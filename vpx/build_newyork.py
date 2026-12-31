"""Builds the table "New York (Gottlieb 1976)" for the engine from the Visual Pinball X table of that name.

    python3 build_newyork.py "New York (Gottlieb 1976) (Hybrid) v1.2.1.vpx" "New York (Gottlieb 1976).directb2s" OUT_FOLDER

OUT_FOLDER gets NEWYORK.DAT (pictures, depth maps, walls, parts) and Sound/. The pictures and sounds are the table
authors' work and stay out of the repository, as the Full Tilt tables' data does. Needs numpy, pillow and olefile.
The rules are not data: they are in SpaceCadetPinball/newyork.cpp, translated from the table's script.
"""
import base64
import io
import os
import re
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import newyork_scene as scenery
from builder import BALL, HIGH, SCALE, SIZES, SUPER, WIDE, TableBuilder, with_variants
from parts import moved
from partout import floats, label, shorts, value, wall
from scene import Frame, circle, tube

CLOSER = 5  # each flipper's shift towards the middle
PANEL = (904, 12, 524)  # backglass: x, y, size at 1440 x 1080

LAMPS = ['Bonus%d000' % n for n in range(1, 11)] + [
    'CenterDoubleBonus', 'CenterExtraBall', 'CenterSpecial', 'DoubleBonus', 'LeftInlaneLightA', 'LeftInlaneLightB',
    'MiddleLightA', 'MiddleLightE', 'RightInlaneLightD', 'RightInlaneLightE', 'UpperLightB', 'UpperLightC',
    'UpperLightD', 'StarLight1', 'StarLight2', 'StarLight3', 'StarLight4', 'StarLight5', 'ShootAgainLight']

# engine sound: (sound in the table, loudness)
SOUNDS = {
    'start': ('StartUpSequence', 0.8), 'newball1': ('StartBall1', 0.8), 'newball': ('StartBall2-5', 0.8),
    'nextplayer': ('RotateThruPlayers', 0.8), 'gameover': ('MotorLeer', 0.6), 'flipup_l': ('Flipper_L01', 0.7),
    'flipup_r': ('Flipper_R01', 0.7), 'flipdown_l': ('Flipper_Left_Down_1', 0.6), 'flipdown_r': ('Flipper_Right_Down_1', 0.6),
    'bumper1': ('Bumpers_Top_1', 0.9), 'bumper2': ('Bumpers_Middle_2', 0.9), 'bumper3': ('Bumpers_Bottom_3', 0.9),
    'pull': ('Plunger_Pull_1', 0.8), 'release': ('Plunger_Release_Ball', 0.9), 'feed': ('BallRelease1', 0.8),
    'drain': ('Drain_1', 0.8), 'saucer_in': ('Saucer_Enter_1', 0.8), 'saucer_out': ('Saucer_Kick', 0.9),
    'target': ('Drop_Target_Down_1', 0.9), 'targetreset': ('Drop_Target_Reset_1', 0.8), 'rollover': ('sensor', 0.5),
    'chime10': ('SJ_Chime_10a', 0.8), 'chime100': ('SJ_Chime_100a', 0.8), 'chime1000': ('SJ_Chime_1000a', 0.8),
    'chime10b': ('SJ_Chime_10b', 0.8), 'chime100b': ('SJ_Chime_100b', 0.8), 'chime1000b': ('SJ_Chime_1000b', 0.8),
    'bonus': ('BonusRelays1', 0.6), 'knocker': ('Knocker_1', 0.9), 'rubber': ('Rubber_1', 0.35),
    'wood': ('Wall_Hit_1', 0.3), 'metal': ('Metal_Touch_1', 0.3), 'gate': ('Gate_FastTrigger_1', 0.4),
    'nudge': ('Nudge_1', 0.6), 'roll': ('BallRoll_0', 1.0), 'fliphit': ('Flipper_Rubber_1', 1.0)}
# how many recordings the script picks from at random; the further ones become snd_NAME_2, snd_NAME_3 ...
VARIANTS = {'flipup_l': (9, '0%d'), 'flipup_r': (9, '0%d'), 'flipdown_l': 7, 'flipdown_r': 8, 'bumper1': 5, 'bumper2': 5, 'bumper3': 5,
            'feed': 7, 'drain': 11, 'saucer_in': 2, 'target': 6, 'targetreset': 6, 'rubber': 9, 'metal': 13, 'wood': 9, 'gate': 2,
            'nudge': 2, 'fliphit': 7}
SOUNDS = with_variants(SOUNDS, VARIANTS)


def curve(c, power):
    return 1 - (1 - np.clip(c, 0, 1)) ** power


class Builder(TableBuilder):
    def __init__(self, vpx, b2s, out):
        super().__init__(vpx, b2s, out, 'New York (Gottlieb 1976)', elevation=46)
        self.look_at([[x, y, z] for x in (-23, 979) for y, z in ((-5, 110), (0, 0), (2072, 114))], (10, 24, 886, 1080),
                     nearest=[[476, 2090, 135]])  # the cabinet's nearest point

    # ---- pictures ----

    def draw_table(self):
        frame = Frame(self.camera, WIDE * SUPER, HIGH * SUPER)
        solid, clear, shadows = scenery.build(self.table)
        self.meshes = {m.name: m for m in solid + clear}
        for mesh in solid:
            frame.draw(mesh)
        # the soft shadows the table's authors made, laid over the playfield (70%, as in the table)
        ys, xs = np.nonzero(~np.isnan(frame.ground[:, :, 0]))
        spot = frame.ground[ys, xs]
        h, w = shadows.shape[:2]
        u = np.clip(spot[:, 0] / self.table.width * w, 0, w - 1).astype(int)
        v = np.clip(spot[:, 1] / self.table.height * h, 0, h - 1).astype(int)
        shade = shadows[v, u, 3:4] * 0.55
        frame.color[ys, xs] = frame.color[ys, xs] * (1 - shade) + shadows[v, u, :3] * shade
        for mesh in clear:
            frame.draw(mesh)
        self.panel(frame.color)
        self.base = frame

    def panel(self, color):
        """right of the table: the backglass, the message box and the instruction card"""
        s = SUPER
        grid = np.linspace(0, 1, HIGH * s)[:, None, None]
        empty = self.base_empty = np.ones(color.shape[:2], bool)
        empty[:, :897 * s] = False
        color[:, 897 * s:] = (np.array([0.05, 0.06, 0.16]) * (1 - grid) + np.array([0.02, 0.02, 0.05]) * grid)
        x, y, size = PANEL
        self.glass = self.b2s_image(r'<BackglassImage Value="([^"]+)"')
        self.glass[:, :, :3] = self.lit_glass(self.glass[:, :, :3])
        self.paste(color, self.glass, x, y, size, size)
        card = self.table.image('IC_5')
        height = round(524 * card.shape[0] / card.shape[1]) if card.shape[0] < card.shape[1] else 0
        if not height:
            card = np.rot90(card)
            height = round(524 * card.shape[0] / card.shape[1])
        height = min(height, HIGH - 700)
        self.paste(color, card, x, HIGH - 12 - height, 524, height)
        self.boxes = [(x, y + size + 12, 524, 58), (x, y + size + 76, 524, 58)]
        for bx, by, bw, bh in self.boxes:
            color[by * s:(by + bh) * s, bx * s:(bx + bw) * s] = 0

    def lamp(self, item):
        x, y = item.vec('VCEN')[:2]
        reach = 75
        color = self.base.color.copy()
        ground = self.base.ground
        with np.errstate(invalid='ignore'):
            ys, xs = np.nonzero((np.abs(ground[:, :, 0] - x) < reach) & (np.abs(ground[:, :, 1] - y) < reach))
        spot = ground[ys, xs]
        poly = np.array([p[:2] for p in item.drag_points()])
        star = item.name.startswith('Star')
        radius = {True: 23}.get(star, 0) or max(min(np.ptp(poly[:, 0]), np.ptp(poly[:, 1])) / 2, 12)
        middle = np.array([x, y - 13]) if star else (poly.min(0) + poly.max(0)) / 2
        gap = np.linalg.norm(spot - middle, axis=1) - min(radius, 30)
        inside = np.clip(1 - gap / 3, 0, 1)[:, None]
        halo = np.exp(-np.maximum(gap, 0) / 7)[:, None] * (gap < 22)[:, None]
        old = color[ys, xs]
        near = old[inside[:, 0] > 0.9]
        tint = np.median(near, 0) if len(near) else np.ones(3)
        tint = tint / max(tint.max(), 0.01)
        if tint.min() > 0.7:
            tint = np.array([1.0, 0.93, 0.62])  # the grey letter inserts glow warm white
        if item.name.startswith('Bonus'):
            tint = np.array([1.0, 0.86, 0.15])
        if item.name == 'DoubleBonus' or star:
            tint = np.array([1.0, 0.25, 0.18])
        glow = np.clip(old * 1.3 + tint * 0.45 * np.clip(0.35 + old.max(1, keepdims=True), 0, 1), 0, 1)
        color[ys, xs] = np.clip(old * (1 - inside) + glow * inside + tint * halo * 0.22 * (1 - inside), 0, 1)
        return self.lit(color)

    def cap_lamp(self, n):
        """a pop bumper's cap lit from inside, with its light on the playfield"""
        frame = self.base.copy()
        cap = scenery.primitive(self.table, 'BumperCap%d' % n)
        x, y = self.table.items['Bumper%d' % n].vec('VCEN')[:2]
        disc = self.meshes[{1: 'Primitive1', 2: 'Primitive60', 3: 'Primitive62'}[n]]
        shown = Frame(self.camera, frame.width, frame.height)
        for mesh in (disc, cap):
            shown.draw(mesh)
        mask = (shown.depth < 1e8) & (np.abs(shown.depth - frame.depth) < 0.02)
        warm = np.array([1.0, 0.95, 0.72])
        frame.color[mask] = np.clip(frame.color[mask] * warm * 1.04 + warm * 0.04, 0, 1)
        with np.errstate(invalid='ignore'):
            away = np.hypot(frame.ground[:, :, 0] - x, frame.ground[:, :, 1] - y)
            near = away < 95
        frame.color[near] = np.clip(frame.color[near] * (1 + 0.25 * (1 - away[near] / 95))[:, None], 0, 1)
        return self.lit(frame.color)

    def hole_lamp(self):
        color = self.base.color.copy()
        shown = Frame(self.camera, WIDE * SUPER, HIGH * SUPER)
        shown.draw(self.meshes['kickcupright'])
        mask = (shown.depth < 1e8) & (np.abs(shown.depth - self.base.depth) < 0.02)
        color[mask] = np.clip(color[mask] * 1.5 + np.array([0.45, 0.08, 0.05]), 0, 1)
        return self.lit(color)

    # ---- shapes ----

    # ---- parts ----

    def build(self):
        d, t, items = self.dat, self.table, self.table.items
        self.draw_table()
        print('table drawn')
        self.add_sounds(SOUNDS, 'NY')
        snd = self.sounds

        self.add_frame()

        rubber = d.material(0.98, 0.78, snd.get('rubber'))
        wood = d.material(0.985, 0.40, snd.get('wood'))
        metal = d.material(0.99, 0.35, snd.get('metal'))
        arch = d.material(1.0, 0.30)

        self.add_table(snd['start'])

        def still(name, points, material):
            self.part(1000, name, wall(self.solid_wall(points)), attributes=(300, material))

        # walls, rails and rubbers, where the table has them at the ball's height
        for name, material in (('Wall78', metal), ('Wall350', wood), ('Wall3', wood), ('Wall5bottom', wood),
                               ('Wall5top1', wood), ('HEADER1', arch), ('RubberWall1', rubber), ('Metal5', metal),
                               ('WR1', metal), ('WR2', metal)):
            still(name, items[name].outline(step=14), material)
        still('LaneSide', [(838, 1540), (867, 1540), (867, 1650), (838, 1650)], wood)
        for item in t.of_type('Rubber'):
            if item.i('CLDR', 1) and item.name not in ('Pin5', 'Pin6', 'Pin7', 'Pin8'):
                # a ring above or below the ball's middle does not reach as far: taken at its full width, the one at the end
                # of the post beside lane E left less room than the ball needs
                slack = BALL - np.sqrt(BALL ** 2 - min(abs(item.f('HTTP') - BALL), BALL - 1) ** 2)
                still(item.name, self.grown(item.outline(step=30), (item.i('WDTP') or 8) / 2 - slack), rubber)
        for item in t.of_type('Ramp'):
            if item.i('TYPE') and item.i('CLDR'):
                still(item.name, self.ribbon(item.outline(closed=False, step=14), 2.6), metal)
        for name in ('Primitive65', 'Primitive68', 'Primitive41', 'Primitive2', 'Primitive14', 'Primitive17', 'lanep1', 'lanep5'):
            verts, _ = items[name].mesh()
            still(name, self.hull(verts[(verts[:, 2] > 5) & (verts[:, 2] < 48), :2]), wood)

        # the switches behind the rubbers: 10 points
        leaf = d.kicker(401, 1.5, 402, 0)
        for n in range(1, 7):
            self.part(1000, 'RubberScoreWall%d' % n, wall(self.solid_wall(items['RubberScoreWall%d' % n].outline())),
                      attributes=(300, rubber, 400, leaf))

        for n in range(1, 4):
            item = items['Bumper%d' % n]
            x, y = self.world(item.vec('VCEN')[:2])
            kick = d.kicker(401, 1.2, 402, item.f('FORC', 7) * 100 * SCALE, 406, snd['bumper%d' % n])
            self.part(1005, item.name, wall((x, y, item.f('RADI') * SCALE)), floats(407, 0.1), attributes=(300, rubber, 400, kick))
            self.part(1002, 'Bumper%dLight' % n, *self.cap_lamp(n))

        for n in range(1, 9):
            hit = d.kicker(401, 1.0, 402, 0, 406, snd['target'])
            extra = (304, snd['targetreset']) if n in (1, 5) else ()
            self.part(1006, 'sw%d' % n, wall(self.solid_wall(items['sw%d' % n].outline())), floats(407, 0.25 if n < 5 else 0.5),
                      *self.sprite([scenery.primitive(t, 'sw%dp' % n, color=np.ones(3) * 1.3)]), attributes=(300, wood, 400, hit, *extra))

        for item in t.of_type('Trigger'):
            if not item.name.startswith(('TriggerTop', 'TriggerLeft', 'TriggerRight', 'StarTrigger')) or item.name in ('TriggerLF', 'TriggerRF'):
                continue
            zone = circle(*item.vec('VCEN')[:2], 27, 12) if item.name.startswith('Star') else item.outline()
            outer = self.solid_wall(zone)
            inner = self.solid_wall(self.grown(zone, -2))[::-1]
            self.part(1015, item.name, wall(outer), wall(inner, 603), attributes=(304, snd['rollover']))

        item = items['CenterKicker']
        x, y = self.world(item.vec('VCEN')[:2])
        aim = np.radians(165)
        throw = d.kicker(402, 15 * 100 * SCALE, 403, 100 / 15, 404, -np.sin(aim), -np.cos(aim), 0, 405, np.radians(2), 406, snd['saucer_out'])
        self.part(1012, 'CenterKicker', wall((x, y, 27 * SCALE)), floats(305, 30), floats(306, 0.4),
                  floats(408, x, y, 1, -4 * SCALE), attributes=(304, snd['saucer_in'], 400, throw))
        self.part(1002, 'KickLight1', *self.hole_lamp())

        for name in LAMPS:
            self.part(1002, name, *self.lamp(items[name]))
        print('lamps drawn')

        # flippers: 9 pictures from rest to raised, 46 degrees
        for kind, name, mesh_name, side in ((1003, 'LeftFlipper', 'Lflip', 1), (1004, 'RightFlipper', 'RFlip', -1)):
            item = items[name]
            x, y = item.vec('VCEN')[:2]
            mesh = scenery.primitive(t, mesh_name)
            about = items[mesh_name].vec('VPOS')[:2]
            # a little closer together than the table has them, at the user's wish
            x += side * CLOSER
            about = [about[0] + side * CLOSER, about[1]]
            mesh.verts[:, 0] += side * CLOSER
            sweep = abs(item.f('ANGS') - item.f('ANGE'))
            states = [self.sprite([moved(mesh, turn=-side * sweep * k / 8, about=about)]) for k in range(9)]
            tips = []
            for a in (item.f('ANGS'), item.f('ANGE')):
                a = np.radians(a)
                tip = np.array([x + np.sin(a) * item.f('FLPR'), y - np.cos(a) * item.f('FLPR')])
                tips.append((*self.world(tip), item.f('ENDR') * SCALE))
            s = 'l' if side > 0 else 'r'
            rubber_flip = d.material(0.95, 0.70)
            self.part(kind, name, floats(800, *self.world([x, y]), item.f('BASR') * SCALE), floats(801, *tips[0]),
                      floats(802, *tips[1]), floats(803, 1.2), floats(804, 20.0), floats(805, 9.0),
                      attributes=(300, rubber_flip, 1100, snd['flipup_' + s], 1101, snd['flipdown_' + s]), states=states)

        # plunger: its tip rests at y 1640, in sight above the lane's cover (the original's is under it)
        def plunger(tip):
            steel = dict(color=np.array([0.8, 0.8, 0.84]), metal=True)
            rod = tube(np.array([[898.0, tip + 14], [898.0, 1905.0]]), 25, 6, False, **steel)
            head = tube(np.array([[898.0, tip], [898.0, tip + 5], [898.0, tip + 15]]), 25, 13, False, color=np.array([0.95, 0.94, 0.9]))
            disc = tube(np.array([[898.0, tip + 15], [898.0, tip + 19]]), 25, 16, False, **steel)
            coils = np.linspace(tip + 20, 1890, 90)
            turn = np.linspace(0, 2 * np.pi * 15, 90)
            spring = tube(np.stack([898 + 11 * np.cos(turn), coils], 1), 25 + 11 * np.sin(turn), 1.6, False, rings=5, **steel)
            return self.sprite([rod, spring, head, disc])
        lane = self.world([(868, 1640), (929, 1640)])
        feed = self.world([898, 1590])
        launch = d.kicker(401, 1, 402, 1, 406, snd['pull'])
        self.part(1001, 'Plunger', wall(lane[::-1]), floats(601, *feed), floats(402, 50),
                  attributes=(400, launch, 1100, snd['feed'], 1101, snd['release']),
                  states=[plunger(1640 + 9 * k) for k in range(10)])

        self.part(1007, 'Drain', wall(self.world([(330, 1800), (570, 1800)])[::-1]), floats(407, 0.5), attributes=(304, snd['drain']))
        across = np.radians(items['Gate'].f('ROTA'))
        x, y = items['Gate'].vec('VCEN')[:2]
        ends = self.world([(x - 50 * np.cos(across), y - 50 * np.sin(across)), (x + 50 * np.cos(across), y + 50 * np.sin(across))])
        self.part(1016, 'Gate', wall(ends[::-1]), attributes=(300, metal, 406, snd.get('gate', snd['rollover'])))

        self.part(1023, 'demo',
                  *[wall(self.world(line)[::-1], tag) for tag, line in (
                      (1400, [(190, 1440), (415, 1540)]), (1401, [(262, 1520), (400, 1592)]),
                      (1402, [(447, 1540), (672, 1440)]), (1403, [(462, 1592), (602, 1520)]), (1404, [(868, 1630), (929, 1630)]))])

        for n, name in enumerate(('info_text_box', 'mission_text_box')):
            self.objects.append((1033, d.next_index()))
            for r, (w, _) in enumerate(SIZES):
                box = [round(k * w / WIDE) for k in self.boxes[n]]
                d.add([value(200)] + ([label(name)] if r == 0 else []) + [shorts(1500, *box, 0, 0, 0)])

        self.backglass_parts()
        self.add_object_list()
        # the launcher's card picture
        glass = Image.fromarray((np.clip(self.glass[:, :, :3], 0, 1) * 255).astype(np.uint8))
        strip = self.table.image('Gottlieb_Reel')
        zero = Image.fromarray((np.clip(strip[:, :strip.shape[1] // 10, :3], 0, 1) * 255).astype(np.uint8)).resize((112, 160), Image.LANCZOS)
        for top_y in (412, 873):
            for k in range(5):
                glass.paste(zero, (1345 + k * 128 + (14 if k > 1 else 0), top_y))
        glass.crop((0, 300, 2048, 1836)).resize((320, 240), Image.LANCZOS).save(os.path.join(self.out, 'NEWYORK.BMP'))
        self.write('NEWYORK.DAT')

    def backglass_parts(self):
        """type 1050 (an addition for this table): pictures its rules switch: score reels and backglass lamps"""
        px, py, size = PANEL
        unit = size / 2048
        depth = np.full(self.base.depth.shape, self.near + 100 / self.depth_scale, np.float32)

        def shown(pastes):
            color, mask = self.base.color, np.zeros(depth.shape, bool)
            kept = []
            for image, x, y, w, h in pastes:
                place = (px + x * unit, py + y * unit, w * unit, h * unit)
                x0, y0, x1, y1 = (round(k * SUPER) for k in (place[0], place[1], place[0] + place[2], place[1] + place[3]))
                around = (slice(max(y0 - 4, 0), y1 + 4), slice(max(x0 - 4, 0), x1 + 4))
                kept.append((around, color[around].copy()))
                self.paste(color, image, *place)
                mask[y0:y1, x0:x1] = True
            result = self.pictures(color, depth, mask)
            for around, before in reversed(kept):
                color[around] = before
            return result

        def bright(pastes):  # B2S draws these with intensity 3
            stronger = []
            for image, *place in pastes:
                image = image.copy()
                solid = image[:, :, 3:] > 0.5
                image[:, :, 3] = np.clip(image[:, :, 3] * 1.6, 0, 1)
                image[:, :, :3] = np.where(solid, image[:, :, :3] * 0.35 + 0.65, image[:, :, :3])
                stronger.append((image, *place))
            return stronger

        strip = self.table.image('Gottlieb_Reel')
        cell = strip.shape[1] // 10

        def turned(n, quarter):  # a reel on its way to the next digit
            two = np.concatenate([strip[:, k * cell:(k + 1) * cell] for k in (n, (n + 1) % 10)])
            start = strip.shape[0] * quarter // 4
            return two[start:start + strip.shape[0]]

        for player, (top_y, high) in enumerate(((412, 160), (873, 160))):
            for k in range(5):
                x = 1345 + k * 128 + (14 if k > 1 else 0)
                self.part(1050, 'Reel%d_%d' % (player + 1, k),
                          states=[shown([(turned(n, quarter), x, top_y, 112, high)]) for n in range(10) for quarter in range(4)])

        bulbs = {}
        for tag in re.findall(r'<Bulb [^>]*>', self.b2s, re.S):
            a = dict(re.findall(r'(\w+)="([^"]*)"', tag))
            if not a.get('Image'):
                continue
            raw = base64.b64decode(a['Image'].replace('&#xD;&#xA;', ''))
            image = np.asarray(Image.open(io.BytesIO(raw)).convert('RGBA')).astype(np.float32) / 255
            bulbs.setdefault((a['B2SID'], a['B2SValue']), []).append(
                (image, int(a['LocX']), int(a['LocY']), int(a['Width']), int(a['Height'])))
        self.part(1050, 'BallInPlay', states=[shown(bright(bulbs['32', str(n)])) for n in range(1, 6)])
        for name, key in (('CanPlay1', ('31', '1')), ('CanPlay2', ('31', '2')), ('GameOver', ('35', '0')), ('Tilt', ('33', '0'))):
            self.part(1050, name, *shown(bulbs[key]))
        for player, key in ((1, ('81', '0')), (2, ('82', '0'))):
            badge = [b for b in bulbs[key] if b[3] < 80]  # the number; the rest is the glow behind the reels
            self.part(1050, 'PlayerUp%d' % player, *shown(badge))


if __name__ == '__main__':
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    os.makedirs(sys.argv[3], exist_ok=True)
    Builder(*sys.argv[1:]).build()
