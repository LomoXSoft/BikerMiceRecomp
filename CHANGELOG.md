# Changelog

Newest first. The version is in `VERSION`.

## 0.3.3 - automatic repair of missing build tools
- Windows setup now checks for missing or empty build tools before starting CMake. If the
  compiler is missing, setup reinstalls it without downloading the other tools again.

## 0.3.2 - dynamic third-person camera
- Choose **Isometric (Classic)** or **3rd Person** under **Picture → Camera View**. The game
  shows the four camera sliders only in 3rd Person and remembers their values when you switch.
- The chase camera and headlights now point straight down the starting grid. During hard turns,
  the rider keeps the same drawing between game ticks, including on high-refresh displays.
- The camera stays behind the bike when a crash sends it backwards. Passing a wall or rail
  no longer makes the rider briefly switch poses and jump sideways.
- The chase camera widens the view as the bike speeds up, banks gently into turns and softens
  landings. Each rider in split screen has independent camera movement. The race panel and
  direction hand stay level.
- Adjust chase motion, camera height, distance and field of view in the Picture menu or under
  Show Advanced Options in RecompLauncher. Set motion to 0% and leave the other three at 100%
  for the previous framing.

## 0.3.1 - night racing in the chase camera
- The visual overhaul now works in the chase camera. Headlights turn with each bike, brake lights
  reflect on the road, and shadows soften as riders jump. Torches, lamps and explosions cast a glow.
- Choose Night to race under the stars. City windows light up and street lamps cast pools of light
  beneath their arms. The race panel and direction hand stay bright.
- Beach water moves in both views. Ripples and glints follow the water as the camera turns.
- F6 changes the visual effects and F9 changes the race view independently. Both shortcuts show the
  current camera and visual overhaul setting together.
- The chase camera now shares terrain and lighting work across CPU cores to speed up races,
  especially at night with the visual overhaul enabled. When interpolating motion on high-refresh
  displays, the single-player camera skips drawing frames that would never reach the screen.
- RecompLauncher recognizes two verified ZIPs, one per region, alongside the raw cartridge dumps.
  Easy Setup shows the version it builds and the region it verified.

## 0.3.0 - all 30 tracks from behind
- Press F9 during a race to try the updated chase camera. All 30 tracks now have course-specific scenery,
  with replay tests for both the USA and European releases.
- The view from behind now builds the city from the full palette even during the fade from black. Buildings keep
  their windows, and smoke from the side view no longer follows the camera.
- In the same view, riders turn to show the side facing the camera, nearer bikes cover farther ones, and the
  shadows follow the wheels through a skid.
- On the first city course, guardrails now follow the kerbs around bends. Chain-link fences stay in one piece
  beside buildings, and the boost arrows lie flat on the road.
- In the same chase view, the two concrete jumps and three wooden ramps no longer leave a second image on
  the street. Wooden fences follow the roadside, and the boarded-up buildings have four walls.
- On the first island course, the chase camera follows the wooden ramps and clears the pier on landing.
  The stakes now line the channel, and the palms, signs and carved posts stand on the shore.
- The first island's grassy bank and the blue waterline below the cliffs now follow the bends in the shore
  when seen from behind.
- The Maze now has continuous sewer walls, animated lamps, pipes, pillars and three open arches in the chase
  view. The camera keeps the bike in frame around tight corners. Bats fly over the trap rooms.
- On Jumping Square, hay bales and pickets follow the road, banners stay between their posts, and the metal
  ramps meet the raised platforms. The chase camera clears the jump behind the bike on landing.
- On Moon Base, rails and girders follow the suspended track around each bend. The overhead machines in the US
  game and the boards in the European game stand on the rails. The boost jump clears a glowing grate and fans.
- On Broken Overpass the elevated road keeps its lane markings, kerbs, lamps and guardrails around the
  bends. The concrete jump clears the landing, and the three wooden ramps leave the other lane open.
- On Crab Hill Island the stakes follow both bends of the channel. Palms and totems stand on the headlands,
  the shallows keep their pools and sandbars, and the chase camera clears the ramps on landing.
- Flame Hall's lamps and pipes follow both sides of the road. Four arches span the passages, and the
  ceiling follows the descent into the trap room and the climb back to the start.
- Desert Storm now has a raised finish gate, continuous kerbs and metal ramps, staggered jumps, and
  banners and hay bales along the track. Each striped roadside post has a round shaft, a visible top
  and its own shadow. The camera clears the launch ramps on slow landings.
- On Mercury Base, orange rails and girders follow the suspended road, and the gantries span it.
  Five fans face the striped openings. The boost ramp clears a glowing grate, and the chase camera
  follows the bike as the crane lifts it back onto the road.
- On Corner Corner the guardrails wrap around the first bend and the wooden jumps alternate lanes.
  The timber fences have shaded edges, the chain-link panels follow the kerbs and the boarded-up
  buildings have four walls.
- On Dr. Ino's Island the palms and totems stand on the headland, the ramps follow the three
  small islands and the launch pier clears the landing. The village huts have four walls and
  pitched roofs. The arrow boards and the rows of stakes follow the shoreline.
- Sewer Trap now has a vaulted passage over the starting straight, continuous pipes, and lamps
  between the pillars. Both currents run from barred drains to rows of spikes. The chase camera
  follows the bike as the claw lifts it out of the trap.
- Silent Circuit now has a fenced banked turn, solid striped posts, ridged dirt and raised terraces
  in the chase view. The banners stand outside the kerbs and the two goal posts flank the climb
  on the lane beside the start. The camera clears the jump behind the bike on landing.
- On Venus Base, round green pipes pass through solid steel brackets along the raised road.
  The pipes follow the slopes and join at the bends. Gantries span the track. Eight
  fans face across the track, warning stripes mark the open edges and six floor fans lead to
  the lift. The chase camera follows the bike through a fall and back up on the crane.
- On Twin Road City, the guardrails follow the bends and the wooden fences have shaded edges.
  The outer route has a half-width jump with a clear lane beside it. Boarded buildings enclose
  their lots along both routes, and the dirt patches stay on the inner road.
- Creek Island's two wooden bridges now stand on piles above the water. Palms and carved poles
  follow the raised banks. The stakes mark the channel through the shallows, where three
  staggered jumps leave room to ride alongside them. The checkered finish line spans the sandy lane.
- On Black Walls, the ceiling and red pipes follow the climb and descent. Seven arches span the road.
  Three barred drains feed the currents on the upper floor. The camera stays above the edge
  when the bike falls and the claw lifts it back onto the road.
- On Two & Five, the metal ramps follow the riding surface. Solid barriers line both sides of
  the five flat decks, and striped posts and hay bales mark the bends.
  The six spike plates have raised teeth, the timber stand has four walls
  and the checkered finish line spans the lane.
- On Jupiter Base, round green pipes run through steel brackets down the long descent and
  around the hairpins. Eight gantries span the track. The lights on the lower straight
  sit flush with the deck, and the finish stripe is visible across the upper straight.
- On Snake City, both slopes join a raised road with kerbs, amber rails and street lamps.
  The lower street passes between the bridge supports and under the girders.
  The checkered stripe spans the starting straight.
- On Big Rock Island, two timber bridges cross the water and the sand banks around the hairpin.
  The twin rocks stay in the shallows behind the palms. The camera cuts into the uphill
  side of the bank to keep the bike visible through the turn.
  Wooden supports carry the climb to the summit and the three jumps on the return.
  The finish line spans the whole starting straight.
- Across the Drain has a brick ceiling that rises over the jumps, a stone arch, lamps and pipes.
  Twelve channels run from barred drains to recessed spike walls. The recovery claw carries
  the rider back to the road after a hit.
- On Crown Circuit, the checkered stripe spans the starting straight and the two GOAL signs stand
  on either side of the west jump. Solid rails line all three raised decks. The spikes stand
  above their plates at the first bank, and striped posts and hay bales follow the bends.
- On Saturn Base, orange pipes follow the raised track and stop at both jumps. Five gantries
  stand over the road. Three fans face a striped drop where the camera follows the recovery
  claw. The starting stripe spans the upper straight and the four boosts lead up the stepped climb.
- On Sunset City, the elevated street crosses the home straight on steel piers and jumps
  the next street. Amber rails follow the high bends. The climb and launch ramp have
  raised kerbs, and boarded buildings enclose both brick corners.
- On Whirlpools, the narrow landing pier stands on timber piles beside a separate ramp
  out of the shallows. Palms and carved poles stand on the headlands, round stakes follow
  the bends through the whirlpools, and the finish stripe crosses the sand.
- In King's Labyrinth, four stone arches span the passages and the ceiling rises above
  the two boosted jumps. Five currents flow from barred drains into open drops.
  The recovery claw carries the bike back to the track, and the finish line spans the tunnel.
- On Dragon's Valley, solid kerbs follow both heights of the raised road and the short slope between them.
  Striped stakes, hay bales and banners line the bends. The spikes stand above their plates.
  A checkered stripe spans the starting spur and two GOAL signs flank the climb to the finish.
- On Mars Base, green pipes follow the raised roads, with six gantries over the track.
  The high jump crosses the first straight and the lower jump clears a lit grate.
  Three fans face a striped drop. The recovery claw stays visible there and below the shortcut.
- All five opening courses have wider start and finish markings in the chase view. Square Town has raised
  concrete edges on the jumps and shadows at the foot of buildings. Midsea Island has round timber stakes
  and roadside signs that stay aligned with the track. Lamps in The Maze stand clear of the walls.
  Jumping Square has round pickets and solid kerbs. On Moon Base, green pipes run through steel brackets
  and the overhead machines fade with their supports.
- The turn hand on all thirty courses now points relative to each player's chase camera,
  including in split screen.
- The Windows installer can verify tool downloads when launched from PowerShell 7.

## 0.2.0 - up to 6 players local
- A championship for three to six players, experimental. "2 PLAYERS" on the title screen is "MULTIPLAYER" now and
  opens a list of 2 to 6 players. Two play the game as it always was. Three or more get what two have:
  - Everybody chooses a rider at the same time, with a hand of their own on the screen; the fastest one gets the
    rider. The two panels show the riders of whoever moved last.
  - Everybody has a shop, money, points and parts of their own. Shop and race results are shown for all at once, two
    players to a screen as in the game for two, side by side; who is done reads "READY" until the others are.
  - In a race each player has a view that follows their own bike, with their rank, laps and items, and their lap times
    at the end. Four players get a quarter of the window each, five and six get three views above and the rest
    below, and with three the first player's view is the large one. The race goes on until every player is
    through; who is through rides on by the game's hand.
  - After a round all go on if any player is among the first three, everyone who is gets the credit for it, and the
    ending shows the player with the most.
- Players 1 and 2 play with what the settings give them. Every further player needs a controller, dealt in the
  order they were plugged in; up to eight controllers are seen now, not four. If some are missing, a line says so.
- What a party does not have yet: the battle race and practice; passwords for more than players 1 and 2, so a
  saved state is the way to go on another day; the sound of more than the first view; and vibration for more than
  players 1 and 2. It is not for online play. A key or button does not save or load a state in a party: the
  settings menu does, and a state saved in the results or the shop begins again with the results.
- The views of a race have everything the game for one has: the picture styles, the lights, the night, smooth motion,
  and the view from behind, with a camera behind the bike of each player. Each view is made on a processor core of its
  own for that. On a fast display, smooth motion shows as many pictures between two frames of the game as there is
  time for, at an even pace; if there is none, the game keeps its speed without them.
- With several views the sound keeps a larger reserve (80 ms instead of 50), so that a late picture does not leave a
  gap in the music, and the echo of replaced songs is that of the first view only.
- The hand before the start of a race shows each player of a party their own bike, with their own number, 1P to 6P,
  and each picture glides to that bike; it was the first player's in every view. Players 3 to 6 no longer lose their
  bike off the edge of the picture right after the start.
- Race view from behind: that hand is above the bike it points at. It stood beside it, for one and two players too.
- New test `party_*`: six players from the title screen by way of the choice of the riders and the shop into a race,
  the recompiled code against the interpreter, and the machine of another player's view against the first one's.
  And `views_*`: the pictures of that race, at night and from behind, have to be the same whether the views are made at
  the same time or one after the other.

## 0.1.2 - in the air, from behind
- Race view from behind: Throttle in the air was drawn from the side or from the front, as the game has him,
  while everybody else showed their back. The game keeps his drawing in the air from behind apart from the
  rest of his drawings, and the view did not look for it there. A few more of every rider were in the same
  place, falling, cheering, caught by a whirlwind: those are found now too, and drawn as the game has them.

## 0.1.1 - the races from behind, experimental
- Race view, experimental: *From behind* in the settings, page Picture, or F9 in a race. The races are seen from
  behind your bike, with the track in 3D. Nothing is added to the game for it: the ground is the track's own
  picture laid over the height map the game drives on, and what the picture has standing on it, houses, fences,
  palms, walls, rails, is stood up where its foot is. The riders are the game's own drawings of each machine from
  the side the camera sees. The counters stay where they are, two players get a view each, and it works in every
  format. The race itself does not change, so save states and online play are as before.
- Each kind of track is built as one scene from the game's own drawings, not taken pixel for pixel from the picture,
  which shows everything from one side only. City: the houses are solid, with a roof and four walls; a house the
  picture hides behind a raised road is built like the others of its size, and a street lamp holds its arm over the
  street from whichever side it is seen, and the band of a fence hangs between its posts. Fortress: brick walls with
  their lanterns on both sides of the road, the near one built from a piece of the far one; a wall between the
  camera and the bike is cut down to its coping, and the camera stays inside the walls. Factory: the pipe rail on
  both edges of the deck, its posts drawn from the side the camera is on, and the truss below it, the machines
  standing around it, also one the picture shows behind a rail. Beach and desert: a cliff or the flank of a pier is
  the side of the ground itself, and the side the picture does not show is given what the other side of the same
  block shows; a hut turns to the camera like a palm does, and the strips painted on the road lie flat.
- The beach has its piers and scaffolds as decks on posts: the sea shows between the posts and under the deck,
  with the deck's shadow on it, and a row of stakes in the water is a row of stakes. The sea goes on to the horizon
  on every side, so a rock far out stands in the water. A ramp seen from its back has the ground's own look, and
  ground the picture hides behind something is filled in from the ground beside it.
- The camera comes down with the bike off a jump, so the whole bike stays in the picture. A street lamp right at
  the camera is left out as a whole, not its post alone. An arch or a post painted in front of a fortress wall no
  longer pulls a strip of that wall out into the road.
- Where one road of the city crosses over another, each view shows the road its rider is on.
- Fortress, tidied: where the picture cuts a wall down to a stump so that the road behind it shows, has an arch
  across the road, or draws the top of a wall in steps along a climbing road, the wall is built whole from a
  piece of it; and the road under such a stump or arch is plain road, not the stump lying flat on it. A wall is
  no longer cut beside a rider who rides right along it, and that rider is not hidden by it. The camera goes
  round its rider when the bike backs into a corner, keeps more room from the walls there, and stays out of the
  spiked panels in a wall.
- Beach and desert: the sides of a bank or pier that the picture does not show look like the cliff the track has
  elsewhere. Factory: a machine that stands under a raised road is no longer lifted onto it, and tall thin
  leftovers along the edges are gone. City: fences and ruined walls stand on one straight line, so from the side
  their boards and bricks are even.
- City, the ruins: a broken house front is one wall again. What the picture has above a window opening, its
  arch and the boards nailed across it, used to stand somewhere behind the wall, each piece on its own, so
  that the wall fell apart into stripes up close. And the wall is as thick as its end shows: it has a back
  and a far end, and through the windows the back of it is seen.
- Factory: a machine out beyond the far rail that the rail hides in part no longer leaves a slice of itself
  standing on that rail, a tall slab against the sky; the slice goes where the rest of the machine is, and
  a machine the rail hides all along is one thing out there that faces the camera. Columns one or two
  pixels wide that stood far above what is beside them, hairs against the sky, are cut down.
- Factory, the towers: the machine that stands some hundreds of times out around each track is taken from the
  tiles it is made of and stood up whole, one thing that faces the camera. A sign or a rail in front of one
  used to cut it into slices that stood apart, and one with its body in the lower layer lay flat on the
  nothing with only its head standing. What a sign hides of one half is the other half, mirrored.
- Factory, the rails: more of the far rail is built like the near one, also where the picture has it a row up
  or down on the steps of an edge; it was a jumble of stripes there when seen along its length. The rail of
  an edge that runs straight up the picture is no mast any more, and a piece of what hangs under an edge no
  longer stands far out on the nothing.
- Factory, the rail itself: the piece of rail that is built has its pipe from post to post. The shadow under
  the pipe has the colour of the nothing around the track, the piece was taken to end there, and so a rail
  was posts that stood apart with rests of the picture's own rail between them. With the whole piece more of
  the far rail is found and built, and up a slope as well, where the picture has a level rail of its own.
- What is drawn large, a wall, a rail or a lantern near the camera, has the steps of its slanting lines
  rounded: a corner of a pixel takes the colour of the two pixels it lies between where those are alike.
- What stands right before the camera thins out through a mesh and is gone before it reaches it, in place of
  a few pixels of a wall filling the side of the picture. Not in the fortress, where walls are all there is.
- Factory, the gaps in the rail: beside such a gap the map has a patch of ground the picture leaves empty, a
  pit to fall into. It was taken for road, so a rail and what hangs under it were built around it, pieces
  of pipe flying off beside the track. A pit is nothing now, the rail ends where the picture ends it, and
  the nothing beside a raised road no longer shows that road's own picture a second time, far below.
- Factory, the signs: the sign that hangs over the road is taken out of the picture whole and stood up as
  one board on its pipe at the rail, across the road as the game has it, as high over a raised road as the
  picture shows. It was cut into columns before, each standing where its lowest pixel was: pieces of a
  board all over the road. Its writing reads from both sides, and it fades before the camera reaches it.
- Factory, the far rail: where the picture has a few columns of it apart from the rest, they stood as a
  thing of their own that turned to the camera, a piece of rail drawn the game's way in the middle of a
  rail that is built: posts facing the wrong way, and no straight pipe. They are rail like the rest.
- A sky for each kind of track, where the view had one colour running into another above the horizon. City: a
  hazy day, the sun behind thin cloud, the roofs of the town far off. Beach: heaped clouds, the sun, islands.
  Fortress: night, stars and a moon, crags and a wall with its towers. Desert: a low sun between table rocks.
  Factory: smoke, a glow low down, chimneys with their lights. It is a ring around the track that turns as the
  camera turns, so it shows which way the road bends. No picture is added for it: it is worked out when a
  track starts, in flat steps of the few colours a sky of this game would have.
- Known limits of this view: no lights and no night; things that are sprites in the game, items and dust, only
  appear when the game's own picture has them; a raised road has pillars but no underside; a rider right at the
  camera is left out; an arch over a fortress road is left out; a wall beside the road shows large pixels
  as it comes near, until the mesh takes it: its slanting lines are rounded, the pattern of its bricks is
  not; in the factory a rail that the camera looks straight along is a thin line.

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
