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
import struct
import sys
import wave

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import newyork_scene as scenery
from partout import DataFile, bitmap, floats, label, shorts, value, wall, zmap, PALETTE
from scene import Camera, Frame, Mesh, circle, quad, sides, top, tube
from vpxfile import Table

SCALE = 0.012  # Visual Pinball units to the engine's (Space Cadet's ball is about 0.3 in radius, VP's is 25)
BALL = 25
CLOSER = 5  # each flipper's shift towards the middle
SIZES = [(640, 480), (1024, 768), (1440, 1080)]
WIDE, HIGH = 1440, 1080
SUPER = 2  # the pictures are drawn at twice the largest size and reduced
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
    'nudge': ('Nudge_1', 0.6)}
# how many recordings the script picks from at random; the further ones become snd_NAME_2, snd_NAME_3 ...
VARIANTS = {'flipup_l': 9, 'flipup_r': 9, 'flipdown_l': 7, 'flipdown_r': 8, 'bumper1': 5, 'bumper2': 5, 'bumper3': 5,
            'feed': 7, 'drain': 11, 'saucer_in': 2, 'target': 6, 'targetreset': 6, 'rubber': 9, 'metal': 13, 'wood': 9, 'gate': 2,
            'nudge': 2}
for _name, _count in VARIANTS.items():
    _source, _loud = SOUNDS[_name]
    _stem = _source.rstrip('0123456789')
    _others = [n for n in range(1, _count + 1) if n != int(_source[len(_stem):])]
    for _k, _n in enumerate(_others):
        _zero = '0' if _name.startswith('flipup') else ''
        SOUNDS['%s_%d' % (_name, _k + 2)] = ('%s%s%d' % (_stem, _zero, _n), _loud)


def curve(c, power):
    return 1 - (1 - np.clip(c, 0, 1)) ** power


class Builder:
    def __init__(self, vpx, b2s, out):
        self.table, self.out = Table(vpx), out
        self.b2s = open(b2s, encoding='utf-8', errors='replace').read()
        self.dat = DataFile('New York (Gottlieb 1976)', 'Visual Pinball X table, converted for the Full Tilt engine')
        self.objects, self.sounds = [], {}
        self.camera = Camera(self.table, SCALE, 46, 42)
        edge = np.array([[x, y, z] for x in (-23, 979) for y, z in ((-5, 110), (0, 0), (2072, 114))], float)
        self.camera.fit(edge, (10 * SUPER, 24 * SUPER, 886 * SUPER, 1080 * SUPER))
        edge = np.concatenate([edge, [[476, 2090, 135]]])  # the nearest point of the cabinet
        distances = self.camera.project(edge)[:, 3]
        self.near = distances.min() - 1.5
        self.depth_scale = 60000 / (distances.max() + 1.5 - self.near)

    # ---- pictures ----

    def depth16(self, z):
        return np.where(z > 1e8, 0xFFFE, np.clip((z - self.near) * self.depth_scale, 0, 0xFFF0)).astype(np.uint16)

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

    def b2s_image(self, pattern):
        data = re.search(pattern, self.b2s, re.S).group(1).replace('&#xD;&#xA;', '')
        return np.asarray(Image.open(io.BytesIO(base64.b64decode(data))).convert('RGBA')).astype(np.float32) / 255

    @staticmethod
    def paste(color, image, x, y, w, h):
        """image over the picture; the place in 1440 x 1080 units"""
        x0, y0, x1, y1 = (round(k * SUPER) for k in (x, y, x + w, y + h))
        small = Image.fromarray((np.clip(image, 0, 1) * 255).astype(np.uint8)).resize((x1 - x0, y1 - y0), Image.LANCZOS)
        small = np.asarray(small).astype(np.float32) / 255
        a = small[:, :, 3:4]
        color[y0:y1, x0:x1] = color[y0:y1, x0:x1] * (1 - a) + small[:, :, :3] * a

    def pictures(self, color, depth, mask=None):
        """bitmap and depth entries for the three sizes; mask: the pixels that belong to a sprite"""
        entries = []
        if mask is None:
            box = (0, 0, WIDE * SUPER, HIGH * SUPER)
        else:
            ys, xs = np.nonzero(mask)
            box = (max(xs.min() - 6, 0), max(ys.min() - 6, 0), min(xs.max() + 7, WIDE * SUPER), min(ys.max() + 7, HIGH * SUPER))
        for resolution, (w, h) in enumerate(SIZES):
            f = w / (WIDE * SUPER)
            x0, y0 = int(box[0] * f), int(box[1] * f)
            x1, y1 = min(int(np.ceil(box[2] * f)), w), min(int(np.ceil(box[3] * f)), h)
            source = (x0 / f, y0 / f, x1 / f, y1 / f)
            sx0, sy0 = int(source[0]), int(source[1])
            sx1, sy1 = min(int(np.ceil(source[2])) + 4, WIDE * SUPER), min(int(np.ceil(source[3])) + 4, HIGH * SUPER)
            local = tuple(a - b for a, b in zip(source, (sx0, sy0, sx0, sy0)))
            size = (x1 - x0, y1 - y0)
            part = Image.fromarray((np.clip(color[sy0:sy1, sx0:sx1], 0, 1) * 255 + 0.5).astype(np.uint8))
            pixels = np.asarray(part.resize(size, Image.BOX, box=local))
            ix = np.minimum(((np.arange(size[0]) + x0 + 0.5) / f).astype(int), WIDE * SUPER - 1)
            iy = np.minimum(((np.arange(size[1]) + y0 + 0.5) / f).astype(int), HIGH * SUPER - 1)
            z = self.depth16(depth[np.ix_(iy, ix)])
            if mask is not None:
                cover = Image.fromarray((mask[sy0:sy1, sx0:sx1] * 255).astype(np.uint8)).resize(size, Image.BOX, box=local)
                z = np.where(np.asarray(cover) >= 110, z, 0xFFFF)
            entries += [bitmap(resolution, x0, y0, pixels), zmap(resolution, z)]
        return entries

    def sprite(self, meshes, nudge=0.0):
        """the pictures of a moving part, drawn over the empty table (so its edges blend into it)"""
        frame = self.base.copy()
        frame.depth = np.full_like(self.base.depth, 1e9)
        for mesh in meshes:
            frame.draw(mesh)
        mask = frame.depth < 1e8
        return self.pictures(frame.color, frame.depth - nudge, mask)

    def lit(self, color):
        """the pictures of a lamp: where the lit table differs from the dark one"""
        mask = np.abs(color - self.base.color).max(2) > 0.02
        return self.pictures(color, self.base.depth, mask)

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

    @staticmethod
    def lit_glass(color):
        """the backglass with its lamps on. The file has it unlit (white is grey there); where the real machine's
        lamps sit is not in it, so this is an even row of soft warm lamps (APPROXIMATION)"""
        high, wide = color.shape[:2]
        y, x = np.mgrid[0:high, 0:wide].astype(np.float32) / wide
        glow = np.zeros((high, wide), np.float32)
        for row in range(4):
            for column in range(4):
                glow += np.exp(-((x - (column + 0.5) / 4) ** 2 + (y - (row + 0.5) / 4) ** 2) / 0.022)
        glow = 0.88 + 0.14 * glow / glow.max()
        grey = np.histogram(color.min(2), 64, (0.4, 1))  # the commonest light grey is the art's white
        white = grey[1][grey[0].argmax()] + 0.01
        light = np.clip(color / white, 0, 1)
        return np.clip(light * glow[:, :, None] * np.array([1.0, 0.98, 0.92], np.float32), 0, 1)

    def ball(self):
        """the ball at twelve distances, far to near"""
        states = []
        for y in np.linspace(20, 1900, 16):
            middle = np.array([[self.table.width / 2, y, BALL]])
            distance = self.camera.project(middle)[0, 3]
            entries = []
            for resolution, (w, _) in enumerate(SIZES):
                r = -self.camera.d * w / (WIDE * SUPER) * BALL * SCALE / distance
                size = int(np.ceil(r * 2)) + 1
                q = (np.arange(size * 4) + 0.5) / 4 - size / 2
                nx, ny = np.meshgrid(q / r, q / r)
                rr = nx ** 2 + ny ** 2
                nz = np.sqrt(np.clip(1 - rr, 0, 1))
                # polished steel: the bright room above, a dark horizon, the lit playfield below, two lamps
                horizon = 0.16 + 0.22 * nx ** 2
                room = 0.50 + 0.42 * np.clip((horizon - ny) / 1.1, 0, 1) ** 0.8
                floor = 0.24 + 0.50 * np.clip((ny - horizon) / 0.8, 0, 1)
                edge = np.clip((ny - horizon) / 0.10 + 0.5, 0, 1)
                shine = (room * (1 - edge) + floor * edge) * (0.72 + 0.28 * nz)
                shine += 0.85 * np.exp(-((nx + 0.32) ** 2 + (ny + 0.42) ** 2) / 0.020)
                shine += 0.45 * np.exp(-((nx - 0.30) ** 2 + (ny + 0.50) ** 2) / 0.008)
                shine *= np.clip((1.02 - np.sqrt(rr)) * 6, 0.35, 1)
                shine = np.where(rr <= 1, np.clip(shine, 0.02, 1), 0)
                small = shine.reshape(size, 4, size, 4).mean((1, 3))
                cover = (rr <= 1).reshape(size, 4, size, 4).mean((1, 3))
                value8 = np.clip(small / np.maximum(cover, 0.01) * 255, 3, 255)
                rgb = np.stack([value8 * 0.97, value8 * 0.98, value8], 2)
                pixels = np.where(cover[:, :, None] >= 0.45, rgb, 0).astype(np.uint8)
                kind, data = bitmap(resolution, 0, 0, pixels)
                raw = bytearray(data)
                alpha = np.where(cover >= 0.45, 255, 0).astype(np.uint8)[::-1]
                raw[14 + 3::4] = alpha.tobytes()
                entries.append((kind, bytes(raw)))
            w = self.camera.world(middle)[0]
            states.append(entries + [floats(501, *w)])
        return states

    # ---- shapes ----

    def world(self, points):
        return self.camera.world(np.asarray(points, float))

    def solid_wall(self, points):
        """an outline with its hard side out"""
        w = self.world(points)
        area = np.sum(w[:, 0] * np.roll(w[:, 1], -1) - np.roll(w[:, 0], -1) * w[:, 1])
        return w if area > 0 else w[::-1]

    @staticmethod
    def grown(poly, by):
        area = np.sum(poly[:, 0] * np.roll(poly[:, 1], -1) - np.roll(poly[:, 0], -1) * poly[:, 1])
        d = np.roll(poly, -1, 0) - np.roll(poly, 1, 0)
        d /= np.linalg.norm(d, axis=1, keepdims=True)
        return poly + np.stack([d[:, 1], -d[:, 0]], 1) * by * (1 if area > 0 else -1)

    @staticmethod
    def ribbon(path, half):
        d = np.gradient(path, axis=0)
        d /= np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-9)
        n = np.stack([-d[:, 1], d[:, 0]], 1) * half
        ends = d[0] * -half, d[-1] * half
        return np.concatenate([[path[0] + ends[0]], path + n, [path[-1] + ends[1]], (path - n)[::-1]])

    @staticmethod
    def hull(points):
        pts = sorted(map(tuple, np.round(points, 1)))
        cross = lambda o, a, b: (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
        halves = []
        for run in (pts, pts[::-1]):
            half = []
            for p in run:
                while len(half) > 1 and cross(half[-2], half[-1], p) <= 1:
                    half.pop()
                half.append(p)
            halves += half[:-1]
        return np.array(halves)

    # ---- parts ----

    def part(self, kind, name, *entries, attributes=(), states=None):
        """one object of the table; states: the entries of each of its pictures"""
        first = [value(200), label(name), *entries]
        extra = list(attributes)
        if states and len(states) > 1:
            extra = [100, len(states)] + extra
        if extra:
            first.append(shorts(*extra))
        if states:
            first += states[0]
        group = self.dat.add(first)
        for more in (states or [])[1:]:
            self.dat.add([value(201), *more])
        self.objects.append((kind, group))
        return group

    def add_sounds(self):
        os.makedirs(os.path.join(self.out, 'Sound'), exist_ok=True)
        for name, (source, loud) in SOUNDS.items():
            found = self.table.sound(source)
            if not found:
                print('sound not in the table:', source)
                continue
            channels, rate, bits, data = found
            pcm = np.frombuffer(data[:len(data) // (bits // 8) * (bits // 8)], np.uint8 if bits == 8 else '<i2').astype(float)
            pcm = (pcm - 128) * 256 if bits == 8 else pcm
            pcm = pcm[:len(pcm) // channels * channels].reshape(-1, channels).mean(1)
            peak = max(np.abs(pcm).max(), 1)
            pcm = pcm * min(loud, loud * 32000 / peak if name.startswith(('chime', 'knocker')) else loud)
            pcm = np.clip(pcm, -32700, 32700).astype('<i2')
            file_name = 'NY_%s.WAV' % name.upper()
            with wave.open(os.path.join(self.out, 'Sound', file_name), 'wb') as f:
                f.setnchannels(1)
                f.setsampwidth(2)
                f.setframerate(rate)
                f.writeframes(pcm.tobytes())
            self.sounds[name] = self.dat.sound('snd_' + name, file_name)

    def build(self):
        d, t, items = self.dat, self.table, self.table.items
        self.draw_table()
        print('table drawn')
        self.add_sounds()
        snd = self.sounds

        # frame of the file: colours (unused: the pictures are true colour), camera, screen boxes
        black = np.zeros((4, 4, 3), np.uint8)
        d.add([value(200), label('background'), (PALETTE, bytes(1024))] + [bitmap(r, 0, 0, black) for r in range(3)])
        for r, (w, h) in enumerate(SIZES):
            d.add([value(200)] + ([label('camera_info')] if r == 0 else []) +
                  [floats(*self.camera.matrix.ravel(), self.camera.d * w / (WIDE * SUPER), self.near, self.depth_scale)])
        # the engine's own score is not shown (the reels are): digits without width
        empty = d.next_index()
        for _ in range(10):
            d.add([value(200)] + [bitmap(r, 0, 0, np.zeros((1, 0, 3), np.uint8)) for r in range(3)])
        for name in ('score1', 'ballcount1', 'player_number1'):
            for r in range(3):
                d.add([value(200)] + ([label(name)] if r == 0 else []) + [shorts(empty, 0, 0, 0, 0)])
        ball = self.ball()
        d.add([value(200), label('ball'), shorts(100, len(ball)), floats(500, BALL * SCALE)] + ball[0])
        for more in ball[1:]:
            d.add([value(201), *more])

        rubber = d.material(0.98, 0.78, snd.get('rubber'))
        wood = d.material(0.985, 0.40, snd.get('wood'))
        metal = d.material(0.99, 0.35, snd.get('metal'))
        arch = d.material(1.0, 0.30)

        edge = self.solid_wall([(0, 0), (t.width, 0), (t.width, t.height), (0, t.height)])
        # VP: gravity constant 1.7628 (per 10 ms, squared) on a slope of 5.3 degrees = 1628 units / s2
        angle = 0.5
        centers = [floats(700 + r, self.camera.cx * w / (WIDE * SUPER), self.camera.cy * w / (WIDE * SUPER))
                   for r, (w, _) in enumerate(SIZES)]
        table_group = d.add([value(200), label('table'), shorts(1100, snd['start']), wall(edge),
                             floats(305, 1628 * SCALE / np.sin(angle), angle, np.pi / 2)] + centers +
                            self.pictures(self.base.color, self.base.depth))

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
                still(item.name, self.grown(item.outline(step=30), (item.i('WDTP') or 8) / 2), rubber)
        for item in t.of_type('Ramp'):
            if item.i('TYPE') and item.i('CLDR'):
                still(item.name, self.ribbon(item.outline(closed=False, step=14), 3.4), metal)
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
            states = [self.sprite([scenery.moved(mesh, turn=-side * sweep * k / 8, about=about)]) for k in range(9)]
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
        d.add([value(200), label('table_objects'), shorts(1025, *[k for pair in self.objects for k in pair])])
        # the launcher's card picture
        glass = Image.fromarray((np.clip(self.glass[:, :, :3], 0, 1) * 255).astype(np.uint8))
        strip = self.table.image('Gottlieb_Reel')
        zero = Image.fromarray((np.clip(strip[:, :strip.shape[1] // 10, :3], 0, 1) * 255).astype(np.uint8)).resize((112, 160), Image.LANCZOS)
        for top_y in (412, 873):
            for k in range(5):
                glass.paste(zero, (1345 + k * 128 + (14 if k > 1 else 0), top_y))
        glass.crop((0, 300, 2048, 1836)).resize((320, 240), Image.LANCZOS).save(os.path.join(self.out, 'NEWYORK.BMP'))
        d.write(os.path.join(self.out, 'NEWYORK.DAT'))
        print('%d groups, %d objects' % (len(d.groups), len(self.objects)))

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
