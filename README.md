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

## Install on Windows

Windows 10 or 11 (64-bit), about 2 GB of free space and your own dump (`.sfc`, `.smc`, or a `.zip` with one inside).

- **With [RecompLauncher](https://recomplauncher.com):** it uses `BikerMiceRecomp-v0.2.0-Windows-x64.zip` from the
  [releases](https://github.com/LomoXSoft/BikerMiceRecomp/releases), asks for your dump and builds the game. Picture and
  sound settings are on the game's page. Saves and settings stay in the launcher's data folder for the game.
- **Without it:** unpack the same ZIP into a folder of your own and double-click `install.bat`. Then play
  `game\bikermice.exe`. To update, unpack the new ZIP over the folder and run `install.bat` again.

The first build downloads about 270 MB of free build tools (llvm-mingw, CMake, Ninja, Python, SDL2) from their official
sources into the game's folder, each checked against a fixed SHA-256. Nothing is installed in Windows and no admin
rights are needed. If it fails, the reason is in `install.log`. **Never attach ROMs or built games to an issue.**

## Building

Requires CMake 3.16+, Python 3, SDL2 and GCC or Clang (on Windows: MSYS2/MinGW).

    mkdir roms                      # put your dumps here as usa.sfc and/or eur.sfc
    cmake -S . -B build -G Ninja
    cmake --build build
    ./build/bikermice

One ROM is enough; only the regions present at build time are included.

### Windows

Install [MSYS2](https://www.msys2.org), open its **UCRT64** terminal and run:

    pacman -S --needed git mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,python,SDL2}
    cd /x/BMFM-Recomp               # the folder of this repository; ROMs go to its roms folder
    cmake -S . -B build -G Ninja
    cmake --build build
    cp /ucrt64/bin/SDL2.dll build/
    ./build/bikermice.exe

LLVM's clang works as well, together with the Visual Studio Build Tools, CMake, Ninja, Python and the `VC` development
package of [SDL2](https://github.com/libsdl-org/SDL/releases). In PowerShell, with `$sdl` set to the unpacked package:

    cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_RC_COMPILER=llvm-rc "-DSDL2_DIR=$sdl/cmake"
    cmake --build build
    copy $sdl/lib/x64/SDL2.dll build

`build/bikermice.exe` and `build/SDL2.dll` are all that is needed to run the game. Visual Studio's compiler is not supported.
`cmake-mingw.cmake` cross-compiles the same program on Linux.

## Enhancements

- Widescreen (16:10, 16:9, 21:9) in races, split screen included: real track and opponents, not a stretched
  picture. The menus fill the screen too, and the race panel sits at its edges.
- A settings menu inside the game, for controller and keyboard: picture, sound, buttons and keys, save states,
  and how to play, which the game itself never explains
- Vibration: crashes, hits, landings, turbos and rough ground
- Lighting: the lamps, torches, flames, explosions and lightning that the game paints light what is around them.
  Every machine has its own headlight, most a brake light, and riders in the air cast a soft shadow. A beam
  shows as a round spot on the wall it meets, lights a rider on the side it comes from, and glints on metal.
  A lamp stays on its bike in every drawing, and looks up with it in a wheelie
- The sea of the beach tracks moves: its ripples sway, wavelets come and go, foam runs up the shore and around
  the rocks, and the sun glints on it. The game draws it once and it stands still
- *Visual overhaul* in the settings: one switch for the new artwork, the lighting, the shadows and the sea, off = the game
  as it was
- *Time of day* in the settings, with Visual overhaul on: *Night* dims the tracks, lights the city's street lamps
  and windows, and leaves the headlights to see by. The game has no night of its own; it is off unless you choose it.
- *Race view* in the settings, experimental: *From behind* shows the races from behind your bike, the track in 3D,
  built from the picture and the height map the game already has, under a sky for each kind of track. The race
  itself is the same; the lights and the night are not in this view, and it has rough spots. Off unless you choose it
- *Multiplayer* on the title screen: two players as in the original, or, experimental, three to six on one screen. All
  choose their riders at once, each has a view of their own in the race and money, points and parts of their own in
  the shop. The lights, the night, smooth motion and the view from behind work in every view. Players 3 to 6 need a
  controller each.
- Picture styles: sharp pixels, smooth, rounded edges, or the glow and lines of a 90s television, flat or curved
- Motion interpolation for displays of 75 Hz and more
- Replacement music from your own files
- Two-player games over the network, with rollback, started from the settings menu
- Optional removal of the sprites-per-line limit
- Save states, rewind, fast forward, resume where you left off
- Keyboard and game controllers, both rebindable; each player chooses a controller or the keyboard

## Controls

| Key | |
|---|---|
| Z / S | speed up / brake |
| Left, right | steer |
| A / X | attack / use item |
| Q / W | power slide or ram, left / right |
| Down, up | lean back or forward in a jump; menus |
| Enter / Right Shift | pause / select |
| F1, or hold L3 + R3 | settings menu; the game waits behind it, except online |
| F5 / F7, 0-9 | save / load state, choose slot; the settings can give both a key and a controller button of your own. With two players or a party only the settings menu saves and loads |
| Backspace / Tab | rewind / fast forward (hold) |
| P, O | pause, advance one frame |
| F2 / F3 / F4 | widescreen / sprite limit / motion interpolation |
| F8 | picture style: sharp, smooth, rounded edges, 90s TV, curved 90s TV |
| F6 | visual overhaul on or off: the new artwork, the lighting and the shadows, to compare with the game as it was |
| F9 | race view: from the side as the game has it, or from behind your bike (experimental) |
| F11, Ctrl+R, Esc | fullscreen, reset, quit |

All settings are also in `bikermice.ini`, with a few more than the menu has. It is created on first start in the user data directory
(`~/.local/share/BikerMiceRecomp` on Linux, `%APPDATA%\BikerMiceRecomp` on Windows, or the folder in the environment
variable `RECOMPLAUNCHER_DATA`).

## Replacement music

Put Ogg Vorbis or WAV files into a folder `music`, either in the folder you start the game from or next to
`bikermice.ini`. The file name is the number of the song, for example `music/43.ogg`. Sound effects and voices
stay, songs without a file play as usual. Files loop as a whole; name one `43.once.ogg` to play it only once.
`music_volume` in `bikermice.ini` adjusts the level. Numbers known so far, the same in both regions:

| Song | |
|---|---|
| 4a / 4b | intro / title screen |
| 4d | player selection |
| 4e / 4f | track introduction / start of the race |
| 43 | race (first track) |

## Online play

In the settings menu (F1, or hold L3 + R3), page Online:

1. One player chooses *Host a game* and gives the other one their address. The page shows it, and *Copy my address*
   puts it on the clipboard. The program asks the host's router to let players from the internet in (UPnP) and shows
   the address the internet sees. Where the router does not answer, the page shows the address in the home network.
   Over the internet it is then the host's public address, and the port has to be forwarded by hand.
2. The other player enters it at *Host's address* (typed, pasted with Ctrl+V, or with a controller) and chooses
   *Join a game*. `ADDRESS:PORT` works too.
3. Once both are connected the game starts from the beginning. Choose a two-player mode at the title.

Both players need the same version of this program and a ROM of the same region. The game uses UDP port 7245
(`net_port`). The host's router opens it by itself if it has UPnP switched on; the port is given back when the session
ends. *Router port: By hand* (`net_upnp = 0`) leaves the router alone. Some providers share one address among many
customers; then nobody can join from the internet, and the page says so. Windows may ask the host whether the program
may use the network. The host's picture format and input delay apply to both sides. Save states, rewind, pause and fast
forward are off during a session. Your own game waits meanwhile and is back when the session ends. Traffic is not
encrypted, and the host accepts the first player who connects.

From the command line:

    bikermice --host                # player 1
    bikermice --join ADDRESS        # player 2, or ADDRESS:PORT

To try it on one computer, start the program twice and join `127.0.0.1`.

## How it works

- `tools/recomp.py` follows the control flow and emits C for every (address, register width) state it finds.
- `src/core/cpu_ops.h` defines each instruction once, for both the generated code and the interpreter.
- `src/core/exec.c` dispatches blocks; code the recompiler did not find falls back to the interpreter.
- `src/core/widescreen.c` finds the extra columns: from the level data in work RAM in races, from fitting
  parts of the picture in the menus.
- `src/core/scenery.c` fills the ground that some tracks leave empty, with copies of what the track consists of.
- `art/` holds the pictures of this project; `tools/art.py` turns them into C during the build.
- `src/core/dsp.c` tracks which voices belong to the music, so that replaced songs can be left out of the mix.
- `src/port/menu.c` draws the settings menu and `src/port/riff.c` computes its guitar.
- `src/core/party.c` makes the game for two one for up to six: the riders the computer would steer get players, the
  tables for two players are moved to where six have room (`tools/party_sites.py` finds the instructions that use
  them), and every view of a race, and every two players in the shop, are a machine of their own, on a thread of
  its own (`src/core/crew.c`). What a machine or its picture remembers is marked `PER_VIEW`: each thread has its own.
- `src/port/rumble.c` feels crashes and turbos by watching the riders in work RAM; it never writes to it.
- `src/port/icon.c` runs the game during the build until its logo appears, and makes the program's icon and the
  picture behind the settings menu from it.
- `src/port/net.c` runs frames with a guess of the remote input and replays them from a saved state if it was wrong.
- `config/*.hints` lists entry points that cannot be found statically. To extend it, record a session with
  `headless ROM --interp --input ... --coverage FILE`, then run `recomp.py ROM --hints config/usa.hints --learn FILE`.

## Tests

`ctest --test-dir build --output-on-failure -j 3`

- `lockstep_*` run the recompiled code and the interpreter side by side and compare the complete machine state:
  the attract mode, a single-player race and the menus.
- `party_*` play six players from the title screen into a race: the recompiled code against the interpreter, and the
  view of another player against the first one's, which have to be the same race.
- `views_*` compare the pictures of that race, at night and from behind, made at the same time on several threads and
  one after the other.
- `netplay_*` play a two-player race between two processes over a simulated line (10 % loss, 15-22 ms each way) and
  compare the result with the same race played offline. By hand, in two terminals; both must print the same number:

      build/nettest roms/usa.sfc host 47300 3600 10 15
      build/nettest roms/usa.sfc join 47300 3600 10 15

## Status

Early version. All tests pass for both regions on Windows 11, and passed on Linux before 0.0.1. For both regions a
script has also raced the championship on Hard, all 30 tracks in the game's order, to the credits, and the five rounds of
Normal to their ending. It got extra points and prize money where it was too slow to qualify. It also raced in battle
mode and bought parts in the shop. The interpreter came to the same result in every one of these races. Vibration
was felt on a real controller, and two players were tried with a keyboard and a controller. The lighting and the
sea of 0.1.0 were checked in pictures taken from played races, and played by hand only in part. The view from
behind of 0.1.1 is experimental: it was checked in pictures of all 27 tracks of the European game, with two
players on one track only, and hardly played by hand. The championship for three to six of 0.2.0 is experimental
too: scripts played it with three, five and six players over a few races in both regions, and it was tried by hand.
The end of a round, nobody going through and the ending were reached by changing the game's memory. A whole
championship with that many people was not played. Not tested so far: online play over the internet, macOS, and the
views of a party on Linux.

## Roadmap

- Remaining song numbers for replacement music

## License

The code of this project is under the [GPL-3.0](LICENSE). `third_party/stb_vorbis.c` is public domain or MIT, see the
file. The licence does not cover `art/`, which shows a character and a sign from the game. Biker Mice from Mars is a
trademark of its respective owners; this project is not affiliated with them.
