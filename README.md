# PocketRecast

Tools for turning PS4 games you own into native Android builds.

Everything is generated **on the player's phone from their own dump**: the converter translates
the game's x86-64 code straight to ARM64 ahead of time and runs it with native versions of the
PS4 libraries and GPU. Individual functions can then be rewritten as readable code that is
checked to behave bit for bit like the original. See [docs/PLAN.md](docs/PLAN.md).

## Layout

- `tools/` – shared tools that read PS4 game files (SELF/PRX to ELF, IL2CPP metadata inventory, …)
- `engines/unity/` – Unity-specific helpers (IL2CPP metadata, engine conventions)
- `docs/` – design and plan
- `games/<title id>/` – per-game settings and notes

This repository contains only PocketRecast's own code. It never contains game files, game assets
or code recovered from a game: every player supplies their own copy, and per-game work lives
outside this public repository.

## Tools

```
python3 tools/self2elf.py eboot.bin eboot.elf
python3 tools/il2cpp_inventory.py global-metadata.dat
python3 tools/function_inventory.py eboot.elf
```

## Native ports

PocketRecast is moving to native ports: the game's code is compiled once, on the phone, into an
ARM64 library and runs with native versions of the PS4 system functions and shadPS4's renderer,
with no emulator. The code for this is in `native/`, starting from ducvd89's Bloodborne-Android and
its Rebuild Tool (see [native/UPSTREAM.md](native/UPSTREAM.md)); the plan, starting with
CUSA53327, is [docs/NATIVE_PORT_PLAN.md](docs/NATIVE_PORT_PLAN.md).

## Licence

GNU General Public License version 3 or later (`LICENSE`). Parts of `native/` were published
under GPL-2.0-or-later and are used here under version 3; the recompiler's additional terms are
in `native/tools/recomp/ADDITIONAL_TERMS.md`.
