"""A small software renderer: the table as the engine's pre-rendered picture and depth map."""
import numpy as np


class Camera:
    """The engine's projection (proj.cpp). World: x to the left, y towards the player, z up."""
    def __init__(self, table, scale, elevation, distance):
        self.table, self.scale = table, scale
        a, b = -np.sin(np.radians(elevation)), np.cos(np.radians(elevation))
        self.matrix = np.array([[1, 0, 0, 0], [0, a, b, 0], [0, -b, a, distance]])
        self.d, self.cx, self.cy = -1.0, 0.0, 0.0

    def world(self, p):
        p = np.asarray(p, float)
        out = p.copy()
        out[..., 0] = (self.table.width / 2 - p[..., 0]) * self.scale
        out[..., 1] = (p[..., 1] - self.table.height / 2) * self.scale
        if p.shape[-1] > 2:
            out[..., 2] = p[..., 2] * self.scale
        return out

    def view(self, p):
        w = self.world(p)
        return w @ self.matrix[:, :3].T + self.matrix[:, 3]

    def project(self, p):
        """screen x, y and distance to the eye"""
        v = self.view(p)
        return np.stack([v[..., 0] * self.d / v[..., 2] + self.cx, v[..., 1] * self.d / v[..., 2] + self.cy,
                         v[..., 2], np.linalg.norm(v, axis=-1)], -1)

    def fit(self, points, box):
        """zoom and centre so the points fill box (x0, y0, x1, y1)"""
        self.d, self.cx, self.cy = -1.0, 0.0, 0.0
        s = self.project(points)
        lo, hi = s[:, :2].min(0), s[:, :2].max(0)
        zoom = min((box[2] - box[0]) / (hi[0] - lo[0]), (box[3] - box[1]) / (hi[1] - lo[1]))
        self.d = -zoom
        self.cx = (box[0] + box[2]) / 2 - zoom * (lo[0] + hi[0]) / 2
        self.cy = (box[1] + box[3]) / 2 - zoom * (lo[1] + hi[1]) / 2


class Mesh:
    def __init__(self, verts, tris, color=(1, 1, 1), texture=None, opacity=1.0, metal=False, flat=False, name='',
                 ground=False):
        self.verts, self.tris = np.asarray(verts, float), np.asarray(tris, int)
        self.color, self.texture, self.opacity = np.asarray(color, float), texture, opacity
        self.metal, self.flat, self.name, self.ground = metal, flat, name, ground


def mips(texture, cache={}):
    key = id(texture)
    if key not in cache:
        levels = [texture]
        while min(levels[-1].shape[:2]) > 8:
            t = levels[-1]
            h, w = t.shape[0] // 2 * 2, t.shape[1] // 2 * 2
            t = t[:h, :w]
            levels.append((t[::2, ::2] + t[1::2, ::2] + t[::2, 1::2] + t[1::2, 1::2]) / 4)
        cache[key] = (levels, texture)
    return cache[key][0]


def sample(texture, u, v):
    h, w = texture.shape[:2]
    x, y = np.clip(u % 1.0 if u.max() > 1.01 or u.min() < -0.01 else u, 0, 1) * w - 0.5, \
        np.clip(v % 1.0 if v.max() > 1.01 or v.min() < -0.01 else v, 0, 1) * h - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    x1, y1 = np.clip(x0 + 1, 0, w - 1), np.clip(y0 + 1, 0, h - 1)
    x0, y0 = np.clip(x0, 0, w - 1), np.clip(y0, 0, h - 1)
    return (texture[y0, x0] * (1 - fx) + texture[y0, x1] * fx) * (1 - fy) + \
        (texture[y1, x0] * (1 - fx) + texture[y1, x1] * fx) * fy


class Frame:
    def __init__(self, camera, width, height):
        self.camera, self.width, self.height = camera, width, height
        self.color = np.zeros((height, width, 3), np.float32)
        self.depth = np.full((height, width), 1e9, np.float32)
        # table x, y of the pixels that show the playfield itself (for the lamps), nan elsewhere
        self.ground = np.full((height, width, 2), np.nan, np.float32)

    def copy(self):
        out = Frame.__new__(Frame)
        out.camera, out.width, out.height = self.camera, self.width, self.height
        out.color, out.depth, out.ground = self.color.copy(), self.depth.copy(), self.ground.copy()
        return out

    LIGHT = np.array([0.25, 0.35, 0.90]) / np.linalg.norm([0.25, 0.35, 0.90])

    def draw(self, mesh):
        if not len(mesh.tris):
            return
        screen = self.camera.project(mesh.verts[:, :3])
        normal = mesh.verts[:, 3:6]
        if mesh.flat:
            light = np.ones(len(normal))
        elif mesh.metal:
            light = 0.35 + 0.75 * np.abs(normal[:, 2]) ** 2 + 0.25 * np.clip(normal @ np.array([-0.6, 0.6, 0.5]), 0, 1) ** 4
        else:
            light = 0.55 + 0.47 * np.clip(normal @ self.LIGHT, 0, 1)
        levels = mips(mesh.texture) if mesh.texture is not None else None
        for tri in mesh.tris:
            p = screen[tri]
            lo = np.maximum(np.ceil(p[:, :2].min(0) - 0.5), 0).astype(int)
            hi = np.minimum(np.floor(p[:, :2].max(0) - 0.5), [self.width - 1, self.height - 1]).astype(int)
            if lo[0] > hi[0] or lo[1] > hi[1]:
                continue
            (x0, y0), (x1, y1), (x2, y2) = p[:, :2]
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-9:
                continue
            ys, xs = np.mgrid[lo[1]:hi[1] + 1, lo[0]:hi[0] + 1]
            sx, sy = xs + 0.5, ys + 0.5
            b1 = ((sx - x0) * (y2 - y0) - (x2 - x0) * (sy - y0)) / area
            b2 = ((x1 - x0) * (sy - y0) - (sx - x0) * (y1 - y0)) / area
            b0 = 1 - b1 - b2
            inside = (b0 >= -1e-6) & (b1 >= -1e-6) & (b2 >= -1e-6)
            if not inside.any():
                continue
            ys, xs = ys[inside], xs[inside]
            w = np.stack([b0[inside], b1[inside], b2[inside]], 1) / p[:, 2]
            w /= w.sum(1, keepdims=True)
            z = w @ p[:, 3]
            if np.ptp(mesh.verts[tri, :2], axis=0).max() > 200:  # across a large triangle the distance is no straight line
                z = np.linalg.norm(w @ self.camera.view(mesh.verts[tri, :3]), axis=1)
            if getattr(mesh, 'over', None) is not None:
                z = z - w @ mesh.over[tri]  # counts as nearer than it is
            near = z < self.depth[ys, xs]
            if not near.any():
                continue
            ys, xs, w, z = ys[near], xs[near], w[near], z[near]
            rgb = np.repeat(mesh.color[None], len(z), 0)
            alpha = np.full(len(z), mesh.opacity)
            if levels:
                uv = mesh.verts[tri, 6:8]
                th, tw = levels[0].shape[:2]
                texels = abs((uv[1, 0] - uv[0, 0]) * (uv[2, 1] - uv[0, 1]) -
                             (uv[2, 0] - uv[0, 0]) * (uv[1, 1] - uv[0, 1])) * th * tw
                level = int(np.clip(0.5 * np.log2(max(texels / abs(area), 1)) + 0.2, 0, len(levels) - 1))
                t = w @ uv
                tex = sample(levels[level], t[:, 0], t[:, 1])
                rgb = rgb * tex[:, :3]
                alpha = alpha * tex[:, 3]
            rgb = rgb * (w @ light[tri])[:, None]
            seen = alpha > 0.03
            if not seen.all():
                ys, xs, w, z, rgb, alpha = ys[seen], xs[seen], w[seen], z[seen], rgb[seen], alpha[seen]
            a = alpha[:, None]
            self.color[ys, xs] = self.color[ys, xs] * (1 - a) + np.clip(rgb, 0, 1) * a
            solid = alpha > 0.35
            self.depth[ys[solid], xs[solid]] = z[solid]
            if mesh.ground:
                self.ground[ys, xs] = w @ mesh.verts[tri, :2]
            else:
                self.ground[ys[solid], xs[solid]] = np.nan


# ---- shapes ----

def triangulate(poly):
    """ear clipping"""
    pts = [tuple(p) for p in poly]
    index = list(range(len(pts)))
    area = sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in index)
    if area < 0:
        index.reverse()
    cross = lambda a, b, c: (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    out, guard = [], 0
    while len(index) > 3 and guard < 5000:
        guard += 1
        for k in range(len(index)):
            i, j, l = index[k - 1], index[k], index[(k + 1) % len(index)]
            a, b, c = pts[i], pts[j], pts[l]
            if cross(a, b, c) <= 1e-9:
                continue
            if any(cross(a, b, pts[q]) >= 0 and cross(b, c, pts[q]) >= 0 and cross(c, a, pts[q]) >= 0
                   for q in index if q not in (i, j, l)):
                continue
            out.append((i, j, l))
            index.pop(k)
            break
        else:
            index.pop(0)
    out.append(tuple(index[:3]))
    return np.array(out)


def top(poly, z, uv, **kw):
    n = len(poly)
    v = np.zeros((n, 8))
    v[:, :2], v[:, 2], v[:, 5], v[:, 6:8] = poly, z, 1, uv(poly)
    return Mesh(v, triangulate(poly), **kw)


def sides(poly, z0, z1, **kw):
    n = len(poly)
    verts, tris = [], []
    area = np.sum(poly[:, 0] * np.roll(poly[:, 1], -1) - np.roll(poly[:, 0], -1) * poly[:, 1])
    run = 0.0
    for k in range(n):
        a, b = poly[k], poly[(k + 1) % n]
        size = np.linalg.norm(b - a)
        nx, ny = np.array([b[1] - a[1], a[0] - b[0]]) / max(size, 1e-9) * (1 if area > 0 else -1)
        base = len(verts)
        for p, z, u, v in ((a, z0, run, 1), (b, z0, run + size, 1), (b, z1, run + size, 0), (a, z1, run, 0)):
            verts.append([p[0], p[1], z, nx, ny, 0, u / 2000, v])
        tris += [(base, base + 1, base + 2), (base, base + 2, base + 3)]
        run += size
    return Mesh(np.array(verts), tris, **kw)


def tube(path, z, radius, closed, rings=8, **kw):
    """a round rubber or wire along a path; z may be one height or one per point"""
    n = len(path)
    zs = np.broadcast_to(z, n)
    verts, tris = [], []
    for k in range(n):
        a = path[k - 1] if closed or k else path[k]
        b = path[(k + 1) % n] if closed or k < n - 1 else path[k]
        d = (b - a) / max(np.linalg.norm(b - a), 1e-9)
        for r in range(rings):
            c, s = np.cos(2 * np.pi * r / rings), np.sin(2 * np.pi * r / rings)
            nrm = np.array([-d[1] * c, d[0] * c, s])
            verts.append([path[k][0] + nrm[0] * radius, path[k][1] + nrm[1] * radius, zs[k] + s * radius, *nrm, 0, 0])
    for k in range(n if closed else n - 1):
        for r in range(rings):
            a, b = k * rings + r, k * rings + (r + 1) % rings
            c, d = (k + 1) % n * rings + r, (k + 1) % n * rings + (r + 1) % rings
            tris += [(a, b, d), (a, d, c)]
    return Mesh(np.array(verts), tris, **kw)


def circle(x, y, r, n=32):
    t = np.arange(n) * 2 * np.pi / n
    return np.stack([x + r * np.cos(t), y + r * np.sin(t)], 1)


def quad(x0, y0, x1, y1, z, **kw):
    v = [[x0, y0, z, 0, 0, 1, 0, 0], [x1, y0, z, 0, 0, 1, 1, 0], [x1, y1, z, 0, 0, 1, 1, 1], [x0, y1, z, 0, 0, 1, 0, 1]]
    return Mesh(np.array(v), [(0, 1, 2), (0, 2, 3)], **kw)
