# Native ports: plan

PocketRecast turns a PS4 game the player owns into a native Android program on their phone:
no emulator, no x86 translation while playing. It starts from Bloodborne-Android (see
`native/UPSTREAM.md`), which already does this for one game, and makes it work for others.
The first new game is **CUSA53327** (an Unreal Engine 4 game that already reaches rendering in
PocketOberon); Have a Nice Death (Unity, IL2CPP) comes later.

## How a native port works (as in Bloodborne-Android)

```
player's game folder ──► prepare (decrypt-free SELF parse, link eboot + sce_module libraries
                         into one flat image) ──► recompile (FEX front end ► LLVM ► ARM64,
                         on the phone, a few minutes) ──► libbbaot.so
app ──► game process (one Android process, NDK/bionic)
          ├─ libbbaot.so: the game's code, native ARM64
          ├─ runtime (src/*.c): PS4 system functions the game imports, native
          └─ GPU (gpu/, shadPS4's renderer + shader recompiler) ──► Vulkan ──► Turnip
```

Nothing from a game is stored in the repository or built by GitHub: the app builds everything
game-derived on the player's phone.

## What is tied to Bloodborne today

| Part | Where | What has to change |
|---|---|---|
| Game check | `scripts/game_check.py`, `aot` JSON | Accepts only the Bloodborne 1.09 eboot (sha256). Becomes a per-game profile: serials and, optionally, known builds. |
| Image layout | `scripts/link_modules.py`, `prepare.py`; recompiler `--boot` | Links `libc.prx` and `libSceFios2.prx` at fixed offsets (`+0x56e0000`, `+0x57c0000`). Take the module list from the game's `sce_module` and lay them out in order. Code that hard-codes those offsets (e.g. `runtime_pad.c`) goes. |
| Imports | `src/runtime.c` and `runtime_*_resolve` | Implements the ~750 imports Bloodborne uses ("exact scoped imports for CUSA03173"); the rest go to libc.prx's own exports. Other games import more: see the census below. |
| Game hooks and patches | `gpu/shim/bbport_*` (engine fixes, frame rate, guest hooks, heap sites), `src/runtime_patches.c`, `patches/`, recompiler `variants/` | Bloodborne addresses. Already partly behind `gpu/games/` profiles; move the rest behind profiles so a game without one runs on the generic paths. |
| Extras | `src/runtime_atlas.c` (map), `gpu/bbnet*` (online), cheats, mods, Bloodframe | Bloodborne features. Kept out of other games (off unless the profile turns them on). |
| App | `tools/android/frontend` (`com.ducvd89.bloodborne`, Java) | New app `com.hcode91.pocketrecast` with its own name and icon: game list, build native code, play, About notice naming ducvd89 (see `native/UPSTREAM.md`). |
| Build | `tools/android/*.sh`, `shell.nix` | Upstream builds on a Linux PC. PocketRecast needs a GitHub Actions workflow (NDK, the libraries, the APK), with nothing game-related in it. |

## Milestones

1. **Import** (done): Bloodborne-Android and the Rebuild Tool in `native/`, licence GPL-3.0-or-later.
2. **CI build of the unchanged code**: a GitHub Actions workflow that builds the runtime, the GPU
   library, the on-phone recompiler and the APK, so every later change is checked by a build.
3. **Any game's image**: `prepare`/`link_modules` and the recompiler take the eboot and every
   library in `sce_module` (CUSA53327: `libc.prx`, `libSceFios2.prx`, `libSceNpToolkit2.prx`),
   with no fixed offsets; the game check becomes a profile.
4. **Import census on the phone**: the app prepares the game and lists every function it imports,
   marked implemented, served by a game library, or missing. For CUSA53327 that list is the work
   for milestone 6. (It runs on the phone because the game files never leave it.)
5. **Native code for CUSA53327**: the on-phone recompiler builds `libbbaot.so` for the whole image
   (eboot 87 MB of code, the three libraries). Memory and time on the S23 measured.
6. **Runtime coverage**: implement the missing imports, taking shadPS4's implementations (the same
   ones PocketOberon runs) where the runtime has none: Unreal needs more of the kernel (fixed
   address mappings at 0x4000000000 and 0x6000000000), threads, files (`/app0`, `/savedata0`,
   `/download0`, `/temp0`), save data, app content, user and system services, audio, pad.
7. **First boot**: CUSA53327 to its first frame, then to gameplay. GPU fixes found in PocketOberon
   carry over (EXEC as a 64-bit shader operand, texture quality, the memory-aware collector, which
   upstream already has).
8. **Have a Nice Death**: the same path for a Unity IL2CPP game (about 260,000 functions: a longer
   on-phone build).

## Notes

- 39-bit address space: Bloodborne-Android lifts the image at `0x2b00000000`; CUSA53327 also maps
  memory at fixed addresses up to `0x60xxxxxxxx`. The runtime's memory map has to allow those.
- What PocketOberon has taught us stays useful as a comparison: it shows which system functions a
  game calls and in which order.
