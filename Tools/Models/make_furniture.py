# Makes the base's rooms' furniture and the yard's cover (the shooter's plan, the base's dressing: the rooms' furniture as models, after the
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
#   RadioSet     radio sets standing on a desk (its Bottom the desk's top): units with dials, meters and lit windows,
#                a handset, a speaker (Phase 10.2: the night's charge goes on them)
#   FuelTank     a tank lying on two saddles, a pump with its hose at its +x end, DIESEL on its front (Phase 10.2)
# The busier ones (Locker, Cupboard, Shelf, ServerRack, Bunk) have a level of detail 1 (_LOD1): their bodies only.
# The yard's cover, the same way from a Cover's Model under Assets/Models/Cover/ (the level's Barrier boxes, 2026-12-09):
#   Cargo        supply cargo: a stack in each 2.5 m of it, two tiers of crates on pallets, some loads under a strapped tarp
#   Sandbags     a sandbag wall: courses of bags on its front and back (every other one set off by half a bag), its ends
#                closed, a course across its top
# Both have a _LOD1 (a box a stack's tier, a box a course). Faces that lie over one another are at least 1 cm apart:
# closer, or in one plane, they flicker at a distance (the bunks' blankets did).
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
COVER_OUTPUT = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "Cover")
# The level's folders this script makes models for: each its output folder and its types (None: all but the cover's)
FOLDERS = {"Assets/Models/Furniture/": (OUTPUT, None), "Assets/Models/Cover/": (COVER_OUTPUT, ("Cargo", "Sandbags"))}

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
    # The yard's cover
    "Burlap": ((0.46, 0.40, 0.28, 1.0), 0.0, 0.95, 0.0),
    "BurlapDark": ((0.38, 0.33, 0.23, 1.0), 0.0, 0.95, 0.0),
    "BurlapLight": ((0.53, 0.47, 0.34, 1.0), 0.0, 0.95, 0.0),
    "Fill": ((0.12, 0.10, 0.08, 1.0), 0.0, 1.0, 0.0),
    "Crate": ((0.45, 0.32, 0.17, 1.0), 0.0, 0.75, 0.0),
    "CrateDark": ((0.36, 0.26, 0.14, 1.0), 0.0, 0.75, 0.0),
    "CrateEdge": ((0.30, 0.21, 0.11, 1.0), 0.0, 0.75, 0.0),
    "Pallet": ((0.55, 0.42, 0.26, 1.0), 0.0, 0.8, 0.0),
    "Tarp": ((0.22, 0.26, 0.16, 1.0), 0.0, 0.9, 0.0),
    "Strap": ((0.60, 0.42, 0.06, 1.0), 0.0, 0.6, 0.0),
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
        # Its frame's rails, the mattress, the blanket, the pillow at +x. Faces that lie over one another are 1-1.5 cm apart:
        # closer (or in one plane) they flicker against each other at a distance (z-fighting)
        b.box((-L / 2 + post, -D / 2, deck - 0.06), (L / 2 - post, -D / 2 + 0.03, deck), "Olive")
        b.box((-L / 2 + post, D / 2 - 0.03, deck - 0.06), (L / 2 - post, D / 2, deck), "Olive")
        b.box((-L / 2 + post, -D / 2 + 0.03, deck - 0.02), (L / 2 - post, D / 2 - 0.03, deck), "Steel")
        b.box((-L / 2 + post + 0.01, -D / 2 + 0.04, deck), (L / 2 - post - 0.01, D / 2 - 0.04, deck + 0.12), "Mattress")
        if lod:
            continue
        b.box((-L / 2 + post + 0.025, -D / 2 + 0.025, deck + 0.03), (L / 2 - 0.55, D / 2 - 0.025, deck + 0.14), "Blanket")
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
        b.box((x - 0.015, -D / 2 - 0.01, 0.0), (x + 0.015, -D / 2 + 0.02, H - 0.25), "Olive")  # 1 cm in front of the rails
    for z in (0.75, 1.0):
        b.box((lx, -D / 2 - 0.005, z - 0.015), (lx + 0.36, -D / 2 + 0.015, z + 0.015), "Olive")


def toilet(b, L, D, H, lod, rng):
    # The cistern's box at the back (on the wall), the bowl standing out from it, its seat and closed lid. Drawn for a
    # 0.4 x 0.6 x 0.45 m toilet, scaled by k to the size the level names (2026-12-10: the toilets 50% larger, 0.6 x 0.9 x
    # 0.675). The flush plate's button stands on the cistern's top (their tops in one plane flickered), the lid on two
    # millimeters' bumpers over the seat.
    k = min(L / 0.4, D / 0.6, H / 0.45)
    top = H - 0.006
    b.box((-L / 2 + 0.02 * k, D / 2 - 0.16 * k, 0.12 * k), (L / 2 - 0.02 * k, D / 2, top), "Ceramic")
    b.box((-0.08 * k, D / 2 - 0.3 * k, 0.12 * k), (0.08 * k, D / 2 - 0.16 * k, 0.30 * k), "Ceramic")
    cy = D / 2 - 0.36 * k
    b.prism(ellipse(0.0, cy, 0.17 * k, 0.21 * k, 14), 0.20 * k, H - 0.05 * k, "Ceramic")
    b.prism(ellipse(0.0, cy, 0.18 * k, 0.22 * k, 14), H - 0.05 * k, H - 0.035 * k, "Seat")
    b.prism(ellipse(0.0, cy, 0.175 * k, 0.215 * k, 14), H - 0.035 * k + 0.002, H - 0.02 * k, "Seat")
    b.box((-0.06 * k, D / 2 - 0.12 * k, top - 0.01), (0.06 * k, D / 2 - 0.02 * k, H), "Chrome")  # the flush plate's button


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


# ---------------------------------------------------------------------------------------------------------------------
# The yard's cover (the level's Barrier boxes with a Model under Assets/Models/Cover/): what a guard hides behind


def sandbag(b, x0, x1, y0, y1, z0, z1, mat):
    """One sandbag lying along x from x0 to x1 (along y when it is longer that way): a prism of a chamfered cross
    section, its corners cut by 30% of its height (28 triangles)"""
    along_x = (x1 - x0) >= (y1 - y0)
    c = 0.3 * (z1 - z0)
    if along_x:
        u0, u1, s0, s1 = y0, y1, x0, x1
    else:
        u0, u1, s0, s1 = x0, x1, y0, y1
    ring = [(u0 + c, z0), (u1 - c, z0), (u1, z0 + c), (u1, z1 - c), (u1 - c, z1), (u0 + c, z1), (u0, z1 - c), (u0, z0 + c)]
    before = set(b.bm.faces)
    ends = []
    for s in (s0, s1):
        ends.append([b.bm.verts.new((s, u, z) if along_x else (u, s, z)) for u, z in ring])
    b.bm.faces.new(list(reversed(ends[0])))
    b.bm.faces.new(ends[1])
    for i in range(len(ring)):
        j = (i + 1) % len(ring)
        b.bm.faces.new((ends[0][i], ends[0][j], ends[1][j], ends[1][i]))
    b.paint(before, mat)


def sandbags(b, L, D, H, lod, rng):
    """A sandbag wall: courses of bags along its front and back, every other course set off by half a bag, a course
    of bags across its top; the fill between (hidden) dark. Level 1: a box a course"""
    courses = max(1, round(H / 0.16))
    h = H / courses
    if lod:
        for k in range(courses):
            inset = 0.02 if k % 2 else 0.0
            b.box((-L / 2 + inset, -D / 2 + inset, k * h), (L / 2 - inset, D / 2 - inset, (k + 1) * h), "Burlap")
        return
    bag, width, seam = 0.55, 0.32, 0.006
    b.box((-L / 2 + 0.05, -D / 2 + width - 0.04, 0.0), (L / 2 - 0.05, D / 2 - width + 0.04, H - h - 0.01), "Fill")
    for k in range(courses - 1):
        z0, z1 = k * h, (k + 1) * h
        n = max(1, round(L / bag))
        step = L / n
        edges = [-L / 2 + i * step for i in range(n + 1)]
        if k % 2:
            edges = [-L / 2] + [e + step / 2 for e in edges[:-1]] + [L / 2]
        tone = ("Burlap", "BurlapDark", "Burlap", "BurlapLight")
        for i in range(len(edges) - 1):
            for y0, y1 in ((-D / 2, -D / 2 + width), (D / 2 - width, D / 2)):
                sandbag(b, edges[i] + seam, edges[i + 1] - seam, y0, y1, z0, z1, tone[rng.randrange(len(tone))])
        # The wall's ends closed: a bag across between the front's and the back's, 1 cm in from their ends
        for x in (-L / 2 + seam + 0.01, L / 2 - width - 0.01):
            sandbag(b, x, x + width - seam, -D / 2 + width + seam, D / 2 - width - seam, z0, z1, tone[rng.randrange(len(tone))])
    # The top course: bags across
    n = max(1, round(L / (width + 0.02)))
    step = L / n
    for i in range(n):
        x0 = -L / 2 + i * step
        sandbag(b, x0 + seam, x0 + step - seam, -D / 2 + 0.01, D / 2 - 0.01, H - h, H, ("Burlap", "BurlapDark", "BurlapLight")[rng.randrange(3)])


def cargo_crate(b, lo, hi, mat):
    """A wooden crate: its box, battens up its corners and round its top and bottom (1 cm proud of its faces)"""
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    b.box(lo, hi, mat)
    t, p = 0.08, 0.01
    for x in (x0 - p, x1 - t + p):
        for y in (y0 - p, y1 - t + p):
            b.box((x, y, z0), (x + t, y + t, z1 + p), "CrateEdge")
    for za, zb in ((z0, z0 + t), (z1 - t, z1 + p)):
        for y in (y0 - p, y1 - p):
            b.box((x0 - p + t, y, za), (x1 + p - t, y + p, zb), "CrateEdge")  # along x, on the front and back
        for x in (x0 - p, x1 - p):
            b.box((x, y0 - p + t, za), (x + p, y1 + p - t, zb), "CrateEdge")  # along y, on the ends


def cargo_pallet(b, x0, x1, y0, y1, z):
    """A pallet under a stack: three runners, its top's boards; returns its top's height"""
    for k in range(3):
        y = y0 + 0.06 + k * (y1 - y0 - 0.12) / 2
        b.box((x0 + 0.02, y - 0.05, z), (x1 - 0.02, y + 0.05, z + 0.11), "Pallet")
    boards = max(3, round((x1 - x0) / 0.25))
    for k in range(boards):
        xx = x0 + 0.05 + k * (x1 - x0 - 0.1) / (boards - 1)
        b.box((xx - 0.05, y0, z + 0.11), (xx + 0.05, y1, z + 0.135), "Pallet")
    return z + 0.135


def cargo(b, L, D, H, lod, rng):
    """Supply cargo stacked in the yard: a stack in each 2.5 m cell, two tiers of crates on pallets; some tops a load
    under a tarp, strapped. It fills its box (its collider) all round. Level 1: a box a stack's tier"""
    nx, ny = max(1, round(L / 2.5)), max(1, round(D / 2.5))
    cw, cd, gap = L / nx, D / ny, 0.06
    tier = H / 2
    for i in range(nx):
        for j in range(ny):
            x0, x1 = -L / 2 + i * cw + gap / 2, -L / 2 + (i + 1) * cw - gap / 2
            y0, y1 = -D / 2 + j * cd + gap / 2, -D / 2 + (j + 1) * cd - gap / 2
            top_kind = rng.choice(("crate", "crates", "tarp", "crate"))
            low = 0.0 if top_kind == "crate" else rng.uniform(0.05, 0.15)  # (its box, the collider, is a little higher there)
            if lod:
                b.box((x0, y0, 0.0), (x1, y1, tier), "Crate")
                b.box((x0 + 0.03, y0 + 0.03, tier), (x1 - 0.03, y1 - 0.03, H - low), "Tarp" if top_kind == "tarp" else "CrateDark")
                continue
            for t in range(2):
                z = cargo_pallet(b, x0, x1, y0, y1, t * tier)
                top = (t + 1) * tier - (low if t == 1 else 0.0) - 0.012
                inset = 0.012
                if t == 1 and top_kind == "tarp":
                    # A load under a tarp, two straps over it (1 cm proud)
                    b.box((x0 + inset, y0 + inset, z), (x1 - inset, y1 - inset, top), "Tarp")
                    for f in (0.3, 0.7):
                        ys = y0 + f * (y1 - y0)
                        b.box((x0, ys - 0.025, z + 0.05), (x1, ys + 0.025, top + 0.01), "Strap")
                elif t == 1 and top_kind == "crates":
                    middle = x0 + (x1 - x0) * rng.uniform(0.45, 0.55)
                    cargo_crate(b, (x0 + inset, y0 + inset, z), (middle - 0.02, y1 - inset, top), "CrateDark")
                    cargo_crate(b, (middle + 0.02, y0 + inset, z), (x1 - inset, y1 - inset, top - rng.uniform(0.1, 0.25)), "Crate")
                else:
                    cargo_crate(b, (x0 + inset, y0 + inset, z), (x1 - inset, y1 - inset, top), "Crate" if (i + j + t) % 2 else "CrateDark")


def radio_set(b, L, D, H, lod, rng):
    """The radio room's sets on its desk (Phase 10.2, the night's charge goes on them): three units side by side, a
    taller one in the middle with a smaller one on top, their faces dials, meters and a lit frequency window; a handset
    lying at the -x end, a speaker at the +x end"""
    hand = 0.28                                   # the handset's place at the -x end
    units = [(-L / 2 + hand, -L / 2 + hand + (L - hand - 0.3) * 0.38, 0.0, H * 0.48),
             (-L / 2 + hand + (L - hand - 0.3) * 0.38 + 0.01, L / 2 - 0.3 - (L - hand - 0.3) * 0.2, 0.0, H * 0.62),
             (-L / 2 + hand + (L - hand - 0.3) * 0.38 + 0.01, L / 2 - 0.3 - (L - hand - 0.3) * 0.2, H * 0.62 + 0.01, H),
             (L / 2 - 0.3 - (L - hand - 0.3) * 0.2 + 0.01, L / 2 - 0.31, 0.0, H * 0.4)]
    y0 = -D / 2 + 0.03
    for i, (x0, x1, z0, z1) in enumerate(units):
        b.box((x0, y0, z0), (x1, D / 2, z1), "SteelDark" if i % 2 else "Olive", bevel=0.006)
        b.box((x0 + 0.01, y0 - 0.008, z0 + 0.01), (x1 - 0.01, y0, z1 - 0.01), "RackBlack")  # its face plate
        # Its face: a lit frequency window, a row of knobs, a meter or two
        front = y0 - 0.008
        w = x1 - x0
        front_quad(b, x0 + 0.05, x0 + 0.05 + min(0.22, w * 0.4), z1 - 0.09, z1 - 0.045, front - 0.001,
                   "LedGreen" if i != 2 else "LedAmber")
        knobs = max(2, int((w - 0.1) / 0.09))
        for k in range(knobs):
            x = x0 + 0.06 + k * (w - 0.12) / max(1, knobs - 1)
            b.cylinder((x, front - 0.012, z0 + 0.05 + (z1 - z0) * 0.15), "y", 0.018, 0.024, "Handle", segments=10)
        if z1 - z0 > 0.2:
            for k in range(2 if w > 0.5 else 1):
                x = x1 - 0.08 - k * 0.14
                b.box((x - 0.05, front - 0.004, z0 + (z1 - z0) * 0.45), (x + 0.05, front, z0 + (z1 - z0) * 0.45 + 0.07),
                      "Laminate")
    # The handset lying on the desk at the -x end, its curly cord a bar to the first unit
    b.box((-L / 2 + 0.04, -0.09, 0.0), (-L / 2 + 0.09, 0.13, 0.045), "RackBlack", bevel=0.01)
    b.bar((-L / 2 + 0.07, 0.11, 0.02), (-L / 2 + hand, 0.12, 0.06), 0.012, "Plinth")
    # The speaker at the +x end: a box, its grille facing the room
    b.box((L / 2 - 0.29, -D / 2 + 0.06, 0.0), (L / 2, D / 2 - 0.08, 0.26), "SteelDark", bevel=0.008)
    front_quad(b, L / 2 - 0.26, L / 2 - 0.03, 0.03, 0.23, -D / 2 + 0.059, "Grille")


def fuel_tank(b, L, D, H, lod, rng):
    """The motor pool's fuel (Phase 10.2, the night's charge goes on it): an olive tank lying along x on two steel
    saddles, a pump at its +x end with its hose hung on it, a filler and a vent on top, DIESEL on its front"""
    pump = 0.45                                    # the pump's place at the +x end
    r = min(D / 2 - 0.05, (H - 0.3) / 2)
    cz = H - r - 0.12                              # its axis (the filler on top)
    x0, x1 = -L / 2, L / 2 - pump - 0.05
    b.cylinder(((x0 + x1) / 2, 0.0, cz), "x", r, x1 - x0, "Olive", segments=20)
    for x in (x0 + 0.08, x1 - 0.08):               # its ends' rims
        b.cylinder((x, 0.0, cz), "x", r + 0.015, 0.05, "SteelDark", segments=20)
    for x in (x0 + (x1 - x0) * 0.2, x0 + (x1 - x0) * 0.8):  # the saddles
        b.box((x - 0.09, -r * 0.8, 0.0), (x + 0.09, r * 0.8, cz - r * 0.55), "Steel")
        b.box((x - 0.12, -r * 0.9, 0.0), (x + 0.12, r * 0.9, 0.05), "Steel")
    # The filler (a cap on a neck) and the vent pipe on top
    top = cz + r
    b.cylinder((x0 + (x1 - x0) * 0.35, 0.0, top + 0.04), "z", 0.09, 0.12, "SteelDark", segments=12)
    b.cylinder((x0 + (x1 - x0) * 0.35, 0.0, top + 0.105), "z", 0.11, 0.03, "Strap", segments=12)
    b.cylinder((x0 + (x1 - x0) * 0.7, 0.0, top + 0.05), "z", 0.025, 0.14, "Steel", segments=8)
    # A yellow band round it, and DIESEL on its front (a little off the curve)
    b.cylinder((x0 + (x1 - x0) * 0.12, 0.0, cz), "x", r + 0.005, 0.08, "Strap", segments=20)
    b.letter("DIESEL", min(0.22, r * 0.35), ((x0 + x1) / 2, -r - 0.015, cz), (1.0, 0.0, 0.0), (0.0, 0.0, 1.0), "Sheet")
    # The pump at the +x end: a cabinet, its meter, its hose round a hook, the nozzle hung on it
    px0 = L / 2 - pump
    b.box((px0, -0.3, 0.0), (L / 2, 0.3, min(H, 1.35)), "Laminate", bevel=0.01)
    b.box((px0 + 0.05, -0.3 - 0.006, 0.95), (L / 2 - 0.05, -0.3, 1.2), "RackBlack")
    front_quad(b, px0 + 0.09, L / 2 - 0.09, 1.04, 1.12, -0.3 - 0.007, "LedAmber")
    b.bar((x1, 0.0, cz), (px0, 0.0, cz), 0.05, "SteelDark")           # the pipe to the pump
    b.cylinder((px0 + pump / 2, -0.3 - 0.06, 0.75), "y", 0.13, 0.04, "Plinth", segments=14)   # the hose's coil
    b.box((px0 + pump / 2 - 0.03, -0.3 - 0.1, 0.55), (px0 + pump / 2 + 0.03, -0.3 - 0.02, 0.68), "SteelDark")  # nozzle


TYPES = {
    "Desk": (desk, False), "Table": (table, False), "Counter": (counter, False), "KitchenCounter": (kitchen_counter, False),
    "Workbench": (workbench, False), "SinkCounter": (sink_counter, False), "Cupboard": (cupboard, True),
    "Locker": (locker, True), "Shelf": (shelf, True), "ServerRack": (server_rack, True), "Bunk": (bunk, True),
    "Toilet": (toilet, False), "Partition": (partition, False), "Bench": (bench, False), "Sofa": (sofa, False),
    "RadioSet": (radio_set, False), "FuelTank": (fuel_tank, False),
}
# The yard's cover, in its own folder (FOLDERS)
COVER_TYPES = {"Cargo": (cargo, True), "Sandbags": (sandbags, True)}
TYPES.update(COVER_TYPES)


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
    bpy.ops.wm.read_factory_settings(use_empty=True)
    shown = []
    for prefix, (output, types) in FOLDERS.items():
        types = types or [t for t in TYPES if t not in COVER_TYPES]
        names = sorted({os.path.splitext(c["Model"][len(prefix):])[0] for c in data.get("Cover", [])
                        if isinstance(c.get("Model"), str) and c["Model"].startswith(prefix)})
        for name in names:
            if name.split("_")[0] not in types:
                raise SystemExit(f"make_furniture: {prefix}{name}: not one of {', '.join(types)}")
        os.makedirs(output, exist_ok=True)
        # This script's files no longer named go (of its types and sizes only: the folder has others, the canteen's)
        for old in os.listdir(output):
            stem = old[:-len(".glb.meta")] if old.endswith(".glb.meta") else old[:-len(".glb")]
            ours = re.fullmatch(r"([A-Za-z]+)_[0-9.]+x[0-9.]+x[0-9.]+", stem)
            if old.endswith((".glb", ".glb.meta")) and ours and ours.group(1) in types and stem not in names:
                os.remove(os.path.join(output, old))
                print(f"make_furniture: removed {old}")
        yard.OUTPUT = output
        for name in names:
            if only in (None, name):
                objects = make(name)
                yard.export(objects, name)
                shown += objects
        print(f"make_furniture: {prefix}: {len(names)} models of {len({n.split('_')[0] for n in names})} types")
    if folder:
        yard.preview(shown, folder)

main()
