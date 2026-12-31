"""What every converted Visual Pinball table needs: the camera, pictures and sprites, walls, sounds, the data file's
frame. A table's own converter (build_newyork.py is the worked example) derives from TableBuilder. See PORTING.md."""
import time
import base64
import io
import os
import re
import wave

import numpy as np
from PIL import Image

from partout import DataFile, bitmap, floats, label, shorts, value, wall, zmap, PALETTE
from scene import Camera
from vpxfile import Table

SCALE = 0.012  # Visual Pinball units to the engine's (Space Cadet's ball is about 0.3 in radius, VP's is 25)
BALL = 25
SIZES = [(640, 480), (1024, 768), (1440, 1080)]
WIDE, HIGH = 1440, 1080
SUPER = 2  # the pictures are drawn at twice the largest size and reduced
# the engine knows these tables by it (pb.cpp), the launcher takes the copy with the latest time
DESCRIPTION = time.strftime('Visual Pinball X table, converted for the Full Tilt engine #%Y%m%d%H%M', time.gmtime())


def with_variants(sounds, variants):
    """adds the further recordings the script picks from at random, as NAME_2, NAME_3 ... (vpx_rules::Recordings).
    variants: {engine name: how many, or (how many, how the number is written, e.g. '0%d')}"""
    out = dict(sounds)
    for name, count in variants.items():
        count, form = count if isinstance(count, tuple) else (count, '%d')
        source, loud = sounds[name]
        stem = source.rstrip('0123456789')
        others = [n for n in range(1, count + 1) if n != int(source[len(stem):])]
        for k, n in enumerate(others):
            out['%s_%d' % (name, k + 2)] = (stem + form % n, loud)
    return out


class TableBuilder:
    def __init__(self, vpx, b2s, out, name, elevation=46, distance=42):
        self.table, self.out = Table(vpx), out
        self.b2s = open(b2s, encoding='utf-8', errors='replace').read() if b2s else ''
        self.dat = DataFile(name, DESCRIPTION)
        self.objects, self.sounds = [], {}
        self.camera = Camera(self.table, SCALE, elevation, distance)
        self.base = None  # the Frame with everything that does not move, set by the table's draw_table

    def look_at(self, points, box, nearest=()):
        """fits these points of the table into box (x0, y0, x1, y1 at 1440 x 1080); nearest: points nearer to the eye"""
        points = np.array(points, float)
        self.camera.fit(points, tuple(k * SUPER for k in box))
        if len(nearest):
            points = np.concatenate([points, np.array(nearest, float)])
        distances = self.camera.project(points)[:, 3]
        self.near = distances.min() - 1.5
        self.depth_scale = 60000 / (distances.max() + 1.5 - self.near)

    def depth16(self, z):
        return np.where(z > 1e8, 0xFFFE, np.clip((z - self.near) * self.depth_scale, 0, 0xFFF0)).astype(np.uint16)

    def b2s_image(self, pattern):
        data = re.search(pattern, self.b2s, re.S).group(1).replace('&#xD;&#xA;', '')
        return np.asarray(Image.open(io.BytesIO(base64.b64decode(data))).convert('RGBA')).astype(np.float32) / 255

    def classic_panel(self, canvas, art, shape):
        """Right of the table, as on Space Cadet: a grey bevelled frame with the art (width / height: shape), the display in the
        score's place, the message box and the mission box below each other"""
        s, face, light, dark = SUPER, 0.50, 0.74, 0.24
        x0, y0, x1, y1, edge = 900, 31, 1436, 1051, 10

        def fill(left, top, right, bottom, tone):
            canvas[int(top * s):int(bottom * s), int(left * s):int(right * s)] = np.array([1, 1, 1.02]) * tone

        def bevel(left, top, right, bottom, upper, lower):
            for k in range(2 * s):  # two units wide, mitred at the corners
                k /= s
                fill(left + k, top + k, right - k, top + k + 1 / s, upper)
                fill(left + k, top + k, left + k + 1 / s, bottom - k, upper)
                fill(left + k, bottom - k - 1 / s, right - k, bottom - k, lower)
                fill(right - k - 1 / s, top + k, right - k, bottom - k, lower)

        canvas[:, 897 * s:] = 0
        fill(x0, y0, x1, y1, face)
        bevel(x0, y0, x1, y1, light, dark)
        x, wide = x0 + edge, x1 - x0 - 2 * edge
        high = min(int(round(wide / shape)), 520)
        fields, y = [], y0 + edge
        for tall in (high, 132, 150, None):
            tall = tall or y1 - edge - y
            fields.append((x, y, wide, tall))
            bevel(x - 2, y - 2, x + wide + 2, y + tall + 2, dark, light)
            fill(x, y, x + wide, y + tall, 0)
            y += tall + edge
        if art is not None:
            art = art[:, :, :3] * art[:, :, 3:] if art.shape[2] > 3 else art
            broad = min(wide, int(round(high * shape)))
            self.paste(canvas, np.dstack([art, np.ones(art.shape[:2], np.float32)]), x + (wide - broad) // 2, y0 + edge, broad, high)
        self.display = (x + 2, fields[1][1] + 2, 512, 128)  # four pixels a dot at the largest size
        self.boxes = [(bx + 6, by + 4, w - 12, h - 8) for bx, by, w, h in fields[2:]]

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

    def add_sounds(self, sounds, prefix):
        """sounds: {engine name: (sound in the table, loudness)}; each becomes the group snd_NAME"""
        os.makedirs(os.path.join(self.out, 'Sound'), exist_ok=True)
        for name, (source, loud) in sounds.items():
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
            file_name = '%s_%s.WAV' % (prefix, name.upper())
            with wave.open(os.path.join(self.out, 'Sound', file_name), 'wb') as f:
                f.setnchannels(1)
                f.setsampwidth(2)
                f.setframerate(rate)
                f.writeframes(pcm.tobytes())
            self.sounds[name] = self.dat.sound('snd_' + name, file_name)

    # ---- the file ----

    def add_frame(self):
        """the groups every data file starts with"""
        d = self.dat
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

    def add_table(self, start_sound):
        """the table itself: its outline, gravity and picture"""
        d, t = self.dat, self.table
        edge = self.solid_wall([(0, 0), (t.width, 0), (t.width, t.height), (0, t.height)])
        # VP: gravity constant 1.7628 (per 10 ms, squared) on a slope of 5.3 degrees = 1628 units / s2
        angle = 0.5
        centers = [floats(700 + r, self.camera.cx * w / (WIDE * SUPER), self.camera.cy * w / (WIDE * SUPER))
                   for r, (w, _) in enumerate(SIZES)]
        return d.add([value(200), label('table'), shorts(1100, start_sound), wall(edge),
                      floats(305, 1628 * SCALE / np.sin(angle), angle, np.pi / 2)] + centers +
                     self.pictures(self.base.color, self.base.depth))

    def add_object_list(self):
        self.dat.add([value(200), label('table_objects'), shorts(1025, *[k for pair in self.objects for k in pair])])

    def write(self, file_name):
        self.dat.write(os.path.join(self.out, file_name))
        print('%d groups, %d objects' % (len(self.dat.groups), len(self.objects)))
