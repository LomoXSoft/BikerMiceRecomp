# Changelog

Newest first. The version is in `VERSION`.

## 0.1.0 - lights that work, a sea that moves
- Lighting: what shines in the game now lights what is around it. The lanterns on the fortress walls, the torches on
  the beach, the lamps and the glowing edge in the factory, and on every track flames, explosions, the electric blue
  and lightning. The counters and signs of the game stay as they are, and in split screen each view keeps its own
  light. Only the picture changes; the game does not know about it.
- Headlights: every machine throws light on the road ahead of it, each with the lamps its drawing has: Throttle's
  one big lamp with blue glass, Modo's white one at the top of the fork, Vinnie's long narrow beam, Grease Pit's small
  orange lamp, the wide light of the two round yellow globes on Karbunkle's walker, and the two red lamps on the
  front of Limburger's tub. Each lamp glows where the drawing has it, whichever way the machine is turned, and the
  beam points the way the machine is drawn, also while it slides. The light lies on the ground of the track: it climbs ramps, stops at ledges, and goes
  behind the walls and fences that the riders go behind. Where a beam meets something that stands, a wall of the
  fortress or the factory, a fence, a post, the front of a house in the city, it shows on it as a round spot, bright
  in the middle, and faint where it only grazes it. In the city and the desert it goes on over the pavement and the
  sand beside the road. Those with a rear light show red behind them when they slow down hard. The jet
  under Karbunkle's walker glows between its legs while he is in the air.
- A rider in the beam of another is lit on the side the light comes from, in the colour of that lamp, and the far
  side stays as it was. The polished metal of the machines, the chrome of the bikes and the shine on Limburger's tub,
  answers to light with a small glint.
- Shadows: the grey disc that the game puts under a rider in the air is a soft shadow now, which darkens the ground
  and takes the light that falls on it.
- The lamp of a bike stays on the lamp in every drawing the game has of it: leaning into a turn, in the air, and
  reared up on the back wheel. In a wheelie the lamp looks up, so its beam leaves the road, and what stands ahead is
  lit higher up. Before, the glow stayed where the lamp is while riding straight.
- A rider that has fallen in the sea shows no headlight until the crane has set it back on the track, and neither
  does one that a bomb has burnt to a heap. Water that splashes and the dolphins of the beach are not lights.
- The sea of the beach tracks moves. The game draws it once and it stands still; now its ripples sway, wavelets come
  and go on the open water, foam runs up the shore and around the rocks that stand in the sea, and by day the sun
  glints on it. It holds to the track, and it is the water alone: sand, riders and the game's counters stay as they
  are. Part of Visual overhaul.
- *Visual overhaul* on the Picture page: one switch for every change to the game's look, the new artwork, the
  lighting and the shadows. Off shows the game as it was. It takes the place of *New artwork*; `new_art` in an older
  `bikermice.ini` is read as `overhaul`. F6 switches it.
- *Time of day* on the Picture page, with Visual overhaul: *Night* holds the races in the dark. The tracks are
  dimmed, what shines stays bright and lights more around it, the street lamps and the windows of the city are
  lit, the torches at the door of the beach hut burn, and the headlights are what one sees by.
  The game itself has no night; this is new, and off unless you choose it.
- Online: while you host, the program asks your router to let players from the internet in (UPnP), and gives the port
  back when the session ends. The page then shows the address the internet sees. It says so when the router does not
  answer, refuses, or sits behind another router or an address shared by the provider. *Router port: By hand* turns
  this off.
- Online page: *Copy my address* puts your address on the clipboard, the one from the internet if it is known.

## 0.0.6 - a device for each player, save slots with pictures
- The brick wall behind the status panel and the password goes on naturally at the sides of a wide picture. It was
  a mirror image of the original part before.
- Player select in a wide picture: to the right it shows what the game's own map of the scene has there, the runway
  with its arrows, fireworks in the sky and the end of the crowd. To the left, where the map has nothing, the crowd goes
  on along the stage. Both sides were mirror images before, with a black bar through the crowd.
- Races in a wide picture: the puff of smoke that drifts over a track, and what other tracks have in its place, is
  shown once and crosses the whole screen. It came back every 256 columns before, so the same one could be seen twice.
- Vibration: the controller knocks while the bike rattles over rough ground, like the brown bricks of the first track.
- Controls page of the settings: its first row switches between player 1 and player 2, and each of them chooses the
  keyboard or one of the controllers. "Automatic" is as before: a free controller, and the keyboard. Up to four
  controllers are seen, and any of them works in the menu.
- New artwork: the game's own option screen, plain black until now, has the blue band that the game puts behind its
  riders, and on it the game's logo in the same blue. Both are made by the program: the band is counted out line by
  line, the logo is the one the build takes from your ROM. It fades with the screen, works in every picture format,
  and goes away with the new artwork switched off.
- Online page: while you host, your address and the port stand out in gold in the text.
- Save states: the settings show a picture of the moment a slot was saved, with the day and the time, before you save
  over it or load it. The number keys that choose a slot say when it was saved too. States saved by older versions
  have the time, and no picture.
- Saving and loading a state can have a key and a controller button of your own, on the Controls page. They are empty
  until you choose them; F5 and F7 work as before. Saving or loading that way says so over the game, which also shows
  in fullscreen.
- In a game for two players no key or button saves or loads a state, F5 and F7 included, so that nobody does it by
  accident. The settings menu still does.
- The second keyboard layout, for two players on one keyboard, has keys of its own from the start: I, J, K, L and the
  keys around F. It was empty before.

## 0.0.5 - online from the menu, every track raced
- Online games start from the settings menu: a new page to host or to join, with the address typed, pasted or entered
  with a controller. It says what it is waiting for and what to check when nobody answers.
- Your own game waits during an online one and is back afterwards, exactly where it was.
- When a player leaves, the other one is told at once. A host with another version, with the other region's game or
  already playing says so instead of staying silent. Both players need this version.
- The menu shows the names of its pages with more room, four at a time. Moving arrows show where there are more.
- The Controls page says what each button does in a race instead of its name on the console, with a line of explanation.
- Quick presses in the menu each have their own sound, and leaving the Sound page is no longer silent.
- The controller shakes at the first impact of a landing too, not only when the bike comes down again after the bounce.
- The credits after the last round of Hard fill the screen in the wide formats.

## 0.0.4 - options, how to play and vibration
- Settings menu inside the game: F1, or hold L3 + R3. Picture, sound, the keys of both players, the buttons of the
  controllers, save states, restart and quit. Changes show at once and are kept. Behind it is the game's logo, taken
  from your own dump during the build.
- New picture styles, in the menu or with F8: rounded edges, and the glow and lines of a 90s television, either flat or
  stronger and with curved glass.
- The garage around the shop is there for two players too, one in each half, and in 4:3 and 16:10 it has pictures of its
  own in which nothing is cut off. With the new artwork off, 4:3 is the original picture as before.
- How to play, a page of the settings menu: riding, turbos and jumps, attacks and items, the riders and how to win,
  with the buttons or keys you have set.
- Vibration: controllers shake with crashes, hits, landings, turbos and earthquakes. In two-player games each rider
  feels their own. A switch in the menu turns it off.
- The triggers of a controller can be used as buttons.
- Smooth motion is even: every picture in between shows the moment at which the display shows it.

## 0.0.3 - scenery and a garage
- Widescreen: no more plain dark ground beside the city, cave and pipe tracks. The city goes on with its own
  pavement and buildings, more towers stand below the pipes, and the caves have a floor far below.
- Widescreen: the riders drive off the player select screen instead of stopping at its edge.
- New artwork: in widescreen the shop is a whole garage instead of a strip between dark bands (one player). F6 or
  `new_art` in `bikermice.ini` turns it off.

## 0.0.2 - full widescreen
- 16:9, 16:10 and 21:9 fill the screen in the menus too, and from the first moment of a race.
- The race panel sits at the edges of the screen. A new rank is shown whole, and clouds drift over the full width.
- The race menu shows the whole brick wall; the shop has its own wall on both sides.
- The program has an icon, made from your own dump during the build, and its window shows the version.

## 0.0.1 - first public preview
- Biker Mice from Mars (SNES, USA and Europe) as a native Windows program, built on your PC from your own dump.
- Widescreen races, split screen included; smooth motion for displays of 75 Hz and more; replacement music;
  two-player games over the network; save states, rewind and fast forward.
- `recomplauncher.json` and a release ZIP that RecompLauncher builds from. The same ZIP has `install.bat` for
  installing without it.
- Started by RecompLauncher, the game keeps settings and saves in the launcher's folder.
