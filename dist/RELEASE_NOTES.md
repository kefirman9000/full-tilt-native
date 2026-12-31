**Full Tilt Native**: Full Tilt! Pinball tables running natively on Windows 10/11 (64-bit), with no original game programs involved.

**What's in it**
- `FullTiltPinball.exe` — table library launcher (a card per table)
- `FullTiltEngine.exe` — the game engine (built on the SpaceCadetPinball decompilation)

**Game data is not included.** Copy your original game folders into `Put game files here` and start `FullTiltPinball.exe`: tables are found and sorted automatically.

**New in 0.22.0: Medieval Madness (Williams, 1997)**
- Converted from JPSalas' Visual Pinball 9 table (VP91x 2.4.3, a .vpt) and run by the machine's own program: castle with drawbridge
  and gate, moat, catapult, both ramps, the damsel's tower, Merlin and the trolls. No sound from the machine yet: its sound board
  is still to come. It needs your own table file and ROM set (`mm_109c.zip`).
- Tables of Visual Pinball 8 and 9 (.vpt) can be dropped in as well. Others than this one play with simple rules.
- The outline of converted tables is smooth against the backdrop.
- New York: a ball could get wedged beside the posts of the lanes D and E, above the flippers. New York is converted again by
  itself if its original files are in the Visual Pinball screen.

**New in 0.21.0: find Visual Pinball tables**
- Visual Pinball > Find tables: over 2,300 tables to search by name, maker or year, from the community's Virtual Pinball
  Spreadsheet. Tables with their full rules in Full Tilt come first, with the version they need. "Open page" opens the author's
  page in your browser; you sign in and download there.
- New downloads are taken in by themselves: when a table, or a ROM set for one of these tables, arrives in your Downloads folder,
  it is converted and added. It begins with the first page you open, can be switched off, and leaves other downloads alone.
- .7z and .rar packs can be dropped in where Windows can unpack them.

**New in 0.20.1: the background shows through around converted tables**
- Options > Graphics > Backdrop > Transparent table background did nothing on converted tables: they stood in a black box, and with
  the 1995 look the black had faint dots. Now the backdrop fills the whole window. The option is switched on once by this update.
- Behind these tables the ambient glow takes its colours from the playfield.

**New in 0.20.0: drop Visual Pinball tables in, and they stay up to date by themselves**
- The launcher has a second screen, "Visual Pinball". Drag a table (.vpx), its ROM set or a whole pack (.zip) into the window: it is
  converted on your computer and appears in the library. If a ROM set or another file is missing, the screen says which one.
- "Read from a folder..." uses the tables and ROM sets in a folder of yours where they are. Nothing in it is copied or changed.
- When a new version of Full Tilt converts a table better, it is made again by itself. New York, The Addams Family, Twilight Zone,
  The Simpsons Pinball Party and Godzilla need their original .vpx (and ROM set) here once for that.
- New: Cue Ball Wizard (Gottlieb, 1992), run by the machine's own program. No sound yet. It needs your own .vpx and ROM set
  (`cueball.zip`).
- Any other .vpx can be converted too; it plays with simple rules until its own rules or its machine are supported.
- The converter (about 30 MB) is fetched once, when the first table is added. Your tables and ROM sets are never sent anywhere.

**New in 0.19.1: fifteen balls**
- Options > Ball, for every table: steel, softer and satin steel, two like Full Tilt's, gold, copper, eight ball, moon, lava, disco
  ball, crystal, beach ball, plasma and an eyeball. The standard ball of converted tables is polished steel with a dark upper
  half; Full Tilt's and Space Cadet's tables keep their own as the standard one.

**New in 0.19.0: Godzilla (Sega, 1998)**
- Converted from its Visual Pinball table and run by the machine's own program: its display, sound, lamps and rules, one to
  four players. The ramp to the flying saucer's spiral, the tower with its bridge, the hole that keeps the ball for two
  seconds, three captive balls that run round the tower, the small third flipper. The table's files (picture, sounds, the
  machine's ROM) are not included. Not yet played through by a person; the multiballs have not been seen in the tests.
- The dot matrix displays of all converted tables: the outermost dots were cut by the frame.
- For developers: wire ramps are drawn as wires; tables without a plunger; loose captive balls (`vpx/WIRING.md`).

**New in 0.18.5: a new steel ball, a ball that lies still, and new table files always replace the old ones**
- Converted tables: a ball held on a raised flipper lies still instead of trembling, and is no longer sent back to the plunger as
  "stuck". Slow touches hardly bounce now, and a bounce no longer gives the ball extra way.
- Converted tables: the standard ball is polished steel with two lamps in it, in the manner of Marble Drop's steel marble. Full
  Tilt's and Space Cadet's tables keep their own ball. Options > Ball has one like Full Tilt's as well.
- The newest conversion of a table now always wins, whatever its file date and wherever older copies still lie; a table's zip may
  also be put straight into the tables folder. A card with older files says so.

**New in 0.18.4: the ball's shadow**
- Converted tables: the shadow now starts right at the ball. Before, a thin bright rim and a light spot under the ball had none.

**New in 0.18.3: New York's name**
- New York stood in the library as "NEWYORK" when an early version of the launcher had added it. It gets its proper name; a name
  of your own stays. The game window shows the name of a converted table, not "Space Cadet".

**New in 0.18.2: New York's newer table files**
- The table's picture (the steel bar at the front, the side rails) and its sounds are in the table's own files, not in the program:
  an update of the program does not bring them. New York's card now says so when its files are older ones.
- A converted table's zip can be put into `Put game files here` as it is; the launcher unpacks it. With several copies of a table
  there, the newest one counts.

**New in 0.18.1: a classic side panel, the display above the table, no more double tables**
- A table added by a version of the app that did not know it yet stood in the library a second time after an update, without its
  machine's ROM: no lights, no rules, ramps that did nothing. The launcher now moves it to its proper place, with its scores and
  music, and adds the missing ROM files. If both copies are there, only the working one shows; nothing is deleted.
- The Addams Family, Twilight Zone and The Simpsons Pinball Party have a side panel like Space Cadet's: a grey frame with the
  art on top (for The Simpsons the machine's backglass, in its true proportions), under it the machine's display, the message box
  and a mission box with the scores. This needs a new conversion of the table.
- New option for every table: the dot matrix display above the table (Options > Graphics > Dot Matrix Display > Above the table).

**New in 0.18.0: The Simpsons Pinball Party (Stern, 2003)**
- A new table with its real rules, run by the machine's own program: display, music and speech, the living room on the upper
  playfield with its own flippers, the couch and its multiball, the TV, the garage, Itchy & Scratchy, the Comic Book Guy, Otto and
  Bart's captive ball. It is the first table with Stern's boards, so others of that maker and time are now within reach.
- `vpx/convert.py` makes it from your own copy of the Visual Pinball X table (version 4.0) and the ROM set (`simpprty`). The
  table's art and sounds and the ROMs are not included.
- First version: tested by the engine's automatic player on Linux, not yet played by a person on Windows. The machine's tiny
  display inside the TV does not show yet.

**New in 0.17.0: Twilight Zone (Bally, 1993)**
- A new table with its real rules, run by the machine's own program as The Addams Family is: display, music and speech, the
  door, the slot machine, both ramps with their diverters, the three-ball lock and multiball, the working clock, the gumball machine
  with the white Powerball, and the upper playfield with its two magnets.
- It was made by a new converter, `vpx/convert.py`, which works from any Visual Pinball X table; you need your own copy of the table
  (version 2.1) and the ROM set (`tz_94ch`). The table's art and sounds and the ROMs are not included.
- First version: tested by the engine's automatic player on Linux, not yet played by a person on Windows.

**New in 0.16.2: better flippers, and updates without a second window**
- New York and The Addams Family: the flippers no longer stutter when they hit the ball. They are stronger, and when you
  flip now decides how hard and where the shot goes. No new conversion of the tables is needed.
- The launcher updates itself in its own window: you see the progress and can go on playing. Afterwards you choose
  "Restart now" or "Later"; only a restart opens a new window, in the same place. If a file can't be replaced, nothing is changed.
- All messages now stand in one bar of fixed height, so the table cards no longer move or change their size.
- Menus hang below their buttons, and small windows keep whole cards and readable names.

**New in 0.16.1: gentler bumpers**
- New York and The Addams Family: the bumpers throw the ball less hard.
- The Addams Family: the slingshots kick much less hard, and the flippers are stronger, so good shots make the ramps.
- Options > Graphics > 1995 Look: the coarse 640 x 480 choice is replaced by a finer one (960 x 720) that is smoothed
  before the dithering. It shows at the largest table resolution.
- No new conversion of the tables is needed.

**New in 0.16.0: The Addams Family (Bally, 1992)**
- A new table with its real rules: the engine runs the machine's own program, with its dot matrix display, music and
  speech, mansion rooms, three-ball multiball, the bookcase, Thing's hand and The Power's magnets. One to four players.
  `vpx/build_addams.py` makes the table from your copy of the Visual Pinball X table (v2.3.2) and the ROM set
  `taf_l7.zip`; neither is included.
- Options > Graphics > 1995 Look, for the converted tables (New York too): 256 colors, dithered, as the Full Tilt tables
  were drawn, if you like also in their 640 x 480 pixels.

**New in 0.15.4: New York's sound**
- The ball can be heard rolling, louder the faster it goes, and hitting the flippers' rubber; soft touches of walls and
  rubbers are quiet and hard ones loud, as in the original table. Needs a new conversion of the table.

**New in 0.15.3**
- New York: the grey patches at the apron's corners are white (needs a new conversion of the table).
- For developers: other Visual Pinball X tables can be ported more easily: `vpx/PORTING.md` (the rules and steps),
  `vpx/inspect_table.py` (what is in a .vpx), shared converter parts, and one list of tables' rules (`vpx_rules.cpp`).

**New in 0.15.2: New York's cabinet**
- The steel lockdown bar and side rails, a lower view of the table (the drop targets' digits can be read), the whole
  "same player shoots again" sign, and the flippers slightly closer together. Needs a new conversion of the table.

**New in 0.15.1: New York's looks**
- The backglass is lit, its score reels roll from digit to digit, the ball looks like polished steel, and the lamps'
  glow is round (it ended in square edges); the ball's shadow is no longer cut off. The backglass, reels and ball need a
  new conversion of the table (`vpx/build_newyork.py`); update the program first.

**New in 0.15.0: New York (Gottlieb, 1976)**
- A new table: the two-player add-a-ball electromechanical New York, converted from its Visual Pinball X
  table (`vpx/build_newyork.py` makes the data file from your copy of the .vpx and .directb2s; neither is included).
  Pictures up to 1440 x 1080 in true colour, the backglass with its score reels, the machine's own sounds.
- Rules translated from the table's script: A-B-C-D-E, the eight drop targets, the centre hole's extra ball, double
  bonus and special, the score motor and chimes, the bonus (doubled on the last ball), extra balls at 52,000 and 70,000.
- First version: tested by the engine's automatic player, not yet played through by a person on Windows; flipper and
  plunger strength may still change.
- Full Tilt! 1 tables: kickbacks, diverters and accelerators, and what is kept for each player, follow the original
  programs more closely.

**New in 0.14.0: all three Full Tilt! 2 tables run their original rules, function by function**
- Captain Hero, Alien Daze and Mad Scientist now play with rules translated one to one from their own programs
  (hero.exe, Alien.exe, mad.exe: every function of each table's rule module). Set FT2_HERO_OLD=1, FT2_ALIEN_OLD=1
  or FT2_MAD_OLD=1 to go back to the earlier rules.
- Ramps on the Full Tilt! 2 tables pull the ball the right way (down the slope, as the original computes it); a
  ball could sit for good at the top of Mad Scientist's mercury ramp.
- Mad Scientist: the flask (mix with the left flipper, empty with the right), all fifteen potions, the five
  experiments with their timers, the bubbling / plasma / lightning lights, the one-way gates' animations.
- Captain Hero: the henchmen's bumpers appear and disappear with them (a ball could be lost in a henchman's hole).
- Alien Daze: the stun magnet, the gates, gangway and loop diverter move; the corn field holes let fast balls roll
  over; the cow target goes up and down.
- Dragon's Keep and Skulduggery: the credits scroll in the info box after a minute without input, and the original
  cheat codes work (1MAX extra ball, QUOTE, ...).

**New in 0.12.5: Captain Hero's powers and Mr. Pling**
- The kickout s_kout01 gives Super Strength (pop bumpers score x3), Super Speed (pop bumpers and slingshots kick
  much harder) and Flight in turn, 75,000 each, 30 seconds each with their lights (hero.exe 0x4061f0). The Super
  Jackpot gives all three.
- Mr. Pling's battle is a two-ball battle, as in the original: a second ball comes out of the top left hole
  (s_sink13) and heads up the ramp to him.

**New in 0.12.3**
- Mad Scientist's shoot again light: 15 seconds after each new ball goes through the shooter lane's one-way
  (mad.exe 0x42dab8); a drain while it is lit serves the ball again.

**New in 0.12.2**
- Captain Hero changes music with each battle (tabf2-tabf7, from hero.exe 0x40787c) and goes back to the table
  music when the battle ends.

**New in 0.12.1: music changes with the mode**
- Alien Daze plays each mission's own music (tabe2-tabe6) and goes back to the table music after it, as the
  original does. Mad Scientist does the same for its five experiments (tabd2-tabd6).
- Full Tilt! 2 tables now load all eight music tracks (files in the table's Music folder replace them in order).

**New in 0.12.0: Captain Hero plays by its real rules**
Captain Hero's rules were recovered from hero.exe (ft2/hero_rules.md has the details):
- **Battles are timed**: 60 seconds for Quake, Mad Scientist, Mystman, Slime Man and Mr. Pling; shooting the scoop
  during a battle restarts the clock ("Extend Battle"). The side panel counts down.
- **Evil Twin is the final battle**, offered once the other five villains are captured: blow up the five pieces of
  Krypton-@ (the dynamite targets and the kickout behind them, 200,000 each), then three downtown ramp shots for
  the **Super Jackpot** and a multiball. Afterwards all the villains come back.
- **Jackpot and Super Jackpot** grow as you play (holes more than targets; the Super Jackpot only during battles,
  times its multiplier). A capture pays the Jackpot and adds 250,000 to the Super Jackpot.
- **Super Jackpot multiplier** up to 5x and the **Mystery Award** (lit for 5 seconds after a battle starts) at the
  hole by the pop bumpers: 50,000, 100,000, 1 million, all buildings repaired, max bumpers or an extra ball.
- **The city**: balls thrown by targets, kickouts and the magnet pockets damage the buildings they land on; the pop
  bumpers repair them. Standing buildings count in the bonus.
- **Be A Hero!** (30,000 rising to 150,000, with a good deed each time), **extra ball** (light it, then collect it),
  **bumper boost** (both upper holes), the **downtown ramp combo**, and the original **end-of-ball bonus**:
  battles, captures and buildings.

**Alien Daze in 0.12.0**
- The cornfield skill shot: until the launched ball hits anything else, the three cornfield holes pay 75,000,
  Multiball (a second ball, 500,000) or 250,000. On the last ball without an extra ball, the center hole gives an
  extra ball instead.
- The shoot again light (v_lite81): 15 seconds once each ball after it leaves the ray gun, 30 seconds with the
  600,000 landing, and at least 4 seconds with every multiball ball. A drain while it is lit serves the ball again.

**Fixes in 0.12.0**
- Captain Hero: Mr. Pling's walls are only up during his battle, as on the original. Left up, they knocked the ball
  from one upper hole straight into the other, over and over.
- Captain Hero no longer adds the generic bonus on top of its own.

**Fixes in 0.11.2**
- Ramp shots on the Full Tilt! 2 tables were never counted: their ramps have no end wall, which is what reported a
  shot. A ramp now counts when the ball gets off it at another end than the one it came on by. On Alien Daze this
  brings the landing ramp (landing the spacecraft, picking the next mission), the spiral ramp (bonus hold) and the
  loop (extra ball) to life; Captain Hero's and Mad Scientist's ramps score too.

**Fixes in 0.11.1 (Mad Scientist)**
- The element B ramp was blocked halfway: both teleporter diverters stood up. Now one is up at a time, as on the
  original: the ramp goes round to its hole, or to the teleporter when it is lit.
- Ramps that end in a hole (element B, element C, flask ramp) now count when the ball drops through the hole, so
  their elements, combos, brains and monster parts are given.
- The teleporter sends the ball out at the top left onto the teleport exit ramp (its own exit was a dead end).
- The Farm's brains and the plasma field's third shot are at the mercury sink, where the mercury ramp ends.

**New in 0.11.0: Mad Scientist plays by its real rules**
Mad Scientist's own rules were recovered from mad.exe and ported (ft2/mad_rules.md has the details):
- **Five experiments**, started at Igor in single-ball play (Igor adds 10 seconds while one runs; 40 s each):
  Raid Graveyard for Parts (six body parts from the element D kickout and the element C ramp), Fight Angry Mob!
  (the mob's nine targets come up), Steal Brain for Monster (four places, sixteen brains from a Chicken to
  Einstein), Make Elixir of Life, and finally Bring Monster to Life: charge the seven monster targets, then the
  tower sink brings it to life for the jackpot.
- **The flask**: Einsteinium, Lecithin, Yttrium and Bat Tongue from the four element shots. At the flask, left
  flipper mixes (the ball goes into the flask, a new one is served) and right flipper empties it. Fifteen potions:
  points, jackpot, teleporter, bumpers, shoot again, clone ball, plasma field, table multiplier up to 5X, extra
  ball light, a million, multi-ball, extra ball.
- **Teleporter** (all seven monster targets), **clone ball** at the mercury sink, **plasma field** (both plasma
  targets, then three ramps at 250,000), **lightning rod**, ramp **combos**, **ball recapture** from the return
  lanes, the **skill shot** and the end-of-ball bonus (potions, experiments, monster parts, bonus hold).
- The side panel shows the experiment, time left, the flask, the monster parts, the brain and the jackpot.

**New in 0.10.0: Alien Daze plays by its real rules**
Alien Daze's own rules were recovered from Alien.exe and ported (ft2/alien_rules.md has the details):
- **Five missions**: Make Crop Circles, Abduct Humans, Re-capture Bigfoot, Take a Joy Ride and Re-assemble
  Abductee. The next one flashes; shoot the cornfield's center hole to start it (the landing ramp picks another).
  Each has its own shots and texts: crop circles in the cornfield holes, 17 abductees to beam up, Bigfoot walking
  between six spots leaving footprints, playing tag and buzzing landmarks, and putting an abductee back together
  (watch out for the horse head), then releasing or keeping it. Missions are timed (30/25/35/25 s; the last has no
  limit); the scoop on the right offers to extend (right flipper) or cancel (left flipper).
- **Land the spacecraft**: the four gear targets lower the landing gear, the landing ramp lands it (from
  "Emergency Landing -- Cow Crushed" to "Perfect Landing -- Cow Missed"), then the spacecraft lock opens: lock four
  balls for multiball.
- **Tractor beam**: 12 bumper hits switch it on and it lifts the ball up into the spacecraft.
- **Stun magnet**: the three space alien targets make it ready; it grabs the ball, the aim lights go round, and a
  flip fires the ball at the lit one.
- **Reserve power** for the outlane kickback (up to three charges), a **score multiplier** up to 3x from the UFO
  targets, **bonus hold** on the spiral ramp, an **extra ball** from the loop or the cornfield targets, **artifact
  trading** (right flipper yes, left no), bumper stages and the **jackpot**.
- **End-of-ball bonus** as on the original: missions, ship landed, abductees, artifacts traded, encasements.
- The side panel shows the mission, its time left, the gear, the lock and the jackpot.

**Fixes in 0.10.0**
- A ball could get wedged after a weak launch on Alien Daze (between the ray gun and its one-way gate) and never
  move again. Stuck balls on the Full Tilt 2 tables are now recognised (the check was set for Space Cadet's ten
  times smaller scale) and freed; a ball waiting at the plunger is still left alone.
- A kickout that the rules have switched off no longer pulls the ball to its center and holds it there.

**New in 0.9.2**
- **3-D Ultra Pinball (Sierra, 1995)** joins the library. Drop the `UPINBALL` folder from the CD, or the CD image
  (`.iso`), into **Put game files here** and click **Scan for new game files**. Then click **Compile 3-D Ultra
  Pinball** on its card (uses the same build tools as Epic Pinball; **Install build tools** covers both; takes a
  minute or two) and play. Controls match the Full Tilt tables (Shift flips, Space launches, F12 back to the library).
  The game's program is converted from your own copy on your computer; no game files are included.
  Not yet: its music (silent for now) and the intro/ending videos. This is the first release with it on Windows, so
  please report anything odd with **Report a problem**.

**Fixes in 0.9.1**
- **Captain Hero: ramp shots no longer roll back into the plunger lane.** The downtown ramp is also the shooter
  ramp; its return diverter stayed down, so a ball shot up the ramp from the playfield rode it all the way down to
  the plunger. The diverter now drops for each launch and comes back up 3 seconds later, turning those balls away.
- **Skulduggery: the ball no longer rolls off the upper playfield.** The blocker that closes off its bottom is
  raised as in the original, so the ball comes down through the exit ramp.
- **Safety net on every table:** if a ball ever gets outside the table, it is given back at the plunger ("BALL
  RETURNED") instead of being lost, and the log says where it got out.
- **Alien Daze's stun kickout** (and any pocket with no eject direction in its data) rolls the ball out toward the
  flippers instead of holding it.
- Self-test: Skulduggery's cannon lane counts as the plunger, so it no longer reports a false FAIL.

**New in 0.8.4: Epic Pinball (1993), native, whole table on screen**
Copy your Epic Pinball folder into `Put game files here`, click **Scan for new game files**, then **Compile Epic
Pinball tables** (bottom of the launcher; needs Python 3 and a C compiler, takes a few minutes). The original DOS
programs are recompiled to C on your computer from your own copy, then all 13 tables run natively without DOSBox.
The whole table fits on screen with no scrolling; **F11** switches to the original scrolling view. No DOS setup
screens. Sound is not in yet. The game's code is never included in this download (see `epic/README.md`).

**Also new in 0.9.0**
- **Transparent table background** (Options > Graphics > Backdrop): the black around the table art becomes
  see-through, so the ambient glow or the table's title screen shows behind the table, not only beside it.
- **Nudge with Z and /** when the flippers are on Left/Right Shift (Options > Flipper Keys). The nudge keys can
  also be set to any key in Options > Player Controls (F8).
- **The side panel switches itself on once** after updating (settings from older versions had it off); turn it off
  in Options > Graphics if you prefer, and it stays off.
- **Fixed: a crash after a minute without pressing a key** on every table except Space Cadet.
- **Self-test**: `FullTiltEngine --table HERO.DAT --selftest 120` plays a table by itself and reports PASS/FAIL;
  `selftest.ps1` does it for every table in the library.

**Captain Hero in 0.9.0: villain battles**
- **Battle the villains.** Shoot the scoop: the display offers a villain (left flipper for the next, right
  flipper to fight). Quake, Mad Scientist, Mystman, Slime Man, Mr. Pling and Evil Twin each have their own shots
  to beat them, read from the original table program. Beating one pays the jackpot. Messages are the table's
  own, read from hero.exe ("Mystman Captured, Jackpot Awarded!!!").
- **Skill shot awards as on the original**: jackpot increase, forcefields (the ball saver), 1,000,000 or an extra
  ball.
- **Fixed: the ball that never drained.** The hole between the flippers is the table's ball saver; it was always
  open, so most balls came straight back. It now opens only for the ball save time after a launch and from the
  skill shot's forcefields.
- The henchmen now only come out in Mystman's battle.

**Mad Scientist: real point values** read from mad.exe; its beaker bumpers build up to 10,000.

**Dot-matrix display everywhere** (Options > Graphics > Dot Matrix Display > "In the side panel and over every
table"): Space Cadet and the Full Tilt 1 tables show it in their message box, Full Tilt 2 tables without the side
panel beside or above the table. The display animates big moments (flash and chasing border), cycles through the
table's name, high scores and PRESS F2 between games, and asks for your name on a new high score. The side panel
lists the last few messages.

**New in 0.9.0: side panel, dot-matrix display, Table Guide** (Full Tilt 2 tables)
- **Side panel on by default** (Options > Graphics > Side Score Panel): the table's title screen, a dot-matrix
  display with the score and the rules' messages, every player's score, extra ball, the table's best score and
  what the rules are doing now (bonus multiplier, lit pockets, Captain Hero's pop value, henchmen, skill shot).
  The title screen is read from the table's own program (Alien.exe, hero.exe, mad.exe), so nothing extra to copy.
  Put a `panel.bmp` in a table folder to use your own picture. Framed like the Full Tilt 1 panels: a bevelled
  gold border, the picture across the top fading into a dark, blurred backdrop of its own colours, and the score,
  message and high score in black inset boxes.
- **No more black boxes on the table.** The score and message areas used to clear themselves to black over the
  table art. They now show the art underneath, and move to the side panel while it is on.
- **Dot-matrix display** (Options > Graphics, on by default; off shows plain text in the panel).
- **Help > Table Guide**: how the table in play scores, and your statistics for it (games, best, average, last
  game, time played).
- **Practice mode** (Options > Table Rules): every lost ball comes back. Practice games are not high scores or
  statistics.
- **Controller rumble** (Options, on by default): bumpers, slingshots, flippers, nudges, drains and tilt.
- **Upscale Table Art** has two new smooth settings (2x / 4x smooth) with anti-aliased diagonals.

**Captain Hero in 0.9.0: real scoring and the skill shot**
- **Real point values.** Captain Hero's scores were read from the original table program: lanes 5,000-20,000,
  targets and drop targets 5,000-100,000 a hit, scoops 25,000-70,000, mid-table pockets 50,000, and so on.
  Scores now run at the original table's scale. (The original's bigger awards for lit targets and finished
  banks come with the table's modes.)
- **Pop bumpers build up**: 1,000 a hit, 1,000 more every 8 hits, up to 5,000; back to 1,000 for each new ball.
- **Henchmen take five hits**, as on the original: 10,000, 20,000, 30,000, 40,000; the fifth wins Mystman's battle.
- **Skill shot.** Pull the plunger back a little (about a quarter of a second) so the ball only just makes it to
  the top of the shooter lane: 500,000, sometimes 1,000,000, and once a game it can light an extra ball. A tap
  is too soft: the ball comes back down the lane, so just plunge again. A harder pull plays as before.

**Captain Hero fixes in 0.8.9**
- **Enemies only show up when the rules send them out.** The four henchmen on the playfield stood there from the
  first ball. They now start off the table. Complete a set of lanes, targets or drop targets and one of them comes
  out. Hit him three times to knock him out for 25,000 points (times the bonus multiplier).
- **No more balls caught in the middle of the table.** Five invisible pockets in the open playfield kept grabbing
  the ball and spitting it back out. They now stay closed like the other mid-table magnets, and open with them for
  20 seconds when you complete a set.
- **The launch follows the plunger** (all Full Tilt 2 tables): a quick tap is a gentle shot (45% strength) and a
  full pull is the table's full strength. Before, every launch went at 80-100%. Even the weakest shot gets the
  ball out of the shooter lane.
- Pop-up targets that only appear in table modes no longer come up when the next player starts.

**Fixes in 0.8.8: Full Tilt 2 table physics** (Captain Hero, Alien Daze, Mad Scientist)
- **Pockets eject the ball at their real strength.** Many Full Tilt 2 pockets give their eject direction as a long
  line rather than a unit direction, and the engine multiplied the throw speed by that length: Captain Hero's
  pockets fired the ball at the engine's top speed, straight past the flippers. The direction is now normalised.
- **Rolling friction from the table itself.** Full Tilt 2 tables store their own drag setting, which was ignored
  (all of them used Space Cadet's). The ball now slows down the way the table was tuned, so it no longer rattles
  around the playfield at full speed.
- A damaged or incomplete table `.dat` file now shows the "game data missing" message instead of crashing.

**Fix in 0.8.7: ball shadow and reflection hide where the ball hides**
The shadow and gloss were drawn on top of the finished picture, so they showed over ramps, wire rails and plastics
even when the ball went underneath. They are now part of the table picture and use the ball's own depth test:
wherever something covers the ball, it covers its shadow too.

**New in 0.8.6: graphics enhancements for the Full Tilt tables** (Options > Graphics)
- **Ball Shadow & Reflection** (on by default): a soft shadow under the ball and a faint gloss on the playfield.
- **Light Pools** (Off / Soft / Strong, default Soft): lit lamps cast light of their own colour onto the artwork
  around them, on top of the existing Glow.
- **Upscale Table Art** (Off / 2x / 4x): Scale2x pixel-art upscaling rounds off jagged edges and diagonals without
  blurring, for sharper tables on big screens.

**New in 0.8.5: launcher**
- **Install build tools** button: installs Python 3, the GCC compiler and capstone for your user (winget), so
  compiling Epic Pinball needs no manual setup.
- Compiling Epic Pinball shows a **progress bar**.
- **Hide or reorder tables**: right-click a table card to move it left/right, to the start or end, or hide it.
  "Show hidden tables" brings hidden ones back. The layout is kept in `tables/library.ini`.
- Bottom-bar buttons wrap onto a second line instead of running off narrow windows.

**Launcher (0.8.4)**: the "Put game files here" and "Scan for new game files" buttons moved to the bottom bar, next to the
new Epic Pinball button.

**Fixes in 0.8.3**
- **Table library no longer breaks after adding Marble Drop**: its level files could each become a table card,
  shrinking the library to a column of tiny cards that ran off the window. Marble Drop is now recognised by its
  install (COREA.DAT / COREB.DAT), level cards left by an earlier scan are hidden, and the cards scroll instead of
  pushing the footer off screen.
- **Glow only on lights**: Options > Graphics > Glow now blooms lit lights, lane lights and bumper caps only.
  Flippers and the ball (shiny chrome) no longer glow.
- **No more stall when turning music on**: starting MIDI opens Windows' synth, which could freeze the game for up
  to a second. Music now starts on its own thread, and turning it off (or pausing) pauses it instead of closing the
  synth, so turning it back on is instant.
- **Dragon's Keep and Skulduggery show the real ball**: their ball pictures hide a smiley face behind each frame
  (an easter egg), which was replacing the ball. The smiley is now an option: Options > Ball > Smiley.
- **Real point values on Dragon's Keep and Skulduggery**, read from the original 16-bit table programs.
- A timer bug from the original decompilation (cancelling timers by callback could drop other running timers) is fixed.

**New in 0.8.3: Marble Drop marbles as balls**
Marble Drop (Maxis, 1997) was made by the same team on the same engine. Copy your Marble Drop folder into
`Put game files here` and its ten marbles (red, yellow, blue, orange, green, magenta, black, steel, glass, fire)
appear under Options > Ball on every table, scaled to that table's ball. Its level files are stored, not turned
into table cards.

**Fixes in 0.8.1 / 0.8.2**
- **Mad Scientist's plunger tube only bubbles while you pull the plunger back**, not all the time.
- **Pockets spit the ball out properly** (Mad Scientist, and pockets on every table that had the same problem): many
  kickouts and sinks describe their eject as a line from the pocket to where the ball should go. That line was
  ignored, so the ball was thrown with no direction. It is now the throw direction.
- **Captain Hero's mid-table magnet pockets no longer grab the ball just from rolling over them.** The original rules
  only switch them on during modes; they now stay closed and open for 20 seconds when you complete a set or bank.

**New in this version**
Every table that doesn't have its original rules yet (all but Space Cadet) gets real pinball goals, built from its
own parts (Options > Table Rules > Enhanced Rules, on by default):
- **Drop target banks**: knock down a whole bank for a bonus, then the bank pops back up.
- **Lane and target sets**: hit every rollover lane / standup in a set for a bonus; the lane lights reset.
- **Bonus multiplier**: each completed set or bank raises it, up to x5.
- **End-of-ball bonus**: every scoring hit adds to the bonus, paid out times the multiplier when the ball drains.
- **Ball save**: lose the ball within 8 seconds of launching and you get it back once (Off / 5 / 8 / 15 seconds).
- **Extra ball** at 1,500,000 points (once per player per game), with "Shoot Again".
- **Light shows** on completions and extra balls, and an attract light show after the game ends.
- Messages on the table for all of these.


**Graphics** (Options > Graphics):
- **Glow**: lit lights and bright parts bloom softly (Off / Soft / Strong; Soft is on by default).
- **Brightness**: Normal / Bright / Brighter, for dark screens and dark tables.
- **Vignette**: slightly darker edges that pull the eye to the playfield (on by default).
- **Motion Trails**: the ball and flippers leave a short streak (off by default).

**Launcher**:
- **Report a problem** button: collects the logs and settings (never game files) into FullTiltReport.zip next to
  the programs and shows it in Explorer, ready to attach to a GitHub issue.

Also: Skulduggery's ball no longer falls out of the table, and the Full Tilt 2 tables play their sounds (0.7.1).

**Status**
- Alien Daze, Captain Hero, Mad Scientist, Dragon's Keep, Skulduggery: playable with simple placeholder rules
- Space Cadet: full original rules

If you enjoy this project, you can support it through [GitHub Sponsors](https://github.com/sponsors/kefirman9000).
