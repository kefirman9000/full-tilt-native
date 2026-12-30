# Visual Pinball X tables on the Full Tilt engine

Porting another table: read **[PORTING.md](PORTING.md)** first. `inspect_table.py` lists what is in a .vpx.

`build_newyork.py` turns the Visual Pinball X table *New York (Gottlieb 1976)* into a data file for this engine:

    pip install numpy pillow olefile
    python3 build_newyork.py "New York (Gottlieb 1976) (Hybrid) v1.2.1.vpx" "New York (Gottlieb 1976).directb2s" NewYork

Then drop the `NewYork` folder into `Put game files here`. The table's pictures and sounds belong to its authors:
neither the .vpx nor the converted files go into this repository.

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
