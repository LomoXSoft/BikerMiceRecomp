# BikerMiceRecomp

A static recompilation of *Biker Mice from Mars* (SNES, 1994) that runs as a native PC program.

The game's 65816 machine code is translated to C at build time, from **your own** cartridge dump, and
linked against a runtime that provides the console's picture, sound and timing. This repository contains
no ROM, no game assets and no translated game code. Do not share the binaries you build: they contain
code derived from the ROM.

## Supported ROMs

| Region | SHA-1 |
|---|---|
| USA | `3ea3d8b7cf36eba21a9b180a80b645ee0e221bc0` |
| Europe | `6c96e44379ee4cef5556b52cb8205b4a8d50a09b` |

## Building

Requires CMake 3.16+, Python 3, SDL2 and GCC or Clang (on Windows: MSYS2/MinGW).

    mkdir roms                      # put your dumps here as usa.sfc and/or eur.sfc
    cmake -S . -B build -G Ninja
    cmake --build build
    ./build/bikermice

One ROM is enough; only the regions present at build time are included.

## Enhancements

- Widescreen (16:10, 16:9, 21:9) in single-player races: real track and opponents, not a stretched picture.
  Menus and two-player split screen keep the original format.
- Optional removal of the sprites-per-line limit
- Save states, rewind, fast forward, resume where you left off
- Keyboard and game controllers, both rebindable

## Controls

| Key | |
|---|---|
| Arrows, Z X A S, Q W | D-pad, B A Y X, L R |
| Enter / Right Shift | Start / Select |
| F5 / F7, 0-9 | save / load state, choose slot |
| Backspace / Tab | rewind / fast forward (hold) |
| P, O | pause, advance one frame |
| F2 / F3 | widescreen / sprite limit |
| F11, Ctrl+R, Esc | fullscreen, reset, quit |

Everything else is in `bikermice.ini`, created on first start in the user data directory
(`~/.local/share/BikerMiceRecomp` on Linux, `%APPDATA%\BikerMiceRecomp` on Windows).

## How it works

- `tools/recomp.py` follows the control flow and emits C for every (address, register width) state it finds.
- `src/core/cpu_ops.h` defines each instruction once, for both the generated code and the interpreter.
- `src/core/exec.c` dispatches blocks; code the recompiler did not find falls back to the interpreter.
- `src/core/widescreen.c` draws the extra columns from the level data in work RAM.
- `config/*.hints` lists entry points that cannot be found statically. To extend it, record a session with
  `headless ROM --interp --input ... --coverage FILE`, then run `recomp.py ROM --hints config/usa.hints --learn FILE`.

`ctest --test-dir build` runs the recompiled code and the interpreter side by side and compares the complete machine state.

## Roadmap

- Widescreen for two-player split screen
- HUD anchored to the edges in widescreen
- Coverage of all tracks, the shop, battle mode and the ending
- Windows and macOS builds have not been tested yet
