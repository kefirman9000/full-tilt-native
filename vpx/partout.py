"""Writes a table data file in the engine's own format (PARTOUT(4.0)RESOURCE, as CADET.DAT)."""
import struct

import numpy as np

SHORT, BITMAP, NAME, PALETTE, STRING, SHORTS, FLOATS, ZMAP = 0, 1, 3, 5, 9, 10, 11, 12


class DataFile:
    def __init__(self, app_name, description):
        self.app_name, self.description = app_name, description
        self.groups = [[(SHORT, struct.pack('<h', 200))]]  # group 0 is never referred to

    def add(self, entries):
        self.groups.append(sorted(entries, key=lambda e: e[0]))  # fields go by type
        return len(self.groups) - 1

    def next_index(self):
        return len(self.groups)

    def sound(self, name, file_name):
        return self.add([value(202), label(name), (STRING, file_name.encode() + b'\0')])

    def material(self, smoothness, elasticity, sound=None):
        return self.add([value(300), floats(301, smoothness, 302, elasticity, *((304, sound) if sound else ()))])

    def kicker(self, *attributes):
        return self.add([value(400), floats(*attributes)])

    def write(self, path):
        body = bytearray()
        for group in self.groups:
            body.append(len(group))
            for kind, data in group:
                body.append(kind)
                if kind != SHORT:
                    body += struct.pack('<I', len(data))
                body += data
        header = b'PARTOUT(4.0)RESOURCE\0' + self.app_name.encode().ljust(50, b'\0') + \
            self.description.encode().ljust(100, b'\0') + \
            struct.pack('<IHIH', 183 + len(body), len(self.groups), len(body), 0)
        with open(path, 'wb') as out:
            out.write(header + body)


def value(v):
    return SHORT, struct.pack('<h', v)


def label(text):
    return NAME, text.encode() + b'\0'


def shorts(*v):
    return SHORTS, struct.pack('<%dh' % len(v), *v)


def floats(*v):
    return FLOATS, struct.pack('<%df' % len(v), *v)


def bitmap(resolution, x, y, pixels):
    """true colour picture (flag 8, an addition to the format): RGB 0..255 rows from the top"""
    h, w = pixels.shape[:2]
    bgra = np.full((h, w, 4), 255, np.uint8)
    bgra[:, :, :3] = pixels[:, :, ::-1]
    data = bgra[::-1].tobytes()
    return BITMAP, struct.pack('<BhhhhiB', resolution, w, h, x, y, len(data), 1 | 8) + data


def zmap(resolution, depth):
    h, w = depth.shape
    return ZMAP, struct.pack('<Bhhhihh', resolution, w, h, w, 0, 0, 0) + depth[::-1].astype('<u2').tobytes()


def wall(points, tag=600):
    """a closed outline (first point repeated), a line (2 points) or a circle (x, y, r)"""
    if len(points) == 3 and np.isscalar(points[0]):
        return floats(tag, 1, *points)
    if len(points) == 2:
        return floats(tag, 2, *np.ravel(points))
    points = np.asarray(points)
    return floats(tag, len(points) + 1, *points.ravel(), *points[0])
