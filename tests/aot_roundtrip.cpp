// Ahead-of-time cache round trip: translate a guest function into a cache file, then load the
// cache at a different address and run it.
#include "core/fex/fex_guest_engine.h"
#include "core/guest_cpu/fex_guest_cpu.h"
#include <FEXCore/Core/X86Enums.h>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <sys/mman.h>
#include <unistd.h>

namespace {
class Bridge final : public Core::Fex::GuestBridge {
public:
  Core::Fex::EngineResult<bool> Invoke(Core::GuestCpu::HleCallFrame&) override {
    return Core::Fex::EngineFailure {Core::Fex::EngineStage::Bridge, ENOSYS};
  }
};
std::atomic_int Faults {};
void OnSegv(int sig, siginfo_t* info, void*) {
  if (Core::Fex::HandleCodeCacheFault(info->si_addr)) { ++Faults; return; }
  std::fprintf(stderr, "unexpected fault %p\n", info->si_addr);
  _exit(3);
}
} // namespace

int main(int argc, char** argv) {
  const bool generate = argc > 1 && std::strcmp(argv[1], "gen") == 0;
  const uintptr_t base = generate ? 0x200000000ULL : 0x300000000ULL;
  void* code = mmap(reinterpret_cast<void*>(base), 0x2000, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
  void* stack = mmap(nullptr, 0x4000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (code == MAP_FAILED || stack == MAP_FAILED) return 2;
  // f(n): rax = 0; for (rcx = n; rcx; --rcx) rax += rcx*rcx; also rip-relative load; hlt
  const uint8_t fn[] = {
      0x31, 0xc0,                         // xor eax, eax
      0x48, 0x89, 0xf9,                   // mov rcx, rdi
      0x48, 0x89, 0xca,                   // L: mov rdx, rcx
      0x48, 0x0f, 0xaf, 0xd1,             // imul rdx, rcx
      0x48, 0x01, 0xd0,                   // add rax, rdx
      0x48, 0xff, 0xc9,                   // dec rcx
      0x75, 0xf1,                         // jnz L
      0x48, 0x03, 0x05, 0xe5, 0x0f, 0x00, 0x00, // add rax, [rip+0xfe5] -> base+0x1000
      0xf4,                               // hlt
  };
  std::memcpy(code, fn, sizeof(fn));
  const uint64_t extra = 1000;
  std::memcpy(static_cast<char*>(code) + 0x1000, &extra, 8);
  mprotect(code, 0x1000, PROT_READ);

  Core::Fex::AotModuleInfo info;
  info.Name = "test.prx";
  info.Base = base;
  info.Size = 0x2000;
  info.FileId = 0x1234;
  info.CodeRanges = {{base, 0x1000, true, false}};
  info.FunctionOffsets = {0};
  Core::Fex::AotRegisterModule(info);

  struct sigaction sa {};
  sa.sa_sigaction = OnSegv;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, nullptr);

  Bridge bridge;
  auto backendResult = Core::FexGuestCpuBackend::Create(bridge);
  if (std::holds_alternative<Core::GuestExecutionFailure>(backendResult)) { std::puts("backend fail"); return 1; }
  auto backend = std::move(std::get<std::unique_ptr<Core::FexGuestCpuBackend>>(backendResult));
  if (generate) {
    const int rc = Core::Fex::AotGenerate();
    std::printf("generate rc=%d\n", rc);
    return rc;
  }
  Core::GuestExecutionRequest request;
  request.Rip = base;
  request.Rsp = reinterpret_cast<uintptr_t>(stack) + 0x4000 - 16;
  request.Rflags = 1U << 1;
  request.Gpr[FEXCore::X86State::REG_RDI] = 10;
  request.MappedRanges = {{base, 0x1000, true, false},
                          {reinterpret_cast<uintptr_t>(stack), 0x4000, false, true}};
  auto threadResult = backend->CreateThread(request);
  if (std::holds_alternative<Core::GuestExecutionFailure>(threadResult)) { std::puts("thread fail"); return 1; }
  auto thread = std::move(std::get<std::unique_ptr<Core::FexGuestCpuBackend::Thread>>(threadResult));
  auto run = backend->Run(*thread);
  if (std::holds_alternative<Core::GuestExecutionFailure>(run)) { std::puts("run fail"); return 1; }
  const auto state = std::get<Core::GuestExecutionState>(run);
  const auto rax = state.Gpr[static_cast<size_t>(FEXCore::X86State::REG_RAX)];
  std::printf("rax=%llu (expect 1385) cache_page_faults=%d\n", (unsigned long long)rax, Faults.load());
  (void)backend->DestroyThread(thread);
  return rax == 1385 && Faults.load() > 0 ? 0 : 1;
}
