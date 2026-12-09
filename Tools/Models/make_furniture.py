# Makes the base's rooms' furniture (the shooter's plan, the base's dressing: the rooms' furniture as models, after the
# yard's props), in place of the level's Furniture and Fixture boxes: low poly in flat colors as the yard's props, in
# Blender without its window.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Models/make_furniture.py -- [--level Projects/Outpost/Levels/Base.level.json] [--only <Name>]
#       [--preview <folder>]
#
# The level is the source: a Cover's Model under Assets/Models/Furniture/ names its type and its size,
# <Type>_<length>x<depth>x<height>.glb (meters: its length along its model's x, its depth across, its height), and this
# script makes each one the level names, to that size: the level builder places it in its box (the box its collider),
# its front (Blender's -y, the engine's +z) away from the wall behind it, its +x end at a wall if only an end is at one.
# The types:
#   Desk         a wooden top on steel legs, a modesty panel at its back, drawers at its right (two at a long desk's ends)
#   Table        a wooden top on four legs (six on a long one), an apron under it
#   Counter      a cabinet: a plinth, doors with handles, a laminate top (doors on both sides when 1 m deep or more)
#   KitchenCounter  the same in stainless steel; the longest with a hob's four plates
#   Workbench    a thick wooden top on a steel frame, a shelf under it
#   SinkCounter  washbasins in a counter, their taps up to its height
#   Cupboard     doors below, open shelves with binders above
#   Locker       a row of steel lockers (about 0.4 m each): vents, handles
#   Shelf        steel shelving, cartons and bins on it
#   ServerRack   a row of 0.6 m server cabinets: grilles, status lights (glowing)
#   Bunk         a steel bunk bed: two mattresses, blankets, pillows at its +x end, a ladder at its front
#   Toilet       a wall-hung toilet: its bowl, seat and lid, the cistern's box behind it
#   Partition    a toilet stall's or a shower's panel on two feet
#   Bench        wooden slats on steel legs
#   Sofa         a low sofa: cushions, a back, arms
# The busier ones (Locker, Cupboard, Shelf, ServerRack, Bunk) have a level of detail 1 (_LOD1): their bodies only.
# Everything is generated: edits by hand in Blender are lost.

import bpy
import json
import math
import os
import random
import re
import sys
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_yard_props as yard  # noqa: E402  (its Builder, its export and preview)

ROOT = yard.ROOT
OUTPUT = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "Furniture")
FOLDER = "Assets/Models/Furniture/"

# Base color, metallic, roughness, emission strength
COLORS = {
    "Wood": ((0.42, 0.29, 0.17, 1.0), 0.0, 0.6, 0.0),
    "WoodDark": ((0.26, 0.17, 0.10, 1.0), 0.0, 0.6, 0.0),
    "Laminate": ((0.66, 0.66, 0.63, 1.0), 0.0, 0.5, 0.0),
    "Steel": ((0.30, 0.31, 0.32, 1.0), 0.5, 0.5, 0.0),
    "SteelDark": ((0.07, 0.07, 0.08, 1.0), 0.4, 0.5, 0.0),
    "SteelLight": ((0.58, 0.60, 0.60, 1.0), 0.0, 0.45, 0.0),   # painted cabinets
    "Olive": ((0.22, 0.27, 0.17, 1.0), 0.0, 0.55, 0.0),        # lockers, bunks
    "Beige": ((0.56, 0.52, 0.44, 1.0), 0.0, 0.55, 0.0),        # counters' doors
    "Handle": ((0.62, 0.62, 0.62, 1.0), 0.7, 0.35, 0.0),
    "Plinth": ((0.06, 0.06, 0.06, 1.0), 0.0, 0.7, 0.0),
    "Stainless": ((0.58, 0.59, 0.60, 1.0), 0.9, 0.55, 0.0),
    "StainlessDoor": ((0.50, 0.51, 0.52, 1.0), 0.9, 0.6, 0.0),
    "Hob": ((0.03, 0.03, 0.03, 1.0), 0.2, 0.4, 0.0),
    "Ceramic": ((0.86, 0.87, 0.87, 1.0), 0.0, 0.2, 0.0),
    "BasinIn": ((0.70, 0.72, 0.73, 1.0), 0.0, 0.15, 0.0),
    "Chrome": ((0.80, 0.80, 0.80, 1.0), 1.0, 0.15, 0.0),
    "Panel": ((0.44, 0.52, 0.56, 1.0), 0.0, 0.45, 0.0),        # stalls' partitions
    "Seat": ((0.15, 0.15, 0.15, 1.0), 0.0, 0.4, 0.0),
    "Mattress": ((0.55, 0.57, 0.52, 1.0), 0.0, 0.9, 0.0),
    "Blanket": ((0.25, 0.29, 0.20, 1.0), 0.0, 0.95, 0.0),
    "Sheet": ((0.80, 0.80, 0.76, 1.0), 0.0, 0.9, 0.0),
    "Fabric": ((0.22, 0.27, 0.34, 1.0), 0.0, 0.95, 0.0),
    "RackBlack": ((0.025, 0.025, 0.03, 1.0), 0.3, 0.5, 0.0),
    "Grille": ((0.008, 0.008, 0.01, 1.0), 0.2, 0.7, 0.0),
    "LedGreen": ((0.1, 1.0, 0.2, 1.0), 0.0, 0.5, 6.0),
    "LedBlue": ((0.2, 0.5, 1.0, 1.0), 0.0, 0.5, 6.0),
    "LedAmber": ((1.0, 0.55, 0.05, 1.0), 0.0, 0.5, 6.0),
    "Carton": ((0.58, 0.44, 0.27, 1.0), 0.0, 0.85, 0.0),
    "CartonDark": ((0.45, 0.33, 0.19, 1.0), 0.0, 0.85, 0.0),
    "BinBlue": ((0.08, 0.20, 0.45, 1.0), 0.0, 0.5, 0.0),
    "BinGray": ((0.35, 0.36, 0.37, 1.0), 0.0, 0.5, 0.0),
    "BinderBlue": ((0.07, 0.14, 0.35, 1.0), 0.0, 0.6, 0.0),
    "BinderRed": ((0.40, 0.06, 0.05, 1.0), 0.0, 0.6, 0.0),
    "BinderBlack": ((0.05, 0.05, 0.05, 1.0), 0.0, 0.6, 0.0),
    "BinderGreen": ((0.10, 0.25, 0.13, 1.0), 0.0, 0.6, 0.0),
}
BINDERS = ("BinderBlue", "BinderRed", "BinderBlack", "BinderGreen", "BinderBlue", "BinderBlack")
MATERIALS = {}


def material(name):
    """The furniture's materials (the yard's Builder asks its module's material(): pointed here)"""
    if name in MATERIALS:
        return MATERIALS[name]
    color, metallic, roughness, emission = COLORS[name]
    m = bpy.data.materials.new(f"MI_Furniture_{name}")
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = color
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    if emission > 0.0:
        bsdf.inputs["Emission Color"].default_value = color
        bsdf.inputs["Emission Strength"].default_value = emission
    m.diffuse_color = color
    MATERIALS[name] = m
    return m


yard.material = material
yard.OUTPUT = OUTPUT


def quad(b, corners, mat):
    """A flat quad (four points, counterclockwise seen from its front)"""
    before = set(b.bm.faces)
    b.bm.faces.new([b.bm.verts.new(c) for c in corners])
    b.paint(before, mat)


def front_quad(b, x0, x1, z0, z1, y, mat):
    """A flat quad facing -y (the front) at y"""
    quad(b, ((x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)), mat)


def ellipse(cx, cy, rx, ry, n=12):
    return [(cx + rx * math.cos(2 * math.pi * i / n), cy + ry * math.sin(2 * math.pi * i / n)) for i in range(n)]


def spans(length, width):
    """Equal parts about `width` long across `length`: their (start, end) from -length / 2"""
    n = max(1, round(length / width))
    step = length / n
    return [(-length / 2 + i * step, -length / 2 + (i + 1) * step) for i in range(n)]


# ---------------------------------------------------------------------------------------------------------------------
# The types: each (b, L, D, H, lod, rng), its box x -L/2..L/2, y -D/2..D/2 (its front at -y), z 0..H

def legs(b, L, D, z1, inset, size, mat, every=2.0):
    """Square legs at the corners, and pairs between them no more than `every` apart"""
    n = max(1, math.ceil((L - 2 * inset) / every))
    for i in range(n + 1):
        x = -L / 2 + inset + (L - 2 * inset) * i / n
        for y in (-D / 2 + inset, D / 2 - inset):
            b.box((x - size / 2, y - size / 2, 0.0), (x + size / 2, y + size / 2, z1), mat)


def drawers(b, x0, x1, y0, y1, z0, z1, count, body, front):
    """A pedestal from x0 to x1: its body, `count` drawer fronts with handles on its front (y0)"""
    b.box((x0, y0 + 0.012, z0), (x1, y1, z1), body)
    h = (z1 - z0) / count
    for i in range(count):
        lo, hi = z0 + i * h + 0.004, z0 + (i + 1) * h - 0.004
        b.box((x0 + 0.004, y0, lo), (x1 - 0.004, y0 + 0.012, hi), front)
        b.box(((x0 + x1) / 2 - 0.06, y0 - 0.0, hi - 0.05), ((x0 + x1) / 2 + 0.06, y0 + 0.004, hi - 0.035), "Handle")


def desk(b, L, D, H, lod, rng):
    top = 0.03
    b.box((-L / 2, -D / 2, H - top), (L / 2, D / 2, H), "Wood")
    legs(b, L, D, H - top, 0.04, 0.045, "Steel")
    b.box((-L / 2 + 0.07, D / 2 - 0.06, 0.30), (L / 2 - 0.07, D / 2 - 0.04, H - top), "Steel")  # modesty panel
    pedestal = 0.42
    ends = (1, -1) if L > 2.6 else (1,)
    for side in ends:
        x1 = side * (L / 2 - 0.07)
        x0 = x1 - side * pedestal
        drawers(b, min(x0, x1), max(x0, x1), -D / 2 + 0.03, D / 2 - 0.08, 0.06, H - top - 0.01, 3, "SteelLight", "SteelLight")


def table(b, L, D, H, lod, rng):
    top = 0.04
    b.box((-L / 2, -D / 2, H - top), (L / 2, D / 2, H), "Wood")
    inset = 0.08
    b.box((-L / 2 + inset, -D / 2 + inset, H - top - 0.08), (L / 2 - inset, -D / 2 + inset + 0.02, H - top), "WoodDark")
    b.box((-L / 2 + inset, D / 2 - inset - 0.02, H - top - 0.08), (L / 2 - inset, D / 2 - inset, H - top), "WoodDark")
    b.box((-L / 2 + inset, -D / 2 + inset, H - top - 0.08), (-L / 2 + inset + 0.02, D / 2 - inset, H - top), "WoodDark")
    b.box((L / 2 - inset - 0.02, -D / 2 + inset, H - top - 0.08), (L / 2 - inset, D / 2 - inset, H - top), "WoodDark")
    legs(b, L, D, H - top, inset + 0.03, 0.06, "WoodDark", every=2.4)


def cabinet(b, L, D, H, top_z, body, door, top, both_sides, door_width=0.5):
    """A run of base cabinets: a plinth, a body, doors with handles on its front (and back), its top"""
    kick = 0.1
    back = D / 2 if not both_sides else D / 2 - 0.05
    b.box((-L / 2 + 0.01, -D / 2 + 0.06, 0.0), (L / 2 - 0.01, back, kick), "Plinth")
    b.box((-L / 2 + 0.01, -D / 2 + 0.03, kick), (L / 2 - 0.01, D / 2 - (0.03 if both_sides else 0.0), top_z - 0.03), body)
    b.box((-L / 2, -D / 2, top_z - 0.03), (L / 2, D / 2, top_z), top)
    sides = (-1, 1) if both_sides else (-1,)
    for s in sides:
        face = s * (D / 2 - 0.03)
        y0, y1 = (face - 0.015, face) if s < 0 else (face, face + 0.015)
        for x0, x1 in spans(L - 0.02, door_width):
            b.box((x0 + 0.014, y0, kick + 0.01), (x1 - 0.004, y1, top_z - 0.05), door)
            hx = x1 - 0.06
            hy0, hy1 = (y0 - 0.012, y0) if s < 0 else (y1, y1 + 0.012)
            b.box((hx - 0.01, hy0, top_z - 0.22), (hx + 0.01, hy1, top_z - 0.08), "Handle")


def counter(b, L, D, H, lod, rng):
    cabinet(b, L, D, H, H, "Beige", "Beige", "Laminate", D >= 1.0)


def kitchen_counter(b, L, D, H, lod, rng):
    cabinet(b, L, D, H, H, "Stainless", "StainlessDoor", "Stainless", D >= 1.0, 0.6)
    if L >= 5.0:  # the hob: four plates in the top
        cx = -L / 2 + 1.0
        for dx in (-0.16, 0.16):
            for dy in (-0.1, 0.12):
                b.cylinder((cx + dx, dy, H - 0.004), "z", 0.09, 0.01, "Hob", segments=12)


def workbench(b, L, D, H, lod, rng):
    b.box((-L / 2, -D / 2, H - 0.05), (L / 2, D / 2, H), "Wood")
    legs(b, L, D, H - 0.05, 0.04, 0.05, "Olive", every=1.4)
    b.box((-L / 2 + 0.04, -D / 2 + 0.06, 0.15), (L / 2 - 0.04, D / 2 - 0.04, 0.18), "Olive")
    b.box((-L / 2 + 0.04, -D / 2 + 0.035, H - 0.15), (L / 2 - 0.04, -D / 2 + 0.06, H - 0.05), "Olive")  # front rail
    # Toolboxes on the shelf
    for x0, x1 in spans(L - 0.3, 1.0):
        if rng.random() < 0.6:
            w = rng.uniform(0.35, 0.55)
            x = rng.uniform(x0 + w / 2 + 0.05, x1 - w / 2 - 0.05)
            b.box((x - w / 2, -0.12, 0.18), (x + w / 2, 0.12, 0.18 + rng.uniform(0.18, 0.26)),
                  rng.choice(("SteelDark", "BinBlue", "BinderRed")))


def sink_counter(b, L, D, H, lod, rng):
    top_z = H - 0.07
    cabinet(b, L, D, H, top_z, "Laminate", "Laminate", "Ceramic", False, 0.55)
    for x0, x1 in spans(L, 0.95):
        cx = (x0 + x1) / 2
        b.prism(ellipse(cx, -0.03, 0.2, 0.14, 14), top_z - 0.001, top_z + 0.002, "BasinIn")
        b.prism(ellipse(cx, -0.03, 0.05, 0.035, 8), top_z, top_z + 0.004, "Plinth")  # its drain
        b.cylinder((cx, D / 2 - 0.08, top_z + 0.03), "z", 0.018, 0.06, "Chrome", segments=8)
        b.box((cx - 0.012, D / 2 - 0.2, H - 0.02), (cx + 0.012, D / 2 - 0.07, H), "Chrome")  # the spout
        b.box((cx - 0.008, D / 2 - 0.10, top_z + 0.06), (cx + 0.008, D / 2 - 0.06, H), "Chrome")


def cupboard(b, L, D, H, lod, rng):
    low = 0.9
    b.box((-L / 2, -D / 2 + 0.02, 0.0), (L / 2, D / 2, 0.06), "Plinth")
    b.box((-L / 2, -D / 2 + 0.02, 0.06), (L / 2, D / 2, low), "SteelLight")  # the doors' part
    # The shelves' part: back, sides, top, shelves
    b.box((-L / 2, D / 2 - 0.02, low), (L / 2, D / 2, H), "SteelLight")
    b.box((-L / 2, -D / 2 + 0.02, low), (-L / 2 + 0.02, D / 2, H), "SteelLight")
    b.box((L / 2 - 0.02, -D / 2 + 0.02, low), (L / 2, D / 2, H), "SteelLight")
    b.box((-L / 2, -D / 2 + 0.02, H - 0.025), (L / 2, D / 2, H), "SteelLight")
    shelf = (H - 0.025 - low) / 2
    for i in range(1, 2):
        z = low + i * shelf
        b.box((-L / 2 + 0.02, -D / 2 + 0.03, z - 0.015), (L / 2 - 0.02, D / 2 - 0.02, z), "SteelLight")
    for x0, x1 in spans(L, 0.5):
        b.box((x0 + 0.005, -D / 2, 0.07), (x1 - 0.005, -D / 2 + 0.02, low - 0.01), "SteelLight")
        b.box((x1 - 0.06, -D / 2 - 0.0, low - 0.25), (x1 - 0.045, -D / 2 + 0.005, low - 0.1), "Handle")
    if lod:
        return
    # Binders and boxes on the shelves (runs of them, gaps between)
    for i in range(2):
        z = low + i * shelf + (0.0 if i == 0 else 0.0)
        z0 = z if i == 0 else z
        room = shelf - 0.06
        x = -L / 2 + 0.03 + rng.uniform(0.0, 0.15)
        while x < L / 2 - 0.1:
            run = rng.randint(4, 9)
            color = rng.choice(BINDERS)
            for _ in range(run):
                w = 0.055
                if x + w > L / 2 - 0.03:
                    break
                h = min(room, rng.choice((0.30, 0.30, 0.32, 0.24)))
                b.box((x, -D / 2 + 0.06, z0), (x + w - 0.004, D / 2 - 0.05, z0 + h), color)
                x += w
            x += rng.uniform(0.08, 0.35)


def locker(b, L, D, H, lod, rng):
    b.box((-L / 2, -D / 2 + 0.02, 0.0), (L / 2, D / 2, 0.08), "Plinth")
    b.box((-L / 2, -D / 2 + 0.02, 0.08), (L / 2, D / 2, H), "Olive")
    for x0, x1 in spans(L, 0.4):
        b.box((x0 + 0.006, -D / 2, 0.1), (x1 - 0.006, -D / 2 + 0.02, H - 0.03), "Olive")
        if lod:
            continue
        cx = (x0 + x1) / 2
        for z in (H - 0.16, H - 0.20, H - 0.24, 0.30, 0.26, 0.22):
            front_quad(b, cx - 0.1, cx + 0.1, z, z + 0.015, -D / 2 - 0.001, "Grille")
        b.box((x1 - 0.06, -D / 2 - 0.0, 1.0), (x1 - 0.04, -D / 2 + 0.003, 1.14), "Handle")


def shelf(b, L, D, H, lod, rng):
    levels = 5 if H >= 1.9 else 4
    heights = [0.12 + (H - 0.12) * i / (levels - 1) for i in range(levels)]
    heights[-1] = H - 0.02
    bays = spans(L, 1.0)
    for x0, x1 in bays + [(bays[-1][1], bays[-1][1])]:
        for y in (-D / 2 + 0.02, D / 2 - 0.02):
            b.box((x0 - 0.015 + (0.015 if x0 <= -L / 2 + 1e-6 else 0.0) - (0.015 if x0 >= L / 2 - 1e-6 else 0.0), y - 0.015, 0.0),
                  (x0 + 0.015 + (0.015 if x0 <= -L / 2 + 1e-6 else 0.0) - (0.015 if x0 >= L / 2 - 1e-6 else 0.0), y + 0.015, H),
                  "Steel")
    for z in heights:
        b.box((-L / 2, -D / 2, z), (L / 2, D / 2, z + 0.02), "SteelLight")
    if lod:
        return
    for x0, x1 in bays:
        for i, z in enumerate(heights[:-1]):
            room = heights[i + 1] - z - 0.04
            x = x0 + 0.04
            while x < x1 - 0.2:
                kind = rng.random()
                if kind < 0.25:
                    x += rng.uniform(0.1, 0.3)  # a gap
                    continue
                w = rng.uniform(0.25, 0.45)
                if x + w > x1 - 0.03:
                    break
                d = rng.uniform(0.3, D - 0.08)
                h = min(room, rng.uniform(0.18, 0.34))
                y0 = -D / 2 + 0.04 + rng.uniform(0.0, D - 0.08 - d)
                mat = "BinBlue" if kind > 0.85 else "BinGray" if kind > 0.75 else rng.choice(("Carton", "Carton", "CartonDark"))
                b.box((x, y0, z + 0.02), (x + w, y0 + d, z + 0.02 + h), mat)
                x += w + 0.02


def server_rack(b, L, D, H, lod, rng):
    b.box((-L / 2, -D / 2 + 0.03, 0.0), (L / 2, D / 2, H), "RackBlack")
    for x0, x1 in spans(L, 0.6):
        # Its door's frame, the grille in it, a handle
        b.box((x0 + 0.004, -D / 2, 0.02), (x1 - 0.004, -D / 2 + 0.03, H - 0.02), "RackBlack")
        if lod:
            continue
        front_quad(b, x0 + 0.05, x1 - 0.05, 0.10, H - 0.12, -D / 2 - 0.001, "Grille")
        b.box((x1 - 0.045, -D / 2 - 0.008, H * 0.45), (x1 - 0.03, -D / 2, H * 0.55), "Handle")
        # Status lights behind the grille: columns of small glowing squares, some off
        for row in range(14):
            z = 0.18 + row * (H - 0.4) / 13
            for col in range(3):
                if rng.random() < 0.35:
                    continue
                x = x0 + 0.09 + col * 0.05
                mat = "LedGreen" if rng.random() < 0.7 else ("LedBlue" if rng.random() < 0.6 else "LedAmber")
                front_quad(b, x, x + 0.012, z, z + 0.012, -D / 2 - 0.002, mat)


def bunk(b, L, D, H, lod, rng):
    post = 0.045
    for x in (-L / 2 + post / 2, L / 2 - post / 2):
        for y in (-D / 2 + post / 2, D / 2 - post / 2):
            b.box((x - post / 2, y - post / 2, 0.0), (x + post / 2, y + post / 2, H), "Olive")
    for deck in (0.32, 1.22):
        # Its frame's rails, the mattress, the blanket, the pillow at +x
        b.box((-L / 2 + post, -D / 2, deck - 0.06), (L / 2 - post, -D / 2 + 0.03, deck), "Olive")
        b.box((-L / 2 + post, D / 2 - 0.03, deck - 0.06), (L / 2 - post, D / 2, deck), "Olive")
        b.box((-L / 2 + post, -D / 2 + 0.03, deck - 0.02), (L / 2 - post, D / 2 - 0.03, deck), "Steel")
        b.box((-L / 2 + post + 0.01, -D / 2 + 0.04, deck), (L / 2 - post - 0.01, D / 2 - 0.04, deck + 0.12), "Mattress")
        if lod:
            continue
        b.box((-L / 2 + post + 0.01, -D / 2 + 0.035, deck + 0.02), (L / 2 - 0.55, D / 2 - 0.035, deck + 0.135), "Blanket")
        b.box((L / 2 - 0.45, -D / 2 + 0.12, deck + 0.12), (L / 2 - post - 0.06, D / 2 - 0.12, deck + 0.2), "Sheet")
    # The ends' boards, the upper deck's rail, a ladder at the front near -x
    for x in (-L / 2, L / 2 - post):
        for z0, z1 in ((0.40, 0.62), (1.30, 1.55)):
            b.box((x, -D / 2 + post, z0), (x + post, D / 2 - post, z1), "Olive")
    b.box((-L / 2 + post, D / 2 - 0.03, H - 0.24), (L / 2 - post, D / 2, H - 0.2), "Olive")
    if lod:
        return
    lx = -L / 2 + 0.35
    for x in (lx, lx + 0.36):
        b.box((x - 0.015, -D / 2 - 0.0, 0.0), (x + 0.015, -D / 2 + 0.03, H - 0.25), "Olive")
    for z in (0.75, 1.0):
        b.box((lx, -D / 2 + 0.005, z - 0.015), (lx + 0.36, -D / 2 + 0.025, z + 0.015), "Olive")


def toilet(b, L, D, H, lod, rng):
    # The cistern's box at the back (on the wall), the bowl standing out from it, its seat and closed lid
    b.box((-L / 2 + 0.02, D / 2 - 0.16, 0.12), (L / 2 - 0.02, D / 2, H), "Ceramic")
    b.box((-0.08, D / 2 - 0.3, 0.12), (0.08, D / 2 - 0.16, 0.30), "Ceramic")
    cy = D / 2 - 0.36
    b.prism(ellipse(0.0, cy, 0.17, 0.21, 14), 0.20, H - 0.05, "Ceramic")
    b.prism(ellipse(0.0, cy, 0.18, 0.22, 14), H - 0.05, H - 0.035, "Seat")
    b.prism(ellipse(0.0, cy, 0.175, 0.215, 14), H - 0.035, H - 0.02, "Seat")
    b.box((-0.06, D / 2 - 0.12, H - 0.012), (0.06, D / 2 - 0.02, H), "Chrome")  # the flush plate's button


def partition(b, L, D, H, lod, rng):
    b.box((-L / 2, -D / 2, 0.15), (L / 2, D / 2, H), "Panel")
    for x in (-L / 2 + 0.06, L / 2 - 0.06):
        b.box((x - 0.02, -D / 2, 0.0), (x + 0.02, D / 2, 0.15), "Chrome")
    b.box((-L / 2, -D / 2, H - 0.03), (L / 2, D / 2, H), "Steel")


def bench(b, L, D, H, lod, rng):
    for i in range(3):
        y0 = -D / 2 + i * D / 3 + 0.01
        b.box((-L / 2, y0, H - 0.035), (L / 2, y0 + D / 3 - 0.02, H), "Wood")
    for x0, x1 in spans(L, 1.5) + [(L / 2, L / 2)]:
        x = min(max(x0, -L / 2 + 0.1), L / 2 - 0.1)
        b.box((x - 0.025, -D / 2 + 0.03, 0.0), (x + 0.025, D / 2 - 0.03, H - 0.035), "SteelDark")


def sofa(b, L, D, H, lod, rng):
    b.box((-L / 2 + 0.05, -D / 2 + 0.05, 0.0), (L / 2 - 0.05, D / 2 - 0.05, 0.06), "Plinth")
    b.box((-L / 2, -D / 2 + 0.02, 0.06), (L / 2, D / 2, 0.26), "Fabric")
    for x0, x1 in spans(L - 0.3, 0.9):
        b.box((x0 + 0.005, -D / 2, 0.26), (x1 - 0.005, D / 2 - 0.22, 0.38), "Fabric")
    b.box((-L / 2, D / 2 - 0.22, 0.26), (L / 2, D / 2, H), "Fabric")
    for x in (-L / 2, L / 2 - 0.15):
        b.box((x, -D / 2 + 0.02, 0.26), (x + 0.15, D / 2 - 0.22, H - 0.04), "Fabric")


TYPES = {
    "Desk": (desk, False), "Table": (table, False), "Counter": (counter, False), "KitchenCounter": (kitchen_counter, False),
    "Workbench": (workbench, False), "SinkCounter": (sink_counter, False), "Cupboard": (cupboard, True),
    "Locker": (locker, True), "Shelf": (shelf, True), "ServerRack": (server_rack, True), "Bunk": (bunk, True),
    "Toilet": (toilet, False), "Partition": (partition, False), "Bench": (bench, False), "Sofa": (sofa, False),
}


def make(name):
    """A model's objects from its name, <Type>_<L>x<D>x<H> (with its LOD1 for the busier types)"""
    match = re.fullmatch(r"([A-Za-z]+)_([0-9.]+)x([0-9.]+)x([0-9.]+)", name)
    if not match or match.group(1) not in TYPES:
        raise SystemExit(f"make_furniture: {name}: not <Type>_<length>x<depth>x<height> of {', '.join(TYPES)}")
    maker, detailed = TYPES[match.group(1)]
    L, D, H = (float(match.group(i)) for i in (2, 3, 4))
    objects = []
    for lod in ((0, 1) if detailed else (0,)):
        b = yard.Builder(name + (f"_LOD{lod}" if lod else ""))
        maker(b, L, D, H, lod, random.Random(name))
        objects.append(b.finish())
    # Its bounds must be its box's (the level builder checks it too)
    for obj in objects:
        lo = [min(v.co[a] for v in obj.data.vertices) for a in range(3)]
        hi = [max(v.co[a] for v in obj.data.vertices) for a in range(3)]
        if lo[0] < -L / 2 - 0.01 or hi[0] > L / 2 + 0.01 or lo[1] < -D / 2 - 0.01 or hi[1] > D / 2 + 0.01 or lo[2] < -0.01 or hi[2] > H + 0.01:
            raise SystemExit(f"make_furniture: {obj.name} out of its box: {lo} .. {hi}")
    return objects


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    level = argv[argv.index("--level") + 1] if "--level" in argv else os.path.join("Projects", "Outpost", "Levels", "Base.level.json")
    folder = os.path.abspath(argv[argv.index("--preview") + 1]) if "--preview" in argv else None
    only = argv[argv.index("--only") + 1] if "--only" in argv else None
    with open(os.path.join(ROOT, level) if not os.path.isabs(level) else level, encoding="utf-8") as f:
        data = json.load(f)
    names = sorted({os.path.splitext(c["Model"][len(FOLDER):])[0] for c in data.get("Cover", [])
                    if isinstance(c.get("Model"), str) and c["Model"].startswith(FOLDER)})
    bpy.ops.wm.read_factory_settings(use_empty=True)
    os.makedirs(OUTPUT, exist_ok=True)
    # This script's files no longer named go (of its types and sizes only: the folder has others, the canteen's)
    for old in os.listdir(OUTPUT):
        stem = old[:-len(".glb.meta")] if old.endswith(".glb.meta") else old[:-len(".glb")]
        ours = re.fullmatch(r"([A-Za-z]+)_[0-9.]+x[0-9.]+x[0-9.]+", stem)
        if old.endswith((".glb", ".glb.meta")) and ours and ours.group(1) in TYPES and stem not in names:
            os.remove(os.path.join(OUTPUT, old))
            print(f"make_furniture: removed {old}")
    shown = []
    for name in names:
        if only in (None, name):
            objects = make(name)
            yard.export(objects, name)
            shown += objects
    print(f"make_furniture: {len(names)} models of {len({n.split('_')[0] for n in names})} types")
    if folder:
        yard.preview(shown, folder)


main()
