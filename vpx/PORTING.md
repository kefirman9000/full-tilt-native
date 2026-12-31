# Porting a Visual Pinball X table: the rules

New York (Gottlieb 1976) is the worked example. Everything here was learned from it, the mistakes included.
The Addams Family (Bally 1992) is the example of a table whose rules are in a ROM. Expect the shared code to need changes
for the next table, and add to this file.

## The table's entry in recipes.py
The launcher converts the user's own .vpx files with `library.py` (shipped as FullTiltTables.pyz) and does it again when the
converter changes. A new table needs an entry in `recipes.py`, with the same id and .DAT name as in `KnownTables` in
`launcher/launcher.cpp`, and a line in `KnownList` in `launcher/catalogue.cpp`, with the page of the very version it was made
with, so that users find that one under "Find tables". The version is a hash of the code a table uses, so every change to `convert.py` or `builder.py` makes
the users' computers convert their tables again (a minute each): put changes together. A converter must work from a zip:
read files that come with it through `library.source()`, never by a path next to `__file__`.
Try it: `python3 vpx/library.py SOME_FOLDER`, with the files in `SOME_FOLDER/VPX tables`.

## Rules that are not negotiable
1. **Translate, never invent.** The rules come from the table's script, routine by routine; name the script's routine in
   the C++ comment. What the script does not say is marked `APPROXIMATION` or `TODO`, in the code and in the README.
2. **The table's art, sounds and script are its authors'.** Never commit the .vpx, .directb2s, the converted .DAT, WAVs,
   the preview or `inspect_table.py`'s output.
3. **Look first whether the rules are in the script at all.** Tables that start VPinMAME run the machine's ROM; their
   script holds no rules. `inspect_table.py` says so in its first section. Tell the user before doing anything else.
4. **No other table may change.** Engine changes for these tables stand behind `pb::VpxTable`; changes for one table's
   rules live in its own file.
5. **Look at the picture and play it.** "The self-test passes" is not "it works": see "Traps" below.

## Tables that run a ROM
The user must have the ROM set. Then the rules are not translated, the machine's program runs (`wpc.h`), and the work is
its playfield (`addams.cpp`). This board fits Williams / Bally WPC machines of 1991-93 with a dot matrix, Fliptronics and
pre-DCS sound; others need another board. Learned the hard way:
- **Get the program running on its own first**, in a small test without the engine; it is quick to try things there.
- **Optos are the trap.** A beam's switch is closed while no ball breaks it. The machine's switch test shows raw levels
  and does not tell. Try both: a motor that stops when its end switch *opens* has it the wrong way round. While it was,
  Thing's hand stayed in its box and nothing else looked wrong.
- **Motors stop at once** when their coil goes off (`CoilNow`); pulsed coils count as held for 40 ms (`Coil`).
- **Look at the display for minutes, not once**: an interrupt too many left old pages standing behind the new ones.
- **It wants a machine that works**: with a motor or a ball missing it will not start a game.
- **The first start restores factory settings** and wants a second one; its memory must be kept.
- **A set with one sound chip can be complete.** Run the sound program and see which banks it asks for.
- Score, ball and player: save the memory at each stage of a game and compare.

## The steps
1. `python3 vpx/inspect_table.py TABLE.vpx OUT` : the script, the parts with their events, timers, sounds, cabinet parts.
2. Read the script. List its scoring, bonus, lamps, ball and player handling, awards, tilt. Leave out options, credits,
   VR, shadows, DOF, and the flipper and ball physics helpers (the engine has its own).
3. **The converter**: copy `build_newyork.py` and `newyork_scene.py` to the table's names. Class `TableBuilder`
   (`builder.py`) does the camera, pictures, walls, sounds and the file's frame; `parts.py` makes meshes.
   - `LEFT_OUT` in the scene: VR room, operator menu, high score cards, flipper shadows, anything that moves.
   - Draw everything that never moves first; what moves or lights is a sprite over that picture.
   - The name given to `TableBuilder` is what the engine knows the table by; keep it under 50 characters.
4. **Try it without rules**: a converted table runs on the engine's generic rules. Check picture, walls, plunger, drain.
5. **The rules**: a file `SpaceCadetPinball/TABLE.cpp` with Link, Clear, Handle, TableHandler (and Nudged, Recording if
   needed), its two files in `CMakeLists.txt`, one line in the list in `vpx_rules.cpp`.
6. **The launcher**: a line in `KnownTables` (`launcher.cpp`; there the test for "NEWYORK.DAT" that replaces an older
   conversion needs the new name too) and a guide text in `table_guide.cpp`.
7. Check (below), then the README's list of differences and the release notes.

## Converting by itself
`python3 vpx/convert.py TABLE.vpx OUT` converts a table with nothing set by hand: picture, walls, rubbers, targets, bumpers,
rollovers, flippers, plunger and some holes. It runs on the engine's generic rules. Tried on Twilight Zone and The Simpsons
Pinball Party. `convert.txt` says what was left out and why, `plan.png` shows all walls and ways from above: look at it first when
a shot does not go where it should.

With `--wiring FILE --rom SET.zip` the machine's own program runs the table (WPC boards of 1991-93, Stern's
Whitestar). Lamps, flashers, touches and
rollovers come from the script, ramps from the table's parts; the wiring file adds what neither says plainly (`WIRING.md`).
Twilight Zone is the worked example: about 130 lines, no code of its own but for its clock. What took the time:
- **Which switches are light beams.** Wrong ones look harmless: the lock coil fired on and on. The ROM's texts can tell ("OPTO ..."
  in the French or German switch names), and the program's own switch and clock tests.
- **Where the program keeps player, ball and score**: save the memory at each stage of a game and compare.
- **Low rails** (`Wall134`): the engine has one height; where the real ball is lifted over one, make it a short way.
- **More than four flippers**: The Simpsons Pinball Party has five; the engine had room for four and the fifth stopped the ball.
- **A plain wall says nothing.** One the script listens to gets a sensor (`touch`), which the converter now sees to.
- **One wire of a wire ramp at the ball's height is a fence** (VP's ramp type 5): the converter makes it a wall. Godzilla's captive
  balls live between two of them (`loose`, `pen`).
- **A table without a plunger** has the trigger of its `cvpmImpulseP` in its place.
- **Holes that destroy the ball and make it elsewhere** (`K2.destroyball: K3.createball`): a `way` from the one to the other; a timer
  between them is `after`.
- **Player, ball, score**: `ROM_SHOTS="3 mFILE; ..."` writes the machine's memory at each stage; draining balls meanwhile shows
  which bytes count 1, 2, 3. A second player's start button may only be seen once the game runs.
- **Models that are ramps** (`MetalRamp1`): leave out their walls (`skip`) and give the middle line.

Tried without a ROM (2026-12-31): **Show Boat** (Gottlieb 1961, electro-mechanical: its rules are in the script, which
the app cannot run yet) plays on the generic rules: four flippers, seven bumpers, rollovers, lanes. **Cue Ball Wizard**
(Gottlieb 1992, ROM `cueball`: a Gottlieb System 3 board, not emulated) converts and looks right, but cannot be played: its
shooter lane runs up a ramp (`Ramp389`, height 0 to 50) over two walls 50-55 high (`Wall17`, `Wall18`), and ramps are
ways for the ball only with a wiring file and a ROM (`romtable`'s rails). In generic mode the launched ball climbs to the
walls and falls back, every time.
**Cue Ball Wizard on its ROM** (later the same day): the Gottlieb System 3 board is emulated now (`board gts3`:
SpaceCadetPinball/gts3.*, a 65C02 in m65c02.*; the sound board not yet) and `wiring/cueball.txt` plays a whole game. Found on
the way:
- **Factory settings.** System 3 keeps each setting three times (Cue Ball: 0680, 0700, 0780 + n). At power-on the ROM keeps
  what two copies agree on and loads its defaults where all three differ. An all-zero RAM agrees on 0: coins counted
  nothing, replay read 00. A fresh RAM is filled with a pattern now (address / 128) and the ROM sets itself up.
- **The plunger gate** (`PlungerGate`, 0-104 high) stands across the left wire return (`Ramp2025`, 60 high). A shot ball
  waits there until coil 8: a `hold` with no switch, at 0.63 of the wire (`-Ramp2025@0-0.63`), then `-Ramp2025@0.66-1`.
- **The side panel**: the backglass is the left half of the table's `backdrop` picture (`panel backdrop 0 0 0.42 0.455`).
- **Sound** (`gts3_sound.*`, `oki6295.*`, after PinMAME's gts80s.c): the Y CPU plays the music (YM2151 at 4 MHz, so the
  existing `Ym2151` gives 62500 samples a second) and the speech (OKI6295 at 1 MHz / 132, banks of arom1 and arom2); the
  D CPU plays drums on the DAC. A command is the game's port A, inverted twice; the first one and 0xFF are dropped. No
  reply line: PinMAME reads U5's CA1 as 0. Tested standalone: two coins, start (a ball in the trough, switch 41), then
  the game's music; the machine runs about 9 times faster than real time.
- **The launcher's entry** (`CUEBALL` in `vpx/recipes.py`) converts the table and finds the set from `cueball.zip`; the
  result passes the self-test. What they showed in the picture:
- **Parts under the playfield.** VP hides them; drawn, Show Boat's `Blackout` (a black ramp the table's width, 24 units
  down) covered the whole playfield. Ramps whose top is below 0 are left out now (`not drawn, under the playfield`).
- **Pictures on ramps in wrap mode** (`ALGN` 1: decals, aprons, cards) run 1 at the ramp's start to 0 at its end, as VP's
  ramp ratio (1 - length so far / whole length). Taken the other way, Cue Ball Wizard's apron and cards stood upside down
  and hid the inserts above them. Every table converted before this had the same flip on such ramps.

## Numbers that carry over
| What | Value |
|---|---|
| Scale | 1 VP unit = 0.012; a VP ball (radius 25) is 0.3, about Space Cadet's |
| Axes | world x = (width/2 - x) * 0.012 (mirrored), y = (y - height/2) * 0.012 |
| VP speed | units per 10 ms: engine speed = VP speed * 100 * 0.012 (bumper force, kicker strength) |
| Gravity | 1.763 * sin(slope) per 10 ms squared; New York uses 1628 units / s2 = a slope of 5.3 degrees |
| Camera | elevation 46 degrees, distance 42; lower shows more of the targets' faces and lets the table fill the height |
| Flippers | 805 = 9; how fast they turn and throw (30, 1.1) is set by the engine for every table (`vpx_rules::Link`), a table's rules may change it with `vpx_rules::SetFlipper` (by feel) |
| Plunger | 402 = 50 (by feel); the engine launches directly on release |
| Elasticity | rubber 0.78, flipper 0.70, wood 0.40, metal 0.35 (by feel); bumpers 0.65, set by the engine (`TBumper.cpp`) |
| Slingshot | a third of its force, in VP speed (force 50 = 17) |

Parts: 1000 wall, 1001 plunger, 1002 lamp, 1003 / 1004 flippers, 1005 bumper, 1006 drop target, 1007 drain, 1012 hole,
1015 rollover, 1016 one-way gate, 1033 text box, 1050 pictures the rules switch (reels, backglass lamps). Others exist
(`TPinballTable.cpp`) but have not been used from a converted table yet: 1018 spinner, 1019 standing target, 1021 ramp.

## Traps
- **Walls have one hard side.** A closed outline must run so that its hard side is out (`solid_wall` sees to it). A one-way
  gate laid the wrong way traps the ball in the lane.
- **A wall is flat.** Take a mesh's outline at the ball's height only (z 5 to 48, `hull`), or a plastic's edge blocks the ball.
- **A hole answers with ControlCollision**, not with a "ball captured" message; missing it, the ball stays there for good.
- **The engine frees "stuck" balls.** One waiting on the plunger is not stuck: leave a ball alone for two minutes and see.
- **Bumpers without pictures**: code that swaps a bumper's picture must cope with there being none.
- **The plunger's tip must be seen.** If the table's cover hides it, rest it higher.
- **Lamps**: the engine's glow uses the picture's box; the soft masks in `render.cpp` are for that. Do not light too much.
- **The apron**: parallax hides what is behind it. If it is seated lower, give it `mesh.over` or the ball rolls on top of it.
- **Normals can be wrong in the file**: a grey patch in white art. Set `flat` on that mesh.
- **The cabinet**: tables often have the lockdown bar and rails only among their `VR_` parts. Without them the table ends
  in bare wood.
- **Backglasses are stored unlit**: white is grey there (`lit_glass`).
- **New pictures, old program**: when the number of a part's pictures changes, the program must take the old number too.
- **Sounds**: `snd_roll` (the ball rolling) and `snd_fliphit` (a flipper's rubber) play by themselves when the table has them;
  loudness by speed is the rules' `Loudness`.
- **Stale output**: build into a fresh folder when comparing; a failed build leaves the old files standing.

## Checks before it goes out
- [ ] Self-test, 20 minutes and more, several random seeds: PASS (`ft2/tools/selftest.sh ENGINE FOLDER 1200`).
- [ ] Two players (`Players=2` in imgui_pb.ini): order, each one's score, bonus on the last ball.
- [ ] Every award forced once and compared with the script: extra ball, special, bonus, replay scores, tilt.
- [ ] Real key presses (xdotool): start, launch after a long wait, both flippers, nudge, tilt.
- [ ] A sweep of shots in all directions (`FT2_SWEEP=1`): no ball through a wall, none stuck.
- [ ] Every sound heard, and none far too often (count them).
- [ ] Close-ups at full size: drain frame by frame, plunger, lamps lit and unlit, targets up and down, shadow, all corners.
- [ ] The three picture sizes, and a 1920 x 1080 screen.
- [ ] New York again (and any other converted table) after a change to the shared files.

## Not done yet, for whoever needs it first
Spinners, slingshots with an arm, more than one level of playfield (ramps are ways in `addams.cpp`, on which the ball is
led; multiball, standing targets, magnets and the dot matrix display are there too). The engine has parts for most of these from its other tables; a converted table
has not used them. `newyork.cpp`'s score motor, chimes, lamp map and reels would suit other electromechanical tables:
move them to a shared file when the second one needs them.
