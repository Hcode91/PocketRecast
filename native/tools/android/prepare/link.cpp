#include <algorithm>
#include <cstdio>
#include <unordered_map>

#include "boot.h"
#include "io.h"
#include "ps4.h"

namespace {
constexpr u64 LIMIT = 512u * 1024 * 1024;
const u8 FS_LOAD[9] = {0x64, 0x48, 0x8b, 0x04, 0x25, 0, 0, 0, 0};  // mov rax, fs:[0]

// Rewrite initial-exec `mov rax, fs:[0]` to GS: glibc owned FS on Linux (kept for the same bytes).
u64 patch_fs_loads(Bytes& image, const std::vector<Phdr>& ph, u64 base) {
    u64 patched = 0;
    for (auto& p : ph) {
        if (p.type != 1 || !(p.flags & 1)) continue;
        u128 start = (u128)base + p.vaddr, end = (u128)base + p.vaddr + p.filesz;
        if (end > image.size()) end = image.size();
        size_t at = (size_t)start;
        while (start < end && at < end) {
            const void* f = memmem(image.data() + at, (size_t)end - at, FS_LOAD, sizeof FS_LOAD);
            if (!f) break;
            size_t pos = (const u8*)f - image.data();
            image[pos] = 0x65;
            patched++;
            at = pos + sizeof FS_LOAD;
        }
    }
    return patched;
}

struct Export {
    u64 address;
    u64 kind;
};
struct TableEntry {
    u64 base, size, init, tls_address, tls_memsz, tls_filesz, tls_module;
    std::string file;
};
struct Binding {
    u64 index, address, kind;
};

void put_q(Bytes& image, u64 target, u64 v) { std::memcpy(image.data() + target, &v, 8); }
}  // namespace

void link_modules(const std::string& game, const std::string& out_dir, Boot& boot) {
    static const char* const DEFAULT_MODULES[] = {"libc.prx", "libSceFios2.prx"};
    Module main;
    {
        MappedFile f = read_file(path_join(game, "eboot.bin"));
        main = read_module(f.view());
    }
    main.self.elf = Bytes();  // only the headers, symbols and tables are needed from here on

    std::vector<std::array<u64, 3>> segments = boot.segments;
    std::vector<Rel> relocs = std::move(boot.relocs);
    std::vector<std::string> names = std::move(boot.names);
    Bytes image = std::move(boot.image);
    u64 size = boot.size, entry = boot.entry, flags = boot.flags;

    // identities = {main['identity'](name): i ...}: a dict (first position kept, last index wins).
    std::vector<Ident> id_list;
    std::vector<u64> id_index;
    std::unordered_map<std::string, size_t> id_pos;
    auto set_identity = [&](const Ident& id, u64 index) {
        auto [it, fresh] = id_pos.emplace(id.key(), id_list.size());
        if (fresh) {
            id_list.push_back(id);
            id_index.push_back(index);
        } else id_index[it->second] = index;
    };
    for (size_t i = 0; i < names.size(); i++) set_identity(main.identity(names[i]), i);
    // main_libraries = {identity: key}: the last key of an identity wins.
    std::unordered_map<std::string, std::string> main_libraries, main_modules;
    auto idkey = [](const std::pair<std::string, int>& id) { return id.first + '\0' + std::to_string(id.second); };
    for (auto& [k, id] : main.libraries) main_libraries[idkey(id)] = k;
    for (auto& [k, id] : main.modules) main_modules[idkey(id)] = k;

    auto imported = [&](const Ident& key) -> u64 {
        auto it = id_pos.find(key.key());
        if (it == id_pos.end()) {
            if (!key.valid) raise("TypeError", "cannot unpack non-iterable NoneType object");
            auto l = main_libraries.find(idkey({key.lib, key.libver}));
            auto m = main_modules.find(idkey({key.mod, key.modver}));
            std::string name = (l != main_libraries.end() && m != main_modules.end())
                                   ? key.n + '#' + l->second + '#' + m->second
                                   : key.n + '#' + key.lib;
            set_identity(key, names.size());
            names.push_back(name);
            return names.size() - 1;
        }
        return id_index[it->second];
    };

    std::unordered_map<std::string, Export> exports;  // identity key -> export
    // PocketRecast: libc exports the runtime has host stand-ins for (runtime_extra.c), for host-overrides.txt.
    static const char* const host_override_nids[] = {"8u8lPzUEq+U", "ob5xAW4ln-0", "j4ViWNHEgww", "aesyjrHVWy4",
                                                     "6sJWiWSRuqk", "DQbtGaBKlaw", "9yDWMxEFdJU"};
    std::vector<std::pair<u64, std::string>> host_overrides;
    std::unordered_map<std::string, std::vector<Export>> by_nid;  // (nid, library name)
    std::vector<TableEntry> table;
    u64 base = (size + 65535) & ~(u64)65535;
    u64 fs_patched = patch_fs_loads(image, main.self.ph, 0);
    u64 tls_module = 2;
    for (const char* filename : DEFAULT_MODULES) {
        std::string fname = filename;
        MappedFile f = read_file(path_join(path_join(game, "sce_module"), fname));
        Module m = read_module(f.view());
        f.close();
        std::vector<Phdr> loads;
        for (auto& p : m.self.ph)
            if (p.type == 1 || p.type == PT_SCE_RELRO) loads.push_back(p);
        if (loads.empty()) raise("ValueError", "max() iterable argument is empty");
        u128 modsize = 0;
        for (auto& p : loads) modsize = std::max(modsize, (u128)p.vaddr + p.memsz);
        if ((u128)base + modsize > LIMIT) raise("ValueError", "linked image exceeds probe limit");
        image.resize((size_t)(base + modsize), 0);
        auto mapped = [&](u128 address, u128 length = 8) {
            for (auto& p : loads)
                if (p.vaddr <= address && address + length <= (u128)p.vaddr + p.memsz) return true;
            return false;
        };
        for (auto& p : loads) {
            if (p.filesz > p.memsz) raise("ValueError", fname + ": invalid segment size");
            View src = span(view(m.self.elf), p.offset, p.filesz);
            std::memcpy(image.data() + base + p.vaddr, src.p, src.n);
            segments.push_back({base + p.vaddr, p.memsz, p.flags});
        }
        const Phdr* tls = find_phdr(m.self.ph, PT_TLS);
        u64 module_id = 0;
        if (tls) {
            if (tls->filesz > tls->memsz || !mapped(tls->vaddr, tls->memsz))
                raise("ValueError", fname + ": unsupported TLS layout");
            module_id = tls_module++;
        }
        for (auto& r : m.relocs) {
            if (!mapped(r.target)) raise("ValueError", fname + ": relocation outside image " + hex(r.target));
            u64 target = r.target + base;
            if (r.kind == 8) {
                relocs.push_back({target, 0, (i128)base + r.addend, 0});
            } else if (r.kind == 16) {
                if (r.sym >= m.symbols.size()) raise("IndexError", "list index out of range");
                const Sym& s = m.symbols[r.sym];
                if (!s.name.empty() || s.type != 3 || r.addend || !module_id)
                    raise("ValueError", fname + ": unsupported external TLS relocation");
                put_q(image, target, module_id);
            } else if (r.kind == 1 || r.kind == 6 || r.kind == 7) {
                if (r.sym >= m.symbols.size()) raise("IndexError", "list index out of range");
                const Sym& s = m.symbols[r.sym];
                if (s.section) {
                    if (s.section == 0xfff1) put_q(image, target, checked_q_unsigned((i128)s.value + r.addend));
                    else relocs.push_back({target, 0, (i128)base + s.value + r.addend, 0});
                } else if (!m.identities[r.sym].valid && s.binding == 2) {
                    put_q(image, target, 0);  // weak undefined (module_start/stop)
                } else {
                    u64 rk = s.type == 1 ? 2 : 1;
                    if ((rk == 1 && r.addend) || !(0 <= r.addend && r.addend < 4096))
                        raise("ValueError", fname + ": unsupported import addend");
                    relocs.push_back({target, rk, (i64)imported(m.identities[r.sym]), r.addend});
                }
            } else {
                raise("ValueError", fname + ": unsupported relocation type " + std::to_string(r.kind));
            }
        }
        u64 count = 0;
        for (size_t si = 0; si < m.symbols.size(); si++) {
            const Sym& s = m.symbols[si];
            const Ident& id = m.identities[si];
            if (s.section && (s.binding == 1 || s.binding == 2) && id.valid && (s.type == 1 || s.type == 2)) {
                if (!mapped(s.value, std::max<u64>(1, s.size))) raise("ValueError", fname + ": export outside load segments");
                if (exports.count(id.key())) raise("ValueError", fname + ": ambiguous export");
                Export e{base + s.value, s.type == 1 ? 2u : 1u};
                exports[id.key()] = e;
                for (const char* nid : host_override_nids)
                    if (id.n == nid && s.type == 2) host_overrides.push_back({base + s.value, id.n});
                by_nid[id.n + '\0' + id.lib].push_back(e);
                count++;
            }
        }
        (void)count;
        fs_patched += patch_fs_loads(image, m.self.ph, base);
        auto it = m.dyn.tags.find(12);
        table.push_back({base, (u64)modsize, base + (it == m.dyn.tags.end() ? 0 : it->second),
                         tls ? base + tls->vaddr : 0, tls ? tls->memsz : 0, tls ? tls->filesz : 0, module_id, fname});
        base = (u64)(((u128)base + modsize + 65535) & ~(u128)65535);
    }

    std::vector<Binding> bindings;
    u64 unresolved = 0;
    for (size_t k = 0; k < id_list.size(); k++) {
        const Ident& id = id_list[k];
        u64 index = id_index[k];
        const Export* found = nullptr;
        auto e = exports.find(id.key());
        if (id.valid && e != exports.end()) found = &e->second;
        if (!found && id.valid && id.lib == "libSceLibcInternal") {
            auto c = by_nid.find(id.n + '\0' + "libc");
            if (c != by_nid.end() && c->second.size() == 1) found = &c->second[0];
        }
        if (found) bindings.push_back({index, found->address, found->kind});
        else unresolved++;
    }

    const Phdr* main_tls = find_phdr(main.self.ph, PT_TLS);
    u64 mt[4] = {0, 0, 0, 0};
    if (main_tls) {
        mt[0] = main_tls->vaddr; mt[1] = main_tls->filesz; mt[2] = main_tls->memsz; mt[3] = main_tls->align;
        if (main_tls->filesz > main_tls->memsz || main_tls->memsz > 1024 * 1024 || (u128)main_tls->vaddr + main_tls->filesz > size)
            raise("ValueError", "unsupported eboot TLS layout");
    }
    const Phdr& procparam = require_phdr(main.self.ph, PT_SCE_PROCPARAM);

    std::string path = path_join(out_dir, "boot-linked.bin");
    OutFile out(path);
    Bytes head;
    auto q = [&](u64 v) { head.insert(head.end(), (u8*)&v, (u8*)&v + 8); };
    head.insert(head.end(), {'B', 'B', 'P', 'R', 'O', 'B', 'E', '5'});
    q(image.size()); q(entry); q(segments.size()); q(relocs.size()); q(names.size()); q(flags);
    q(procparam.vaddr);
    for (u64 v : mt) q(v);
    q(table.size());
    for (auto& t : table) { q(t.base); q(t.size); q(t.init); q(t.tls_address); q(t.tls_memsz); q(t.tls_filesz); q(t.tls_module); }
    q(bindings.size());
    for (auto& b : bindings) { q(b.index); q(b.address); q(b.kind); }
    for (auto& s : segments) { q(s[0]); q(s[1]); q(s[2]); }
    for (auto& n : names) {
        if (n.size() >= 128) raise("ValueError", "name too long");
        head.insert(head.end(), n.begin(), n.end());
        head.insert(head.end(), 128 - n.size(), 0);
    }
    for (auto& r : relocs) { q(r.target); q(r.kind); q((u64)checked_q_signed(r.value)); q((u64)r.addend); }
    out.write(head.data(), head.size());
    out.write(image.data(), image.size());
    out.close();

    // PocketRecast: extra-entries-v5.txt, addresses in the eboot's code that the Rebuild Tool's discovery misses. It takes
    // data pointers and follows calls only between the first and the last FDE function, and some games have megabytes of
    // code before their first FDE (CUSA53327: 6 MB; stops at +0x9810, entered through a data pointer, and +0x223e0,
    // reached by direct calls). Below the first FDE: every base-relative pointer and every direct call (E8) target at a
    // 16-byte boundary after padding or a return (function starts, not jump table targets). Code from the first FDE on
    // is left to the tool (v2 listed pointers there too: 124,000 more pseudo-functions, a 28-minute build). The app
    // passes the file to the tool (--extra-entries) for a game other than Bloodborne.
    // v5: direct call targets and switch cases in all of the code. The tool's discovery stops after 16 rounds of
    // following calls, and CUSA53327 has 70 MB of code without FDEs (+0x615b20 to +0x4a82090): it stopped at +0x4996de0,
    // a function reached only by a direct call. Listing the call targets gives the discovery all of them in round 0.
    {
        std::vector<std::array<u64, 2>> exec;
        for (auto& sg : boot.segments) if (sg[2] & 1) exec.push_back({sg[0], std::min<u64>(sg[0] + sg[1], image.size())});
        // The first FDE function: .eh_frame_hdr's sorted table (datarel sdata4, as PS4 SDK binaries have).
        u64 first_fde = ~0ull;
        if (const Phdr* eh = find_phdr(main.self.ph, 0x6474e550u); eh && eh->vaddr + 12 <= image.size()) {
            const u8* h = image.data() + eh->vaddr;
            if (h[0] == 1 && h[3] == 0x3b && h[2] == 0x03) {
                const auto rd32 = [](const u8* q) { return (int32_t)(q[0] | q[1] << 8 | q[2] << 16 | (uint32_t)q[3] << 24); };
                int count = rd32(h + 8);
                if (count > 0 && eh->vaddr + 20 <= image.size()) first_fde = (u64)((i128)eh->vaddr + rd32(h + 12));
            }
        }
        if (first_fde == ~0ull) std::printf("Possible function entries: no .eh_frame_hdr table, whole code segment scanned\n");
        const auto exec_of = [&](i128 a) -> const std::array<u64, 2>* { for (auto& e : exec) if (a >= (i128)e[0] && a < (i128)e[1]) return &e; return nullptr; };
        const auto boundary = [&](u64 a, const std::array<u64, 2>& e, bool anywhere = false) {
            if (a % 16 || (a >= first_fde && !anywhere)) return false;
            const u8 before = a > e[0] ? image[a - 1] : 0x90;
            return before == 0x90 || before == 0xc3 || before == 0xcc || before == 0x00;
        };
        std::vector<u64> entries;
        for (auto& r : relocs) {
            if (r.kind != 0) continue;
            const auto* e = exec_of(r.value);
            if (e && boundary((u64)r.value, *e)) entries.push_back((u64)r.value);
        }
        for (auto& e : exec)
            for (u64 p = e[0]; p + 5 <= e[1]; ++p) {
                if (image[p] != 0xe8) continue;
                const int32_t d = (int32_t)(image[p + 1] | image[p + 2] << 8 | image[p + 3] << 16 | (uint32_t)image[p + 4] << 24);
                const i128 t = (i128)p + 5 + d;
                if (t < (i128)e[0] || t + 4 > (i128)e[1]) continue;
                const u8* c = image.data() + (u64)t;
                if (c[0] == 0x55 && c[1] == 0x48 && c[2] == 0x89 && c[3] == 0xe5 && boundary((u64)t, *exec_of(t), true)) entries.push_back((u64)t);
            }
        // v4: the cases of switches below the first FDE. The tool lifts a pseudo-function only from its entry and does not
        // resolve the jump (lea REG,[rip+table]; movsxd DST,[REG+IDX*4]; add; jmp), so cases nothing else branches to are
        // never lifted and granular does not help (CUSA53327 stopped at the case +0x1a75ad). The table's length comes
        // from the bound check before the jump (cmp IDX,imm then ja/jae/jbe/jb); a switch without one found is left out.
        size_t cases = 0;
        const auto rd32s = [&](u64 o) { return (int32_t)(image[o] | image[o + 1] << 8 | image[o + 2] << 16 | (uint32_t)image[o + 3] << 24); };
        for (auto& e : exec) {
            const u64 lo = e[0], hi = e[1];
            for (u64 p = lo + 64; p + 4 <= hi; ++p) {
                const u8 rex = image[p], op = image[p + 1], modrm = image[p + 2], sib = image[p + 3];
                if (rex < 0x48 || rex > 0x4f || op != 0x63 || (modrm & 0xc7) != 0x04 || (sib >> 6) != 2) continue;
                const unsigned base = (sib & 7) | ((rex & 1) << 3);
                u64 lea = 0;
                for (u64 q = p - 1; q + 48 > p; --q)
                    if ((image[q] == 0x48 || image[q] == 0x4c) && image[q + 1] == 0x8d && (image[q + 2] & 0xc7) == 0x05 &&
                        ((unsigned)(((image[q + 2] >> 3) & 7) | (((image[q] >> 2) & 1) << 3)) == base)) { lea = q; break; }
                if (!lea) continue;
                const i128 table = (i128)lea + 7 + rd32s(lea + 3);
                u64 n = 0;
                for (u64 c = p - 1; c + 64 > p && !n; --c) {
                    const u64 k = (image[c] & 0xf0) == 0x40 ? c + 1 : c;
                    const u8 b0 = image[k], b1 = image[k + 1];
                    const bool slash7 = (b1 >> 6) == 3 && ((b1 >> 3) & 7) == 7;
                    u64 imm, end;
                    if (b0 == 0x83 && slash7) { imm = image[k + 2]; end = k + 3; }
                    else if (b0 == 0x80 && slash7) { imm = image[k + 2]; end = k + 3; }
                    else if (b0 == 0x81 && slash7) { imm = (uint32_t)rd32s(k + 2); end = k + 6; }
                    else if (b0 == 0x3d) { imm = (uint32_t)rd32s(k + 1); end = k + 5; }
                    else if (b0 == 0x3c) { imm = image[k + 1]; end = k + 2; }
                    else continue;
                    for (u64 j = end; j + 1 < p && !n; ++j) {
                        const u8 a = image[j], b = image[j + 1];
                        if (a == 0x77 || a == 0x76 || (a == 0x0f && (b == 0x87 || b == 0x86))) n = imm + 1;
                        else if (a == 0x73 || a == 0x72 || (a == 0x0f && (b == 0x83 || b == 0x82))) n = imm ? imm : ~0ull;
                    }
                }
                if (!n || n > 4096) continue;
                for (u64 i = 0; i < n; ++i) {
                    const i128 slot = table + 4 * (i128)i;
                    if (slot < 0 || slot + 4 > (i128)image.size()) break;
                    const i128 t = table + rd32s((u64)slot);
                    if (t >= (i128)lo && t < (i128)hi && t + 0x10000 > (i128)p && t < (i128)p + 0x10000) { entries.push_back((u64)t); ++cases; }
                }
            }
        }
        std::sort(entries.begin(), entries.end());
        entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
        std::printf("Switch cases: %zu\n", cases);
        std::string text = "# PocketRecast: possible function entries in the eboot (bb-prepare)\n";
        char line[32];
        for (u64 a : entries) { std::snprintf(line, sizeof line, "%llx\n", (unsigned long long)a); text += line; }
        OutFile extra(path_join(out_dir, "extra-entries-v5.txt"));
        extra.write(text.data(), text.size());
        extra.close();
        std::printf("Possible function entries: %zu (extra-entries-v5.txt)\n", entries.size());
    }

    {
        std::string text;
        char line[64];
        for (auto& [address, nid] : host_overrides) { std::snprintf(line, sizeof line, "%llx %s\n", (unsigned long long)address, nid.c_str()); text += line; }
        OutFile out_h(path_join(out_dir, "host-overrides.txt"));
        out_h.write(text.data(), text.size());
        out_h.close();
        std::printf("Host stand-ins for libc functions: %zu (host-overrides.txt)\n", host_overrides.size());
    }
    // PocketRecast: granular-v1.txt, the sites of switch jumps through relative jump tables (lea REG,[rip+table];
    // movsxd DST,[REG+IDX*4]; add; jmp DST), anywhere in the eboot's code. The Rebuild Tool resolves none of them for
    // CUSA53327 ("0 jump tables") and makes granular only the functions its lifter saw (CUSA53327 stopped at +0x226ea, a
    // case of a switch in a pseudo-function). The app passes the file as --granular-funcs: the functions holding these
    // addresses can be entered at every instruction.
    {
        std::vector<u64> sites;
        for (auto& sg : boot.segments) {
            if (!(sg[2] & 1)) continue;
            const u64 lo = sg[0], hi = std::min<u64>(sg[0] + sg[1], image.size());
            for (u64 p = lo + 8; p + 4 <= hi; ++p) {
                const u8 rex = image[p], op = image[p + 1], modrm = image[p + 2], sib = image[p + 3];
                if (rex < 0x48 || rex > 0x4f || op != 0x63 || (modrm & 0xc7) != 0x04 || (sib >> 6) != 2) continue;
                const unsigned base = (sib & 7) | ((rex & 1) << 3);
                for (u64 q = p - 1; q + 48 > p && q > lo; --q) {
                    if ((image[q] == 0x48 || image[q] == 0x4c) && image[q + 1] == 0x8d && (image[q + 2] & 0xc7) == 0x05 &&
                        ((unsigned)(((image[q + 2] >> 3) & 7) | (((image[q] >> 2) & 1) << 3)) == base)) {
                        sites.push_back(p);
                        break;
                    }
                }
            }
        }
        std::string text = "# PocketRecast: switch jumps through relative jump tables in the eboot (bb-prepare)\n";
        char line[32];
        for (u64 a : sites) { std::snprintf(line, sizeof line, "%llx\n", (unsigned long long)a); text += line; }
        OutFile out_g(path_join(out_dir, "granular-v1.txt"));
        out_g.write(text.data(), text.size());
        out_g.close();
        std::printf("Switch jumps through jump tables: %zu (granular-v1.txt)\n", sites.size());
    }

    std::string summary;
    for (auto& t : table) {
        if (!summary.empty()) summary += ", ";
        summary += t.file + "@" + hex(t.base);
    }
    std::printf("Linked modules: %s; %zu native bindings, %llu imports left to the host runtime, fs->gs patched=%llu\n",
                summary.c_str(), bindings.size(), (unsigned long long)unresolved, (unsigned long long)fs_patched);
    std::fflush(stdout);
}
