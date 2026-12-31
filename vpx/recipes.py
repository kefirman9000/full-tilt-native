"""Which Visual Pinball tables have a converter of their own, for library.py. One entry a table; a new table needs only this.

id        the .DAT's name without its ending (launcher.cpp's KnownTables has the same one)
script    pattern of the script's cGameName, which tells the table
build     ('convert', 'NAME.txt') for convert.py with wiring/NAME.txt, or the module with a Builder(vpx, second file, out)
second    what that Builder's second file is: 'b2s' (backglass) or 'rom'
rom       the ROM set as the user knows it; roms: the files needed (default: those of the wiring file)
common    the ROM files have names that other machines use as well (gprom.bin): only the .zip with the set's name counts
ending    .vpt for a table of Visual Pinball 8 or 9; the machine's newer tables are others and get the simple rules
made_for  the version of the table the converter was made with: said when another one fails
"""

RECIPES = [
    dict(id='NEWYORK', title='New York', maker='Gottlieb 1976', script=r'new_?york_1976', build='build_newyork', second='b2s',
         made_for='New York (Gottlieb 1976) (Hybrid) v1.2.1'),
    dict(id='ADDAMS', title='The Addams Family', maker='Bally 1992', script=r'taf_\w+', build='build_addams', second='rom',
         rom='taf_l7', roms=['addam_l7.rom', 'tafu18l1.rom'], made_for='The Addams Family (Bally1992) v2.3.2'),
    dict(id='TWILIGHT', title='Twilight Zone', maker='Bally 1993', script=r'tz_\w+', build=('convert', 'twilight_zone.txt'),
         rom='tz_94ch', made_for="ninuzzu's Twilight Zone 2.1"),
    dict(id='SIMPSONS', title='The Simpsons Pinball Party', maker='Stern 2003', script=r'simpprty\w*',
         build=('convert', 'simpsons.txt'), rom='simpprty', made_for='The Simpsons Pinball Party 4.0'),
    dict(id='GODZILLA', title='Godzilla', maker='Sega 1998', script=r'godzilla\w*', build=('convert', 'godzilla.txt'),
         rom='godzilla', made_for='Godzilla limited edition 2.6'),
    dict(id='CUEBALL', title='Cue Ball Wizard', maker='Gottlieb 1992', script=r'cueball\w*', build=('convert', 'cueball.txt'),
         rom='cueball', common=True, made_for='Cue Ball Wizard 5.0'),
    dict(id='MEDIEVAL', title='Medieval Madness', maker='Williams 1997', script=r'mm_\w+', ending='.vpt',
         build=('convert', 'medieval_madness.txt'), rom='mm_109c', made_for="JPSalas' Medieval Madness VP91x 2.4.3 (.vpt)"),
]
