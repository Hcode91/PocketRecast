# PocketRecast

Tools for turning PS4 games you own into native Android builds.

PS4 games are built in very different ways, so PocketRecast has one route per kind of game and
shares what they have in common:

| Route | Games | How |
|---|---|---|
| `engines/unity` | Unity games built with IL2CPP | Recover the content and the code structure from the game, rewrite the game's own scripts in C#, build with the matching Unity version for Android |
| static recompiler (planned) | Other engines and custom C++ | Translate x86-64 to ARM64 ahead of time, with native versions of the PS4 libraries and GPU |

## Layout

- `tools/` – shared tools that read PS4 game files (SELF/PRX to ELF, IL2CPP metadata inventory, …)
- `engines/unity/` – the Unity route: project template and Android build
- `games/<title id>/` – per-game settings and notes

This repository contains only PocketRecast's own code. It never contains game files, game assets
or code recovered from a game: every player supplies their own copy, and per-game work lives
outside this public repository.

## Tools

```
python3 tools/self2elf.py eboot.bin eboot.elf
python3 tools/il2cpp_inventory.py global-metadata.dat
```
