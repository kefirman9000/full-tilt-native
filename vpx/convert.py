"""Converts a Visual Pinball X table by itself: no scene file, no names, nothing set for one table.

    python3 convert.py TABLE.vpx OUT_FOLDER [--name TWILIGHT] [--wiring wiring/twilight_zone.txt] [--rom SET.zip] [--picture]

Everything comes from the parts' own properties, and from the script where it says plainly
what belongs together (which model turns with which flipper, where a hole throws the ball, which switch, lamp and coil is
what). Without --wiring the table runs on the engine's generic rules. With it and the machine's ROM set, the machine's own
program runs it (SpaceCadetPinball/romtable.cpp): NAME.WIR is written from the script and that file, see WIRING.md.
OUT_FOLDER/convert.txt says what was used and what was left out, and why.
--picture draws only the table's picture. What it guesses is marked APPROXIMATION.
"""
import collections
import os
import re
import struct
import sys
import zipfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from builder import BALL, HIGH, SCALE, SIZES, SUPER, WIDE, TableBuilder
from parts import look, moved, primitive
from partout import floats, label, shorts, value, wall
from scene import Frame, Mesh, circle, quad, sides, top, tube
import oldtable
import vpxfile

RIGHT = 897  # the table's picture ends here, the panel begins

# what a sound is for, by its name in the table: the first that is there
SOUNDS = {'flipup_l': (r'(left)?flip\w*up', 0.5), 'flipup_r': (r'(right)?flip\w*up', 0.5), 'flipdown_l': (r'flip\w*down', 0.5),
          'flipdown_r': (r'flip\w*down', 0.5), 'bumper': (r'bumper', 1), 'sling': (r'sling', 0.9), 'pull': (r'plunger_?pull', 0.8),
          'release': (r'launch|plunger$|plunger_?rel', 0.9), 'feed': (r'ball_?rel', 0.9), 'drain': (r'drain', 0.7),
          'target': (r'target', 0.7), 'rubber': (r'^(fx_)?rubber', 0.4), 'metal': (r'metal_?hit', 0.3), 'gate': (r'gate', 0.4),
          'rollover': (r'sensor|rollover', 0.5), 'hole_in': (r'kicker_?(catch|enter)|saucer|hole', 0.8),
          'hole_out': (r'(solon|popper|kicker)', 0.8), 'roll': (r'ballrolling', 0.8), 'fliphit': (r'flip_hit', 0.8)}


class Converter(TableBuilder):
    def __init__(self, vpx, out, wiring=None):
        name = re.sub(r'\.vp[xt]$', '', os.path.basename(vpx), flags=re.I)
        super().__init__(vpx, None, out, re.sub(r'[_\s]+', ' ', name)[:48], elevation=50)
        self.script = '\n'.join(line.split("'")[0] for line in
                                self.table.data['CODE'].decode('latin1').replace('\r\n', '\n').split('\n'))
        self.old = oldtable.modernise(self.table, self.script) if oldtable.is_old(self.table) else None
        self.notes = collections.OrderedDict()
        self.plan, self.drops = [], set()
        self.wiring, self.lines, self.skipped, self.hands = None, [], set(), []
        if wiring:
            with open(wiring, encoding='utf-8') as f:
                self.wiring = [line.split('#')[0].split() for line in f if line.split('#')[0].strip()]
            names = {n.lower(): n for n in self.table.items}  # parts may be written in any case

            def exact(word):
                sign, name, tail = re.match(r'(-?)([^@]*)(.*)', word).groups()
                return sign + (name if name in self.table.items else names.get(name.lower(), name)) + tail
            self.wiring = [line[:1] + [exact(word) for word in line[1:]] for line in self.wiring]
            self.skipped = {name for line in self.wiring if line[0] == 'skip' for name in line[1:]}
        self.drops = {line[1] for line in self.wiring or [] if line[0] == 'drop'}
        self.upper = self.upper_playfield()
        w, h = self.table.width, self.table.height
        bottom = max([h] + [float(line[1]) for line in self.wiring or [] if line[0] == 'bottom'])
        self.look_at([[x, y, z] for x in (-20, w + 20) for y, z in ((0, 170), (0, 0), (bottom, 60))], (8, 14, 890, 1072),
                     nearest=[[w / 2, bottom, 300]])

    def note(self, what, item, why=''):
        self.notes.setdefault((what, why), []).append(item if isinstance(item, str) else item.name)

    # ---- what the file says about a part ----

    def upper_playfield(self):
        """the wiring file's `upper NAME`, or the surface that carries at least three rollovers above the ramps' feet, or None"""
        named = next((line[1] for line in self.wiring or [] if line[0] == 'upper'), None)
        if named:
            return self.table.items[named]
        stands = collections.Counter(i.text('SURF') for i in self.table.of_type('Trigger') if self.events(i.name))
        for name, count in stands.most_common():
            item = self.table.items.get(name)
            if count >= 3 and item is not None and item.type == 'Surface' and item.f('HTTP') > 60:
                return item
        return None

    def on_upper(self, points):
        if self.upper is None:
            return False
        p, q = np.asarray(points)[:, :2], self.upper.outline()
        lo, hi = q.min(0) - 25, q.max(0) + 25
        return bool((p.min(0) >= lo).all() and (p.max(0) <= hi).all())

    def switch(self, name):
        """the switch a part closes, by its _Hit routine, or None"""
        body = re.search(r'sub\s+%s_(?:hit|slingshot|spin)\b(.*?)end\s+sub' % re.escape(name), self.script, re.I | re.S)
        found = body and re.search(r'PulseSw\s*\(?\s*(\d+)|Controller\.Switch\s*\(\s*(\d+)\s*\)\s*=\s*(?:1|true)', body.group(1), re.I)
        return int(found.group(1) or found.group(2)) if found else None

    def lights(self):
        """({lamp: [lights]}, {coil: [lights]}) from JP's lamp routines: `NFadeL 12, l12`, and `SetLamp 117,` for coils"""
        lamps, coils = {}, {}
        names = {n.lower(): i for n, i in self.table.items.items()}
        by_coil = {int(number): int(coil) for coil, number in
                   re.findall(r'SolCallback\s*\(\s*(\d+)\s*\)\s*=\s*"\s*SetLamp\s+(\d+)', self.script, re.I)}
        for number, name in re.findall(r'(?:NFade\w+|FadeL\w*|Flashm?)\s+(\d+)\s*,\s*(\w+)', self.script, re.I):
            item = names.get(name.lower())
            if item is None or item.type != 'Light':
                continue
            number = int(number)
            if number in by_coil:
                coil = by_coil[number]
                coils.setdefault(coil - 14 if coil > 50 else coil, []).append(item)  # VPinMAME's 51.. are 37.. on the extra board
            elif number < self.last_lamp():
                lamps.setdefault(number, []).append(item)
        for number, name in (self.old or {}).get('flashes', []):
            if number in by_coil and name in self.table.items:
                coil = by_coil[number]
                coils.setdefault(coil - 14 if coil > 50 else coil, []).append(self.table.items[name])
        return lamps, coils

    def last_lamp(self):
        """lamp numbers end below this: WPC 11-88 (and 90s for other uses), Whitestar 1-80, Gottlieb System 3 up to 117
        (column * 10 + row, twelve columns)"""
        board = next((line[1] for line in self.wiring or [] if line[0] == 'board' and len(line) > 1), 'wpc')
        return 118 if board == 'gts3' else 90

    def level(self, item):
        """the height of the surface or ramp a part stands on"""
        base = self.table.items.get(item.text('SURF'))
        return base.f('HTTP') if base is not None and base.type in ('Surface', 'Ramp') else 0.0

    def on_table(self, points, margin=30):
        p = np.asarray(points)[:, :2]
        lo, hi = p.min(0), p.max(0)
        return lo[0] < self.table.width + margin and hi[0] > -margin and lo[1] < self.table.height - 5 and hi[1] > -margin

    def turning(self):
        """{flipper: [(model, axis)]} from lines like `FlipperL.RotZ = LeftFlipper.CurrentAngle`"""
        out = {}
        axes = {'rotx': 0, 'roty': 1, 'rotz': 2, 'objrotx': 6, 'objroty': 7, 'objrotz': 8}
        names = {n.lower(): n for n in self.table.items}
        for model, axis, flipper in re.findall(r'(\w+)\.(\w+)\s*=\s*(\w+)\.CurrentAngle', self.script, re.I):
            if axis.lower() in axes and model.lower() in names and flipper.lower() in names and \
                    'M3VN' in self.table.items[names[model.lower()]].rec:
                out.setdefault(names[flipper.lower()], []).append((names[model.lower()], axes[axis.lower()]))
        return out

    def events(self, name, what='hit'):
        return re.search(r'sub\s+%s_%s\b' % (re.escape(name), what), self.script, re.I) is not None

    def throw(self, item):
        """(direction, strength) a kicker is fired with, or None"""
        name = re.escape(item.name)
        number = r'\s*,\s*(-?[\d.]+)'
        found = re.search(r'InitKicker\s+%s\s*,\s*-?\w+%s%s' % (name, number, number), self.script, re.I) or \
            re.search(r'InitSaucer\s+%s\s*,\s*-?\w+%s%s' % (name, number, number), self.script, re.I) or \
            re.search(r'\b%s\.kick\w*\s*\(?\s*(-?[\d.]+)%s' % (name, number), self.script, re.I)
        return (float(found.group(1)), float(found.group(2))) if found else None

    # ---- the picture ----

    def scene(self, moving):
        t, solid, clear = self.table, [], []
        uv = lambda p: np.asarray(p) / [t.width, t.height]

        def add(mesh):
            see_through = mesh.opacity < 0.98
            (clear if see_through else solid).append(mesh)

        field = t.image(t.data['IMAG'][4:].decode('latin1')) if len(t.data.get('IMAG', b'')) > 4 else None
        name = next((n for n in t.items if n.lower() == 'playfield_mesh'), None)
        if name:
            mesh = primitive(t, name, ground=True, opacity=1.0, color=np.ones(3))
            mesh.texture = mesh.texture if mesh.texture is not None else field
        else:
            mesh = quad(0, 0, t.width, t.height, -40 if self.old and self.old['base'] else 0, texture=field, ground=True, **(dict(color=np.ones(3) * 0.03) if self.old and field is None else {}))
        mesh.flat = True
        solid.append(mesh)

        for item in t.of_type('Surface'):
            poly, z0, z1 = item.outline(), item.f('HTBT'), item.f('HTTP')
            if self.old and item.name in self.old['hidden']:
                continue
            if self.old and item.i('VSBL') and abs(z1) < 1 and len(poly) > 2:  # the playfield itself, and parts of it
                add(top(poly, z1 + 0.05, uv, ground=True, **look(t, item, 'TOMA', 'IMAG')))
                continue
            if z1 <= 0 or not self.on_table(poly) or len(poly) < 3:
                continue
            if item.i('SVBL'):
                add(sides(poly, max(z0, 0), z1, **look(t, item, 'SIMA', 'SIMG')))
            if item.i('VSBL'):
                add(top(poly, z1, uv, **look(t, item, 'TOMA', 'IMAG')))

        for item in t.of_type('Rubber'):
            if item.i('RVIS'):
                style = look(t, item)
                if style['texture'] is not None:  # a tube has no use for the picture: its mean colour
                    style.update(color=style['texture'][:, :, :3].mean((0, 1)), texture=None)
                add(tube(item.outline(), item.f('HTTP'), (item.i('WDTP') or 8) / 2, True, **style))

        for item in t.of_type('Ramp'):
            if item.i('RVIS') and not (self.old and item.name in self.old['hidden']):
                if max(item.f('HTBT'), item.f('HTTP')) < 0:
                    # under the playfield, which hides it in VP; drawn, it covered the playfield's art (Show Boat's
                    # Blackout, a black ramp the table's width 24 units down)
                    self.note('not drawn, under the playfield', item)
                elif len(item.outline(closed=False)) > 1:
                    for mesh in self.ramp_meshes(item):
                        add(mesh)
                else:
                    self.note('not drawn', item, 'without length')

        for item in t.of_type('Primitive'):
            if not item.i('TVIS') or item.name in moving or item.name == name:
                continue
            if 'M3VN' not in item.rec:
                self.note('not drawn', item, 'a shape VP makes itself')
                continue
            if item.vec('VPOS')[2] < -60:
                continue
            mesh = primitive(t, item.name)
            if self.on_table(mesh.verts, 60):
                add(mesh)

        for item in t.of_type('HitTarget'):
            if item.i('TVIS') and item.name not in self.drops:
                for mesh in self.target_meshes(item):
                    add(mesh)

        for item in t.of_type('Bumper'):
            x, y = item.vec('VCEN')[:2]
            z, r = self.level(item), item.f('RADI')
            if item.i('BSVS'):
                add(sides(circle(x, y, r * 0.75), z, z + item.f('HISC', 90), **look(t, item, 'BAMA')))
            if item.i('CAVI'):
                add(top(circle(x, y, r), z + item.f('HISC', 90), uv, **dict(look(t, item, 'MATR'), texture=None)))

        for item in t.of_type('Trigger'):
            if item.i('VSBL') and item.i('SHAP') not in (0, 2, 3):
                x, y = item.vec('VCEN')[:2]
                span = 26 * item.f('SCAY', 1)
                z = self.level(item)
                path = np.array([[x, y - span], [x, y - span / 2], [x, y + span / 2], [x, y + span]])
                add(tube(path, np.array([0.0, 9, 9, 0]) + z, 2, False, color=np.array([0.85, 0.85, 0.88]), metal=True))
        for line in self.wiring or []:
            if line[0] == 'ball':
                add(self.steel_ball(float(line[2]), float(line[3])))
        clear.sort(key=lambda m: m.verts[:, 2].max())
        return solid + clear

    @staticmethod
    def steel_ball(x, y):
        verts, tris, n = [], [], 16
        for i in range(n + 1):
            for k in range(2 * n):
                a, b = np.pi * i / n, np.pi * k / n
                out = np.array([np.sin(a) * np.cos(b), np.sin(a) * np.sin(b), np.cos(a)])
                verts.append([x + BALL * out[0], y + BALL * out[1], BALL + BALL * out[2], *out, 0, 0])
                if i < n:
                    j = i * 2 * n
                    m = (k + 1) % (2 * n)
                    tris += [(j + k, j + m, j + 2 * n + m), (j + k, j + 2 * n + m, j + 2 * n + k)]
        return Mesh(np.array(verts), tris, color=np.array([0.85, 0.86, 0.9]), metal=True)

    def ramp_meshes(self, item):
        """a flat ramp, or the wires of a wire ramp (VP's types 1: four wires, 2: two, 3 and 4: three, 5: one)"""
        kind, path = item.i('TYPE'), item.outline(closed=False)
        if not 1 <= kind <= 5:
            return [self.ramp_mesh(item)]
        d = np.gradient(path, axis=0)
        d /= np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-9)
        n = np.stack([-d[:, 1], d[:, 0]], 1)
        run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
        z = item.f('HTBT') + (item.f('HTTP') - item.f('HTBT')) * run / max(run[-1], 1e-9)
        thick, low, high = item.f('RADI', 8) / 2, item.f('RADX', 38) / 2, item.f('RADY', 88) / 2
        wires = [(0, 0)] if kind == 5 else [(-low, 3), (low, 3)]
        if kind in (1, 3):
            wires.append((-high, high / 2 + 3))
        if kind in (1, 4):
            wires.append((high, high / 2 + 3))
        return [tube(path + n * aside, z + up, thick, False, 6, **dict(look(self.table, item), texture=None)) for aside, up in wires]

    def ramp_mesh(self, item):
        t = self.table
        path = item.outline(closed=False)
        d = np.gradient(path, axis=0)
        d /= np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-9)
        n = np.stack([-d[:, 1], d[:, 0]], 1)
        run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
        run /= max(run[-1], 1e-9)
        z = item.f('HTBT') + (item.f('HTTP') - item.f('HTBT')) * run
        half = (item.f('WDBT') + (item.f('WDTP') - item.f('WDBT')) * run) / 2
        verts, tris = [], []
        for k in range(len(path)):
            for side in (-1, 1):
                p = path[k] + n[k] * half[k] * side
                # wrap mode: across 0 to 1 from the -normal side, along 1 at the start to 0 at the end (VP's ramp ratio is
                # 1 - length so far / whole length); with run[k] the pictures on such ramps came out upside down (Cue Ball
                # Wizard's apron cards)
                at = (p[0] / t.width, p[1] / t.height) if not item.i('ALGN') else ((side + 1) / 2, 1 - run[k])
                verts.append([p[0], p[1], z[k], 0, 0, 1, *at])
        for k in range(len(path) - 1):
            tris += [(2 * k, 2 * k + 1, 2 * k + 3), (2 * k, 2 * k + 3, 2 * k + 2)]
        return Mesh(np.array(verts), tris, **look(t, item))

    def target_meshes(self, item):
        box, z, style = self.target_box(item), item.vec('VPOS')[2], look(self.table, item)
        high = z + item.vec('VSIZ')[2] * 1.4
        return [sides(box, z, high, **style), top(box, high, lambda p: np.zeros((len(p), 2)), **dict(style, texture=None))]

    @staticmethod
    def target_box(item):
        x, y = item.vec('VPOS')[:2]
        a = np.radians(item.f('ROTZ'))
        across, out = np.array([np.cos(a), np.sin(a)]), np.array([-np.sin(a), np.cos(a)])
        half = item.vec('VSIZ')[0] * 0.7
        return np.array([np.array([x, y]) + across * i + out * j for i, j in ((-half, -5), (half, -5), (half, 5), (-half, 5))])

    def panel(self, canvas):
        """the art of the side panel: the picture the wiring names (the backglass), or else the playfield's middle"""
        for line in self.wiring or []:
            if line[0] == 'panel':  # panel IMAGE left top right bottom [SHAPE]
                art = self.table.image(line[1])
                if art is None:
                    self.note('panel picture missing', line[1])
                    continue
                left, top, right, low = [float(v) for v in line[2:6]] or (0, 0, 1, 1)
                h, across = art.shape[:2]
                art = art[int(top * h):int(low * h), int(left * across):int(right * across)]
                return self.classic_panel(canvas, art, float(line[6]) if len(line) > 6 else art.shape[1] / art.shape[0])
        art = self.table.image(self.table.data['IMAG'][4:].decode('latin1')) if len(self.table.data.get('IMAG', b'')) > 4 else None
        if art is not None:
            h, across = art.shape[:2]
            tall = 0.7 * self.table.width / 1.25 / self.table.height
            art = art[int((0.62 - tall / 2) * h):int((0.62 + tall / 2) * h), int(0.15 * across):int(0.85 * across)]
        self.classic_panel(canvas, art, 1.25)

    def draw_table(self, moving):
        frame = Frame(self.camera, WIDE * SUPER, HIGH * SUPER)
        for mesh in self.scene(moving):
            frame.draw(mesh)
        s = SUPER
        self.panel(frame.color)
        self.base = frame
        self.lit = frame.color.copy()
        if self.wiring is not None:
            done = set()
            for items in self.lights()[0].values():
                for item in items:
                    if item.name not in done and len(item.points) > 2 and np.ptp(item.outline(step=30), axis=0).max() < 130 and self.level(item) < 30:
                        done.add(item.name)
                        self.insert(frame.color, item, dark=True)

    # ---- the parts ----

    def convert(self, picture_only=False):
        d, t = self.dat, self.table
        turning = self.turning()
        flippers = [i for i in t.of_type('Flipper') if self.is_flipper(i)]
        moving = {m for f in flippers for m, _ in turning.get(f.name, [])}
        self.hands = next((line[1:3] for line in self.wiring or [] if line[0] == 'hands'), [])
        moving |= set(self.hands) | {line[2].split('@')[0] for line in self.wiring or [] if line[0] == 'turn'}
        self.low = max((i.vec('VCEN')[1] for i in flippers), default=t.height * 0.85)
        self.draw_table(moving)
        shot = Image.fromarray((np.clip(self.base.color, 0, 1) * 255).astype(np.uint8))
        shot.resize((WIDE, HIGH), Image.LANCZOS).save(os.path.join(self.out, 'picture.png'))
        print('table drawn')
        if picture_only:
            return
        chosen = {}
        names = self.sound_names()
        for role, (pattern, loud) in SOUNDS.items():
            found = next((n for n in names if re.search(pattern, n, re.I)), None)
            if found:
                chosen[role] = (found, loud)
            else:
                self.note('sound missing', role)
        self.add_sounds(chosen, 'VPX')
        snd = collections.defaultdict(lambda: next(iter(self.sounds.values())), self.sounds)
        self.add_frame()
        rubber, metal = d.material(0.98, 0.78, snd['rubber']), d.material(0.99, 0.35, snd['metal'])
        self.add_table(snd['gate'])
        self.touch = d.kicker(401, 1.2, 402, 0, 406, snd['target'])  # what the program hears of
        self.walls(rubber, metal, snd)
        self.targets(metal, snd)

        for item in t.of_type('Bumper'):
            if item.name in self.skipped:
                continue
            if self.level(item) > 30:
                self.note('left out', item, 'on an upper level')
                continue
            x, y = self.world(item.vec('VCEN')[:2])
            kick = d.kicker(401, 1.2, 402, item.f('FORC', 7) * 100 * SCALE, 406, snd['bumper'])
            self.part(1005, item.name, wall((x, y, item.f('RADI') * SCALE)), floats(407, 0.1), attributes=(300, rubber, 400, kick))
            self.note('bumper', item)

        for item in t.of_type('Trigger'):
            x, y = item.vec('VCEN')[:2]
            if not self.events(item.name) or not item.i('EBLD', 1):
                continue
            if self.wiring is not None:
                self.zone(item)
                continue
            if abs(self.level(item)) > 30:
                self.note('left out', item, 'on another level')
                continue
            zone = item.outline() if item.i('SHAP') == 0 and len(item.points) > 2 else circle(x, y, max(item.f('RADI'), 15), 12)
            outer = self.solid_wall(zone)
            inner = self.solid_wall(self.grown(zone, -2))[::-1]
            self.part(1015, item.name, wall(outer), wall(inner, 603), attributes=(304, snd['rollover']))
            self.note('rollover', item)

        if self.wiring is None:
            self.holes(snd)
        else:
            self.lamps()
            self.moving_parts(metal)
        for item in flippers:
            self.flipper(item, turning.get(item.name, []), snd)
        self.lane(snd, metal)
        for n, name in enumerate(('info_text_box', 'mission_text_box')):
            self.objects.append((1033, d.next_index()))
            for r, (w, _) in enumerate(SIZES):
                box = [round(k * w / WIDE) for k in self.boxes[n]]
                d.add([value(200)] + ([label(name)] if r == 0 else []) + [shorts(1500, *box, 0, 0, 0)])
        if self.wiring is not None:
            x, y, w, h = self.display  # the engine paints the dots into this picture
            mask = np.zeros(self.base.depth.shape, bool)
            mask[y * SUPER:(y + h) * SUPER, x * SUPER:(x + w) * SUPER] = True
            depth = np.full(self.base.depth.shape, self.near + 100 / self.depth_scale, np.float32)
            self.part(1050, 'Display', *self.pictures(self.base.color, depth, mask))
        self.add_object_list()
        shown = Image.fromarray((np.clip(self.base.color[120 * SUPER:720 * SUPER, 50 * SUPER:850 * SUPER], 0, 1) * 255).astype(np.uint8))
        shown.resize((320, 240), Image.LANCZOS).save(os.path.join(self.out, self.stem + '.BMP'))
        self.write(self.stem + '.DAT')
        if self.wiring is not None:
            self.write_wiring()
        self.draw_plan()

    # ---- the wiring ----

    def zone(self, item):
        number, z = self.switch(item.name), self.level(item)
        if number is None or item.name in self.skipped:
            return
        x, y = item.vec('VCEN')[:2]
        upper = self.upper is not None and item.text('SURF') == self.upper.name
        if abs(z) > 30 and not upper:
            self.note('on a way', item)
            return
        self.lines.append('zone %d %.0f %.0f %.0f %d' % (number, x, y, max(item.f('RADI') * 0.8, 18), upper))
        self.note('zone', item)

    def way_points(self, names):
        """the middle line of the table's ramps, one after the other; -NAME: from its top end;
        NAME@A-B: only that stretch of it, A and B parts of its length in the way's direction"""
        out = []
        for name in names:
            name, _, part = name.partition('@')
            item = self.table.items[name.lstrip('-')]
            path = item.outline(closed=False, step=60)
            run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
            z = item.f('HTBT') + (item.f('HTTP') - item.f('HTBT')) * run / max(run[-1], 1e-9)
            points = np.column_stack([path, z])
            if name.startswith('-'):
                points = points[::-1]
            if part:
                a, b = (float(x) for x in part.split('-'))
                run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(points[:, :2], axis=0), axis=1))])
                run = run / max(run[-1], 1e-9)
                at = lambda f: np.array([np.interp(f, run, points[:, k]) for k in range(3)])
                points = np.array([at(a)] + [p for p, r in zip(points, run) if a < r < b] + [at(b)])
            for p in points:
                if not out or np.linalg.norm(p[:2] - out[-1][:2]) > 8:
                    out.append(p)
        return out

    def write_wiring(self):
        """NAME.WIR: what the script says, then the wiring file's own lines"""
        t = self.table
        out = ['title ' + self.dat.app_name, 'size %.3f %.3f' % (t.width, t.height), 'drain %.0f %.0f' % self.drain_line]
        for kind in ('Surface', 'HitTarget', 'Bumper'):
            for item in t.of_type(kind):
                number = self.switch(item.name)
                if number is not None and item.name not in self.skipped and item.name not in self.drops:
                    out.append('touch %s %d' % (item.name, number))
        if self.upper is not None:
            out.append('level 1 %.0f' % self.upper.f('HTTP'))
            out.append('floor 1 ' + ' '.join('%.0f %.0f' % tuple(p) for p in self.upper.outline(step=25)))
        out += self.lines
        surfaces = {}
        for item in t.of_type('Trigger'):
            number = self.switch(item.name)
            if number is not None and item.name not in self.skipped:
                surfaces.setdefault(item.text('SURF'), []).append((number, *item.vec('VCEN')[:2]))
        for line in self.wiring:
            if line[0] in ('upright', 'popup'):
                out.append('show %s %s' % (line[1], line[2]))
                continue
            if line[0] in ('skip', 'hands', 'upper', 'ball', 'panel', 'wall', 'bottom'):
                continue
            if line[0] == 'way':  # way NAME least GOAL... : RAMP RAMP ...
                at = line.index(':')
                points = self.way_points(line[at + 1:])
                out.append('rail ' + ' '.join(line[1:at]))
                out.append('points %s ' % line[1] + ' '.join('%.0f %.0f %.0f' % tuple(p) for p in points))
                for name in line[at + 1:]:
                    out += ['contact %s %d %.0f %.0f' % (line[1], *c) for c in surfaces.get(name.lstrip('-').split('@')[0], [])]
            else:
                out.append(' '.join(line[:3] if line[0] == 'turn' else line))
        with open(os.path.join(self.out, self.stem + '.WIR'), 'w', encoding='utf-8') as f:
            f.write('\n'.join(out) + '\n')

    def copy_roms(self, source):
        names = [n for line in self.wiring if line[0] in ('cpu', 'display', 'sound') for n in line[1:]]
        with zipfile.ZipFile(source) as z:
            inside = {os.path.basename(n).lower(): n for n in z.namelist()}
            for name in names:
                if name.lower() not in inside:
                    sys.exit('%s is not in the ROM set' % name)
                with open(os.path.join(self.out, name), 'wb') as f:
                    f.write(z.read(inside[name.lower()]))

    # ---- lamps ----

    @staticmethod
    def rgb(item, tag='COLR'):
        return np.frombuffer(item.rec[tag][:3], np.uint8) / 255.0 if tag in item.rec else np.ones(3)

    def glow(self, color, item, strength):
        """a light in the air or a wide one: a soft round glow (APPROXIMATION of VP's falloff)"""
        x, y = item.vec('VCEN')[:2]
        z = self.level(item) + max(item.f('BHHI', 28), 0)
        reach = float(np.clip(item.f('RADI', 50) * 0.45, 22, 110))
        spot = self.camera.project(np.array([[x, y, z], [x - reach, y, z], [x + reach, y, z]], float))
        r = max(abs(spot[2, 0] - spot[1, 0]) / 2, 2)
        cx, cy = spot[0, :2]
        x0, x1 = max(int(cx - 2 * r), 0), min(int(cx + 2 * r), RIGHT * SUPER)
        y0, y1 = max(int(cy - 2 * r), 0), min(int(cy + 2 * r), HIGH * SUPER)
        if x0 >= x1 or y0 >= y1:
            return
        ys, xs = np.mgrid[y0:y1, x0:x1]
        near = strength * np.clip(1 - np.hypot(xs - cx, ys - cy) / r / 2, 0, 1)[:, :, None] ** 2
        tint = self.rgb(item)
        tint = tint / max(tint.max(), 0.3)
        part = color[y0:y1, x0:x1]
        color[y0:y1, x0:x1] = np.clip(part * (1 + 1.1 * near) + tint * near * 0.6, 0, 1)

    def insert(self, color, item, dark=False):
        """a lamp under the playfield: its outline lights up. dark: the unlit insert, for the table's own picture, as the
        art shows them fully coloured"""
        ground, poly = self.base.ground, item.outline(step=6)
        lo, hi = poly.min(0) - 14, poly.max(0) + 14
        with np.errstate(invalid='ignore'):
            ys, xs = np.nonzero((ground[:, :, 0] > lo[0]) & (ground[:, :, 0] < hi[0]) & (ground[:, :, 1] > lo[1]) & (ground[:, :, 1] < hi[1]))
        if not len(ys):
            return False
        spot = ground[ys, xs]
        inside, gap = np.zeros(len(spot), bool), np.full(len(spot), 1e9)
        for p, q in zip(poly, np.roll(poly, -1, 0)):
            cross = (p[1] > spot[:, 1]) != (q[1] > spot[:, 1])
            with np.errstate(divide='ignore', invalid='ignore'):
                inside ^= cross & (spot[:, 0] < (q[0] - p[0]) * (spot[:, 1] - p[1]) / (q[1] - p[1]) + p[0])
            d = q - p
            t = np.clip(((spot - p) @ d) / max(d @ d, 1e-9), 0, 1)
            gap = np.minimum(gap, np.linalg.norm(spot - p - t[:, None] * d, axis=1))
        if self.old and item.name in self.old['lamp_pictures']:  # drawn lit in the table's picture; its other one shows it dark
            y, x = ys[inside], xs[inside]
            if dark:
                on = self.table.image(self.old['lamp_pictures'][item.name])
                off = self.table.image(item.text('IMG1'))

                def sample(image):
                    h, w = image.shape[:2]
                    at = spot[inside] / [self.table.width, self.table.height] * [w, h]
                    return image[np.clip(at[:, 1], 0, h - 1).astype(int), np.clip(at[:, 0], 0, w - 1).astype(int), :3]
                color[y, x] = np.minimum(color[y, x], color[y, x] * (sample(off) + 0.02) / (sample(on) + 0.02)) * 0.9
            else:
                color[y, x] = np.clip(self.lit[y, x] * 1.12, 0, 1)
            return True
        if dark:
            color[ys[inside], xs[inside]] *= 0.55
            return True
        tint = self.rgb(item)
        halo = (np.exp(-np.where(inside, 0, gap) / 5) * (gap < 14))[:, None]
        old = color[ys, xs]
        lit = np.clip(old / 0.55 * 1.12 + tint * (0.05 + 0.10 * old.max(1, keepdims=True) / 0.55), 0, 1)
        color[ys, xs] = np.where(inside[:, None], lit, np.clip(old + tint * halo * 0.16, 0, 1))
        return True

    def lamps(self):
        lamps, coils = self.lights()

        def is_insert(item):
            return len(item.points) > 2 and np.ptp(item.outline(step=30), axis=0).max() < 130 and self.level(item) < 30
        for letter, group in (('L', lamps), ('F', coils)):
            for number, items in sorted(group.items()):
                color, drawn, places = self.base.color.copy(), False, []
                for item in sorted(items, key=lambda i: -i.f('RADI', 50)):
                    if letter == 'L' and is_insert(item) and self.insert(color, item):
                        drawn = True
                    else:
                        # several lights in one spot (a bumper's) are one lamp: together they came out as a white blot
                        at = item.vec('VCEN')[:2]
                        if any(np.linalg.norm(at - other) < 20 for other in places):
                            continue
                        places.append(at)
                        strength = 1.0 if letter == 'L' else 1.3
                        if any(np.linalg.norm(at - b.vec('VCEN')[:2]) < 30 for b in self.table.of_type('Bumper')):
                            strength *= 0.25  # under a bumper's cap, which is light already: burnt out otherwise
                        self.glow(color, item, strength)
                        drawn = True
                mask = np.abs(color - self.base.color).max(2) > (0.02 if letter == 'L' else 0.06)
                if drawn and mask.any():
                    self.part(1002, '%s%d' % (letter, number), *self.pictures(color, self.base.depth, mask))
                    self.note('lamp' if letter == 'L' else 'flasher', str(number))
        for number, name, on in re.findall(r'NFadeObjm?\s+(\d+)\s*,\s*(\w+)\s*,\s*"[^"]*"\s*,\s*"([^"]+)"', self.script, re.I):
            item = next((i for n, i in self.table.items.items() if n.lower() == name.lower()), None)
            texture = self.table.image(on)
            if item is None or item.type != 'Primitive' or 'M3VN' not in item.rec or texture is None or int(number) >= max(self.last_lamp(), 99) or int(number) in lamps:
                continue
            mesh = primitive(self.table, item.name, texture=texture, opacity=1.0, color=np.ones(3) * 1.2)
            frame = self.base.copy()
            frame.depth = np.full_like(self.base.depth, 1e9)
            frame.draw(mesh)
            if not (frame.depth < 1e8).any():
                self.note('lamp not in sight', item)
                continue
            self.part(1002, 'L%s' % number, *self.sprite([mesh], nudge=0.02))
            self.note('lamp', number)
        print('lamps drawn')

    def moving_parts(self, metal):
        t = self.table
        for line in self.wiring:
            if line[0] == 'turn':  # turn COIL PART@turn AXIS FROM TO: it swings while the coil is on
                item, axis = t.items[line[2].split('@')[0]], {'rotx': 0, 'roty': 1, 'rotz': 2, 'objrotx': 6, 'objroty': 7, 'objrotz': 8}[line[3].lower()]
                states = []
                for k in range(8):
                    item.rec['RTV%d' % axis] = struct.pack('<f', float(line[4]) + (float(line[5]) - float(line[4])) * k / 7)
                    states.append(self.sprite([primitive(t, item.name, opacity=1.0)]))
                self.part(1050, line[2], states=states)
            if line[0] == 'upright':  # upright STATE NAME IMAGE ax ay bx by LOW HIGH
                (ax, ay, bx, by, low, high), texture = [float(v) for v in line[4:10]], t.image(line[3])
                u0, v0, u1, v1 = [float(v) for v in line[10:14]] or (0, 0, 1, 1)
                verts = [[ax, ay, high, 0, 1, 0, u0, v0], [bx, by, high, 0, 1, 0, u1, v0], [bx, by, low, 0, 1, 0, u1, v1], [ax, ay, low, 0, 1, 0, u0, v1]]
                self.part(1050, line[2], *self.sprite([Mesh(np.array(verts, float), [(0, 1, 2), (0, 2, 3)], texture=texture, flat=True)], nudge=0.02))
            if line[0] == 'popup':  # popup STATE NAME FACE l t r b LID l t r b x y TURN WIDE DEEP HIGH
                self.part(1050, line[2], states=[self.sprite(m, nudge=0.02) for m in self.popup(line)])
            if line[0] == 'ball':  # ball PART x y: a caught ball
                x, y = float(line[2]), float(line[3])
                self.part(1000, line[1], wall((*self.world([x, y]), 24 * SCALE)), attributes=(300, metal, 400, self.touch))
                self.plan.append((line[1], circle(x, y, 24, 12), False))
            if line[0] in ('wallon', 'walloff') and t.items[line[2].split('@')[0]].type == 'Flipper':  # a diverter made from a flipper: a wall where it stands
                item = t.items[line[2].split('@')[0]]
                a = np.radians(item.f('ANGE' if line[0] == 'wallon' else 'ANGS'))
                x, y = item.vec('VCEN')[:2]
                tip = np.array([x + np.sin(a) * item.f('FLPR'), y - np.cos(a) * item.f('FLPR')])
                self.part(1000, line[2], wall(self.solid_wall(self.ribbon(np.array([[x, y], tip]), 5))), attributes=(300, metal))
        if self.hands:
            states = []
            for k in range(72):  # ten minutes each
                for name, angle in zip(self.hands, (k * 60 % 360, k * 5 - 45)):  # UpdateClock
                    t.items[name].rec['RTV1'] = struct.pack('<f', angle)
                states.append(self.sprite([primitive(t, name, opacity=1.0) for name in self.hands], nudge=0.02))
            self.part(1050, 'Clock', states=states)

    def popup(self, line):
        """a head under a lid in the playfield: ([the lid shut], [the lid open behind it, the head up])"""
        def cut(name, box):
            image = self.table.image(name)
            h, w = image.shape[:2]
            l, t, r, b = [float(v) for v in box]
            out = image[int(t * h):int(b * h), int(l * w):int(r * w)].copy()
            grey = (np.abs(out[:, :, :3] - out[2, 2, :3]).max(2) < 0.035)  # the plain ground round the face
            return out, grey
        (face, ground), (lid, _) = cut(line[3], line[4:8]), cut(line[8], line[9:13])
        face[ground, 3] = 0
        x, y, turn, wide, deep, high = [float(v) for v in line[13:19]]
        a = np.radians(turn)
        along, back = np.array([np.cos(a), np.sin(a)]), np.array([np.sin(a), -np.cos(a)])

        def sheet(texture, half, rows, tone=1.0):
            """rows: (how far back, how high, half width there), from its top edge down; round from left to right"""
            verts, tris, n = [], [], 10
            for r, (behind, z, bulge) in enumerate(rows):
                for k in range(n + 1):
                    u = 2 * k / n - 1
                    p = np.array([x, y]) + along * half * u + back * (behind + bulge * (1 - np.sqrt(max(1 - (0.92 * u) ** 2, 0))))
                    verts.append([*p, z, 0, 0, 1, k / n, r / (len(rows) - 1)])
            for r in range(len(rows) - 1):
                for k in range(n):
                    i = r * (n + 1) + k
                    tris += [(i, i + 1, i + n + 2), (i, i + n + 2, i + n + 1)]
            return Mesh(np.array(verts), tris, texture=texture, color=np.ones(3) * tone, flat=True)
        shut = sheet(lid, wide / 2, [(deep / 2, 1.5, 0), (-deep / 2, 1.5, 0)])
        opened = sheet(lid, wide / 2, [(deep / 2 + 22, min(deep * 0.8, high), 0), (deep / 2, 1, 0)], 0.75)
        head = wide * 0.46
        rows = [(deep * 0.45 * (1 - c) - deep * 0.40 * c, high * s, wide * 0.25)
                for c, s in ((0.0, 0.92), (0.25, 1.0), (0.5, 0.95), (0.75, 0.75), (0.92, 0.42), (1.0, 0.0))]
        return [shut], [opened, sheet(face, head, rows)]

    def sound_names(self):
        out = []
        for _, raw in self.table.streams('Sound'):
            size = int.from_bytes(raw[:4], 'little')
            out.append(raw[4:4 + size].decode('latin1'))
        return out

    def is_flipper(self, item):
        """the player's, not a gate or diverter made from a flipper: the script turns those from another coil"""
        if not re.search(r'flipper', item.name, re.I) and not item.i('VSBL'):
            self.note('left out', item, 'a diverter made from a flipper')
            return False
        return bool(item.i('ENBL', 1))

    def walls(self, rubber, metal, snd):
        t = self.table

        def still(item, points, material, attributes=(), upper=False):
            if item.name in self.skipped or self.old and item.name in self.old['down'] - self.raised:
                return
            layer = (602, 1) if upper else ()
            self.plan.append((item.name, points, upper))
            self.part(1000, item.name[:30], wall(self.solid_wall(points)), attributes=(300, material, *attributes, *layer))
            self.note('wall of the upper playfield' if upper else 'wall', item)
        height = self.upper.f('HTTP') if self.upper is not None else None
        self.raised = {line[2] for line in self.wiring or [] if line[0] in ('wallon', 'walloff')}

        for item in t.of_type('Surface'):
            z0, z1 = item.f('HTBT'), item.f('HTTP')
            poly = item.outline(step=14)
            if not self.on_table(poly, -5) or not item.i('CLDW', 1):
                continue
            area = abs(np.sum(poly[:, 0] * np.roll(poly[:, 1], -1) - np.roll(poly[:, 0], -1) * poly[:, 1])) / 2
            around = np.linalg.norm(poly - np.roll(poly, 1, 0), axis=1).sum()
            if abs(z1 - z0) <= 2 and min(z0, z1) > 28 and area / around > 12:  # lower ones are guides at the ball's middle
                self.note('left out', item, 'a floor')
                continue
            if height and item is not self.upper and z0 > 60 and z0 <= height + 20 <= z1 and self.on_upper(poly):
                still(item, poly, metal, upper=True)
                continue
            z0, z1 = min(z0, z1), max(z0, z1)
            if z1 < 12 or z0 > 40:
                self.note('left out', item, 'above or below the ball')
                continue
            if self.events(item.name, 'slingshot'):
                kick = self.dat.kicker(401, 3.0, 402, item.f('SLGF', 30) * 100 * SCALE * 0.17, 406, snd['sling'])
                still(item, poly, rubber, (400, kick))
            else:
                still(item, poly, metal, (400, self.touch) if self.switch(item.name) is not None else ())
        for line in self.wiring or []:
            if line[0] == 'wall':  # wall NAME x y x y ...: one the table does not have
                points = np.array([float(v) for v in line[2:]]).reshape(-1, 2)
                self.plan.append((line[1], points, False))
                self.part(1000, line[1], wall(self.solid_wall(points)), attributes=(300, metal))
        for item in t.of_type('Rubber'):
            if item.i('CLDR', 1) and 10 < item.f('HTTP') < 50:
                still(item, self.grown(item.outline(step=30), (item.i('WDTP') or 8) / 2), rubber)
            elif height and item.i('CLDR', 1) and height + 5 < item.f('HTTP') < height + 50 and self.on_upper(item.outline(step=30)):
                still(item, self.grown(item.outline(step=30), (item.i('WDTP') or 8) / 2), rubber, upper=True)
        for item in t.of_type('Ramp'):
            low, wide = min(item.f('HTBT'), item.f('HTTP')), max(item.f('WDBT'), item.f('WDTP'))
            if not item.i('CLDR') or len(item.outline(closed=False, step=14)) < 2:
                continue
            if item.i('TYPE') == 5:  # one wire: a fence, if it is at the ball's height
                if 8 <= low <= 45:
                    still(item, self.ribbon(item.outline(closed=False, step=14), max(item.f('RADI', 8) / 2, 2)), metal)
                continue
            if low <= 40 and (item.i('TYPE') == 1 or wide < 10):
                still(item, self.ribbon(item.outline(closed=False, step=14), max(wide / 2, 2)), metal)
            elif wide >= 40:
                self.note('way for the ball, not used yet', item, 'ramp' if max(item.f('HTBT'), item.f('HTTP')) > 0 else 'subway')
        for item in t.of_type('Primitive'):
            if not item.i('CLDR', 1) or item.i('ISTO') or 'M3VN' not in item.rec:
                continue
            verts, tris = item.mesh()
            near = (verts[:, 2] > 5) & (verts[:, 2] < 48)
            if near.sum() < 3 or not self.on_table(verts, -5):
                continue
            hull = self.hull(verts[near, :2])
            middle = (hull.min(0) + hull.max(0)) / 2
            away = np.linalg.norm(hull - middle, axis=1)
            if len(hull) > 5 and away.max() < 40 and away.min() > 0.85 * away.max():  # a round post: with a corner on top, never a
                hull = circle(*middle, away.max(), 16)                                # flat side for a ball to lie on
            if len(hull) < 3:
                continue
            if np.ptp(hull, axis=0).max() > 160:  # its outline would close off what it only surrounds
                self.note('left out', item, 'a large solid model')
                continue
            still(item, hull, metal)

    def targets(self, metal, snd):
        for item in self.table.of_type('HitTarget'):
            box = self.target_box(item)
            upper = item.vec('VPOS')[2] > 60 and self.upper is not None and self.on_upper(box)
            if item.vec('VPOS')[2] > 40 and not upper:
                self.note('left out', item, 'on another level')
                continue
            self.part(1000, item.name, wall(self.solid_wall(box)), attributes=(300, metal, 400, self.touch) + ((602, 1) if upper else ()))
            self.plan.append((item.name, box, upper))
            if item.name in self.drops:
                self.part(1050, item.name + '@', *self.sprite([Mesh(m.verts, m.tris, m.color, m.texture, 1.0) for m in self.target_meshes(item)]))
            self.note('target', item)

    def holes(self, snd):
        kickers = [i for i in self.table.of_type('Kicker') if self.events(i.name)]
        self.drain = max(kickers, key=lambda i: i.vec('VCEN')[1]) if kickers else None
        apron = self.low + 60
        for item in kickers:
            x, y = item.vec('VCEN')[:2]
            if item is self.drain or y > apron:
                self.note('trough', item)
                continue
            if abs(self.level(item)) > 30:
                self.note('left out', item, 'on another level')
                continue
            throw = self.throw(item)
            if not throw:
                self.note('left out', item, 'leads into a subway: where the ball comes out is not known')
                continue
            aim, force = np.radians(throw[0]), max(throw[1], 5)
            at = self.world([x, y])
            kick = self.dat.kicker(402, force * 100 * SCALE, 403, 100 / force, 404, -np.sin(aim), -np.cos(aim), 0, 405,
                                   np.radians(2), 406, snd['hole_out'])
            self.part(1012, item.name, wall((*at, 27 * SCALE)), floats(305, 30), floats(306, 0.4),
                      floats(408, *at, 1, -4 * SCALE), attributes=(304, snd['hole_in'], 400, kick))
            self.note('hole', item)

    def flipper(self, item, models, snd):
        t = self.table
        x, y = item.vec('VCEN')[:2]
        z = self.level(item)
        upper = z > 30 and self.upper is not None and self.on_upper([[x, y]])
        if z > 30 and not upper:
            self.note('left out', item, 'on another level')
            return
        start, end = item.f('ANGS'), item.f('ANGE')
        states = []
        for k in range(9):
            angle = start + (end - start) * k / 8
            meshes = []
            for model, axis in models:
                t.items[model].rec['RTV%d' % axis] = struct.pack('<f', angle)
                meshes.append(primitive(t, model, opacity=1.0))
            if not meshes:
                meshes = self.own_flipper(item, angle, z)
            states.append(self.sprite(meshes))
        tips = []
        for a in (start, end):
            a = np.radians(a)
            tip = np.array([x + np.sin(a) * item.f('FLPR'), y - np.cos(a) * item.f('FLPR')])
            tips.append((*self.world(tip), item.f('ENDR') * SCALE))
        left = np.sin(np.radians(start)) > 0
        s = 'l' if left else 'r'
        self.part(1003 if left else 1004, item.name, floats(800, *self.world([x, y]), item.f('BASR') * SCALE), floats(801, *tips[0]),
                  floats(802, *tips[1]), floats(803, 1.2), floats(804, 20.0), floats(805, 9.0),
                  attributes=(300, self.dat.material(0.95, 0.70), 1100, snd['flipup_' + s], 1101, snd['flipdown_' + s]) + ((602, 1) if upper else ()), states=states)
        self.note('flipper', item)

    def own_flipper(self, item, angle, z):
        """the one VP draws: two circles and what is between them"""
        x, y = item.vec('VCEN')[:2]
        a = np.radians(angle)
        tip = np.array([x + np.sin(a) * item.f('FLPR'), y - np.cos(a) * item.f('FLPR')])
        out = []
        for wide, z0, z1, tag in ((1.0, z + 8, z + 42, 'RUMA'), (0.72, z + 2, z + 50, 'MATR')):
            poly = self.hull(np.concatenate([circle(x, y, item.f('BASR') * wide), circle(*tip, item.f('ENDR') * wide)]))
            style = dict(look(self.table, item, tag), texture=None, opacity=1.0)
            out += [sides(poly, z0, z1, **style), top(poly, z1, lambda p: np.zeros((len(p), 2)), **style)]
        return out

    def lane(self, snd, metal):
        d, t = self.dat, self.table
        plungers = [i for i in t.of_type('Plunger') if self.on_table([i.vec('VCEN')])]
        # a table with an automatic launcher only: the trigger its cvpmImpulseP works on
        impulse = re.search(r'InitImpulseP\s+(\w+)', self.script, re.I)
        if plungers:
            item = max(plungers, key=lambda i: i.vec('VCEN')[1])
        else:
            item = next(i for i in t.items.values() if impulse and i.name.lower() == impulse.group(1).lower())
        x = item.vec('VCEN')[0]
        half = max(item.f('WDTH', 25), 25)
        # its tip rests where a ball that lies on it can be seen (APPROXIMATION): the script's lane switch, if there is one
        rest = min(item.vec('VCEN')[1] - item.f('HPSL', 80), t.height - 210)

        def picture(tip):
            steel = dict(color=np.array([0.8, 0.8, 0.84]), metal=True)
            return self.sprite([tube(np.array([[x, tip + 14], [x, t.height]]), 25, 6, False, **steel),
                                tube(np.array([[x, tip], [x, tip + 5], [x, tip + 15]]), 25, 13, False, color=np.array([0.95, 0.94, 0.9]))])
        lane = self.world([(x - half - 6, rest), (x + half + 6, rest)])
        launch = d.kicker(401, 1, 402, 1, 406, snd['pull'])
        self.part(1001, 'Plunger', wall(lane[::-1]), floats(601, *self.world([x, rest - BALL - 5])), floats(402, 60),
                  attributes=(400, launch, 1100, snd['feed'], 1101, snd['release']), states=[picture(rest + 8 * k) for k in range(10)])
        self.note('plunger', item)
        low = self.low
        # everything below the flippers and the outlanes is the drain
        self.drain_line = (low + 178, x - half - 12)
        self.part(1007, 'Drain', wall(self.world([(20, low + 170), (x - half - 12, low + 170)])[::-1]), floats(407, 0.5),
                  attributes=(304, snd['drain']))
        # the zones that tell the engine's own player when to flip, above the two lowest flippers (APPROXIMATION)
        lowest = sorted((i for i in t.of_type('Flipper') if abs(i.vec('VCEN')[1] - low) < 40), key=lambda i: i.vec('VCEN')[0])
        (lx, ly), (rx, ry) = lowest[0].vec('VCEN')[:2], lowest[-1].vec('VCEN')[:2]
        self.part(1023, 'demo', *[wall(self.world(line)[::-1], tag) for tag, line in (
            (1400, [(lx - 128, ly - 305), (lx + 97, ly - 205)]), (1401, [(lx - 56, ly - 225), (lx + 82, ly - 153)]),
            (1402, [(rx - 97, ry - 205), (rx + 128, ry - 305)]), (1403, [(rx - 82, ry - 153), (rx + 56, ry - 225)]),
            (1404, [(x - half, rest - 16), (x + half, rest - 16)]))])
        for item in t.of_type('Gate'):
            layer = ()
            if self.level(item) > 30:
                if self.upper is None or item.text('SURF') != self.upper.name:
                    self.note('left out', item, 'on another level')
                    continue
                layer = (602, 1)
            if item.name in self.skipped:
                continue
            gx, gy = item.vec('VCEN')[:2]
            across, half_gate = np.radians(item.f('ROTA')), item.f('LGTH', 100) / 2
            step = np.array([np.cos(across), np.sin(across)]) * half_gate
            if item.i('TWWA', 0):
                self.note('left out', item, 'opens both ways')
                continue
            self.part(1016, item.name, wall(self.world([np.array([gx, gy]) - step, np.array([gx, gy]) + step])[::-1]),
                      attributes=(300, metal, 406, snd['gate'], *layer))
            self.plan.append((item.name, [np.array([gx, gy]) - step, np.array([gx, gy]) + step], bool(layer)))
            self.note('gate', item)

    def draw_plan(self):
        """plan.png: the table from above, its walls (upper playfield: blue) and the wiring's ways, holes and rollovers"""
        from PIL import ImageDraw
        size = (int(self.table.width), int(self.table.height))
        art = self.table.image(self.table.data['IMAG'][4:].decode('latin1')) if len(self.table.data.get('IMAG', b'')) > 4 else None
        plan = Image.fromarray((np.clip(art[:, :, :3], 0, 1) * 90 + 150).astype(np.uint8)).resize(size) if art is not None else Image.new('RGB', size, 'white')
        draw = ImageDraw.Draw(plan)
        for name, points, upper in self.plan:
            p = [tuple(q[:2]) for q in points]
            draw.line(p + p[:1], fill=(0, 60, 255) if upper else (0, 0, 0), width=2)
            draw.text(p[0], name, fill=(120, 0, 0))
        path = os.path.join(self.out, self.stem + '.WIR')
        for line in open(path, encoding='utf-8') if self.wiring is not None else []:
            w = line.split()
            if w[0] == 'points':
                draw.line([(float(w[k]), float(w[k + 1])) for k in range(2, len(w) - 2, 3)], fill=(0, 140, 0), width=3)
            elif w[0] in ('hole', 'zone'):
                x, y, reach = map(float, w[2:5])
                draw.ellipse((x - reach, y - reach, x + reach, y + reach), outline=(220, 0, 0) if w[0] == 'hole' else (200, 0, 200), width=2)
                draw.text((x - 8, y - 5), w[1], fill=(200, 0, 0))
            elif w[0] in ('mouth', 'exit'):
                draw.line([tuple(map(float, w[2:4])), tuple(map(float, w[4:6]))], fill=(255, 120, 0), width=4)
        plan.save(os.path.join(self.out, 'plan.png'))

    def report(self):
        lines = ['Converted by itself: ' + self.table.ole.fp.name if hasattr(self.table.ole, 'fp') else 'Converted by itself', '']
        for (what, why), names in self.notes.items():
            lines.append('%s%s: %d (%s)' % (what, ', ' + why if why else '', len(names), ', '.join(names)))
        text = '\n'.join(lines)
        with open(os.path.join(self.out, 'convert.txt'), 'w', encoding='utf-8') as f:
            f.write(text + '\n')
        return text


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('table')
    parser.add_argument('out')
    parser.add_argument('--name', default='VPXTABLE')
    parser.add_argument('--wiring')
    parser.add_argument('--rom')
    parser.add_argument('--picture', action='store_true')
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    converter = Converter(args.table, args.out, args.wiring)
    converter.stem = args.name
    if args.rom:
        converter.copy_roms(args.rom)
    converter.convert(args.picture)
    print(converter.report())
