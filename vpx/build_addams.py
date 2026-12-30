"""Builds the table "The Addams Family (Bally 1992)" for the engine from the Visual Pinball X table of that name.

    python3 build_addams.py "The Addams Family (Bally1992) v2.3.2.vpx" taf_l7.zip OUT_FOLDER

OUT_FOLDER gets ADDAMS.DAT (pictures, depth maps, walls, parts), Sound/, and the machine's two ROM files, which hold its
rules: the engine runs them (SpaceCadetPinball/wpc.cpp, addams.cpp). The pictures and sounds are the table authors'
work, the ROMs the manufacturer's: none of them goes into the repository. Needs numpy, pillow and olefile.
"""
import os
import sys
import zipfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import addams_scene as scenery
from builder import HIGH, SCALE, SIZES, SUPER, WIDE, TableBuilder
from partout import floats, label, shorts, value, wall
from scene import Frame, tube

ROMS = ('addam_l7.rom', 'tafu18l1.rom')
PANEL = (904, 12, 524)     # x, y, width at 1440 x 1080
DISPLAY = (910, 18, 512, 128)  # the dot matrix, four pixels a dot at the largest size

# engine sound: (sound in the table, loudness)
SOUNDS = {
    'flipup_l': ('LeftFlipperUp', 0.4), 'flipup_r': ('RightFlipperUp', 0.4), 'flipdown_l': ('LeftFlipperDown', 0.4),
    'flipdown_r': ('RightFlipperDown', 0.4), 'bumper': ('Bumper', 1.0), 'bumper2': ('Bumper2', 1.0), 'sling': ('Slingshot', 0.9),
    'pull': ('plungerpull', 0.8), 'release': ('plunger', 0.9), 'feed': ('ballrelease', 0.9), 'drain': ('DrainHit', 0.5),
    'outhole': ('drain', 0.8), 'target': ('target', 0.7), 'rubber': ('rubber_hit_1', 0.35), 'metal': ('MetalHit1', 0.3),
    'gate': ('LaunchGate', 0.4), 'pin': ('pinhit_low', 0.4), 'knocker': ('knocker', 1.0), 'diverter': ('DiverterSol', 0.8),
    'chair_in': ('ChairEntry', 0.9), 'chair_out': ('ChairKickOut', 0.75), 'swamp_in': ('SwampScoopHit', 0.9),
    'swamp_out': ('SwampKick', 0.9), 'swamp_release': ('SwampSol', 0.8), 'swamp_hit': ('SwampHit', 0.7),
    'ramp': ('RampHit2', 0.5), 'wireramp': ('WireRamp', 0.7), 'drop_wire': ('BallDropWireRamp', 0.8),
    'drop_ramp': ('BallDropRampEnd2', 0.8), 'drop_launch': ('BallDropLaunch', 0.8), 'launch': ('LaunchRamp', 0.6),
    'thing_ramp': ('ThingRamp', 0.6), 'thing_in': ('ThingSaucerHit', 0.8), 'thing_out': ('ThingSaucerKick', 0.5),
    'thing_grab': ('ThingGrab', 0.9), 'thing_drop': ('ThingDrop', 0.9), 'thing_motor': ('ThingMotor', 0.5),
    'subway': ('SubwayKick', 0.7), 'vault': ('VaultHit', 0.7), 'bookcase': ('BookCaseMotor', 0.6), 'roll': ('fx_ballrolling0', 0.8)}

# name: (z of the bulb, reach) for the lamps that stand above the playfield; the others are its inserts
RAISED = {21: (75, 62), 22: (75, 62), 23: (75, 62), 24: (75, 62), 25: (75, 62), 47: (77, 34), 64: (77, 34),
          74: (75, 30), 75: (75, 30), 77: (175, 30), 78: (175, 30)}
# solenoid: (light laid over the playfield, bulbs)
FLASHERS = {17: (('flasher3_r', 'flasher5_w'), ('Light5', 'Light18')), 18: (('flasher2_r', 'flasher4_w'), ('Light3', 'Light35')),
            19: (('flasher1_r',), ('Light12',)), 20: (('flasher7_w',), ('Light15',)), 21: (('flasher6_w',), ('Light6',)), 22: ((), ('ThePower',))}
RED = ('Light5', 'Light35', 'Light12', 'ThePower')

# at the ball's height; Wall58 is the shut bookcase, Wall62 the open one
WALLS = ('Wall350', 'Wall228', 'Wall12', 'Wall6', 'Wall106', 'Wall71', 'Wall3', 'Wall17', 'Wall16', 'HoldoutWall', 'Wall49', 'Wall4',
         'Wall51', 'Wall68', 'WallSwampAXS', 'Wall78', 'Wall58', 'Wall62')
POSTS = ('Wall26', 'Wall30', 'Wall32', 'Wall34', 'Wall36', 'Wall39', 'Wall13', 'Wall8')
TARGETS = ('SW41', 'SW42', 'SW44a1', 'SW44a2', 'sw44b1', 'sw44b2', 'SW45', 'SW47', 'SW48', 'SW62', 'sw86')


def rgb(item, tag='COLR'):
    return np.frombuffer(item.rec[tag][:3], np.uint8) / 255.0


class Builder(TableBuilder):
    def __init__(self, vpx, roms, out):
        super().__init__(vpx, None, out, 'The Addams Family (Bally 1992)', elevation=50)
        script = self.table.data['CODE'].decode('latin1').replace('\r\n', '\n')
        self.images = scenery.lit_images(script)
        self.look_at([[x, y, z] for x in (-30, 983) for y, z in ((-5, 170), (0, 0), (2150, 110))], (8, 14, 890, 1080),
                     nearest=[[476, 2170, 200]])
        self.copy_roms(roms)

    def copy_roms(self, source):
        """from the ROM set's zip, or a folder"""
        for name in ROMS:
            if os.path.isdir(source):
                with open(os.path.join(source, name), 'rb') as f:
                    data = f.read()
            else:
                with zipfile.ZipFile(source) as z:
                    data = z.read(name)
            if len(data) != 0x80000:
                sys.exit('%s: not the size of the real one' % name)
            with open(os.path.join(self.out, name), 'wb') as f:
                f.write(data)

    # ---- pictures ----

    def draw_table(self):
        frame = Frame(self.camera, WIDE * SUPER, HIGH * SUPER)
        solid, clear = scenery.build(self.table, self.images)
        for mesh in solid + clear:
            frame.draw(mesh)
        self.panel(frame.color)
        self.base = frame

    def panel(self, color):
        """right of the table: the display, the message boxes and the instruction card"""
        s = SUPER
        grid = np.linspace(0, 1, HIGH * s)[:, None, None]
        color[:, 897 * s:] = np.array([0.10, 0.04, 0.16]) * (1 - grid) + np.array([0.02, 0.01, 0.04]) * grid
        x, y, w = PANEL
        color[y * s:(y + 140) * s, x * s:(x + w) * s] = 0.02
        self.boxes = [(x, y + 152, w, 58), (x, y + 216, w, 58)]
        for bx, by, bw, bh in self.boxes:
            color[by * s:(by + bh) * s, bx * s:(bx + bw) * s] = 0
        card = self.table.image('instruction card')
        high = round(w * card.shape[0] / card.shape[1])
        self.paste(color, card, x, HIGH - 12 - high, w, high)
        field = scenery.brighter(scenery.playfield(self.table))  # between them the playfield's middle, in its own colours
        h, across = field.shape[:2]
        top, free = y + 286, HIGH - 24 - high - (y + 286)
        x0, x1 = 268 / self.table.width, 698 / self.table.width
        tall = (x1 - x0) * self.table.width * free / w / self.table.height
        middle = 1290 / self.table.height
        self.paste(color, field[int((middle - tall / 2) * h):int((middle + tall / 2) * h), int(x0 * across):int(x1 * across)], x, top, w, free)

    def bulb(self, color, x, y, z, reach, tint, strength):
        """a light in the air: a soft round glow"""
        spot = self.camera.project(np.array([[x, y, z], [x - reach, y, z], [x + reach, y, z]], float))
        r = abs(spot[2, 0] - spot[1, 0]) / 2
        cx, cy = spot[0, :2]
        x0, x1 = max(int(cx - 2 * r), 0), min(int(cx + 2 * r), 897 * SUPER)
        y0, y1 = max(int(cy - 2 * r), 0), min(int(cy + 2 * r), HIGH * SUPER)
        ys, xs = np.mgrid[y0:y1, x0:x1]
        away = np.hypot(xs - cx, ys - cy) / r
        glow = strength * np.clip(1 - away / 2, 0, 1)[:, :, None] ** 2
        part = color[y0:y1, x0:x1]
        color[y0:y1, x0:x1] = np.clip(part * (1 + 1.2 * glow) + tint * glow * 0.75, 0, 1)

    def lamp(self, item, number):
        color = self.base.color.copy()
        tint = rgb(item)
        if tint.max() < 0.3:
            tint = rgb(item, 'COL2')
        x, y = item.vec('VCEN')[:2]
        if number in RAISED:
            z, reach = RAISED[number]
            self.bulb(color, x, y, z, reach, tint / tint.max(), 1.0)
            return self.lit(color)
        poly = item.outline(step=6)
        ground = self.base.ground
        lo, hi = poly.min(0) - 14, poly.max(0) + 14
        with np.errstate(invalid='ignore'):
            ys, xs = np.nonzero((ground[:, :, 0] > lo[0]) & (ground[:, :, 0] < hi[0]) & (ground[:, :, 1] > lo[1]) & (ground[:, :, 1] < hi[1]))
        if not len(ys):
            return None
        spot = ground[ys, xs]
        a, b = poly, np.roll(poly, -1, 0)
        inside = np.zeros(len(spot), bool)
        gap = np.full(len(spot), 1e9)
        for p, q in zip(a, b):
            cross = (p[1] > spot[:, 1]) != (q[1] > spot[:, 1])
            with np.errstate(divide='ignore', invalid='ignore'):
                inside ^= cross & (spot[:, 0] < (q[0] - p[0]) * (spot[:, 1] - p[1]) / (q[1] - p[1]) + p[0])
            d = q - p
            t = np.clip(((spot - p) @ d) / max(d @ d, 1e-9), 0, 1)
            gap = np.minimum(gap, np.linalg.norm(spot - p - t[:, None] * d, axis=1))
        gap = np.where(inside, 0, gap)
        halo = (np.exp(-gap / 5) * (gap < 14))[:, None]
        old = color[ys, xs]
        # the insert's own colour, lit from below: the table's light adds its full colour to the picture (VP's additive light)
        near = old * np.where(inside, 1, 0)[:, None]
        lit = np.clip(old * 1.55 + (rgb(item, 'COL2') * 0.5 + tint * 0.5) * (0.10 + 0.38 * old.max(1, keepdims=True)), 0, 1)
        color[ys, xs] = np.where(near.max(1, keepdims=True) > 0, lit, np.clip(old + tint * halo * 0.16, 0, 1))
        return self.lit(color)

    def flasher(self, over, bulbs):
        color = self.base.color.copy()
        ys, xs = np.nonzero(~np.isnan(self.base.ground[:, :, 0]))
        spot = self.base.ground[ys, xs]
        for name in over:
            image = self.table.image(name)
            h, w = image.shape[:2]
            u = np.clip(spot[:, 0] / self.table.width * w, 0, w - 1).astype(int)
            v = np.clip(spot[:, 1] / self.table.height * h, 0, h - 1).astype(int)
            # added to the picture before it was made brighter
            light = color[ys, xs] ** (1 / 0.72) + image[v, u, :3] * image[v, u, 3:4] * 0.6
            color[ys, xs] = np.clip(light, 0, 1) ** 0.72
        for name in bulbs:
            item = self.table.items[name]
            x, y = item.vec('VCEN')[:2]
            z = {'FlasherLevel': 175, 'FlasherLevel2': 75}.get(item.text('SURF'), 75 if name != 'ThePower' else 0)
            self.bulb(color, x, y, z, 60, np.array([1.0, 0.2, 0.12]) if name in RED else np.array([1.0, 1.0, 0.95]), 1.3)
        color = np.clip(color, 0, 1)
        mask = np.abs(color - self.base.color).max(2) > 0.07  # not its faint edges: they would hide other lamps
        return self.pictures(color, self.base.depth, mask)

    # ---- parts ----

    def build(self):
        d, t, items = self.dat, self.table, self.table.items
        self.draw_table()
        print('table drawn')
        self.add_sounds(SOUNDS, 'TAF')
        snd = self.sounds
        self.add_frame()
        rubber = d.material(0.98, 0.78, snd['rubber'])
        wood = d.material(0.985, 0.40, snd['metal'])
        metal = d.material(0.99, 0.35, snd['metal'])
        arch = d.material(1.0, 0.30)
        self.add_table(snd['gate'])  # the engine wants a sound for a new game; the machine has its own

        def still(name, points, material):
            self.part(1000, name, wall(self.solid_wall(points)), attributes=(300, material))

        for name in WALLS:
            still(name, items[name].outline(step=14), wood if name in ('Wall71', 'Wall78') else metal)
        for name in POSTS:
            still(name, items[name].outline(step=14), rubber)
        for item in t.of_type('Rubber'):
            if item.i('CLDR', 1) and 10 < item.f('HTTP') < 50 and item.name not in ('RSling1', 'RSling2', 'LSling1', 'LSling2'):
                # Rubber1, the post at the right outlane: slimmer, or the ball would not fit past it (APPROXIMATION)
                thick = 1 if item.name == 'Rubber1' else item.i('WDTP') or 8
                still(item.name, self.grown(item.outline(step=30), thick / 2), rubber)
        for item in t.of_type('Ramp'):  # the lanes' guides: ramps as thin as a wall
            if item.i('CLDR') and item.f('WDTP') < 5 and item.name != 'Ramp73':
                still(item.name, self.ribbon(item.outline(closed=False, step=14), 1.2), metal)
        still('Ramp73', self.ribbon(items['Ramp73'].outline(closed=False, step=14), 1.2), metal)
        still('Ramp16', self.ribbon(items['Ramp16'].outline(closed=False), 2), metal)
        still('Ramp10', self.ribbon(items['Ramp10'].outline(closed=False), 2), metal)

        sling = d.kicker(401, 4.0, 402, 20.4, 406, snd['sling'])  # see addams.cpp, which sets it again, as the flippers' strength
        for name in ('LeftSlingShot', 'RightSlingShot'):
            self.part(1000, name, wall(self.solid_wall(items[name].outline(step=14))), attributes=(300, rubber, 400, sling))

        for n in range(1, 6):
            item = items['Bumper%d' % n]
            x, y = self.world(item.vec('VCEN')[:2])
            kick = d.kicker(401, 1.2, 402, item.f('FORC', 7) * 100 * SCALE, 406, snd['bumper2' if n == 2 else 'bumper'])
            self.part(1005, item.name, wall((x, y, item.f('RADI') * SCALE)), floats(407, 0.1), attributes=(300, rubber, 400, kick))

        touch = d.kicker(401, 1.2, 402, 0, 406, snd['target'])
        for name in TARGETS:
            item = items[name]
            x, y = item.vec('VPOS')[:2]
            a = np.radians(item.f('ROTZ'))
            across, out = np.array([np.cos(a), np.sin(a)]), np.array([-np.sin(a), np.cos(a)])
            half = item.vec('VSIZ')[0] * 0.45
            face = [np.array([x, y]) + across * i + out * j for i, j in ((-half, -5), (half, -5), (half, 5), (-half, 5))]
            self.part(1000, name, wall(self.solid_wall(np.array(face))), attributes=(300, metal, 400, touch))

        for item in t.of_type('Light'):
            digits = item.name[1:3]
            if item.name[0] != 'L' or not digits.isdigit() or item.name[3:] not in ('', 'old') or int(digits) > 80:
                continue
            entries = self.lamp(item, int(digits))
            if entries:
                self.part(1002, 'L' + digits, *entries)
            else:
                print('lamp hidden:', item.name)
        for number, (over, bulbs) in FLASHERS.items():
            self.part(1002, 'F%d' % number, *self.flasher(over, bulbs))
        print('lamps drawn')

        # flippers, 9 pictures from rest to raised. Flipper1: the right upper one, Flipper2: Thing's
        rubber_flip = d.material(0.95, 0.70)
        for kind, name, model in ((1003, 'LeftFlipper', 'FlipperL'), (1004, 'RightFlipper', 'FlipperR'),
                                  (1004, 'Flipper1', 'FlipperR1'), (1003, 'Flipper2', 'FlipperT')):
            item = items[name]
            x, y = item.vec('VCEN')[:2]
            start, end = item.f('ANGS'), item.f('ANGE')
            states = []
            for k in range(9):
                scenery.turned(t, model, 2, start + (end - start) * k / 8)
                states.append(self.sprite([scenery.part(t, model, self.images)]))
            tips = []
            for a in (start, end):
                a = np.radians(a)
                tip = np.array([x + np.sin(a) * item.f('FLPR'), y - np.cos(a) * item.f('FLPR')])
                tips.append((*self.world(tip), item.f('ENDR') * SCALE))
            s = 'l' if kind == 1003 else 'r'
            self.part(kind, name, floats(800, *self.world([x, y]), item.f('BASR') * SCALE), floats(801, *tips[0]),
                      floats(802, *tips[1]), floats(803, 1.8 if name in ('LeftFlipper', 'RightFlipper') else 1.5), floats(804, 20.0), floats(805, 9.0),
                      attributes=(300, rubber_flip, 1100, snd['flipup_' + s], 1101, snd['flipdown_' + s]), states=states)

        self.moving_parts()

        # plunger: its tip rests at y 1846, higher than the table's (under the apron), so it can be seen
        def plunger(tip):
            steel = dict(color=np.array([0.8, 0.8, 0.84]), metal=True)
            rod = tube(np.array([[902.0, tip + 14], [902.0, 2060.0]]), 25, 6, False, **steel)
            head = tube(np.array([[902.0, tip], [902.0, tip + 5], [902.0, tip + 15]]), 25, 13, False, color=np.array([0.95, 0.94, 0.9]))
            disc = tube(np.array([[902.0, tip + 15], [902.0, tip + 19]]), 25, 16, False, **steel)
            return self.sprite([rod, head, disc])
        lane = self.world([(868, 1846), (932, 1846)])
        launch = d.kicker(401, 1, 402, 1, 406, snd['pull'])
        self.part(1001, 'Plunger', wall(lane[::-1]), floats(601, *self.world([902, 1816])), floats(402, 60),
                  attributes=(400, launch, 1100, snd['feed'], 1101, snd['release']), states=[plunger(1846 + 8 * k) for k in range(10)])
        self.part(1007, 'Drain', wall(self.world([(320, 1950), (610, 1950)])[::-1]), floats(407, 0.5), attributes=(304, snd['drain']))
        # the one-way gate at the lane's end: a ball that comes back rolls off it to the left, into the swamp
        self.part(1016, 'Gate', wall(self.world([(853, 1279), (947, 1224)])[::-1]), attributes=(300, metal, 406, snd['gate']))

        self.part(1023, 'demo',
                  *[wall(self.world(line)[::-1], tag) for tag, line in (
                      (1400, [(190, 1440), (415, 1540)]), (1401, [(262, 1520), (400, 1592)]),
                      (1402, [(547, 1540), (752, 1440)]), (1403, [(552, 1592), (692, 1520)]), (1404, [(868, 1830), (932, 1830)]))])
        for n, name in enumerate(('info_text_box', 'mission_text_box')):
            self.objects.append((1033, d.next_index()))
            for r, (w, _) in enumerate(SIZES):
                box = [round(k * w / WIDE) for k in self.boxes[n]]
                d.add([value(200)] + ([label(name)] if r == 0 else []) + [shorts(1500, *box, 0, 0, 0)])
        # the dot matrix display: the engine paints the dots into this picture
        x, y, w, h = DISPLAY
        mask = np.zeros(self.base.depth.shape, bool)
        mask[y * SUPER + 6:(y + h) * SUPER - 6, x * SUPER + 6:(x + w) * SUPER - 6] = True  # `pictures` adds 6 around it
        mask[y * SUPER + 6 - 6:(y + h) * SUPER, x * SUPER:(x + w) * SUPER] = True
        depth = np.full(self.base.depth.shape, self.near + 100 / self.depth_scale, np.float32)
        self.part(1050, 'Display', *self.pictures(self.base.color, depth, mask))
        self.add_object_list()
        shown = Image.fromarray((np.clip(self.base.color[120 * SUPER:720 * SUPER, 50 * SUPER:850 * SUPER], 0, 1) * 255).astype(np.uint8))
        shown.resize((320, 240), Image.LANCZOS).save(os.path.join(self.out, 'ADDAMS.BMP'))
        self.write('ADDAMS.DAT')

    def moving_parts(self):
        """type 1050: the bookcase on its turntable, Thing with his box, the ramp's diverter"""
        t = self.table
        states = []
        for k in range(10):  # BookCaseMotor: 0 shut, 90 open
            for name in scenery.BOOKCASE:
                scenery.turned(t, name, 2, 10 * k)
            states.append(self.sprite([scenery.part(t, name, self.images) for name in scenery.BOOKCASE]))
        self.part(1050, 'Bookcase', states=states)
        states = []
        for k in range(13):  # ThingMotor: 0 in the box, 60 out over the hole
            at = 5 * k
            scenery.turned(t, 'Thing', 1, at * 2)
            scenery.turned(t, 'handMAGNET', 1, at * 2)
            scenery.turned(t, 'ThingBOX', 0, at * 1.1 if at < 36 else 37 - 0.3 * (at - 37))
            states.append(self.sprite([scenery.part(t, name, self.images) for name in ('Thing', 'handMAGNET', 'ThingBOX')]))
        self.part(1050, 'Hand', states=states)
        states = []
        for angle in (135, 176):  # DivertRamp
            scenery.turned(t, 'DiverterPrim', 8, angle - 137)
            states.append(self.sprite([scenery.part(t, 'DiverterPrim', self.images)]))
        self.part(1050, 'Diverter', states=states)


if __name__ == '__main__':
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    os.makedirs(sys.argv[3], exist_ok=True)
    Builder(*sys.argv[1:]).build()
