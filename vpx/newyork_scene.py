"""New York (Gottlieb 1976): what is on the table, for the renderer."""
import numpy as np

from scene import Mesh, circle, quad, sides, top, triangulate, tube

LEFT_OUT = ('VR_', 'Option', 'Operator', 'HS', 'PComma', 'PScore', 'Postit', 'LUT', 'BallShadow', 'RFlip', 'Lflip',
            'FlipperRSh', 'FlipperLSh', 'BumperCap', 'BackRail', 'Lockbar', 'Ramp386', 'Pkickarm', 'Clock', 'PrimWalls', 'Wall78',
            'Primitive12', 'HEADER2')
TARGETS = ['sw%dp' % n for n in range(1, 9)]
PLAYFIELD = 'SpiritOf76PF'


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


def build(table):
    """(solid, see-through) lists of meshes for everything that does not move"""
    solid, clear = [], []
    uv = lambda p: np.asarray(p) / [table.width, table.height]

    def skip(item):
        return any(item.name.startswith(w) for w in LEFT_OUT) or item.name in TARGETS

    # playfield, with the shadows the table's authors baked for it
    field = table.image(PLAYFIELD)
    mesh = primitive(table, 'playfield_mesh', texture=field, color=np.ones(3) * 1.0, metal=False, ground=True, opacity=1.0)
    solid.append(mesh)
    shadows = table.image('Pioneer (Gottlieb 1976) shadows 2')

    for item in table.of_type('Surface'):
        if skip(item) or item.i('HTTP') == 0:
            continue
        poly = item.outline()
        z0, z1 = item.f('HTBT'), item.f('HTTP')
        side = look(table, item, 'SIMA', 'SIMG')
        plastic = item.text('IMAG').lower() == 'pioneerplastics'
        side['texture'] = None
        if plastic:
            side.update(color=np.array([0.9, 0.9, 0.95]), opacity=0.45, metal=False)
        elif 'sidewood' in item.text('SIMG').lower():
            side.update(color=np.array([0.62, 0.45, 0.26]), metal=False)
        elif item.name.startswith('Wall78'):
            side.update(color=np.array([0.75, 0.75, 0.75]))
        if item.i('SVBL'):
            (clear if plastic else solid).append(sides(poly, z0, z1, **side))
        if item.i('VSBL') and item.name != 'Wall78':
            face = look(table, item, 'TOMA' if 'TOMA' in item.rec else 'SIMA', 'IMAG')
            if item.text('IMAG') == 'sidewood':
                face.update(texture=None, color=np.array([0.70, 0.52, 0.30]), metal=False)
            face['opacity'] = 1.0
            if plastic:
                face['metal'] = False
            (clear if plastic else solid).append(top(poly, z1, uv, **face))

    for item in table.of_type('Rubber'):
        if skip(item):
            continue
        thick = item.i('WDTP') or 8
        solid.append(tube(item.outline(), item.f('HTTP'), thick / 2, True, color=np.array([0.93, 0.92, 0.88]), name=item.name))

    for item in table.of_type('Ramp'):
        if skip(item) or not item.i('RVIS'):
            continue
        if item.i('TYPE') != 0:
            path = item.outline(closed=False)
            solid.append(tube(path, item.f('HTBT') + 3, 3.4, False, color=np.array([0.85, 0.85, 0.88]), metal=True, name=item.name))
            for end in (path[0], path[-1]):
                solid.append(tube(np.array([end, end + 0.01]), np.array([0.0, item.f('HTBT') + 3]), 3.4, False,
                                  color=np.array([0.8, 0.8, 0.8]), metal=True))
        else:
            style = look(table, item)
            if item.name == 'InstructCard':
                style.update(texture=table.image('IC_5'), color=np.ones(3))
            elif item.name == 'ReplayCard':
                style.update(texture=table.image('SC_1'), color=np.ones(3))
            pts = np.array([p[:2] for p in item.drag_points()])
            half = item.f('WDBT') / 2
            solid.append(quad(pts[:, 0].mean() - half, pts[:, 1].min(), pts[:, 0].mean() + half, pts[:, 1].max(),
                              item.f('HTTP'), **dict(style, flat=True)))

    for item in table.of_type('Primitive'):
        if skip(item) or not item.i('TVIS') or item.name == 'playfield_mesh':
            continue
        style = {}
        if item.name in ('Arch', 'PrimWalls'):
            style = {'opacity': 1.0}
        mesh = primitive(table, item.name, **style)
        post = item.text('IMAG') == 'IMG_4123_CUT'
        guide = item.name.startswith('lanep') or 'laneguide' in item.text('IMAG').lower() or item.name in (
            'Primitive14', 'Primitive17')
        if post:
            mesh.opacity, mesh.texture, mesh.color = 0.55, None, np.array([0.95, 0.95, 0.97])
        elif guide:
            mesh.opacity = 0.9
        (clear if post or guide else solid).append(mesh)

    # bumper bodies (VP draws these itself): skirt, body and ring; the caps are lamps
    for n, skirt in ((1, (0.10, 0.14, 0.55)), (2, (0.70, 0.08, 0.06)), (3, (0.10, 0.14, 0.55))):
        x, y = table.items['Bumper%d' % n].vec('VCEN')[:2]
        solid.append(sides(circle(x, y, 27), 0, 74, color=np.array([0.88, 0.88, 0.86])))
        solid.append(top(circle(x, y, 44), 8, uv, color=np.array(skirt)))
        solid.append(tube(circle(x, y, 47), 46, 3, True, color=np.array([0.85, 0.85, 0.88]), metal=True))
        clear.append(primitive(table, 'BumperCap%d' % n, opacity=1.0))

    # the rollover wires
    for item in table.of_type('Trigger'):
        x, y = item.vec('VCEN')[:2]
        if item.name.startswith('Trigger') and item.i('VSBL'):
            span = 24 * item.f('SCAY', 1)
            path = np.array([[x, y - span], [x, y - span * 0.5], [x, y + span * 0.5], [x, y + span]])
            solid.append(tube(path, np.array([0.0, 9, 9, 0]), 2.2, False, color=np.array([0.85, 0.85, 0.88]), metal=True))
        elif item.name.startswith('StarTrigger'):
            t = np.arange(20) * np.pi / 10 + np.radians(-90)
            r = np.where(np.arange(20) % 2 == 0, 21, 8)
            star = np.stack([x + r * np.cos(t), y + r * np.sin(t)], 1)
            solid.append(top(star, 3, uv, color=np.array([0.95, 0.95, 0.93])))
    clear.sort(key=lambda m: m.verts[:, 2].max())
    return solid, clear, shadows
