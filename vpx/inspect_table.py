"""What is in a Visual Pinball X table, sorted by what porting it needs. The first step of every port (PORTING.md).

    python3 inspect_table.py TABLE.vpx OUT_FOLDER

OUT_FOLDER gets script.vbs (the table's rules) and report.md. Both hold the table authors' work: keep them out of the
repository.
"""
import collections
import os
import re
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vpxfile import Table

# Visual Pinball type: the engine's object (the numbers of TPinballTable.cpp) and how the converter makes it
ENGINE = {
    'Surface': 'wall 1000 (or picture only: Collidable off)', 'Rubber': 'wall 1000, `grown` by half its thickness',
    'Ramp': 'wire guide: wall 1000 as a `ribbon`; a ramp the ball climbs: 1021 (not needed for New York, see "Not done yet")',
    'Primitive': 'picture; its walls with `hull`', 'Flipper': '1003 left, 1004 right, 9 pictures', 'Bumper': '1005, cap lamp 1002',
    'Trigger': '1015 rollover', 'Light': '1002 lamp', 'Kicker': '1012 hole, or none if the script only makes balls there',
    'Gate': '1016 one-way', 'HitTarget': '1006 drop target, 1019 standing target (1019 untested here)', 'Plunger': '1001', 'Spinner': '1018 (untested here)',
    'DispReel': '1050 pictures the rules switch', 'Textbox': 'message box or 1050', 'Flasher': 'usually left out',
    'Timer': 'a timer::set in the rules', 'LightSeq': 'rules', 'Decal': 'picture', 'Ball': 'the engine\'s ball'}
CABINET = ('vr_', 'lockbar', 'siderail', 'backrail')


def code_lines(script):
    """the script without comments"""
    out = []
    for line in script.splitlines():
        quoted, end = False, len(line)
        for n, c in enumerate(line):
            if c == '"':
                quoted = not quoted
            elif c == "'" and not quoted:
                end = n
                break
        out.append(line[:end].rstrip())
    return out


def routines(lines):
    """{name: (first line, lines)} of every Sub and Function"""
    found, name, start = {}, None, 0
    for n, line in enumerate(lines, 1):
        m = re.match(r'\s*(?:Public |Private )?(?:Default )?(Sub|Function)\s+(\w+)', line, re.I)
        if m and not name:
            name, start = m.group(2), n
            if re.search(r':\s*End (Sub|Function)', line, re.I):
                found[name] = (n, 1)
                name = None
        elif name and re.match(r'\s*End (Sub|Function)', line, re.I):
            found[name] = (start, n - start + 1)
            name = None
    return found


def middle(item):
    try:
        if 'VCEN' in item.rec:
            return tuple(item.vec('VCEN')[:2].round().astype(int).tolist())
        if 'VPOS' in item.rec:
            return tuple(item.vec('VPOS')[:2].round().astype(int).tolist())
        points = np.array([p[:2] for p in item.drag_points()])
        if not len(points):
            return ''
        return tuple(points.mean(0).round().astype(int).tolist())
    except (KeyError, IndexError, ValueError):
        return ''


def report(table, script):
    lines = code_lines(script)
    text = '\n'.join(lines)
    subs = routines(lines)
    out = ['# Porting report', '']
    say = out.append
    real = lambda tag: struct.unpack('<f', table.data[tag])[0] if tag in table.data else float('nan')
    say('Playfield %g x %g units; gravity %.4f, slope %.1f to %.1f degrees (the difficulty chooses).' % (
        table.width, table.height, real('GAVT'), real('SLPX'), real('SLOP')))
    say('Script: %d lines, %d routines.' % (len(lines), len(subs)))
    say('')

    say('## Can its rules be translated?')
    rom = re.search(r'cGameName\s*=\s*"([^"]+)"', text, re.I)
    mame = re.search(r'LoadVPM|VPinMAME\.Controller|vpmInit', text, re.I)
    if mame:
        say('**NO, not from the script.** It drives VPinMAME%s: the rules run in the machine\'s ROM, and the script only '
            'connects switches, lamps and coils. A port needs the rules from somewhere else; say so to the user before '
            'starting, and never invent them.' % (' (ROM "%s")' % rom.group(1) if rom else ''))
    else:
        say('Yes: no ROM emulator is started, so the rules are in the script.')
    if re.search(r'CreateObject\("(UltraDMD|FlexDMD)', text, re.I):
        say('It draws on a DMD (UltraDMD / FlexDMD): those texts and pictures need a place in the panel.')
    balls = len(re.findall(r'\.CreateBall|\.CreateSizedBall', text, re.I))
    say('Balls are made in %d places in the script%s.' % (balls, ': look for multiball' if balls > 2 else ''))
    say('')

    say('## Parts')
    kinds = collections.defaultdict(list)
    for item in table.items.values():
        kinds[item.type].append(item)
    events = collections.defaultdict(list)
    lower = {name.lower(): name for name in table.items}
    for name in subs:
        part, _, event = name.rpartition('_')
        if part.lower() in lower:
            events[lower[part.lower()]].append(event)
    for kind in sorted(kinds, key=lambda k: -len(kinds[k])):
        items = [i for i in kinds[kind] if not i.name.lower().startswith(CABINET)]
        used = [i for i in items if events.get(i.name)]
        say('### %s: %d (%d with events in the script)' % (kind, len(items), len(used)))
        say('Engine: %s' % ENGINE.get(kind, 'unknown: read vpxfile.py'))
        say('')
        for i in used:
            line, _ = subs[next(s for s in subs if s.lower() == (i.name + '_' + events[i.name][0]).lower())]
            extra = ' every %d ms' % i.i('TMIN') if kind == 'Timer' else ''
            say('- `%s` %s%s: %s (script line %d)' % (i.name, middle(i), extra, ', '.join(events[i.name]), line))
        rest = [i.name for i in items if not events.get(i.name)]
        if rest:
            say('- without events: ' + ', '.join('`%s`' % r for r in rest[:60]) + (' ...' if len(rest) > 60 else ''))
        say('')
    cabinet = [i.name for i in table.items.values() if i.name.lower().startswith(CABINET)]
    say('### Cabinet parts for the picture')
    say(', '.join('`%s`' % c for c in cabinet) or 'none: draw a lockdown bar and rails, or the table ends in bare wood')
    say('')

    say('## Collections with events')
    say('A `NAME_Hit(idx)` whose NAME is no part belongs to a collection (Walls, Rubbers, Metals ...).')
    for name, (line, _) in subs.items():
        part, _, event = name.rpartition('_')
        if event.lower() in ('hit', 'unhit', 'slingshot', 'spin', 'timer') and part.lower() not in lower:
            say('- `%s` (line %d)' % (name, line))
    say('')

    say('## Sounds')
    names = []
    for _, raw in table.streams('Sound'):
        size = struct.unpack_from('<i', raw, 0)[0]
        names.append(raw[4:4 + size].decode('latin1'))
    groups = collections.defaultdict(list)
    for name in names:
        groups[name.rstrip('0123456789')].append(name)
    say('%d recordings. More than one of a kind: the script picks at random (`VARIANTS` in the converter).' % len(names))
    say('')
    for stem, members in sorted(groups.items()):
        used = stem.lower() in text.lower()
        say('- `%s`%s%s' % (members[0], ' x %d' % len(members) if len(members) > 1 else '', '' if used else ' (not in the script)'))
    say('')

    say('## Routines, longest first')
    say('The rules are in here, between options, VR, shadows and flipper-physics helpers that the port leaves out.')
    say('')
    for name, (line, size) in sorted(subs.items(), key=lambda s: -s[1][1])[:80]:
        say('- `%s`: line %d, %d lines' % (name, line, size))
    return '\n'.join(out) + '\n'


def main(path, folder):
    os.makedirs(folder, exist_ok=True)
    table = Table(path)
    script = table.data.get('CODE', b'').decode('latin1')
    with open(os.path.join(folder, 'script.vbs'), 'w', encoding='latin1', newline='') as out:
        out.write(script)
    with open(os.path.join(folder, 'report.md'), 'w', encoding='utf-8') as out:
        out.write(report(table, script))
    print('wrote script.vbs and report.md in', folder)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
