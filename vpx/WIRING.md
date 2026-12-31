# Wiring files

`wiring/NAME.txt` says about a table what `convert.py` cannot read from it. The converter puts it together with what it does read
into `TABLE.WIR`, next to `TABLE.DAT`; the engine (`SpaceCadetPinball/romtable.cpp`) reads only that. One thing a line, `#` starts a
comment. Coordinates are the Visual Pinball table's (x to the right, y towards the player, z up). Coils and switches are the
machine's numbers; coils of the extra driver board are 37 to 44 (VPinMAME's 51 to 58).

| Line | Meaning |
|---|---|
| `cpu FILE`, `sound U18 U15 U14` | the ROM files |
| `ram GAME PLAYER BALL SCORE` | hexadecimal: game running (1), player, ball, first player's score (6 bytes each) |
| `opto N ...`, `closed N ...` | light beams; switches that are always closed |
| `flipper lowerright PART` | also lowerleft, upperright, upperleft |
| `balls N`, `trough S1 S2 ...`, `outhole SWITCH COIL`, `serve COIL`, `lane SWITCH` | the first trough switch is the ball served next |
| `metalball SWITCH` | closed when the ball to be served is a steel one |
| `servehold COIL HOLD` | with that coil on, a served ball goes there and not to the plunger |
| `way NAME LEAST GOAL : RAMP RAMP ...` | converter only: a way along the table's own ramps; `-RAMP` from its top |
| `rail NAME LEAST GOAL`, `points NAME x y z ...` | a way by its middle line. LEAST: the speed it keeps, 0: free |
| `contact NAME SWITCH x y [metal]` | a switch on it; metal: the white ball does not close it |
| `mouth NAME ax ay bx by [LEVEL]` | its foot: the ball goes in over the line from A's right hand side |
| `hole NAME x y REACH [LEVEL SWITCH]` | a hole that leads to it |
| `hold NAME SWITCH x y z COIL GOAL` | holds a ball until the coil lets it go; `behind NAME NEXT`: rolls on when NEXT is free |
| `magnet COIL x y SIZE STRENGTH LEVEL grab/once/pull` | cvpmMagnet's numbers |
| `exit LEVEL ax ay bx by GOAL` | the edge of an upper playfield |
| `zone SWITCH x y REACH LEVEL`, `touch PART SWITCH` | more rollovers and targets |
| `wallon COIL FLIPPER@on`, `walloff COIL FLIPPER@off` | a diverter the table makes from a flipper |
| `clock FORWARD BACK`, `hands LONG SHORT`, `store MOTOR SWITCH BALLS WAY` | Twilight Zone's clock and gumball machine |
| `coilsound COIL NAME`, `skip PART ...` | a sound for a coil; parts the converter leaves out |

GOAL is one of: `rail NAME`, `fork COIL ON OFF` (two ways), `hold NAME`, `store`, `drop dx dy MOST LEVEL SPREAD` (back onto a playfield,
at most that fast), `kick dx dy SPEED LEVEL SPREAD` (exactly that fast).
