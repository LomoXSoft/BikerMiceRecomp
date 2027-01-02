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

- **RecompLauncher** offers the latest release checked by the [store](https://recomplauncher.com/game/bikermicerecomp).
  This can trail [GitHub Releases](https://github.com/LomoXSoft/BikerMiceRecomp/releases/latest).
  Easy Setup shows the version being built and checks the ROM inside your ZIP. Repacking the ZIP can
  change the launcher's verification badge even when the ROM is identical. You can also select the extracted
  `.sfc` directly. Picture and sound settings are on the game's page. Saves and settings stay in its data folder.
- **To install manually**, unpack the Windows ZIP from GitHub Releases into a folder of your own
  and double-click `install.bat`. Then play
  `game\bikermice.exe`. To update, unpack the new ZIP over the folder and run `install.bat` again.

The first build downloads about 270 MB of free build tools (llvm-mingw, CMake, Ninja, Python, SDL2) from their official
sources into the game's folder, each checked against a fixed SHA-256. Nothing is installed in Windows and no admin
rights are needed. If it fails, the reason is in `install.log`. **Never attach ROMs or built games to an issue.**

If an older installer stops at 72% and CMake says `x86_64-w64-mingw32-clang.exe` is missing,
close setup and rename `build-tools\compiler` to `build-tools\compiler.old` in the installation
folder. Run Easy Setup or `install.bat` again to download a fresh compiler. If it disappears
again, check your security software's protection history and include the new `install.log` in your report.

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
- **F6** toggles *Visual overhaul* in either camera. It controls the new artwork, lighting, soft shadows and moving sea.
  You can keep the chase camera with these effects off or use them in the original side view.
- *Time of day* in the settings, with Visual overhaul on: *Night* dims the tracks, lights the city's street lamps
  and windows, and leaves the headlights to see by. The game has no night of its own; it is off unless you choose it.
- **3rd Person** (experimental) gives all 30 tracks a 3D chase camera. Press **F9** during a race or
  choose *Picture → Camera View → 3rd Person* in the settings. The camera uses each track's artwork and
  height map to place ramps, rails, bridges and buildings. The turn hand follows each player's view,
  including in split screen. *Isometric (Classic)* is the default. **F9** keeps your visual overhaul setting.
  Choose *Picture → Time of day → Night* to race under the stars with the headlights and street lamps on.
- **Chase motion** widens the view at speed, banks into turns and softens landings. Each player's
  camera follows their own bike. Select *3rd Person* to reveal four sliders under *F1 → Picture*.
  In RecompLauncher, also select *Show Advanced Options*. Set motion from 0% (steady) to 100% (full),
  with 65% as the default. Camera height, distance and field of view each range from 90% to 110%.
  For the 0.3.1 framing, use 0% motion and 100% for all three.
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
| F6 | toggle the visual overhaul while keeping your current camera |
| F9 | switch between Isometric (Classic) and 3rd Person while keeping your visual effects |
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

With both cartridge dumps available, CTest runs 76 tests. These include a chase camera replay for
each of the 30 tracks in each region. The first five also check the width of the start line on both
sides of the bike.

- `lockstep_*` run the recompiled code and the interpreter side by side and compare the complete machine state:
  the attract mode, a single-player race and the menus.
- `party_*` play six players from the title screen into a race: the recompiled code against the interpreter, and the
  view of another player against the first one's, which have to be the same race.
- `chase_*` compare the first city race with the camera on from the start and switched on after the fade from black.
  Once the camera settles, both runs must show the same pictures. They also check the guardrail on a straight
  in the European race and around a bend in the US race. The US replay checks the landing and the turn hand.
- `camera_*` compare steady and dynamic night races at different lens settings. They check that the
  race and item slot stay the same and that drawing extra frames leaves the camera motion unchanged.
- The practice replays also capture consecutive frames with `--burst first,last` at five tight
  turns and one island impact. They check for sudden shifts in the rider's position.
- `lighting_*` check headlights, brake lights, shadows, night scenery and the race panel in the city from behind.
  They check that the water moves on the first island and compare single-threaded and parallel renders
  of the same night race.
- `island_*` ride the first island in both regions. They check the camera switch, the sand beneath the bike,
  the bends in both shorelines and the rows of wooden stakes. The US replay also checks the turn hand.
- `maze_*` ride The Maze in practice mode in both regions. They check the camera switch, rider framing in the
  first bend, pipes and arch clearance, and the floor traps. The US replay also checks the left turn signal.
- `circuit_*` ride a lap of Jumping Square in both regions. They check the camera switch, the banner at the
  first turn, the metal ramps, the left turn signal and the chequered jump after the boost strips.
- `moon_*` ride a lap of Moon Base in both regions. They check the camera switch, the overhead machine or
  board, the clear road beneath it, the width and continuity of both pipes, the turn signal and the boost arrows.
- `overpass_*` ride Broken Overpass in both regions. They check the camera switch, lane markings, the turn
  hand and guardrail on the high bend, the concrete jump and the open lane beside the wooden ramps.
- `crab_*` ride a lap of Crab Hill Island in both regions. They check the camera switch, the shoreline,
  the summit palms, the stakes on both banks, the turn hand and the sand beside a half-width jump.
- `flame_*` ride a lap of Flame Hall in both regions. They check the camera switch, walls, four arches,
  turn hand, boost arrows, descending ceiling, trap plates and climb back to the upper passage.
- `storm_*` ride a lap of Desert Storm in both regions. They check the camera switch, goal posts and kerbs,
  turn hand, regional banners, metal climbs, the tops and sides of roadside pickets and the chequered
  ramp back to the start.
- `mercury_*` ride Mercury Base in both regions. They check the gantries, crosswind fans, striped edges,
  turn hand, rails and boost jump. A second run checks the crane lifting the bike after a fall.
- `corner_*` ride a lap of Corner Corner in both regions. They check the camera switch, the continuous
  guardrail at the first bend, the two half-width wooden jumps, the timber fence and the turn hand.
- `ino_*` ride a lap of Dr. Ino's Island in both regions. They check the camera switch, clifftop palms,
  wooden ramp, shoreline, turn hand and the village huts from two directions.
- `trap_*` ride a lap of Sewer Trap in both regions. They check the camera switch, arch, pipes,
  turn hand, currents and spike walls. The US run also checks the recovery claw.
- `silent_*` ride Silent Circuit in both regions. They check the camera switch, start stripe, striped
  posts, bank fence, turn hand, finish ramp and flags, ridged landing and terrace banners.
- `venus_*` ride Venus Base in both regions. They check the camera switch, pipe ends and brackets, turn hand,
  overhead gantry, side fans, striped edges and lift. A second run checks recovery after a fall.
- `twin_*` ride both routes through Twin Road City in both regions. They check the camera switch, turn hand,
  guardrail, half-width jump, landing, timber fences, boarded buildings and dirt patches.
- `creek_*` ride Creek Island in both regions. They check the camera switch, finish line, turn hand, raised palms,
  timber bridges, shoreline, stakes and three staggered jumps in the shallows.
- `black_*` ride Black Walls in both regions. They check the camera switch, finish line, turn hand, pipes,
  arches, currents, drain and the view down the return slope.
- `two_five_*` ride Two & Five in both regions. They check the camera switch, finish line, turn hand,
  striped posts, boost strips, metal ramps, ramp barriers, spike plates, landing and timber stand.
- `jupiter_*` ride Jupiter Base in both regions. They check the camera switch, start stripe, green pipes,
  bracket tops, gantries, turn hand, descent, lower hairpin, inset lights and return climb.
- `snake_*` ride a lap of Snake City in both regions. They check the camera switch, finish stripe, turn hand,
  ramp kerbs, amber rails, boarded buildings and the view both over and under the bridge.
- `big_rock_*` ride a lap of Big Rock Island in both regions. They check the camera switch, finish stripe,
  timber bridge, rocks in the shallows, bank cutaway, turn hand, posts, summit climb and jump supports.
- `across_*` ride a lap of Across the Drain in both regions. They check the camera switch, finish stripe,
  walls, pipes, turn hand, ramps, currents, grates, spikes, recovery claw and the arch on the return.
- `crown_*` ride Crown Circuit in both regions. They check the camera switch, starting stripe, turn hand,
  bank, spikes, deck rails, elevated boost, striped posts, goal signs and the banner at the last bend.
- `saturn_*` ride Saturn Base in both regions. They check the camera switch, starting stripe, pipes,
  gantries, turn hand, jump ramps, side fans, warning stripes, inset lights, stepped climb and recovery claw.
- `sunset_*` ride a lap of Sunset City in both regions. They check the camera switch, starting stripe,
  turn hand, uphill kerbs, high rails, launch ramp, brick corners and both crossings from below.
- `whirlpools_*` ride a lap of Whirlpools in both regions. They check the camera switch, finish stripe,
  turn hand, raised palms, jumps, landing pier, shallow ramp, timber stakes and whirlpools.
- `labyrinth_*` ride a lap of King's Labyrinth in both regions. They check the camera switch, finish line,
  turn hand, four arches, climb, boost ramps, high ceiling, currents, drain grates, trap plates and European signs.
- `valley_*` ride a lap of Dragon's Valley in both regions. They check the camera switch, starting stripe,
  turn hand, striped stakes, split boost, spikes, banners, high boost, kerbs, metal climb and GOAL signs.
- `mars_*` ride a lap of Mars Base and miss the shortcut in both regions. They check the camera switch,
  green pipes, gantries, start stripe, turn hand, inset lights, jumps, boosts, fans, open drops and recovery claw.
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
sea of 0.1.0 were checked in pictures taken from played races, and played by hand only in part.

The chase camera remains experimental. Scripted replays cover all 30 courses in both regions, but they
sample specific routes and camera angles. The championship for three to six players is also experimental.
Scripts played it with three, five and six players over a few races in both regions, and it was tried by hand.
The end of a round, nobody going through and the ending were reached by changing the game's memory. A whole
championship with that many people was not played. Not tested so far: online play over the internet, macOS, and the
views of a party on Linux.

## Roadmap

- Remaining song numbers for replacement music

## License

The code of this project is under the [GPL-3.0](LICENSE). `third_party/stb_vorbis.c` is public domain or MIT, see the
file. The licence does not cover `art/`, which shows a character and a sign from the game. Biker Mice from Mars is a
trademark of its respective owners; this project is not affiliated with them.
