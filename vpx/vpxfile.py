"""Reads a Visual Pinball X table (.vpx): objects, images, sounds, materials and meshes."""
import io
import struct
import zlib

import numpy as np
import olefile
from PIL import Image

TYPES = {0: 'Surface', 1: 'Flipper', 2: 'Timer', 3: 'Plunger', 4: 'Textbox', 5: 'Bumper', 6: 'Trigger', 7: 'Light',
         8: 'Kicker', 9: 'Decal', 10: 'Gate', 11: 'Spinner', 12: 'Ramp', 17: 'DispReel', 18: 'LightSeq',
         19: 'Primitive', 20: 'Flasher', 21: 'Rubber', 22: 'HitTarget', 23: 'Ball'}


def records(data, off=0):
    """BIFF records: (tag, body) pairs; ('END', offset) after each ENDB."""
    while off + 8 <= len(data):
        size = struct.unpack_from('<i', data, off)[0]
        tag = data[off + 4:off + 8].decode('latin1')
        body = data[off + 8:off + 4 + size]
        off += 4 + size
        if tag == 'CODE':
            size = struct.unpack_from('<i', data, off)[0]
            body = data[off + 4:off + 4 + size]
            off += 4 + size
        elif tag == 'FONT':
            size = data[off + 10]
            body = data[off:off + 11 + size]
            off += 11 + size
        yield tag, body
        if tag == 'ENDB':
            yield 'END', off


def unpack_lzw(data, wanted):
    """VP's packing of its bitmaps: GIF's LZW, in blocks led by their length"""
    stream, off = bytearray(), 0
    while off < len(data) and data[off]:
        stream += data[off + 1:off + 1 + data[off]]
        off += 1 + data[off]
    out, bits, count, pos, size = bytearray(), 0, 0, 0, 9
    table, last = [bytes([k]) for k in range(256)] + [b'', b''], None
    while len(out) < wanted:
        while count < size and pos < len(stream):
            bits |= stream[pos] << count
            count += 8
            pos += 1
        if count < size:
            break
        code = bits & ((1 << size) - 1)
        bits >>= size
        count -= size
        if code == 256:
            table, size, last = table[:258], 9, None
            continue
        if code == 257:
            break
        if last is None:
            entry = table[code]
        else:
            entry = table[code] if code < len(table) else last + last[:1]
            if len(table) < 4096:
                table.append(last + entry[:1])
                if len(table) == 1 << size and size < 12:
                    size += 1
        out += entry
        last = entry
    return bytes(out[:wanted]).ljust(wanted, b'\0')


class Item:
    def __init__(self, data):
        self.type = TYPES.get(struct.unpack_from('<i', data, 0)[0], '?')
        self.rec, self.points = {}, []
        point = None
        for tag, body in records(data, 4):
            if tag == 'END':
                point = None
            elif tag == 'DPNT':
                point = {}
                self.points.append(point)
            elif tag != 'ENDB':
                (self.rec if point is None else point)[tag] = body
        self.name = self.wide('NAME')

    def wide(self, tag):
        body = self.rec.get(tag)
        return body[4:].decode('utf-16le') if body else ''

    def text(self, tag):
        body = self.rec.get(tag)
        return body[4:].decode('latin1') if body and len(body) > 4 else ''

    def f(self, tag, default=0.0):
        body = self.rec.get(tag)
        return struct.unpack('<f', body[:4])[0] if body else default

    def i(self, tag, default=0):
        body = self.rec.get(tag)
        return struct.unpack('<i', body[:4])[0] if body else default

    def vec(self, tag):
        body = self.rec[tag]
        return np.array(struct.unpack('<%df' % (len(body) // 4), body))

    def drag_points(self):
        """[(x, y, smooth)]"""
        return [(*struct.unpack('<2f', p['VCEN'][:8]), bool(struct.unpack('<i', p['SMTH'])[0]) if 'SMTH' in p else False)
                for p in self.points]

    def outline(self, closed=True, step=9.0):
        """The drag points with their curves worked out."""
        pts = self.drag_points()
        n, out = len(pts), []
        for k in range(n if closed else n - 1):
            p0, p1 = pts[(k - 1) % n], pts[k]
            p2, p3 = pts[(k + 1) % n], pts[(k + 2) % n]
            a, b = np.array(p1[:2]), np.array(p2[:2])
            out.append(a)
            if not (p1[2] or p2[2]):
                continue
            t1 = (b - np.array(p0[:2])) / 2 if p1[2] and (closed or k > 0) else b - a
            t2 = (np.array(p3[:2]) - a) / 2 if p2[2] and (closed or k < n - 2) else b - a
            size = np.linalg.norm(b - a)
            # keep the tangents in proportion to the segment, as a centripetal curve does
            for t in (t1, t2):
                length = np.linalg.norm(t)
                if length > size > 0:
                    t *= size / length
            for q in range(1, int(size // step) + 1):
                s = q / (int(size // step) + 1)
                out.append((2 * s**3 - 3 * s**2 + 1) * a + (s**3 - 2 * s**2 + s) * t1 +
                           (-2 * s**3 + 3 * s**2) * b + (s**3 - s**2) * t2)
        if not closed:
            out.append(np.array(pts[-1][:2]))
        keep = [out[0]]
        for p in out[1:]:
            if np.linalg.norm(p - keep[-1]) > 0.7:
                keep.append(p)
        if closed and np.linalg.norm(keep[0] - keep[-1]) < 0.7:
            keep.pop()
        return np.array(keep)

    def mesh(self):
        """(vertices n x 8: position, normal, uv; triangles m x 3), placed on the table."""
        count, icount = self.i('M3VN'), self.i('M3FN')
        raw = zlib.decompress(self.rec['M3CX']) if 'M3CX' in self.rec else self.rec['M3DX']
        verts = np.frombuffer(raw, '<f4', count * 8).reshape(-1, 8).astype(float)
        raw = zlib.decompress(self.rec['M3CI']) if 'M3CI' in self.rec else self.rec['M3DI']
        tris = np.frombuffer(raw, '<u2' if len(raw) == icount * 2 else '<u4', icount).reshape(-1, 3).astype(int)
        rot = [self.f('RTV%d' % k) for k in range(9)]
        size, pos = self.vec('VSIZ')[:3], self.vec('VPOS')[:3]

        def turn(axis, deg):
            c, s = np.cos(np.radians(deg)), np.sin(np.radians(deg))
            return {'x': np.array([[1, 0, 0], [0, c, s], [0, -s, c]]), 'y': np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]]),
                    'z': np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])}[axis]
        m = turn('z', rot[2]) @ turn('y', rot[1]) @ turn('x', rot[0]) @ turn('z', rot[8]) @ turn('y', rot[7]) @ turn('x', rot[6])
        out = verts.copy()
        out[:, :3] = (verts[:, :3] * size + np.array(rot[3:6])) @ m + pos
        out[:, 3:6] = (verts[:, 3:6] / np.where(size == 0, 1, size)) @ m
        out[:, 3:6] /= np.maximum(np.linalg.norm(out[:, 3:6], axis=1, keepdims=True), 1e-9)
        return out, tris


class Table:
    def __init__(self, path):
        self.ole = olefile.OleFileIO(path)
        self.data = {}
        for tag, body in records(self.read('GameData')):
            if tag != 'END':
                self.data[tag] = body
        self.items, self.images = {}, {}
        for n, raw in self.streams('GameItem'):
            item = Item(raw)
            self.items[item.name or '#%d' % n] = item
        self.width = struct.unpack('<f', self.data['RGHT'])[0]
        self.height = struct.unpack('<f', self.data['BOTM'])[0]
        self._image_index = {}
        for n, raw in self.streams('Image'):
            size = struct.unpack_from('<i', raw, 12)[0] if raw[4:8] == b'NAME' else 0
            size = struct.unpack_from('<i', raw, 8)[0]
            self._image_index[raw[12:12 + size].decode('latin1').lower()] = n
        self.materials = {}
        blob = self.data.get('MATE', b'')
        for k in range(len(blob) // 76):
            m = blob[k * 76:k * 76 + 76]
            base = m[32:35]
            self.materials[m[:32].split(b'\0')[0].decode('latin1')] = {
                'color': np.array([base[0], base[1], base[2]]) / 255.0, 'metal': m[48] != 0,
                'opacity': struct.unpack_from('<f', m, 68)[0], 'blend': m[72] & 1}

    def read(self, name):
        return self.ole.openstream('GameStg/' + name).read()

    def streams(self, prefix):
        n = 0
        while self.ole.exists('GameStg/%s%d' % (prefix, n)):
            yield n, self.read('%s%d' % (prefix, n))
            n += 1

    def of_type(self, kind):
        return [item for item in self.items.values() if item.type == kind]

    def image(self, name):
        """RGBA array 0..1, or None"""
        key = name.lower()
        if key not in self.images:
            self.images[key] = None
            if key in self._image_index:
                raw = self.read('Image%d' % self._image_index[key])
                off = 0
                while off + 8 <= len(raw):
                    size = struct.unpack_from('<i', raw, off)[0]
                    tag, body = raw[off + 4:off + 8], raw[off + 8:off + 4 + size]
                    off += 4 + size
                    if tag == b'DATA':
                        self.images[key] = np.asarray(Image.open(io.BytesIO(body)).convert('RGBA')).astype(np.float32) / 255
                        break
                    if tag == b'BITS':
                        w, h = (struct.unpack_from('<i', raw, raw.index(t) + 4)[0] for t in (b'WDTH', b'HGHT'))
                        pixels = np.frombuffer(unpack_lzw(raw[off:], w * h * 4), np.uint8).reshape(h, w, 4)
                        image = pixels[:, :, [2, 1, 0, 3]].astype(np.float32) / 255
                        if not image[:, :, 3].any():
                            image[:, :, 3] = 1
                        self.images[key] = image
                        break
        return self.images[key]

    def sound(self, wanted):
        """(channels, rate, bits, samples) of a named sound"""
        for _, raw in self.streams('Sound'):
            size = struct.unpack_from('<i', raw, 0)[0]
            name = raw[4:4 + size].decode('latin1')
            if name.lower() != wanted.lower():
                continue
            off = 4 + size
            for _ in range(2):
                size = struct.unpack_from('<i', raw, off)[0]
                off += 4 + size
            _, channels, rate, _, _, bits, _ = struct.unpack_from('<HHIIHHH', raw, off)
            size = struct.unpack_from('<i', raw, off + 18)[0]
            return channels, rate, bits, raw[off + 22:off + 22 + size]
        return None
