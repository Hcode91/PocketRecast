# Where this code comes from

`native/` is the starting point of PocketRecast's native ports. It is a copy of two projects by
**ducvd89**, taken on 2026-12-06 and changed from here on:

| Here | Project | Commit | Licence |
|---|---|---|---|
| `native/` (everything except `tools/recomp/`) | [Bloodborne-Android](https://github.com/ducvd89/Bloodborne-Android) | `c1c479a` (2.4.0) | GPL-2.0-or-later |
| `native/tools/recomp/` | [Bloodborne Android Rebuild Tool](https://github.com/ducvd89/Bloodborne-android-rebuild-tool) | `6ebb33b` (1.3.0) | GPL-3.0-or-later with the additional terms in `tools/recomp/ADDITIONAL_TERMS.md` |

Bloodborne-Android itself builds on [bloodborne_pc / bbport](https://github.com/deadinside28/bloodborne_pc)
and vendors parts of [shadPS4](https://github.com/shadps4-emu/shadPS4) (GPL-2.0-or-later); see
`gpu/VENDOR.txt`, `NOTICES` files and each file's own header.

Because the recompiler is GPL-3.0-or-later, PocketRecast as a whole is distributed under the
**GNU GPL version 3 or later** (`LICENSE` at the top of the repository).

## Attribution and changes

- Copyright notices, author attributions and `tools/recomp/ADDITIONAL_TERMS.md` are kept as they
  are. PocketRecast is a different program with its own name: it is not Bloodborne-Android or the
  Bloodborne Android Rebuild Tool and is not endorsed by their author.
- Files changed by PocketRecast say so in a `PocketRecast:` comment where they change, as
  upstream marks its own changes with `bbport:`.
- Any interactive version (the app) keeps an About notice naming ducvd89, both projects'
  repositories and the licences, as the recompiler's additional terms ask.
- Left out of the copy: the upstream git history, device photos and donation badges
  (`docs/images`, `docs/donate`) and the issue templates. `README.upstream.md` is upstream's
  README as it was. Third-party submodules are pinned to upstream's commits in `.gitmodules`.

Nothing here contains code or data from any game. Native code for a game is generated on the
player's device from their own files and never stored in this repository.

## PocketRecast changes to the imported code

- tools/android/host.sh: on CI, use all runner cores and no CPU pinning.
- tools/android/build_bionic.sh: use the Boost version found in the header packages (CI installs 1.92.0, as upstream).
- tools/android/ci/setup_linux.sh (new): the Linux/GitHub Actions equivalent of tools/android/macos/setup.sh.
- App renamed: package com.hcode91.pocketrecast, label PocketRecast, version 0.1.0; the menu's About notice names the
  original projects and author and says this is a modified version. The update check is off (it would offer the original app).
- Generic game mode (BB_GENERIC=1): a game folder whose title id is not a Bloodborne one is accepted (GameCheck.java), built
  without Bloodborne's hook sites, patch variants and PC manifest (AotBuildService.java), started without Bloodborne's
  patches (run-bionic.sh) and without the GPU library's hooks into Bloodborne's code (gpu/shim/bbgpu.cpp).
- tools/android/build_release_runtime.py: BB_NO_GAME_PATCHES=1 packs the runtime without the Bloodborne patches.
- tools/android/build_frontend.sh: BB_GENERIC_BUILD=1 builds the APK with the runtime but without the game's icon.
- tools/android/ci/pocketrecast-debug.keystore: a debug signing key for CI builds (not a release key).
- src/runtime_extra.c (new): system functions other games call that the runtime lacked, matched by NID.
- src/runtime.c: imports matched by NID across games' library numbering; src/probe.c: BB_STUB_IMPORTS.
- tools/android/prepare (bb-prepare): writes data/extra-entries-v2.txt (data pointers to function starts the Rebuild Tool's
  discovery may miss); the app passes it and past misses (logs/aot-misses.log) as --extra-entries for another game.
- cpu/guest_cpu_aot.cpp: the start-up check skips units that reach into unmapped parts of the image.
- tools/android/prepare: granular-v1.txt (switch jumps through relative jump tables), passed as --granular-funcs with past misses.
- tools/android/prepare: extra-entries-v5.txt also lists the cases of bounded switches and every direct call target with a frame prologue in all of the code (the tool never lifts unreached cases of pseudo-functions, and its discovery stops after 16 rounds).
- cpu/guest_cpu_native.cpp: BB_CPUID_NO_SSE42 (set for other games) hides SSE4.2 from CPUID.
- Host stand-ins for libc string functions with SSE4.2 instructions: guest_cpu_override (cpu), runtime_libc_override (src/runtime_extra.c), host-overrides.txt (bb-prepare), loaded by src/probe.c.
