# Visual Pinball X tables on the Full Tilt engine

Porting another table: read **[PORTING.md](PORTING.md)** first. `inspect_table.py` lists what is in a .vpx.

`build_newyork.py` turns the Visual Pinball X table *New York (Gottlieb 1976)* into a data file for this engine:

    pip install numpy pillow olefile
    python3 build_newyork.py "New York (Gottlieb 1976) (Hybrid) v1.2.1.vpx" "New York (Gottlieb 1976).directb2s" NewYork

Then drop the `NewYork` folder into `Put game files here`. The table's pictures and sounds belong to its authors:
neither the .vpx nor the converted files go into this repository.

`build_addams.py` does the same for *The Addams Family (Bally 1992)*; it also wants the machine's ROM set:

    python3 build_addams.py "The Addams Family (Bally1992) v2.3.2.vpx" taf_l7.zip AddamsFamily

## How it works
- `vpxfile.py` reads the .vpx (objects, curves, meshes, materials, pictures, sounds).
- `scene.py` is a small software renderer. The engine draws a fixed picture with a depth map, as in 1995, so the 3D
  table is rendered once with the engine's own projection; moving parts and lamps become sprites over it.
- `builder.py` (`TableBuilder`) and `parts.py` are what every converted table needs.
- `newyork_scene.py` lists what is on the table; `build_newyork.py` adds lamps, flippers, targets, plunger, walls,
  the backglass with its reels, and the sounds; `partout.py` writes the `PARTOUT(4.0)RESOURCE` file.
- Rules: `SpaceCadetPinball/newyork.cpp`, translated from the table's script. `FT2_DEBUG=1` logs the game's course.

## Additions to the engine's data format
- Bitmap flag 8 (`bmp8Flags::TrueColor`): 4 bytes a pixel (B, G, R, A), no palette.
- Object type 1050: a set of pictures the rules switch (score reels, backglass lamps).
- The file's description field "Visual Pinball X table ..." selects the picture sizes 640x480, 1024x768 and 1440x1080
  (`pb::VpxTable`), its name field the rules (`vpx_rules.cpp`).

## Differences from the Visual Pinball table (APPROXIMATION)
- The steel lockdown bar and side rails come from the table's VR cabinet. The camera is lower than before (46 degrees),
  and the apron sits 30 units further down with a low front edge, after photos of the sister machine Spirit of 76.
- Each flipper stands 5 units nearer the middle than in the table (`CLOSER` in `build_newyork.py`).
- The backglass file holds the glass unlit; it is lit here by an even set of soft lamps. The ball's steel look is drawn by the converter.
- Scale: 1 VP unit = 0.012. Gravity, bumper and hole kicks are VP's values at that scale; the flippers' and plunger's
  strengths, the elasticities and the drag (Space Cadet's 0.2) are set by feel.
- The plunger rests about 50 units higher than the table's, so its tip can be seen pushing the ball.
- The table picks among several recordings of most events, as the script does, and rubbers and
  walls sound louder the faster the ball is; the metal guides do not (they would hardly be heard), and the rolling
  sound does not rise in pitch; free play (no credits).

## The Addams Family (Bally 1992)
The table's script holds no rules: the machine's own program does. So the engine runs that program (version L-7) from
the ROM files next to `ADDAMS.DAT`; nothing of it is in this repository.

- `SpaceCadetPinball/m6809.*` the processor, `wpc.*` the CPU board (switches, lamps, coils, dot matrix display),
  `wpc_sound.*` the sound board, `ym2151.*` its music chip. They know nothing of this table and suit other WPC machines
  with Fliptronics and pre-DCS sound; protection chips and security (WPC-S and later) are not there.
- `addams.*` is the playfield between program and engine: which switch, coil and lamp is what (from the script), the two
  motors, the trough, locks, magnets, and the ways off the playfield.
- `addams_scene.py`, `build_addams.py`: the pictures. The table's light is baked into its textures.
- Settings and the machine's own high scores are kept in `ADDAMS.NV` next to the table. Delete it for factory settings.
- Development: `FT2_DEBUG=1` logs balls and coils; `ADDAMS_SHOTS` fires planned shots (see `addams.cpp`).

Differences and guesses (APPROXIMATION):
- On ramps, wire guides and in the subway a ball is moved along the middle line with the table's slope and gravity; it
  does not touch their sides, and balls on them do not meet.
- The chair's and the swamp's kicks come out at a set speed with some spread; the table turns them by collisions.
- Flipper, plunger and bumper strengths, elasticities: by feel and by measuring, as for New York; `addams.cpp` sets the
  flippers and slingshots, `TBumper.cpp` the bumpers of all converted tables.
- The tilt bob touches when two nudges come within 0.6 s; warnings and tilt are the program's.
- The general illumination does not dim, flashers and lamps are either on or off, and where two lights overlap the later
  one's picture covers the other's.
- Left out: the owner's extras of the script's F6 menu, target and slingshot movements, the lamps in the backbox.
- The balance of music, samples and speech is by calculation, not compared with a real machine.
- Coins fall in by themselves when a game is started.
- The post at the right outlane is slimmer than in the table, or the ball would not fit past it.
- The plunger rests higher than in the table, so it can be seen.
