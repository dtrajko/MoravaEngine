# Makes the base's yard props (the shooter's plan, the base's dressing, 3: the props; the user chose the yard first,
# 2026-12-08): the shipping containers, the army truck and the warehouse's pallet racks, in place of the level's boxes
# (the level builder's Cover: Kind Container, Vehicle, the warehouse's rack rows), low poly in flat colors as the
# canteen's furniture, in Blender without its window.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Models/make_yard_props.py -- [--only <Name>] [--preview <folder>]
#
# Writes Projects/Outpost/Assets/Models/Props/:
#   Container_<Color>.glb  6 x 2.5 x 2.6 m (Red, Blue, Green, Tan): a 20-foot box's steel frame (corner posts, rails,
#                          corner castings), corrugated sides, back and roof, double doors at +x with their lock bars
#   Army_Truck.glb         7 x 2.5 x 2.95 m, its front at +x: a cab behind a hood, six wheels, a cargo bed under a canvas
#   Warehouse_Rack.glb     19 x 1.6 x 4 m: seven bays of a pallet rack (frames, beams at two levels), pallets on the
#                          floor and on the beams with crates, cartons and wrapped loads, a steel deck on top (walked on:
#                          the warehouse's bridges and stairs reach it)
#
# Each with levels of detail (meshes named _LOD1, _LOD2: the engine draws them far off, from 12 and 30 times the model's
# radius): a container's LOD1 its frame and plain walls (240 triangles of its 2000), LOD2 a box; the truck's and the
# rack's LOD1 boxes (the props first cost the base's valley start 60 fps: a quarter million triangles drawn twice).
# Each stands on its origin, x along its length, y across, z up in Blender (the export turns it Y up: its length along
# the engine's x). The level builder places them at their boxes (Dressing's CoverModels, a Cover's Model), the box its
# Box collider, so each fits in its box. Everything is generated: edits by hand in Blender are lost.

import bpy
import bmesh
import math
import os
import random
import sys
from mathutils import Matrix, Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUTPUT = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "Props")

# Base color, metallic, roughness
COLORS = {
    # The containers' paints, and their frames' castings
    "Red": ((0.42, 0.08, 0.05, 1.0), 0.0, 0.6),
    "Blue": ((0.06, 0.17, 0.36, 1.0), 0.0, 0.6),
    "Green": ((0.10, 0.27, 0.15, 1.0), 0.0, 0.6),
    "Tan": ((0.52, 0.42, 0.27, 1.0), 0.0, 0.65),
    "Casting": ((0.10, 0.10, 0.10, 1.0), 0.3, 0.6),
    "Bar": ((0.55, 0.56, 0.55, 1.0), 0.6, 0.4),       # lock bars, handles: galvanized steel
    # The truck
    "Olive": ((0.20, 0.24, 0.13, 1.0), 0.0, 0.6),
    "Canvas": ((0.27, 0.29, 0.18, 1.0), 0.0, 0.9),
    "Tire": ((0.03, 0.03, 0.03, 1.0), 0.0, 0.85),
    "Glass": ((0.02, 0.03, 0.04, 1.0), 0.0, 0.1),
    "Grille": ((0.04, 0.04, 0.04, 1.0), 0.3, 0.5),
    "Headlight": ((0.85, 0.85, 0.8, 1.0), 0.0, 0.2),
    "TailLight": ((0.5, 0.03, 0.02, 1.0), 0.0, 0.3),
    "Chassis": ((0.05, 0.05, 0.05, 1.0), 0.3, 0.6),
    # The racks
    "RackBlue": ((0.07, 0.20, 0.50, 1.0), 0.0, 0.5),
    "RackOrange": ((0.85, 0.33, 0.04, 1.0), 0.0, 0.5),
    "Deck": ((0.38, 0.39, 0.40, 1.0), 0.7, 0.5),
    "Pallet": ((0.55, 0.42, 0.26, 1.0), 0.0, 0.8),
    "Crate": ((0.45, 0.32, 0.17, 1.0), 0.0, 0.75),
    "CrateEdge": ((0.32, 0.22, 0.11, 1.0), 0.0, 0.75),
    "Carton": ((0.58, 0.44, 0.27, 1.0), 0.0, 0.85),
    "Tape": ((0.68, 0.58, 0.40, 1.0), 0.0, 0.5),
    "Wrap": ((0.75, 0.77, 0.78, 1.0), 0.0, 0.3),
}
MATERIALS = {}


def material(name):
    if name in MATERIALS:
        return MATERIALS[name]
    color, metallic, roughness = COLORS[name]
    m = bpy.data.materials.new(f"MI_Yard_{name}")
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = color
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    m.diffuse_color = color
    MATERIALS[name] = m
    return m


class Builder:
    """One mesh: parts added with a material name each"""

    def __init__(self, name):
        self.name = name
        self.bm = bmesh.new()
        self.slots = []

    def slot(self, mat):
        if mat not in self.slots:
            self.slots.append(mat)
        return self.slots.index(mat)

    def paint(self, before, mat):
        index = self.slot(mat)
        for f in self.bm.faces:
            if f not in before:
                f.material_index = index

    def box(self, lo, hi, mat, bevel=0.0, segments=2):
        """A box from lo to hi (x, y, z), its edges bevelled by `bevel` meters"""
        lo, hi = Vector(lo), Vector(hi)
        before = set(self.bm.faces)
        verts = bmesh.ops.create_cube(self.bm, size=1.0)["verts"]
        bmesh.ops.scale(self.bm, vec=hi - lo, verts=verts)
        bmesh.ops.translate(self.bm, vec=(lo + hi) * 0.5, verts=verts)
        if bevel > 0.0:
            edges = list({e for v in verts for e in v.link_edges})
            bmesh.ops.bevel(self.bm, geom=edges, offset=bevel, segments=segments, affect="EDGES", profile=0.5)
        self.paint(before, mat)

    def bar(self, p0, p1, size, mat):
        """A square bar `size` across from p0 to p1 (any direction)"""
        p0, p1 = Vector(p0), Vector(p1)
        before = set(self.bm.faces)
        verts = bmesh.ops.create_cube(self.bm, size=1.0)["verts"]
        bmesh.ops.scale(self.bm, vec=Vector(((p1 - p0).length, size, size)), verts=verts)
        rotation = Vector((1.0, 0.0, 0.0)).rotation_difference((p1 - p0).normalized()).to_matrix()
        bmesh.ops.rotate(self.bm, cent=Vector(), matrix=rotation, verts=verts)
        bmesh.ops.translate(self.bm, vec=(p0 + p1) * 0.5, verts=verts)
        self.paint(before, mat)

    def cylinder(self, center, axis, radius, length, mat, segments=16):
        """A capped cylinder round `axis` ('x', 'y' or 'z') through center"""
        before = set(self.bm.faces)
        verts = bmesh.ops.create_cone(self.bm, cap_ends=True, segments=segments, radius1=radius, radius2=radius,
                                      depth=length)["verts"]
        if axis == "x":
            bmesh.ops.rotate(self.bm, cent=Vector(), matrix=Matrix.Rotation(math.pi / 2, 3, "Y"), verts=verts)
        elif axis == "y":
            bmesh.ops.rotate(self.bm, cent=Vector(), matrix=Matrix.Rotation(math.pi / 2, 3, "X"), verts=verts)
        bmesh.ops.translate(self.bm, vec=Vector(center), verts=verts)
        self.paint(before, mat)

    def finish(self):
        mesh = bpy.data.meshes.new(self.name)
        for mat in self.slots:
            mesh.materials.append(material(mat))
        bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.to_mesh(mesh)
        self.bm.free()
        for poly in mesh.polygons:
            poly.use_smooth = False
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        return obj


# ---------------------------------------------------------------------------------------------------------------------
# A 20-foot shipping container (6 x 2.5 x 2.6 m, as the level's boxes: the real one is 6.06 x 2.44 x 2.59)

def container(color, lod=0):
    """The container; lod 1: its frame, plain walls, the doors' lock bars; lod 2: a box"""
    if lod:
        return container_low(color, lod)
    b = Builder(f"Container_{color}")
    L, W, H = 6.0, 2.5, 2.6
    hx, hy = L / 2, W / 2
    post, rail_low, rail_top = 0.16, 0.16, 0.12
    # The frame: corner posts, the bottom and top rails all round, a casting at each corner
    for x in (-hx, hx - post):
        for y in (-hy, hy - post):
            b.box((x, y, 0.0), (x + post, y + post, H), color, bevel=0.01, segments=1)
    for y in (-hy, hy - post):
        b.box((-hx + post, y + 0.02, 0.0), (hx - post, y + post - 0.02, rail_low), color, bevel=0.01, segments=1)
        b.box((-hx + post, y + 0.02, H - rail_top), (hx - post, y + post - 0.02, H), color, bevel=0.01, segments=1)
    for x in (-hx, hx - post):
        b.box((x + 0.02, -hy + post, 0.0), (x + post - 0.02, hy - post, rail_low), color, bevel=0.01, segments=1)
        b.box((x + 0.02, -hy + post, H - rail_top), (x + post - 0.02, hy - post, H), color, bevel=0.01, segments=1)
    for x in (-hx, hx - 0.18):
        for y in (-hy, hy - 0.17):
            for z in (0.0, H - 0.12):
                b.box((x, y, z), (x + 0.18, y + 0.17, z + 0.12), "Casting", bevel=0.01, segments=1)

    # The sides: a panel set in, ribs standing out of it (a trapezoid's corrugation, as boxes)
    pitch, rib = 0.278, 0.14
    z0, z1 = rail_low, H - rail_top
    count = int((L - 2 * post) / pitch)
    start = -count * pitch / 2
    for side in (-1.0, 1.0):
        inner, outer = hy - 0.07, hy - 0.025
        b.box((-hx + post, min(side * inner, side * (inner - 0.02)), z0), (hx - post, max(side * inner, side * (inner - 0.02)), z1), color)
        for i in range(count):
            x = start + (i + 0.5) * pitch
            b.box((x - rib / 2, min(side * (inner - 0.01), side * outer), z0), (x + rib / 2, max(side * (inner - 0.01), side * outer), z1), color)  # (no bevels: a container has ~100 ribs)
    # The back (-x): the same, the ribs upright across it
    count_y = int((W - 2 * post) / pitch)
    start_y = -count_y * pitch / 2
    b.box((-hx + 0.05, -hy + post, z0), (-hx + 0.07, hy - post, z1), color)
    for i in range(count_y):
        y = start_y + (i + 0.5) * pitch
        b.box((-hx + 0.025, y - rib / 2, z0), (-hx + 0.06, y + rib / 2, z1), color)
    # The roof: a panel just under the top rails, low ribs across it
    b.box((-hx + post, -hy + post, H - 0.05), (hx - post, hy - post, H - 0.03), color)
    for i in range(int((L - 2 * post) / 0.45)):
        x = -hx + post + 0.225 + i * 0.45
        b.box((x - 0.08, -hy + post, H - 0.03), (x + 0.08, hy - post, H - 0.012), color)

    # The doors (+x): two leaves, each with low ribs upright, two lock bars with their brackets and a handle
    door_x = hx - 0.1  # (its bars and handles within the box)
    b.box((door_x - 0.02, -hy + post, z0), (door_x, hy - post, z1), color)
    b.box((door_x, -0.006, z0), (door_x + 0.015, 0.006, z1), "Casting")  # the seam between the leaves
    for leaf in (-1.0, 1.0):
        y_in, y_out = 0.01 * leaf, (hy - post) * leaf
        lo_y, hi_y = min(y_in, y_out), max(y_in, y_out)
        for i in range(4):
            y = lo_y + (hi_y - lo_y) * (i + 0.5) / 4
            b.box((door_x, y - 0.06, z0 + 0.1), (door_x + 0.012, y + 0.06, z1 - 0.1), color)
        for bar_y in (0.25 * leaf, 0.82 * leaf):
            b.box((door_x + 0.02, bar_y - 0.018, z0 + 0.05), (door_x + 0.056, bar_y + 0.018, z1 - 0.03), "Bar")
            for z in (z0 + 0.15, z1 - 0.12, 1.05):
                b.box((door_x + 0.012, bar_y - 0.04, z - 0.03), (door_x + 0.05, bar_y + 0.04, z + 0.03), "Bar")
            # the handle, from the bar towards the seam
            hy0, hy1 = sorted((bar_y, bar_y - 0.22 * leaf))
            b.box((door_x + 0.056, hy0, 1.18), (door_x + 0.08, hy1, 1.215), "Bar")
    return b.finish()


def container_low(color, lod):
    b = Builder(f"Container_{color}_LOD{lod}")
    L, W, H = 6.0, 2.5, 2.6
    hx, hy = L / 2, W / 2
    if lod >= 2:
        b.box((-hx, -hy, 0.0), (hx, hy, H), color)
        return b.finish()
    post = 0.16
    for x in (-hx, hx - post):
        for y in (-hy, hy - post):
            b.box((x, y, 0.0), (x + post, y + post, H), color)
    for y in (-hy, hy - post):
        for z0, z1 in ((0.0, 0.16), (H - 0.12, H)):
            b.box((-hx + post, y + 0.02, z0), (hx - post, y + post - 0.02, z1), color)
    for x in (-hx, hx - post):
        for z0, z1 in ((0.0, 0.16), (H - 0.12, H)):
            b.box((x + 0.02, -hy + post, z0), (x + post - 0.02, hy - post, z1), color)
    # the walls where the ribs' faces were, the roof, the doors
    b.box((-hx + post, -hy + 0.03, 0.16), (hx - post, hy - 0.03, H - 0.12), color)
    b.box((-hx + post, -hy + post, H - 0.12), (hx - post, hy - post, H - 0.02), color)
    b.box((-hx + 0.03, -hy + post, 0.16), (-hx + post, hy - post, H - 0.12), color)
    b.box((hx - post, -hy + post, 0.16), (hx - 0.1, hy - post, H - 0.12), color)
    for bar_y in (-0.82, -0.25, 0.25, 0.82):
        b.box((hx - 0.08, bar_y - 0.018, 0.21), (hx - 0.044, bar_y + 0.018, H - 0.15), "Bar")
    return b.finish()


# ---------------------------------------------------------------------------------------------------------------------
# An army cargo truck (7 x 2.5 m, 2.95 m high), its front at +x

def truck(lod=0):
    """The truck; lod 1: its wheels coarser, its cab, hood, bed and canvas as boxes"""
    if lod:
        return truck_low(lod)
    b = Builder("Army_Truck")
    R, tire_w = 0.55, 0.38
    # The wheels: one axle in front, two at the back; tires with their hubs
    for x in (2.35, -1.15, -2.45):
        for side in (-1.0, 1.0):
            y = side * (1.25 - tire_w / 2)
            b.cylinder((x, y, R), "y", R, tire_w, "Tire", segments=16)
            b.cylinder((x, y + side * (tire_w / 2), R), "y", 0.28, 0.03, "Olive", segments=12)
            b.cylinder((x, y + side * (tire_w / 2 + 0.02), R), "y", 0.09, 0.03, "Chassis", segments=8)
        b.box((x - 0.06, -0.85, R - 0.06), (x + 0.06, 0.85, R + 0.06), "Chassis")  # the axle
    # The chassis' rails, from the bumper to the back
    for y in (-0.5, 0.5):
        b.box((-3.4, y - 0.07, 0.72), (3.3, y + 0.07, 0.95), "Chassis")
    # (from -3.5 to 3.5: the level's shortest vehicle box is 7 m) The front: a bumper, the hood with its grille and headlights, fenders over the front wheels
    b.box((3.3, -1.15, 0.6), (3.5, 1.15, 0.85), "Olive", bevel=0.03)
    b.box((2.55, -0.82, 0.95), (3.38, 0.82, 1.75), "Olive", bevel=0.06)
    b.box((3.36, -0.62, 1.0), (3.41, 0.62, 1.6), "Grille")
    for i in range(6):
        z = 1.05 + i * 0.1
        b.box((3.40, -0.6, z), (3.43, 0.6, z + 0.03), "Olive")
    for side in (-1.0, 1.0):
        b.box((1.85, min(side * 0.85, side * 1.25), 0.95), (3.3, max(side * 0.85, side * 1.25), 1.25), "Olive", bevel=0.05)
        b.cylinder((3.32, side * 1.0, 1.32), "x", 0.11, 0.08, "Headlight", segments=12)
        b.box((3.2, side * 1.0 - 0.13, 1.25), (3.3, side * 1.0 + 0.13, 1.42), "Olive", bevel=0.02)
    # The cab: its box, the windshield in two panes, side windows, mirrors, a door line
    b.box((1.55, -1.18, 0.95), (2.6, 1.18, 2.6), "Olive", bevel=0.06)
    for side in (-1.0, 1.0):
        lo, hi = sorted((side * 0.06, side * 1.05))
        b.box((2.58, lo, 1.85), (2.63, hi, 2.45), "Glass")
        lo, hi = sorted((side * 1.16, side * 1.2))
        b.box((1.7, lo, 1.85), (2.4, hi, 2.42), "Glass")
        b.box((1.62, lo, 1.0), (1.66, hi, 1.8), "Chassis")  # the door's back edge
        lo, hi = sorted((side * 1.18, side * 1.42))
        b.box((2.45, lo, 2.0), (2.5, hi, 2.04), "Chassis")  # the mirror's arm
        lo, hi = sorted((side * 1.38, side * 1.45))
        b.box((2.42, lo, 1.8), (2.5, hi, 2.2), "Chassis")
        lo, hi = sorted((side * 1.18, side * 1.3))
        b.box((1.7, lo, 0.78), (2.2, hi, 0.84), "Chassis")  # the step under the door
    # The cargo bed: its floor, low side boards, the canvas over bows, the tailgate with its lights, a fuel tank
    b.box((-3.46, -1.24, 0.95), (1.45, 1.24, 1.12), "Olive")
    for side in (-1.0, 1.0):
        lo, hi = sorted((side * 1.18, side * 1.25))
        b.box((-3.46, lo, 1.12), (1.45, hi, 1.62), "Olive", bevel=0.015)
        for x in (-3.2, -2.2, -1.2, -0.2, 0.8):
            b.box((x - 0.04, lo - side * 0.01, 1.12), (x + 0.04, hi + side * 0.01, 1.62), "Olive")  # the boards' stakes
    b.box((1.38, -1.25, 1.12), (1.45, 1.25, 1.62), "Olive")
    b.box((-3.46, -1.25, 1.12), (-3.39, 1.25, 1.62), "Olive", bevel=0.015)
    b.box((-3.43, -1.22, 1.45), (1.43, 1.22, 2.95), "Canvas", bevel=0.28, segments=4)
    for x in (-2.7, -1.7, -0.7, 0.3):
        b.box((x - 0.035, -1.235, 1.6), (x + 0.035, 1.235, 2.96), "Canvas", bevel=0.03)  # the bows under it
    for side in (-1.0, 1.0):
        b.box((-3.5, side * 1.0 - 0.1, 0.98), (-3.46, side * 1.0 + 0.1, 1.08), "TailLight")
        lo, hi = sorted((side * 0.95, side * 1.2))
        b.box((-3.25, lo, 0.35), (-3.2, hi, 0.9), "Chassis")  # the mud flap
    b.cylinder((0.6, -0.95, 0.72), "x", 0.2, 0.9, "Olive", segments=12)
    return b.finish()


def truck_low(lod):
    b = Builder(f"Army_Truck_LOD{lod}")
    R, tire_w = 0.55, 0.38
    for x in (2.35, -1.15, -2.45):
        for side in (-1.0, 1.0):
            b.cylinder((x, side * (1.25 - tire_w / 2), R), "y", R, tire_w, "Tire", segments=8)
    for y in (-0.5, 0.5):
        b.box((-3.4, y - 0.07, 0.72), (3.3, y + 0.07, 0.95), "Chassis")
    b.box((3.3, -1.15, 0.6), (3.5, 1.15, 0.85), "Olive")
    b.box((2.55, -0.82, 0.95), (3.38, 0.82, 1.75), "Olive")
    b.box((3.38, -0.62, 1.0), (3.41, 0.62, 1.6), "Grille")
    for side in (-1.0, 1.0):
        b.box((1.85, min(side * 0.85, side * 1.25), 0.95), (3.3, max(side * 0.85, side * 1.25), 1.25), "Olive")
    b.box((1.55, -1.18, 0.95), (2.6, 1.18, 2.6), "Olive")
    b.box((2.6, -1.05, 1.85), (2.63, 1.05, 2.45), "Glass")
    b.box((1.7, -1.2, 1.85), (2.4, 1.2, 2.42), "Glass")
    b.box((-3.46, -1.25, 0.95), (1.45, 1.25, 1.62), "Olive")
    b.box((-3.43, -1.22, 1.62), (1.43, 1.22, 2.95), "Canvas")
    return b.finish()


# ---------------------------------------------------------------------------------------------------------------------
# A row of pallet racks (19 x 1.6 x 4 m): seven bays, a deck on top

RACK_L, RACK_D, RACK_H = 19.0, 1.6, 4.0
RACK_BAYS = 7
RACK_LEVELS = (0.0, 1.30, 2.62)  # where the loads stand: the floor, the beams' tops


def rack_loads():
    """The rack's loads, the same at every level of detail: (x, z, kind, its height, the cartons' missing ones). Two
    pallets a bay at each level, each with a crate, cartons, a wrapped load, nothing, or no pallet"""
    rng = random.Random(23)
    bay = RACK_L / RACK_BAYS
    loads = []
    for i in range(RACK_BAYS):
        for level, z in enumerate(RACK_LEVELS):
            for slot in range(2):
                x = -RACK_L / 2 + (i + 0.27 + 0.46 * slot) * bay
                kind = rng.choices(("crate", "cartons", "wrap", "empty", "none"), (3, 3, 2, 1, 1 if level else 2))[0]
                height, missing = 0.0, set()
                if kind == "crate":
                    height = rng.uniform(0.6, 0.95)
                elif kind == "cartons":
                    layers = rng.randint(2, 3)
                    height = layers * 0.3
                    missing = {k for k in range(6) if rng.random() < 0.3}
                elif kind == "wrap":
                    height = rng.uniform(0.7, 1.0)
                loads.append((x, z, kind, height, missing))
    return loads


def rack(lod=0):
    """The rack; lod 1: its posts, beams and deck, each pallet and load a box"""
    b = Builder("Warehouse_Rack" + (f"_LOD{lod}" if lod else ""))
    L, D, H = RACK_L, RACK_D, RACK_H
    bay = L / RACK_BAYS
    post = 0.08
    hy = D / 2
    # The frames: two posts each, braced across (rails and diagonals)
    for i in range(RACK_BAYS + 1):
        x = -L / 2 + i * bay
        x = min(max(x, -L / 2 + post / 2), L / 2 - post / 2)
        for y in (-hy + post / 2, hy - post / 2):
            b.box((x - post / 2, y - post / 2, 0.0), (x + post / 2, y + post / 2, H - 0.06), "RackBlue")
            if lod == 0:
                b.box((max(x - 0.07, -L / 2), max(y - 0.05, -hy), 0.0), (min(x + 0.07, L / 2), min(y + 0.05, hy), 0.01), "RackBlue")  # the base plate
        if lod == 0:
            zs = (0.15, 1.05, 1.95, 2.85, 3.7)
            for z in zs:
                b.bar((x, -hy + post, z), (x, hy - post, z), 0.035, "RackBlue")
            for k in range(len(zs) - 1):
                y0, y1 = (-hy + post, hy - post) if k % 2 == 0 else (hy - post, -hy + post)
                b.bar((x, y0, zs[k]), (x, y1, zs[k + 1]), 0.03, "RackBlue")
    # The beams: a pair at each level over every bay (one along the row)
    for z in RACK_LEVELS[1:]:
        for y in (-hy + 0.03, hy - 0.03):
            b.box((-L / 2 + post, y - 0.03, z - 0.12), (L / 2 - post, y + 0.03, z), "RackOrange", bevel=0.008 if lod == 0 else 0.0)
        if lod == 0:
            for i in range(RACK_BAYS):  # the pallets' cross bars
                for t in (0.3, 0.7):
                    x = -L / 2 + (i + t) * bay
                    b.box((x - 0.025, -hy + 0.06, z - 0.05), (x + 0.025, hy - 0.06, z), "RackBlue")
    # The deck on top (the warehouse's bridges lead onto it), with its beams' fascia
    b.box((-L / 2, -hy, H - 0.06), (L / 2, hy, H), "Deck")
    for y in (-hy, hy - 0.04):
        b.box((-L / 2, y, H - 0.2), (L / 2, y + 0.04, H - 0.06), "RackOrange")

    for x, z, kind, height, missing in rack_loads():
        if kind == "none":
            continue
        if lod:
            b.box((x - 0.5, -0.6, z), (x + 0.5, 0.6, z + 0.144), "Pallet")
            top = z + 0.144
            if kind == "crate":
                b.box((x - 0.47, -0.55, top), (x + 0.47, 0.55, top + height), "Crate")
            elif kind == "cartons":
                b.box((x - 0.49, -0.59, top), (x + 0.49, 0.59, top + height - 0.005), "Carton")
            elif kind == "wrap":
                b.box((x - 0.48, -0.58, top), (x + 0.48, 0.58, top + height), "Wrap")
            continue
        top = pallet(b, x, z)
        if kind == "crate":
            crate(b, (x - 0.47, -0.55, top), (x + 0.47, 0.55, top + height))
        elif kind == "cartons":
            cartons(b, x, top, round(height / 0.3), missing)
        elif kind == "wrap":
            b.box((x - 0.48, -0.58, top), (x + 0.48, 0.58, top + height), "Wrap", bevel=0.04)
    return b.finish()


def pallet(b, x, z):
    """A 1.0 x 1.2 m pallet (1.2 across the rack) standing at z: its top's height. Three bottom boards, three stringers
    across them (a block pallet's rows of blocks, as one), five top boards"""
    hx, hy = 0.5, 0.6
    for k in range(3):
        y = -hy + 0.05 + k * (2 * hy - 0.1) / 2
        b.box((x - hx, y - 0.05, z), (x + hx, y + 0.05, z + 0.022), "Pallet")
        b.box((x - hx + 0.02, y - 0.045, z + 0.022), (x + hx - 0.02, y + 0.045, z + 0.122), "Pallet")
    for k in range(5):
        xx = x - hx + 0.05 + k * (2 * hx - 0.1) / 4
        b.box((xx - 0.05, -hy, z + 0.122), (xx + 0.05, hy, z + 0.144), "Pallet")
    return z + 0.144


def crate(b, lo, hi):
    """A wooden crate: its box, battens round its edges"""
    b.box(lo, hi, "Crate")
    t = 0.03
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    for y in (y0 - 0.005, y1 - t + 0.005):
        b.box((x0 - 0.005, y, z0), (x0 + 0.07, y + t, z1), "CrateEdge")
        b.box((x1 - 0.07, y, z0), (x1 + 0.005, y + t, z1), "CrateEdge")
        b.box((x0, y, z1 - 0.07), (x1, y + t, z1 + 0.005), "CrateEdge")
        b.box((x0, y, z0), (x1, y + t, z0 + 0.07), "CrateEdge")
        b.bar((x0 + 0.05, y + t / 2, z0 + 0.05), (x1 - 0.05, y + t / 2, z1 - 0.05), 0.06, "CrateEdge")


def cartons(b, x, z, layers, missing):
    """Cartons stacked on a pallet: layers of six 0.48 x 0.38 boxes, the top layer without the missing ones"""
    h = 0.3
    for layer in range(layers):
        for i in range(2):
            for k in range(3):
                if layer == layers - 1 and i * 3 + k in missing:
                    continue
                cx = x - 0.25 + i * 0.5
                cy = -0.4 + k * 0.4
                lo = (cx - 0.24, cy - 0.19, z + layer * h)
                hi = (cx + 0.24, cy + 0.19, z + (layer + 1) * h - 0.005)
                b.box(lo, hi, "Carton")
                b.box((cx - 0.245, cy - 0.025, hi[2] - 0.002), (cx + 0.245, cy + 0.025, hi[2] + 0.002), "Tape")


def export(objects, name):
    """A model's file: its objects (level 0 first, then its _LOD1, _LOD2: the engine's levels of detail)"""
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        bpy.context.view_layer.objects.active = obj
        obj.select_set(True)
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project()
        bpy.ops.object.mode_set(mode="OBJECT")
        obj.select_set(False)
    for obj in objects:
        obj.select_set(True)
    path = os.path.join(OUTPUT, f"{name}.glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_yup=True, use_selection=True)
    lo = Vector([min(v.co[a] for o in objects for v in o.data.vertices) for a in range(3)])
    hi = Vector([max(v.co[a] for o in objects for v in o.data.vertices) for a in range(3)])
    triangles = ", ".join(str(sum(len(p.vertices) - 2 for p in o.data.polygons)) for o in objects)
    print(f"{name}: triangles by level {triangles}, "
          f"x {lo.x:.3f}..{hi.x:.3f}, y {lo.y:.3f}..{hi.y:.3f}, z {lo.z:.3f}..{hi.z:.3f} m; wrote {path}")


def preview(objects, folder):
    os.makedirs(folder, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.light = "STUDIO"
    scene.render.resolution_x = 900
    scene.render.resolution_y = 560
    camera = bpy.data.objects.new("C", bpy.data.cameras.new("C"))
    scene.collection.objects.link(camera)
    scene.camera = camera
    for obj in objects:
        for o in objects:
            o.hide_render = o != obj
        dims = obj.dimensions
        radius = max(dims.x, dims.y, dims.z)
        target = Vector((0, 0, dims.z * 0.4))
        location = target + Vector((1.1, -1.4, 0.7)).normalized() * radius * 1.25
        camera.location = location
        camera.rotation_euler = (target - location).to_track_quat("-Z", "Y").to_euler()
        camera.data.lens = 40
        scene.render.filepath = os.path.join(folder, f"{obj.name}.png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    folder = os.path.abspath(argv[argv.index("--preview") + 1]) if "--preview" in argv else None
    only = argv[argv.index("--only") + 1] if "--only" in argv else None
    bpy.ops.wm.read_factory_settings(use_empty=True)
    os.makedirs(OUTPUT, exist_ok=True)
    # Each model with its levels of detail
    makers = {f"Container_{c}": (lambda c=c: [container(c), container(c, 1), container(c, 2)])
              for c in ("Red", "Blue", "Green", "Tan")}
    makers["Army_Truck"] = lambda: [truck(), truck(1)]
    makers["Warehouse_Rack"] = lambda: [rack(), rack(1)]
    shown = []
    for name, make in makers.items():
        if only in (None, name):
            objects = make()
            export(objects, name)
            shown += objects
    if folder:
        preview(shown, folder)


main()
