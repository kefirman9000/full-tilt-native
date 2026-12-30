"""The Addams Family (Bally 1992): what is on the table, for the renderer. Its light is baked into its textures."""
import re
import struct

import numpy as np

from parts import look, primitive
from scene import tube

# the unlit twins of the lit parts, the owner's extras (the script's F6 menu; all off here), shadows
LEFT_OUT = re.compile(r'(off|ACTIVE)$|Shadow|^Fester|^CousinITT|^BearRug|^BearHead|^Packard|^Train|^PhoneMod|^ThingBOXmods|'
                      r'^BetaPlastics|^BladeRight|^BladeLeft|^Grill$|^TaperedRubber|^vault_Bug|GIOFF$|UVredOFF$|^playfield_mesh$|^BUMPERcapsALL1$', re.I)
# drawn as sprites: they move
MOVING = ['FlipperL', 'FlipperR', 'FlipperR1', 'FlipperT', 'DiverterPrim', 'Thing', 'handMAGNET', 'ThingBOX']
BOOKCASE = ['vault_base', 'vault_plastic', 'vault_upright', 'vault_post', 'vault_postsback', 'vault_screws']


def lit_images(script):
    """the picture each part wears with the general illumination on: the script's GameTimer1_Timer, case 0"""
    text = script[script.index('case 0:'):script.index('case 1:')]
    return {name.lower(): image for name, image in re.findall(r'^\s*(\w+)\.image\s*=\s*"([^"]+)"', text, re.M)}


def playfield(table):
    """the unlit playfield with the two strings of lamps on it (PLAYFIELD_GI1, PLAYFIELD_GI2: added light)"""
    out = table.image('g5k_playfield_gioff').copy()
    for name in ('g5k_playfield_GI1', 'g5k_playfield_GI2'):
        glow = table.image(name)
        if glow.shape != out.shape:
            from PIL import Image
            glow = np.asarray(Image.fromarray((glow * 255).astype(np.uint8)).resize(out.shape[1::-1])).astype(np.float32) / 255
        out[:, :, :3] += glow[:, :, :3] * glow[:, :, 3:4]
    out[:, :, :3] = np.clip(out[:, :, :3], 0, 1)
    out[:, :, 3] = 1
    return out


def brighter(image, cache={}):
    """the baked pictures are made for VP's bloom and tone mapping; the engine shows them as they are (APPROXIMATION)"""
    if id(image) not in cache:
        out = image.copy()
        out[:, :, :3] = np.clip(out[:, :, :3], 0, 1) ** 0.72
        cache[id(image)] = (out, image)
    return cache[id(image)][0]


def turned(table, name, axis, degrees):
    """sets a model's rotation (axis: 0 to 2 RotX, RotY, RotZ; 6 to 8 ObjRotX, ObjRotY, ObjRotZ), as the script does"""
    table.items[name].rec['RTV%d' % axis] = struct.pack('<f', degrees)


def part(table, name, images, **kw):
    image = images.get(name.lower())
    if image is None or table.image(image) is None:
        image = table.items[name].text('IMAG')
    if image and table.image(image) is not None:
        kw.setdefault('texture', brighter(table.image(image)))
    kw.setdefault('color', np.ones(3))
    mesh = primitive(table, name, **kw)
    mesh.flat = mesh.texture is not None
    return mesh


def build(table, images):
    """(solid, see-through) lists of meshes for everything that does not move"""
    solid, clear = [], []
    field = primitive(table, 'playfield_mesh', texture=brighter(playfield(table)), color=np.ones(3), metal=False, opacity=1.0, ground=True)
    field.flat = True
    solid.append(field)
    for item in table.of_type('Primitive'):
        if not item.i('TVIS') or LEFT_OUT.search(item.name) or item.name in MOVING or item.name in BOOKCASE:
            continue
        mesh = part(table, item.name, images)
        if item.name in ('Lockdownbar', 'Siderails'):
            mesh.flat, mesh.metal, mesh.opacity = False, True, 1.0
        see_through = item.name in ('gRGP4_clearrampREFRACT', 'BUMPERcapsALL', 'gRGP2_plastic')
        if not see_through:
            mesh.opacity = 1.0
        (clear if see_through else solid).append(mesh)
    for item in table.of_type('Rubber'):
        if item.i('RVIS') and not LEFT_OUT.search(item.name) and item.name not in ('RSling1', 'RSling2', 'LSling1', 'LSling2'):
            style = look(table, item)
            style.update(texture=None, opacity=1.0, color=np.array([0.10, 0.10, 0.11]) if style['texture'] is not None else style['color'])
            solid.append(tube(item.outline(), item.f('HTTP'), (item.i('WDTP') or 8) / 2, True, **style))
    clear.sort(key=lambda m: m.verts[:, 2].mean())
    return solid, clear
