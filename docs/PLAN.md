# PocketRecast plan: on-device recompile, then bit-accurate rewrite

Everything that comes from a game is produced **on the player's phone, from the player's own
dump**. This repository and its GitHub Actions builds only ever contain PocketRecast's own code:
the converter app, the runtime and the tools. No game files, no translated game code and no
decompiled game code are stored here or in any build artifact.

## Why not "generate C and compile it on the phone"

Static recompilers such as PS2Recomp turn each instruction into C and compile the result. That
works for a PS2 game, but a Unity PS4 game is far bigger. Have a Nice Death (CUSA43438), counted
with `tools/function_inventory.py`:

| Module | x86-64 code | Functions |
|---|---|---|
| eboot (Unity engine) | 27.9 MB | 35,389 |
| Il2CppUserAssemblies (game scripts, IL2CPP runtime, GC) | 60.7 MB | 224,850 |
| libc | 1.1 MB | 3,505 |

That would be well over a gigabyte of generated C. Compiling it on a phone would take many hours
and more memory than the game itself. So PocketRecast translates **straight from x86-64 to
ARM64 machine code** on the phone, using a translator built into the app, and only uses C for
the small parts a player chooses to rewrite.

## Stages

### 1. Find every function (on device)

- Function starts from each module's unwind table (`.eh_frame_hdr`), which covers nearly every
  compiled function.
- Method addresses and names from IL2CPP metadata (`global-metadata.dat`) for the game scripts.
- Imports and exports from the module's dynamic tables, matched to PS4 library names.
- Targets found by following direct calls and jump tables.

### 2. Translate to ARM64 ahead of time (on device)

- Decode x86-64, translate to an intermediate form and emit ARM64, reusing the FEX
  decoder/IR/backend that the PS4 core already ships, run once per function instead of at
  play time.
- Keep x86 behaviour exactly: flags, SSE/AVX results, floating-point rounding and x86 memory
  ordering (stores stay in program order, including vector and string stores).
- Indirect calls and jumps look up a table of translated functions. Anything not found
  (code the analysis missed) falls back to the existing just-in-time translator, so the game
  still runs while coverage improves.
- Output: one translated-code cache per module, written next to the game on the phone and
  rebuilt automatically if the game files change.

### 3. Native PS4 libraries

The game calls PS4 system libraries for threads, files, time, video, audio and graphics. These
are native Android code already written for the PocketOberon PS4 core (the HLE layer, AvPlayer,
the GNM-to-Vulkan renderer) and are shared rather than rewritten.

### 4. Bit-accurate rewrite, one function at a time (optional, on device)

A function can be replaced by readable C/C++ that must behave **exactly** like the original:
same outputs, same memory writes, same floating-point results for the same inputs.

- The app generates a readable starting point for a chosen function from the player's dump
  (names and types come from IL2CPP metadata), shown and edited on the phone.
- A test harness runs the original translated function and the rewrite side by side on
  recorded inputs and compares every output bit for bit. Only a matching rewrite is used.
- Floating point stays exact by compiling without contraction or reassociation
  (`-ffp-contract=off`, no fast-math) and by calling the game's own maths routines.
- Only rewrites the player makes are compiled on the phone, so the compile stays small.
- Rewrites are derived from the game, so they stay on the player's phone. What can be shared
  publicly is PocketRecast's own code and settings that contain no game code.

What rewrites are for: touch controls, texture-quality and memory options, performance fixes
and bug fixes that are impractical to do on translated machine code.

## First milestones

1. **Inventory** – `tools/function_inventory.py` (done) and a combined report per game:
   modules, functions, imports, IL2CPP methods.
2. **Translator prototype** – done in PocketOberon (patch `0015-aot-code-caches.patch`). Rather
   than a new translator, it uses FEX's own code cache format: the core registers every PS4
   module with FEX, translates all functions from the unwind tables into cache files on the
   phone, and maps them back in when playing (pages relocated on first use, just-in-time
   fallback for the rest). Covers every module at once, not just PS4Util.
   `tests/aot_roundtrip.cpp` checks the round trip: translate at one address, load at another,
   run, compare.
3. **Coverage on Have a Nice Death** – translate every module and record how often the game
   falls back to the just-in-time translator.
   Each play session writes the blocks it still had to translate to `codemap-*.bin` next to the
   caches; their size is the fallback count, and the next translate run includes them.
4. **Converter app** – pick a dump folder, convert with progress, then launch.
5. **Rewrite harness** – side-by-side checking for one function.
