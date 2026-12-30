# The Full Tilt 1 engine, as seen from the table rules

Full Tilt 1 (1995) tables are 16-bit Windows programs. Code segments 1-22 and 24 are the engine (the same in CADET,
DRAGON and PIRATES); segment 23 is the table's rules; the automatic data segment (25 in DRAGON.EXE) holds the rules'
globals and the component pointers. This engine (the Windows XP Space Cadet decompilation) differs in several places
that a faithful port of the rules has to bridge. Everything here was read from the original code; the addresses are
DRAGON.EXE's.

## Tools
(These need the capstone module. Without it, a stand-in built on GNU objdump -m i8086 that prints operands the
way capstone does works for these scripts.)
- `ft1draft.py EXE --all [helpers.txt]`: every function of segment 23 (rule functions and helpers), with component
  names, table fields and helper names. Follows both switch forms (case-value tables and indexed jump tables).
- `ft1condense.py LISTING STRINGS`: folds push/call sequences into one-line calls. Where two branches share one call
  instruction, the jump shows the arguments it carries ("WITH PUSHED ARGS"); always check those.
- `ft1rules.py`, `ft1lift.py`, `ft1rosetta.py`, `ne.py`: rule table, lifting, names learned from CADET.

## Message codes (Full Tilt 1 -> this engine)
Read from the engine's own message switches (case-value tables found by the `mov cx,N / mov bx,TABLE / mov eax,cs:[bx]`
idiom) and paired with this engine's handler of the same component:
- Lights 0-23: same numbers.
- Light groups 28-50 = this engine's 24-46 (+4). Component group 52 = 48.
- Popup/solo targets 53/54 = Disable/Enable. Blockers 55/56 = Disable/Enable (see blockers below), 57-60 extra.
- Gates 62/63, kickout 64, sink 65 (reset timer).
- To the rules: 61 blocker arrived (this engine: Ft1BlockerArrived), 67 ball captured, 68 released, 70 timer
  expired, 71 notify timer, 73 spinner loop, 74 collision, 75/76 multiplier, 77 "last hit moved on" (rules only).
- Flipper [1, 2, 1009, 1010, 1011, 1022, 1024, 1026]: 1009 Resume, 1010 LooseFocus, 1011 SetTiltLock,
  1022 PlayerChanged (this engine 1020), 1024 GameOver (1022), 1026 Reset (1024). Checked in the table: its player
  switch (1023, 15:b50c) sends 1022 with the next player to every part; its 1024 case (15:b753) is the game over
  (sound, info boxes 87 / 90 cleared, 3 s light show), as the decomp's GameOver. (Corrected 2026-12-29: this line
  had 1022 and 1024 the other way round.)
- Plunger: 1016 FeedBall, 1017 StartFeedTimer, 1018 LaunchBall, 1019 RelaunchBall.
- Table (15:acbd): 1000-1005 input, 1008-1010, 1011 tilt, 1012, 1013, 1014 new game, 1020, 1022, 1023 player
  switch, 1024, 1026 reset.

## Objects
- Component: +2 UnusedBaseFlag, +3 ActiveFlag (byte), +4 MessageField (dword), +0x24 Control.
- Light: +0x3a LightOnFlag, +0x3c FlasherOnFlag, +0x40 ToggledOnFlag; the three together = light_on().
- Table (data 2266 holds the pointer): +0x5c score, +0x60 score / 10^9, +0x122 multiplier, +0x124 added score,
  +0x12c bonus, +0x130 bonus flag, +0x132 jackpot, +0x136 jackpot flag, +0x138 super jackpot, +0x13c its flag,
  +0x140 ball count, +0x144 extra balls, +0x146 multiball count, +0x14c shoot-again count, +0x15a tilt lock,
  +0xd8 player count, +0xda current player.

## Scoring (15:b8db AddScore)
`score * multiplier + added`, the multiplier being the value itself (1, 2, ...), not an index as in this engine.
While their flags are set, the jackpot (max 10,000,000), super jackpot (max 20,000,000) and bonus (max 5,000,000)
collect the same points. Table reset (1026): multiplier 1, bonus 10,000, jackpot 20,000, super jackpot 20,000,
flags off; new game and player switch keep the jackpots per player. (This engine's New Game sets the jackpot to
500,000 for all Full Tilt tables; the original does not.)

## Text box (18:1270 Display)
`Display(text, seconds, font)`: font 0 the message font (`pbmsg_ft`), 1 the picture font: `font2`, glyphs from
character 32 like the message font (DRAGON.DAT 20 glyphs, ' '..'3': dragon, Jackpot, gems, weapons; PIRATES.DAT 52,
' '..'S': the skill wheel, cannon doors, treasure chest, fathom gauge, map). Pictures are single characters or short
strings of them in the data segment (Dragon ds:2223 "$" ... ds:2241 "3", eggs ds:21d2 + n*9; Pirates ds:2210..227a).
This engine: score::picture_fontp, a TTextBoxMessage carries its own font; the side panel's dot display skips them.

## Blockers (15:3da3)
Not the on/off blocker of this engine: an animated, multi-position part (Dragon's Keep's sword, rocks, the dragon's
jaw, the center post). 55 lower (value >= 0: after that many seconds), 56 raise (the same), 57 set position
(rounded value), 58 move to position with its animation, 59/60 position from the frame count and a sound, 69 timer;
the timeout tells the rules 61. Implemented in TBlocker (Ft1 mode, Full Tilt 1 tables only): the constructor
(15:3a83) installs each state's wall (600) with its own flag (+0x68 + frame), attribute 903 is the step delay
(+0x7e, default 0.1 s), 409 the initial frame (+0x72, default -1), 407 two durations (+0x74/+0x76, 55/5). Message
(15:3d94): GameOver / Reset / tilt go straight to the initial frame; 55/56 move frame by frame (15:3cd3, one step per
delay) to -1 / the last frame, starting after `value` seconds when it is positive, with sounds +0x98 / +0x96; 58 the
same to round(value); 57 straight there; 59/60 straight to the last frame / none with the sounds; 69 a timer that
tells the rules 70 (this engine: ControlTimerExpired, as timers do). At the target the stepper tells the rules 61
(this engine: Ft1BlockerArrived).
Not done: 57's check for a ball in the way (15:1a68 / 15:0ab1 defer the move).
This engine's codes: Ft1BlockerSetPosition (57), Ft1BlockerMoveTo (58), Ft1BlockerShowLast (59), Ft1BlockerHide (60),
Ft1BlockerTimer (69), Ft1BlockerArrived (61).

## Dragon's Keep segment 23
126 functions: 62 rule functions (75 components) and 64 helpers. 0x06cf scores a hit, 0x072c a given score, 0x0778
is SpecialAddScore, 0x0657 the rules' message handler (the mission system 0xc5d6 hears every message first), 0xc716
dispatches to about fifteen quest handlers (0x7da7 ... 0xc5a9, the largest 0x9fae, 3,767 bytes). The translation is in
`SpaceCadetPinball/ft1_dragon.cpp`, on by default (FT1_DRAGON_OLD=1 for the earlier rules).

Translated: every rule function (all 75 rule table entries, linked by 0595's table at ds:2a34), every quest handler
(states 0-15 and the rest) and the helpers they call. Still open: 0115 / 0000 / 00db (the info box's own messages and
timed texts), 7afe (cheat keys), the info box's queue flag (+0x4e), the picture font, 1eda's sink pointer, and 15:1a68
(a blocker waits for a ball in its way).

## Light sweeps (type 1038, 10:3324 / 10:3979)
light_sweeps puts the table's lights (the table's light group, attribute 501 = position) in a 15 x 25 grid over the
table layer's bounds. 27 with value n reads sweep n's state: 1602 step time (default 0.1), 1604 light time (default the
step), 1600 centre, 1601 outward, 1603 passes (default 1). Each step (10:3880) draws a ring around the centre (10:31be,
a midpoint circle) and lights each light on it with 24 (temporary override) for the light time; the radius shrinks from
the farthest corner (or grows from 0 when outward); after the last pass the rules hear 70. Implemented in TLightSweeps.

## Holes and ramps
The FT1 hole (15:6905) keeps its ball: capture tells the rules 66 (15:667b); 67 with a value lets it go after that
many seconds (at once when <= 0), as does tilt. This engine: THole::Ft1Hold, Ft1HoleRelease (2067); the translation
maps ControlBallCaptured from a hole to 66 and reads ControlBallReleased as 68.
The FT1 ramp (15:7f2c) tells the rules 84 when the ball comes onto it, 74 at line 1 (not when tilted), 85 when it
leaves by line 2 and 86 by line 3 (the shot made). This engine: TRamp::Ft1Events, Ft1RampEnter / Ft1RampExit2 /
Ft1RampExit3 (2084-2086).

Light codes: the original light handler (10:04cc) takes 0-26; 24-26 are the temporary overrides this engine already
has for Full Tilt's Space Cadet (TLightFtTmpOverrideOn/Off/ResetOverride).

Data tables: ds:3514 = the tags of lights 71-75 (indexed by a_rockb's MessageField); ds:21ce "!", ds:21d0 '"'
are picture glyphs too.

Reading the listings: translate from `ft1draft.py --all` (raw); the condensed view hides `les` loads that select
which object a field belongs to (in 1c81 the index is a_rockb's MessageField, not a_kout2's).

## Full Tilt 2 message codes
The Full Tilt 2 engine (32-bit, Borland) is the Full Tilt 1 engine with every message code below 1000 moved up by
2; codes from 1000 up are the same. Read from each part class's Message (GetType `mov eax,TYPE` -> vtable -> slot 1)
in hero.exe:
- lights 2-25 (FT1 0-23; hero.exe sets a light with 17 = FT1 15), light groups 30-52, popup / drop targets 55/56,
  blockers 57-62 and their timer 71, gate 64 open / 65 close (0x4248a8), kickout 66 / 69, sink 67 eject,
  activate / deactivate 77 / 78 (kickback, kickout, magnet).
- to the rules: 63 blocker arrived, 69 ball captured, 70 released, 72 timer expired, 73 notify timer, 76 collision,
  86 / 88 ramp passes.
- FT2 blockers (0x41c0f8 in Alien.exe) are the FT1 multi-position blocker: 57 lower (after value s), 58 raise,
  59 set position, 60 move to (stepping), 61 last frame + sound, 62 hidden + sound; Reset / game over set the
  initial frame. Alien's blockers carry no walls (pictures only).
- FT2 sinks put the ejected ball on attribute 1301's layer (else their own collision group) at the ball radius plus
  601[3] (FT1 15:8fdc / 15:920d, same in FT2).

## Full Tilt 2 part classes (read from mad.exe; the same engine in hero.exe and Alien.exe)
Messages to parts are FT1's + 2 below 1000 except where noted. Read from each class's Message (vtable slot 1):
- Light group (1026, 0x40f780): this engine's TLightGroup code + 6 (30-53): 40 reset, 41 on at index, 43 / 44 the
  on / light counts; below 30 a light message passed to every light.
- Blocker (1011, 0x41c144): the FT1 blocker: 57 down, 58 up, 59 set frame, 60 step to frame, 61 last, 62 none,
  71 timer; arriving tells the rules 63. TBlocker's Ft1 mode, on for FT2 tables when their translated rules run.
- Bumper (1005, 0x41b194): 11 picture index, 12 shown and hittable, 13 hidden (Ft2BumperShow / Ft2BumperHide).
- Target (1019, 0x41bd7c): 77 up, 78 down, 55 / 56 down / up. Popup target (1006, 0x41bb94): 55 down, 56 up after
  `value` s.
- Kickout (1012, 0x41d6c8): 66 eject after `value` s (below 0 its own time), 69 lets the ball go in place onto
  collision group round(value) (Ft2KickoutDrop; Mad's flask), 80 removes the ball, 77 / 78 on / off.
- Sink (1017, 0x41fe9c / collision 0x41fc54): a ball faster than attribute 401 (default 1e9) rolls over it; 67 puts a
  ball out.
- Gate (1013, 0x41c5d8): 64 closed and hidden, 65 open (waits while a ball is in it).
- TAnimLight (1045): a picture lit on its own (Mad's bubbles, plasma, lightning, flask): a TLight under the rules.
- Ramp planes (1021, 0x41e9f0): gravity along the plane z = a x + b y + c is (a k, b k) with
  k = (sin(tilt) b - cos(tilt)) gravity / (a^2 + b^2 + 1), tilt and gravity from the table's attribute 305
  (table +0x119 / +0x115); the stored plane angles are not used.

## The ball's second bitmap (ds:0x1d0, ds:0x9c0)
- The loader's query_visual (11:0d47) takes each visual's bitmap as field_nth(Bitmap8bit, ds:0x9c0): 0 the first
  bitmap, 1 the second. Dragon's Keep and Skulduggery keep a smiley as the second bitmap of every ballN frame.
- The ball constructor (3:05af) sets ds:0x9c0 = ds:0x1d0 for its frames; a frame with no second bitmap clears both
  and is queried again; ds:0x9c0 goes back to 0 after the loop. Nothing else reads ds:0x1d0 (0 at start, never reset).
- The only writers are the cheats PB (DRAGON 23:7b7f) and GMAX (PIRATES 23:a11f): ds:0x1d0 = 1 - ds:0x1d0. So the
  smiley ball is a cheat, and it shows on balls made after it (TPinballTable::AddBall makes one when none is free).
  This engine: TBall::SecondBitmap / TBall::UseSecondBitmap.

## Parts' base, per-player state, diverters, accelerators (2026-12-29)
- Base component Message (15:13ae), called by every part class but the flippers (7:2282) and the ball (3:0817):
  1026 Reset clears MessageField and four per-player copies at +0x14 (15:1313); 1022 PlayerChanged keeps
  MessageField for the current player and loads the next player's (15:134c). The code is never stored in
  MessageField (the decomp's XP base does that). This engine: TPinballComponent::Ft1PlayerState / Ft1Message, on
  while a Full Tilt 1 translation is linked (pb::Ft1Engine); TSink, TPopupTarget and TLight keep their own copies.
- Object types (table constructor switch 15:c630, jump table cs:d275, types 1000-1043): 1029 is the kickout class,
  1034 the plunger class; 1035 16:02fa, 1036 16:07bf, 1043 16:0d6e; 1038 is made once per table (10:3324).
- Case lists read from the part handlers: blocker 15:3d94 (55-60, 69, 1011, 1022, 1026), magnet 15:602b (75, 76,
  1011, 1022, 1026), light sweeps 10:3979 (27, 1011, 1022, 1026), timer 16:0121 (69, 72, 1011, 1022, 1024, 1026),
  drain 15:9462 (1011 stops its timer; 1026 also clears the table's ball-in-drain flag +0x5a; 1022 base only).
- Diverter 1043 (16:0d6e): a one-way wall switched by the rules: 55 / 62 / 76 off, 56 / 63 / 75 on, 1022 its on/off
  per player (+0x74), 1026 off for all. Lines from the visual's 2 points or attribute 604 records
  [2, x1, y1, x2, y2, -]; each record p1->p2 a wall, p2->p1 the open way (16:0b30, as TOneway). Crossing the open
  way: hard-hit sound, FT1 74 to the rules, second picture for attribute 407 s (0.1). Sounds +0x68 / +0x6a are
  never set by the constructor. This engine: TFT2Diverter (ft2_parts.cpp).
- Accelerator 1036 (16:07bf): walls from attribute 600 the ball passes through (16:0951); unless tilted the ball
  is kept, its CollisionDisabledFlag (+0x8b) set, sound SoundIndex3, FT1 74; its field (a circle at the box's
  middle, radius = larger side / 1.8, 5:1442) throws the kept ball once (16:0a9a -> 3:076b throw_ball) along the
  kicker direction, angle ThrowBallAngleMult, speed Boost and ThrowBallMult / 100. This engine: TFt1Accelerator.

## Player change and game over, part by part (2026-12-29)
- FT1 cases from 1000 up (DRAGON.EXE): 1022 and 1026 in every part; also 1011 in drain, blocker, kickout, kickback,
  hole, bar graph, magnet, timer, plunger; 1024 (game over) only in the flipper, demo, light group, component
  group and timer.
- 1022 beyond the per-player state: kickout (15:5cad) as its reset (a held ball goes, off if +0x6a); gate
  (15:43ee) as 62 (off); hole (15:6934) as its reset; spinner (15:32dd) stops its timer; wall (15:1ed8) stops its
  hit timer. Kickback, targets, light rollover, rollover, demo and text box: the per-player state only.
- Full Tilt 2 uses the same numbers from 1000 up: its table sends 1022 with the next player to every part
  (mad.exe 0x42192e). Its blocker (mad.exe 0x41c144: 1011, 1022, 1026) and magnet (Alien.exe 0x41d9f4: 77 on;
  78, 1011, 1022, 1026 off) have no game over case either; its wall (mad.exe 0x41abb4) stops its timer on 1022.
  The three FT2 translations had 1024 as PlayerChanged in their code maps (Ft2Code / ToFt2); now 1022 / 1024.
- Full Tilt 2's base part Message (mad.exe 0x41a3c0, the one-way's) only returns 0: FT2 parts keep no state per
  player. FT2 keeps rule state in the rule tags (+0x8), and its rules save / load it on a player switch themselves
  (SwitchPlayer / RestorePlayer in the three FT2 translations). So pb::Ft1Engine stays off for FT2 tables.
- Kickback (15:52b0, collision 15:4f92): 76 sets a disarm flag (+0x76): the ball still hits it but it never arms
  (this engine had 76 switch it off, so the ball fell through). 75 / 1011 / 1026 clear it and the kick, threshold
  1e9, timer stopped, first picture. Touch: arm (timer +0x68 -> 15:5085: threshold 0, second picture, timer +0x6c);
  a kick: hard hit sound, the second timer at once (-> 15:5196: first picture, threshold 1e9, FT1 70 to the rules
  when the kick went off). This engine: TKickback's pb::Ft1Engine paths.
