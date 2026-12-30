"""Meshes from a Visual Pinball table's objects, for any table's scene (newyork_scene.py is the worked example)."""
import numpy as np

from scene import Mesh


def look(table, item, material_tag='MATR', image_tag='IMAG'):
    material = table.materials.get(item.text(material_tag), {'color': np.ones(3), 'metal': False, 'opacity': 1, 'blend': 0})
    image = item.text(image_tag)
    texture = table.image(image) if image else None
    return dict(color=np.ones(3) if texture is not None else material['color'], texture=texture,
                metal=material['metal'], opacity=material['opacity'] if material['blend'] else 1.0, name=item.name)


def primitive(table, name, **kw):
    item = table.items[name]
    verts, tris = item.mesh()
    style = look(table, item)
    style.update(kw)
    return Mesh(verts, tris, **style)


def moved(mesh, by=(0, 0, 0), turn=0.0, about=(0, 0)):
    """a copy of the mesh, turned (degrees, clockwise on the table) about a point and shifted"""
    out = Mesh(mesh.verts.copy(), mesh.tris, mesh.color, mesh.texture, mesh.opacity, mesh.metal, mesh.flat, mesh.name)
    c, s = np.cos(np.radians(turn)), np.sin(np.radians(turn))
    m = np.array([[c, s], [-s, c]])
    out.verts[:, :2] = (out.verts[:, :2] - about) @ m + about
    out.verts[:, 3:5] = out.verts[:, 3:5] @ m
    out.verts[:, :3] += by
    return out


def steel():
    """brushed steel: u along the part, v across it"""
    rng = np.random.default_rng(1976)
    long, across = 512, 128
    u, v = np.meshgrid((np.arange(long) + 0.5) / long, (np.arange(across) + 0.5) / across)
    lines = np.repeat(rng.normal(0, 1, (across, 1)), long, 1) * 0.6 + np.repeat(rng.normal(0, 1, (across, long // 32)), 32, 1) * 0.4
    shine = 0.50 + 0.30 * np.exp(-((v - 0.34) / 0.16) ** 2) + 0.10 * np.exp(-((v - 0.80) / 0.08) ** 2)
    shine = shine * (0.90 + 0.16 * np.cos((u - 0.42) * 2 * np.pi) ** 2) + 0.012 * lines
    out = np.ones((across, long, 4), np.float32)
    out[:, :, :3] = np.clip(shine, 0, 1)[:, :, None] * np.array([0.97, 0.985, 1.0])
    return out
