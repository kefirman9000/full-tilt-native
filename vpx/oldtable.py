"""Tables from before Visual Pinball X (.vpt, Visual Pinball 8 and 9), made to look like new ones for the converter.

What is different in them, and what is done about it:
- Many have a playfield that is a wall some 50 units high with everything standing on it, so that holes can be real
  holes: all heights are brought down by that much.
- No materials: the parts' own colours become materials. One colour of a picture can stand for "nothing here" (TRNS).
- Lamps are pictures: a light shows a second picture of the playfield or the plastics (IMG2) in its outline while lit.
  The table is drawn with its general illumination on, the lamps' outlines with the dark picture; `lamp_pictures` tells
  the converter which picture lights them.
- Walls that the script lets down at the start stand for something that is not there yet; ramps with a picture of light on
  them (the script's FlashAR) are flashers.
"""
import re
import struct

import numpy as np


def is_old(table):
    raw = table.ole.openstream('GameStg/Version').read()
    return len(raw) >= 4 and struct.unpack('<i', raw[:4])[0] < 1000


def put(item, tag, value):
    item.rec[tag] = struct.pack('<f', value)


def put_text(item, tag, value):
    item.rec[tag] = struct.pack('<i', len(value)) + value.encode('latin1')


def ground_height(table):
    """the top of the wall that is the playfield, or 0"""
    whole, best = table.width * table.height, (0, 0.0)
    for item in table.of_type('Surface'):
        top = item.f('HTTP')
        if 15 < top < 90 and len(item.points) > 2:
            p = item.outline(step=40)
            area = abs(np.sum(p[:, 0] * np.roll(p[:, 1], -1) - np.roll(p[:, 0], -1) * p[:, 1])) / 2
            best = max(best, (area, top))
    return best[1] if best[0] > 0.4 * whole else 0.0


def dropped_at_start(table, script):
    """names of the walls that are down when the table starts, by its _Init routine and what that calls"""
    names = {n.lower(): n for n in table.items}
    subs = {m.group(1).lower(): m.group(2) for m in re.finditer(r'(?ims)^\s*sub\s+(\w+)[^\n]*\n(.*?)^\s*end\s+sub', script)}
    main = next((body for name, body in subs.items() if name.endswith('_init')), '')
    text = main + ''.join('\n' + subs[w.lower()] for w in re.findall(r'(?m)^\s*(\w+)\s*(?:$|:)', main) if w.lower() in subs)
    down = {}
    arrays = {a.lower(): [x.strip() for x in b.split(',')] for a, b in re.findall(r'(?im)^\s*(\w+)\s*=\s*Array\(([^)]*)\)', script)}
    for name in re.findall(r'(?i)for\s+each\s+\w+\s+in\s+(\w+)\s*:\s*\w+\.IsDropped\s*=\s*1', text):
        down.update({n.lower(): True for n in arrays.get(name.lower(), [])})
    for name, state in re.findall(r'(?i)(\w+)\.IsDropped\s*=\s*(\w+)', text):
        down[name.lower()] = state.lower() in ('1', 'true')
    return {names[n] for n, is_down in down.items() if is_down and n in names}


def modernise(table, script):
    """changes the table in place; returns what the converter should know"""
    base = ground_height(table)
    down = dropped_at_start(table, script)
    hidden = set(down)
    for item in table.items.values():
        for tag in ('HTBT', 'HTTP'):
            if tag in item.rec and item.type in ('Surface', 'Ramp', 'Rubber'):
                put(item, tag, item.f(tag) - base)
        if item.type == 'Primitive' and 'VPOS' in item.rec:
            x, y, z = struct.unpack('<3f', item.rec['VPOS'][:12])
            item.rec['VPOS'] = struct.pack('<3f', x, y, z - base) + item.rec['VPOS'][12:]
        # the colours
        for tag, picture, material in (('TCLR', 'IMAG', 'TOMA'), ('SCLR', 'SIMG', 'SIMA'), ('COLR', 'IMAG', 'MATR')):
            if tag not in item.rec or material == 'MATR' and item.type not in ('Ramp', 'Bumper'):
                continue
            r, g, b = item.rec[tag][:3]
            name = '%s %02x%02x%02x' % (material, r, g, b)
            table.materials[name] = {'color': np.array([r, g, b]) / 255.0, 'metal': False, 'opacity': 1.0, 'blend': 0}
            put_text(item, material, name)
    for item in table.of_type('Ramp'):  # pictures laid on something, without a doubt about which is on top
        if item.f('HTBT') == item.f('HTTP') and item.i('TYPE') == 0 and not item.i('CLDR'):
            put(item, 'HTBT', item.f('HTBT') + 3)
            put(item, 'HTTP', item.f('HTTP') + 3)
    # rubber rings are drawn as many thin walls inside each other: the widest of each is enough for the ball
    rings = {}
    for item in table.of_type('Surface'):
        if len(item.points) > 5 and item.f('HTTP') < 60:
            p = item.outline(step=20)
            size = np.ptp(p, axis=0)
            if size.max() < 60 and size.min() > 0.8 * size.max():
                rings.setdefault(tuple(np.round((p.min(0) + p.max(0)) / 2 / 5).astype(int)), []).append((size.max(), item.name))
    doubles = {name for group in rings.values() for _, name in sorted(group)[:-1]}
    # colour keys
    for name, number in table._image_index.items():
        raw = table.read('Image%d' % number)
        at = raw.find(b'TRNS')
        key = np.frombuffer(raw[at + 4:at + 7], np.uint8).astype(np.float32) / 255 if at >= 0 else None
        image = table.image(name)
        if image is None or key is None or image[:, :, 3].min() < 1:
            continue
        near = np.abs(image[:, :, :3] - key).max(2) < (0.16 if np.ptp(key) > 0.8 else 0.004)  # strong colours are meant as keys
        if near.any():
            image = image.copy()
            image[near, 3] = 0
            table.images[name.lower()] = image
    # the pictures of light
    lamps, darkest = {}, {}
    for item in table.of_type('Light'):
        off, on = item.text('IMG1').lower(), item.text('IMG2').lower()
        if not on or table.image(on) is None or table.image(off) is None:
            continue
        lamps[item.name] = on
        value = float(table.image(off)[:, :, :3].mean())
        darkest[on] = min(darkest.get(on, (9, '')), (value, off))
    for item in table.items.values():  # what shows the playfield or the plastics shows them lit
        for on, (_, off) in darkest.items():
            stem = off.rstrip('_abon')
            if 'IMAG' in item.rec and item.type in ('Surface', 'Ramp') and item.text('IMAG').lower() in (off, stem):
                put_text(item, 'IMAG', on)
    # light on a ramp: `FlashAR 90, f23, "rf_on", ..., f23R`: the last is the light that makes it be drawn
    flashes, by_name = [], {n.lower(): n for n in table.items}
    for number, name, picture, light in re.findall(r'(?i)\bFlashARm?\s+(\d+)\s*,\s*(\w+)\s*,\s*"([^"]+)"[^\n]*,\s*(\w+)', script):
        ramp, image = table.items.get(by_name.get(name.lower())), table.image(picture)
        if ramp is None:
            continue
        hidden.add(ramp.name)
        lamp = table.items.get(by_name.get(light.lower()))
        if image is None or len(ramp.points) < 2 or lamp is None or lamp.type != 'Light':
            continue  # no light: another ramp of a flasher that has its own already
        bright = image[:, :, :3] * image[:, :, 3:]
        strong = bright.max(2) >= np.quantile(bright.max(2), 0.97)
        tint = np.clip(bright[strong].mean(0), 0.05, 1)
        lamp.rec['COLR'] = bytes(int(255 * c) for c in tint) + b'\0'
        lamp.rec['VCEN'] = struct.pack('<2f', *ramp.outline(closed=False).mean(0))
        put(lamp, 'RADI', 240)
        put(lamp, 'BHHI', max((ramp.f('HTBT') + ramp.f('HTTP')) / 2, 1))
        put_text(lamp, 'SURF', '')
        lamp.points = []
        flashes.append((int(number), lamp.name))
    return {'base': base, 'hidden': hidden, 'down': down | doubles, 'lamp_pictures': lamps, 'flashes': flashes}
