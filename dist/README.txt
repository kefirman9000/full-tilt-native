FULL TILT NATIVE (Windows 10/11, 64-bit)
========================================
One launcher + one engine that play Full Tilt! Pinball tables natively. The original game programs are never run.

SETUP (once)
  1. Unzip this folder anywhere and keep everything together.
  2. Copy your original game folders into "Put game files here" (whole install folders are fine).
  3. Double-click FullTiltPinball.exe. Your tables are found, sorted into "tables", and shown as cards.
     Added more later? Click "Scan for new game files" in the launcher.

UPDATE
  Double-click FullTiltUpdate.exe (or click Update now in the launcher). It closes the game, installs the newest
  version from GitHub and reopens the launcher.

PLAY
  Click a table. F2 new game, hold and release Space to launch, Z and / flippers, X . Up nudge,
  F3 pause, F4 fullscreen, Game > Options for keys, resolution and sound.
  If Windows says "Windows protected your PC": More info > Run anyway (new, unsigned program).

TABLES IT KNOWS
  Full Tilt! 2:        Alien Daze (playable, simple rules), Mad Scientist (playable, simple rules),
                       Captain Hero (playable, simple rules)
  Full Tilt! Pinball:  Space Cadet (full original rules), Dragon's Keep and Skulduggery (playable, simple rules)
  New York (Gottlieb 1976): converted from its Visual Pinball X table with vpx/build_newyork.py (see vpx/README.md
                       in the source); drop the converted folder in like the others.
  The Addams Family (Bally 1992): converted from its Visual Pinball X table and the machine's ROM set (taf_l7.zip)
                       with vpx/build_addams.py; drop the converted folder in, the two .rom files with it.
  Windows XP 3D Pinball (PINBALL.DAT) works too. Other table files show up as "Untested".
  Addiction Pinball (Worms, World Rally Fever): drop its folder in too. The tables are stored and shown, but can't
  be played until their own engine is added.

3-D ULTRA PINBALL (Sierra, 1995)
  Copy the UPINBALL folder from the CD, or the CD image (.iso) itself, into "Put game files here" and click
  "Scan for new game files". Then click "Compile 3-D Ultra Pinball" at the bottom (once, a minute or two; needs
  Python 3 and a C compiler: "Install build tools" sets them up). The game's own program is recompiled on your
  computer from your copy; it is never part of this download (see sierra/README.md). Sound effects play; the music
  is not in yet. F12 back to the library.

Optional: put a 320x240 preview.bmp in a table's folder to use it as the card picture.
Source: https://github.com/kefirman9000/full-tilt-native
