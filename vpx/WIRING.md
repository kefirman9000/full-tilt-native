# Wiring files

`wiring/NAME.txt` says about a table what `convert.py` cannot read from it. The converter puts it together with what it does read
into `TABLE.WIR`, next to `TABLE.DAT`; the engine (`SpaceCadetPinball/romtable.cpp`) reads only that. One thing a line, `#` starts a
comment. Coordinates are the Visual Pinball table's (x to the right, y towards the player, z up). Coils and switches are the
machine's numbers; coils of the extra driver board are 37 to 44 (VPinMAME's 51 to 58). On `gts3` a switch or lamp is
column * 10 + row as in the script; the cabinet's switches: 0-3 coins, 4 start, -8 test, -7 tilt, -6 slam; coils 1-32.

| Line | Meaning |
|---|---|
| `board whitestar` | the machine's boards: `wpc` (Williams / Bally 1991-93, if the line is missing), `wpc95:559` (theirs of 1995-98; the number is the machine's, which its security chip gives; no sound yet) or `whitestar` (Sega / Stern 1995-2004) or `gts3` (Gottlieb System 3, 1989-96, with the OKI6295 sound board: `sound` yrom, drom, arom1, arom2) |
| `cpu FILE`, `display FILE`, `sound U18 U15 U14` | the ROM files; WPC has none for its display. Whitestar's sound: U7, then the samples |
| `ram GAME PLAYER BALL SCORE [BYTES]` | hexadecimal: game running (not 0), player, ball, first player's score (6 bytes each, or BYTES) |
| `opto N ...`, `closed N ...` | light beams; switches that are always closed |
| `flipper lowerright PART` | also lowerleft, upperright, upperleft; `coil15` and so on where a coil drives it |
| `balls N`, `trough S1 S2 ...`, `outhole SWITCH COIL`, `serve COIL`, `lane SWITCH` | the first trough switch is the ball served next |
| `serve COIL [SWITCH]`, `launch COIL SPEED` | the switch the ball passes on its way to the lane; an automatic plunger |
| `volume FACTOR` | how much louder the sound board is played (1 if missing) |
| `launchbutton SWITCH` | a button in the plunger's place: the plunger key closes it too |
| `loose x y` | a ball that lives in a closed off part of the playfield (captive balls that roll), one line each |
| `pen x y x y ...` | the outline of that part: a loose ball that gets out of it is put back, one in play that gets in is let out |
| `push x y REACH dx dy SPEED` | a ball that comes to rest near there rolls off that way (level ledges) |
| `after NAME SECONDS` | the ball in the hold NAME (its COIL 0) is let go by itself after that time |
| `wall NAME x y x y ...` | converter only: a wall the table does not have |
| `metalball SWITCH` | closed when the ball to be served is a steel one |
| `servehold COIL HOLD` | with that coil on, a served ball goes there and not to the plunger |
| `way NAME LEAST GOAL : RAMP RAMP ...` | converter only: a way along the table's own ramps; `-RAMP` from its top; `RAMP@A-B` only that stretch, A and B parts of its length in the way's direction |
| `rail NAME LEAST GOAL`, `points NAME x y z ...` | a way by its middle line. LEAST: the speed it keeps, 0: free |
| `contact NAME SWITCH x y [metal]` | a switch on it; metal: the white ball does not close it |
| `mouth NAME ax ay bx by [LEVEL]` | its foot: the ball goes in over the line from A's right hand side |
| `hole NAME x y REACH [LEVEL SWITCH [STATE]]` | a hole that leads to it; with STATE: only while that is so |
| `motor NAME COIL SECONDS STEPS` | something that goes round while the coil is on, once in SECONDS; it starts at 0. STATE `NAME:3-6` is true from step 3 to 6 |
| `follow STATE SWITCH` | a switch that a mechanism closes. STATE: a coil's number (while it is on), `!N` (while it is off) or a motor's steps |
| `upright STATE NAME IMAGE ax ay bx by LOW HIGH [left top right bottom]` | converter only: a picture, or that part of it, stands there while STATE is so |
| `popup STATE NAME FACE l t r b LID l t r b x y TURN WIDE DEEP HIGH` | converter only: a head under a lid in the playfield, from two pictures (their parts of 1); up while STATE is so |
| `bottom Y` | converter only: how far down the table is in view, where its apron goes beyond its end |
| `hold NAME SWITCH x y z COIL GOAL` | holds a ball until the coil lets it go; `!COIL`: a post that the coil holds up, open while it is off; `behind NAME NEXT`: rolls on when NEXT is free |
| `magnet COIL x y SIZE STRENGTH LEVEL grab/once/pull` | cvpmMagnet's numbers |
| `upper WALL` | converter only: the wall whose top is the upper playfield. Walls, targets and flippers up there follow by themselves |
| `exit LEVEL ax ay bx by GOAL` | a line at which a ball leaves an upper playfield |
| `fall LEVEL GOAL` | what becomes of a ball that leaves it anywhere else |
| `drop PART SWITCH RESET [TRIP]` | a drop target, its bank's reset coil and the coil that lets it fall |
| `spinner SWITCH ax ay bx by` | a spinner between two points |
| `ball PART x y`, `captive PART NEAR FAR SPEED` | a captive ball: its switches, and how fast a hit reaches the far one |
| `turn COIL PART@turn AXIS FROM TO` | a model that turns with a coil (RotX, RotY, RotZ, ObjRotX ...; degrees) |
| `zone SWITCH x y REACH LEVEL`, `touch PART SWITCH` | more rollovers and targets |
| `wallon STATE FLIPPER@on`, `walloff STATE FLIPPER@off` | a diverter the table makes from a flipper; also any wall that a coil raises or lowers |
| `clock FORWARD BACK`, `hands LONG SHORT`, `store MOTOR SWITCH BALLS WAY` | Twilight Zone's clock and gumball machine |
| `panel IMAGE left top right bottom [SHAPE]` | converter only: the picture for the side panel's art, the backglass if the table has it, cut out in parts of 1; SHAPE is its true width / height where the file has it squeezed. Without it: the playfield's middle |
| `coilsound COIL NAME`, `skip PART ...` | a sound for a coil; parts the converter leaves out |

GOAL is one of: `rail NAME`, `fork COIL ON OFF` (two ways), `hold NAME`, `store`, `drop dx dy MOST LEVEL SPREAD` (back onto a playfield,
at most that fast), `kick dx dy SPEED LEVEL SPREAD` (exactly that fast).
