"""Converts a Visual Pinball X table by itself: no scene file, no names, nothing set for one table.

    python3 convert.py TABLE.vpx OUT_FOLDER [--picture]

A trial of how far that goes. Everything comes from the parts' own properties, and from the script where it says plainly
what belongs together (which model turns with which flipper, where a hole throws the ball). The table then runs on the
engine's generic rules. OUT_FOLDER/convert.txt says what was used and what was left out, and why.
--picture draws only the table's picture. What it guesses is marked APPROXIMATION.
"""
import collections
import os
import re
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from builder import BALL, HIGH, SCALE, SIZES, SUPER, WIDE, TableBuilder
from parts import look, moved, primitive
from partout import floats, label, shorts, value, wall
from scene import Frame, Mesh, circle, quad, sides, top, tube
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
    def __init__(self, vpx, out):
        name = re.sub(r'\.vpx$', '', os.path.basename(vpx), flags=re.I)
        super().__init__(vpx, None, out, re.sub(r'[_\s]+', ' ', name)[:48], elevation=50)
        self.script = '\n'.join(line.split("'")[0] for line in
                                self.table.data['CODE'].decode('latin1').replace('\r\n', '\n').split('\n'))
        self.notes = collections.OrderedDict()
        w, h = self.table.width, self.table.height
        self.look_at([[x, y, z] for x in (-20, w + 20) for y, z in ((0, 170), (0, 0), (h, 60))], (8, 14, 890, 1072),
                     nearest=[[w / 2, h, 300]])

    def note(self, what, item, why=''):
        self.notes.setdefault((what, why), []).append(item if isinstance(item, str) else item.name)

    # ---- what the file says about a part ----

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
            mesh = quad(0, 0, t.width, t.height, 0, texture=field, ground=True)
        mesh.flat = True
        solid.append(mesh)

        for item in t.of_type('Surface'):
            poly, z0, z1 = item.outline(), item.f('HTBT'), item.f('HTTP')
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
            if item.i('RVIS'):
                if len(item.outline(closed=False)) > 1:
                    add(self.ramp_mesh(item))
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
            if item.i('TVIS'):
                box = self.target_box(item)
                z = item.vec('VPOS')[2]
                add(sides(box, z, z + item.vec('VSIZ')[2] * 1.4, **look(t, item)))
                add(top(box, z + item.vec('VSIZ')[2] * 1.4, uv, **dict(look(t, item), texture=None)))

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
        clear.sort(key=lambda m: m.verts[:, 2].max())
        return solid + clear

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
                at = (p[0] / t.width, p[1] / t.height) if not item.i('ALGN') else ((side + 1) / 2, run[k])
                verts.append([p[0], p[1], z[k], 0, 0, 1, *at])
        for k in range(len(path) - 1):
            tris += [(2 * k, 2 * k + 1, 2 * k + 3), (2 * k, 2 * k + 3, 2 * k + 2)]
        return Mesh(np.array(verts), tris, **look(t, item))

    @staticmethod
    def target_box(item):
        x, y = item.vec('VPOS')[:2]
        a = np.radians(item.f('ROTZ'))
        across, out = np.array([np.cos(a), np.sin(a)]), np.array([-np.sin(a), np.cos(a)])
        half = item.vec('VSIZ')[0] * 0.7
        return np.array([np.array([x, y]) + across * i + out * j for i, j in ((-half, -5), (half, -5), (half, 5), (-half, 5))])

    def draw_table(self, moving):
        frame = Frame(self.camera, WIDE * SUPER, HIGH * SUPER)
        for mesh in self.scene(moving):
            frame.draw(mesh)
        s = SUPER
        shade = np.linspace(0, 1, HIGH * s)[:, None, None]
        frame.color[:, RIGHT * s:] = np.array([0.07, 0.08, 0.12]) * (1 - shade) + np.array([0.02, 0.02, 0.03]) * shade
        self.boxes = [(910, 164, 512, 58), (910, 228, 512, 58)]
        for x, y, w, h in self.boxes:
            frame.color[y * s:(y + h) * s, x * s:(x + w) * s] = 0
        self.base = frame

    # ---- the parts ----

    def convert(self, picture_only=False):
        d, t = self.dat, self.table
        turning = self.turning()
        flippers = [i for i in t.of_type('Flipper') if self.is_flipper(i)]
        moving = {m for f in flippers for m, _ in turning.get(f.name, [])}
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
        self.walls(rubber, metal, snd)
        self.targets(metal, snd)

        for item in t.of_type('Bumper'):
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
            if abs(self.level(item)) > 30:
                self.note('left out', item, 'on another level')
                continue
            zone = item.outline() if item.i('SHAP') == 0 and len(item.points) > 2 else circle(x, y, max(item.f('RADI'), 15), 12)
            outer = self.solid_wall(zone)
            inner = self.solid_wall(self.grown(zone, -2))[::-1]
            self.part(1015, item.name, wall(outer), wall(inner, 603), attributes=(304, snd['rollover']))
            self.note('rollover', item)

        self.holes(snd)
        for item in flippers:
            self.flipper(item, turning.get(item.name, []), snd)
        self.lane(snd, metal)
        for n, name in enumerate(('info_text_box', 'mission_text_box')):
            self.objects.append((1033, d.next_index()))
            for r, (w, _) in enumerate(SIZES):
                box = [round(k * w / WIDE) for k in self.boxes[n]]
                d.add([value(200)] + ([label(name)] if r == 0 else []) + [shorts(1500, *box, 0, 0, 0)])
        self.add_object_list()
        self.write('VPXTABLE.DAT')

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

        def still(item, points, material, attributes=()):
            self.part(1000, item.name[:30], wall(self.solid_wall(points)), attributes=(300, material, *attributes))
            self.note('wall', item)

        for item in t.of_type('Surface'):
            z0, z1 = item.f('HTBT'), item.f('HTTP')
            poly = item.outline(step=14)
            if not self.on_table(poly, -5) or not item.i('CLDW', 1):
                continue
            if z1 < 12 or z0 > 40:
                self.note('left out', item, 'above or below the ball')
                continue
            if self.events(item.name, 'slingshot'):
                kick = self.dat.kicker(401, 3.0, 402, item.f('SLGF', 30) * 100 * SCALE * 0.17, 406, snd['sling'])
                still(item, poly, rubber, (400, kick))
            else:
                still(item, poly, metal)
        for item in t.of_type('Rubber'):
            if item.i('CLDR', 1) and 10 < item.f('HTTP') < 50:
                still(item, self.grown(item.outline(step=30), (item.i('WDTP') or 8) / 2), rubber)
        for item in t.of_type('Ramp'):
            low, wide = min(item.f('HTBT'), item.f('HTTP')), max(item.f('WDBT'), item.f('WDTP'))
            if not item.i('CLDR') or len(item.outline(closed=False, step=14)) < 2:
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
            if len(hull) < 3:
                continue
            if np.ptp(hull, axis=0).max() > 160:  # its outline would close off what it only surrounds
                self.note('left out', item, 'a large solid model')
                continue
            still(item, hull, metal)

    def targets(self, metal, snd):
        touch = self.dat.kicker(401, 1.2, 402, 0, 406, snd['target'])
        for item in self.table.of_type('HitTarget'):
            if item.vec('VPOS')[2] > 40:
                self.note('left out', item, 'on an upper level')
                continue
            self.part(1000, item.name, wall(self.solid_wall(self.target_box(item))), attributes=(300, metal, 400, touch))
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
        if z > 30:
            self.note('left out', item, 'on an upper level')
            return
        start, end = item.f('ANGS'), item.f('ANGE')
        states = []
        for k in range(9):
            angle = start + (end - start) * k / 8
            meshes = []
            for model, axis in models:
                import struct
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
                  attributes=(300, self.dat.material(0.95, 0.70), 1100, snd['flipup_' + s], 1101, snd['flipdown_' + s]), states=states)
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
        item = max(plungers, key=lambda i: i.vec('VCEN')[1])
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
            if self.level(item) > 30:
                self.note('left out', item, 'on an upper level')
                continue
            gx, gy = item.vec('VCEN')[:2]
            across, half_gate = np.radians(item.f('ROTA')), item.f('LGTH', 100) / 2
            step = np.array([np.cos(across), np.sin(across)]) * half_gate
            if item.i('TWWA', 0):
                self.note('left out', item, 'opens both ways')
                continue
            self.part(1016, item.name, wall(self.world([np.array([gx, gy]) - step, np.array([gx, gy]) + step])[::-1]),
                      attributes=(300, metal, 406, snd['gate']))
            self.note('gate', item)

    def report(self):
        lines = ['Converted by itself: ' + self.table.ole.fp.name if hasattr(self.table.ole, 'fp') else 'Converted by itself', '']
        for (what, why), names in self.notes.items():
            lines.append('%s%s: %d (%s)' % (what, ', ' + why if why else '', len(names), ', '.join(names)))
        text = '\n'.join(lines)
        with open(os.path.join(self.out, 'convert.txt'), 'w', encoding='utf-8') as f:
            f.write(text + '\n')
        return text


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    os.makedirs(sys.argv[2], exist_ok=True)
    converter = Converter(sys.argv[1], sys.argv[2])
    converter.convert('--picture' in sys.argv)
    print(converter.report())
