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
#   Warehouse_Roof.glb     the warehouse hall's steel trusses and purlins under its roof
#   Warehouse_Floor.glb    the paint on its floor: lanes, arrows, a crossing, a keep-clear hatching, the aisles' lines
#   Warehouse_RackSigns.glb  the rack rows' numbers (1 to 3 from the south door) on red plates at their ends
#                          (these three in the level's coordinates round the hall's middle: HALL below)
#   East_Gate.glb          11.96 x 0.12 x 2.9 m: the east gate closed, two steel leaves (Phase 10.2: BaseNight's, the
#                          night mission shuts it), NO ENTRY on its front (-y)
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
    # The warehouse's hall: its roof's steel, the paint on its floor, the racks' numbers
    "Steel": ((0.11, 0.12, 0.13, 1.0), 0.5, 0.5),
    "LaneYellow": ((0.85, 0.60, 0.04, 1.0), 0.0, 0.55),
    "LaneWhite": ((0.80, 0.80, 0.78, 1.0), 0.0, 0.55),
    "SignRed": ((0.62, 0.03, 0.02, 1.0), 0.0, 0.6),
    "SignWhite": ((0.90, 0.90, 0.88, 1.0), 0.0, 0.6),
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

    def prism(self, points, z0, z1, mat):
        """An upright prism: the polygon `points` ((x, y), counterclockwise) from z0 to z1"""
        before = set(self.bm.faces)
        bottom = [self.bm.verts.new((x, y, z0)) for x, y in points]
        top = [self.bm.verts.new((x, y, z1)) for x, y in points]
        self.bm.faces.new(list(reversed(bottom)))
        self.bm.faces.new(top)
        n = len(points)
        for i in range(n):
            j = (i + 1) % n
            self.bm.faces.new((bottom[i], bottom[j], top[j], top[i]))
        self.paint(before, mat)

    def letter(self, text, height, center, right, up, mat):
        """Text in Blender's own font, its capitals `height` tall, centered on `center`, read along `right`, its tops to
        `up` (its face to right x up), 5 mm thick"""
        curve = bpy.data.curves.new("T", type="FONT")
        curve.body = text
        curve.size = height / 0.7  # (the font's capitals are about 0.7 of its size)
        curve.extrude = 0.0025
        curve.resolution_u = 3
        obj = bpy.data.objects.new("T", curve)
        bpy.context.scene.collection.objects.link(obj)
        mesh = bpy.data.meshes.new_from_object(obj)
        bpy.data.objects.remove(obj)
        bpy.data.curves.remove(curve)
        xs, ys = [v.co.x for v in mesh.vertices], [v.co.y for v in mesh.vertices]
        middle = Vector(((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, 0.0))
        right, up = Vector(right).normalized(), Vector(up).normalized()
        out = right.cross(up)
        basis = Matrix((right, up, out)).transposed().to_4x4()
        mesh.transform(Matrix.Translation(Vector(center) + out * 0.0025) @ basis @ Matrix.Translation(-middle))
        before = set(self.bm.faces)
        self.bm.from_mesh(mesh)
        bpy.data.meshes.remove(mesh)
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

TRUCK_AXLES = (2.35, -1.15, -2.45)
TRUCK_BODY = 1.15  # the bodywork's underside: 5 cm over the tires' tops

def truck(lod=0):
    """The truck; lod 1: its wheels coarser, its cab, hood, bed and canvas as boxes. Nothing over a tire comes nearer
    it than 5 cm (the tires went into the cab, the fenders and the bed, flickering: the user, 2026-12-09): the tires'
    tops at 1.1 m, the cab, hood, fenders and bed from 1.15 m up, the frame's rails between the wheels"""
    if lod:
        return truck_low(lod)
    b = Builder("Army_Truck")
    R, tire_w = 0.55, 0.38
    up = TRUCK_BODY  # the cab's, the hood's, the fenders' and the bed's underside
    # The wheels: one axle in front, two at the back; tires with their hubs
    for x in TRUCK_AXLES:
        for side in (-1.0, 1.0):
            y = side * (1.25 - tire_w / 2)
            b.cylinder((x, y, R), "y", R, tire_w, "Tire", segments=16)
            b.cylinder((x, y + side * (tire_w / 2), R), "y", 0.28, 0.03, "Olive", segments=12)
            b.cylinder((x, y + side * (tire_w / 2 + 0.02), R), "y", 0.09, 0.03, "Chassis", segments=8)
        b.box((x - 0.06, -0.85, R - 0.06), (x + 0.06, 0.85, R + 0.06), "Chassis")  # the axle
    # The chassis' rails, from the bumper to the back (inside the tires), the cab's and the bed's mounts on them
    for y in (-0.5, 0.5):
        b.box((-3.4, y - 0.07, 0.72), (3.3, y + 0.07, 0.95), "Chassis")
    b.box((-3.3, -0.65, 0.95), (3.3, 0.65, up), "Chassis")
    # (from -3.5 to 3.5: the level's shortest vehicle box is 7 m) The front: a bumper, the hood with its grille and headlights, fenders over the front wheels
    b.box((3.3, -1.15, 0.6), (3.5, 1.15, 0.85), "Olive", bevel=0.03)
    b.box((2.6, -0.82, up), (3.38, 0.82, 1.8), "Olive", bevel=0.06)
    b.box((3.36, -0.62, up + 0.05), (3.41, 0.62, 1.65), "Grille")
    for i in range(6):
        z = up + 0.1 + i * 0.09
        b.box((3.40, -0.6, z), (3.43, 0.6, z + 0.03), "Olive")
    for side in (-1.0, 1.0):
        b.box((2.6, min(side * 0.85, side * 1.25), up), (3.3, max(side * 0.85, side * 1.25), up + 0.25), "Olive", bevel=0.05)  # (in front of the cab)
        b.cylinder((3.32, side * 1.0, up + 0.38), "x", 0.11, 0.08, "Headlight", segments=12)
        b.box((3.2, side * 1.0 - 0.13, up + 0.25), (3.3, side * 1.0 + 0.13, up + 0.5), "Olive", bevel=0.02)
    # The cab: its box, the windshield in two panes, side windows, mirrors, a door line
    b.box((1.55, -1.18, up), (2.6, 1.18, 2.6), "Olive", bevel=0.06)
    for side in (-1.0, 1.0):
        lo, hi = sorted((side * 0.06, side * 1.05))
        b.box((2.58, lo, 1.9), (2.63, hi, 2.45), "Glass")
        lo, hi = sorted((side * 1.16, side * 1.2))
        b.box((1.7, lo, 1.9), (2.4, hi, 2.42), "Glass")
        b.box((1.62, lo, up + 0.05), (1.66, hi, 1.85), "Chassis")  # the door's back edge
        lo, hi = sorted((side * 1.18, side * 1.42))
        b.box((2.45, lo, 2.0), (2.5, hi, 2.04), "Chassis")  # the mirror's arm
        lo, hi = sorted((side * 1.38, side * 1.45))
        b.box((2.42, lo, 1.8), (2.5, hi, 2.2), "Chassis")
        lo, hi = sorted((side * 1.0, side * 1.3))
        b.box((1.56, lo, 0.8), (1.72, hi, 0.86), "Chassis")  # the step, behind the front wheel
        lo, hi = sorted((side * 1.08, side * 1.12))
        b.box((1.6, lo, 0.86), (1.66, hi, up), "Chassis")  # its hanger, up to the cab
    # The cargo bed: its floor, low side boards, the canvas over bows, the tailgate with its lights, a fuel tank
    bed0 = up
    bed1 = up + 0.17
    b.box((-3.46, -1.24, bed0), (1.45, 1.24, bed1), "Olive")
    for side in (-1.0, 1.0):
        lo, hi = sorted((side * 1.18, side * 1.25))
        b.box((-3.46, lo, bed1), (1.45, hi, bed1 + 0.5), "Olive", bevel=0.015)
        for x in (-3.2, -2.2, -1.2, -0.2, 0.8):
            b.box((x - 0.04, lo - side * 0.01, bed1), (x + 0.04, hi + side * 0.01, bed1 + 0.5), "Olive")  # the boards' stakes
    b.box((1.38, -1.25, bed1), (1.45, 1.25, bed1 + 0.5), "Olive")
    b.box((-3.46, -1.25, bed1), (-3.39, 1.25, bed1 + 0.5), "Olive", bevel=0.015)
    b.box((-3.43, -1.22, bed1 + 0.33), (1.43, 1.22, 2.95), "Canvas", bevel=0.28, segments=4)
    for x in (-2.7, -1.7, -0.7, 0.3):
        b.box((x - 0.035, -1.235, bed1 + 0.48), (x + 0.035, 1.235, 2.96), "Canvas", bevel=0.03)  # the bows under it
    for side in (-1.0, 1.0):
        b.box((-3.5, side * 1.0 - 0.1, bed0 + 0.03), (-3.46, side * 1.0 + 0.1, bed1 - 0.03), "TailLight")
        lo, hi = sorted((side * 0.95, side * 1.2))
        b.box((-3.25, lo, 0.35), (-3.2, hi, bed0), "Chassis")  # the mud flap
    b.cylinder((0.6, -0.95, 0.72), "x", 0.2, 0.9, "Olive", segments=12)
    return b.finish()


def truck_low(lod):
    b = Builder(f"Army_Truck_LOD{lod}")
    R, tire_w = 0.55, 0.38
    up = TRUCK_BODY
    for x in TRUCK_AXLES:
        for side in (-1.0, 1.0):
            b.cylinder((x, side * (1.25 - tire_w / 2), R), "y", R, tire_w, "Tire", segments=8)
    for y in (-0.5, 0.5):
        b.box((-3.4, y - 0.07, 0.72), (3.3, y + 0.07, 0.95), "Chassis")
    b.box((-3.3, -0.65, 0.95), (3.3, 0.65, up), "Chassis")
    b.box((3.3, -1.15, 0.6), (3.5, 1.15, 0.85), "Olive")
    b.box((2.6, -0.82, up), (3.38, 0.82, 1.8), "Olive")
    b.box((3.38, -0.62, up + 0.05), (3.41, 0.62, 1.65), "Grille")
    for side in (-1.0, 1.0):
        b.box((2.6, min(side * 0.85, side * 1.25), up), (3.3, max(side * 0.85, side * 1.25), up + 0.25), "Olive")
    b.box((1.55, -1.18, up), (2.6, 1.18, 2.6), "Olive")
    b.box((2.6, -1.05, 1.9), (2.63, 1.05, 2.45), "Glass")
    b.box((1.7, -1.2, 1.9), (2.4, 1.2, 2.42), "Glass")
    b.box((-3.46, -1.25, up), (1.45, 1.25, up + 0.67), "Olive")
    b.box((-3.43, -1.22, up + 0.67), (1.43, 1.22, 2.95), "Canvas")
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


# ---------------------------------------------------------------------------------------------------------------------
# The warehouse's hall (the user, 2026-12-09: a look like a real warehouse's): its roof trusses, the paint on its floor,
# the racks' numbers. Each made in the level's own coordinates (the engine's x, z; y up) round the hall's middle, its
# origin: the level places each there (Base.level.json's Props, a prefab with the model alone: nothing to collide with)

HALL = (20.2, -51.8, 59.8, -26.2)  # the hall inside its walls: x0, z0, x1, z1 (the engine's)
HALL_MID = ((HALL[0] + HALL[2]) / 2, (HALL[1] + HALL[3]) / 2)
CEILING = 9.3       # the underside of its roof
TRUSS_X = (28.0, 36.0, 44.0, 52.0)  # between the lamps' rows (x 24.15, 32.05, 40.05, 47.95, 55.85)
ROOF_HOLE = (20.2, -40.0, 21.4, -32.7)  # the roof's hatch over the roof stairs: nothing under it
RACKS = (("3", -44.2), ("2", -39.2), ("1", -34.2))  # the rack rows' numbers and middles (z: 1 nearest the south
# door), x from 35 to 54, 1.6 m deep
RACK_X = (35.0, 54.0)


def hall(x, z, y=0.0):
    """The engine's point (x, z, y up) in the hall's model: Blender's (x, -z, y) round the hall's middle"""
    return Vector((x - HALL_MID[0], -(z - HALL_MID[1]), y))


def hall_box(b, lo, hi, mat):
    """A box in the engine's coordinates: lo, hi (x, y, z)"""
    a, c = hall(lo[0], lo[2], lo[1]), hall(hi[0], hi[2], hi[1])
    b.box((min(a.x, c.x), min(a.y, c.y), a.z), (max(a.x, c.x), max(a.y, c.y), c.z), mat)


def hall_paint(b, points, mat, height=0.006):
    """Paint on the floor: the polygon `points` ((x, z), the engine's) `height` thick"""
    flat = [hall(x, z).to_2d() for x, z in points]
    area = sum(flat[i].x * flat[(i + 1) % len(flat)].y - flat[(i + 1) % len(flat)].x * flat[i].y for i in range(len(flat)))
    if area < 0.0:
        flat.reverse()
    b.prism([(p.x, p.y) for p in flat], 0.0, height, mat)


def warehouse_roof(lod=0):
    """Steel trusses across the hall (north to south) under the roof, purlins between them; lod 1: the chords and
    purlins, fewer webs"""
    b = Builder("Warehouse_Roof" + (f"_LOD{lod}" if lod else ""))
    z0, z1 = HALL[1], HALL[3]
    top0, bottom1 = CEILING - 0.2, CEILING - 0.85  # the top chord's underside, the bottom chord's top
    panels = 16
    step = (z1 - z0) / panels
    for x in TRUSS_X:
        hall_box(b, (x - 0.09, top0, z0), (x + 0.09, CEILING, z1), "Steel")              # the top chord
        hall_box(b, (x - 0.07, bottom1 - 0.15, z0), (x + 0.07, bottom1, z1), "Steel")  # the bottom chord
        for i in range(panels + 1):
            z = z0 + i * step
            if lod and i % 4:
                continue
            zc = min(max(z, z0 + 0.04), z1 - 0.04)
            hall_box(b, (x - 0.04, bottom1, zc - 0.04), (x + 0.04, top0, zc + 0.04), "Steel")  # the posts
            if i < panels and not lod:
                # the diagonals, down to the middle (a Pratt truss): from a post's top to the next one's foot
                za, zb = (z, z + step) if i < panels // 2 else (z + step, z)
                b.bar(hall(x, za, top0), hall(x, zb, bottom1), 0.05, "Steel")
    # The purlins: from wall to truss and truss to truss, a row each between the lamps' rows (none through the hatch)
    for z, start in ((-49.5, HALL[0]), (-43.2, HALL[0]), (-36.4, TRUSS_X[0]), (-32.0, HALL[0]), (-28.0, HALL[0])):
        stops = [start] + [x for x in TRUSS_X if x > start] + [HALL[2]]
        for a, c in zip(stops, stops[1:]):
            a = a + (0.09 if a in TRUSS_X else 0.0)
            c = c - (0.09 if c in TRUSS_X else 0.0)
            if ROOF_HOLE[1] - 0.1 <= z <= ROOF_HOLE[3] + 0.1 and a < ROOF_HOLE[2]:
                continue
            hall_box(b, (a, CEILING - 0.16, z - 0.06), (c, CEILING, z + 0.06), "Steel")
    return b.finish()


def clip_rect(points, rect):
    """A convex polygon ((x, z) points) cut to the rectangle (x0, z0, x1, z1) (Sutherland-Hodgman)"""
    for axis, limit, keep_above in ((0, rect[0], True), (0, rect[2], False), (1, rect[1], True), (1, rect[3], False)):
        out = []
        for i, p in enumerate(points):
            q = points[(i + 1) % len(points)]
            p_in = p[axis] >= limit if keep_above else p[axis] <= limit
            q_in = q[axis] >= limit if keep_above else q[axis] <= limit
            if p_in:
                out.append(p)
            if p_in != q_in:
                t = (limit - p[axis]) / (q[axis] - p[axis])
                out.append((p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1])))
        points = [p for i, p in enumerate(out) if abs(p[0] - out[i - 1][0]) + abs(p[1] - out[i - 1][1]) > 1e-6]
        if len(points) < 3:
            return []
    return points


def warehouse_floor():
    """The paint on the hall's floor: a forklifts' lane along the south (white edges, a double yellow line, arrows each
    way), one up the west of the racks, a pedestrians' crossing at the stairs' foot, a keep-clear hatching inside the
    big door, the aisles' dashed lines and the racks' yellow edges"""
    b = Builder("Warehouse_Floor")
    w = 0.1

    def line_x(x0, x1, z, mat, width=w):
        hall_paint(b, [(x0, z - width / 2), (x1, z - width / 2), (x1, z + width / 2), (x0, z + width / 2)], mat)

    def line_z(z0, z1, x, mat, width=w):
        hall_paint(b, [(x - width / 2, z0), (x + width / 2, z0), (x + width / 2, z1), (x - width / 2, z1)], mat)

    def arrow(x, z, dx, dz):
        """A white arrow 1.6 m long pointing (dx, dz)"""
        shape = [(-0.8, -0.1), (0.2, -0.1), (0.2, -0.32), (0.8, 0.0), (0.2, 0.32), (0.2, 0.1), (-0.8, 0.1)]
        hall_paint(b, [(x + u * dx - v * dz, z + u * dz + v * dx) for u, v in shape], "LaneWhite")

    # The south lane: x 31.2 to 59.4, z -31.8 to -28.8 (clear of the rack stairs' foot, z -33.4, and the stairs to the
    # office, z -28.2); its edges, the double line, an arrow each way in each half
    lane_x0, lane_x1, lane_n, lane_s = 31.2, 59.4, -31.8, -28.8
    mid = (lane_n + lane_s) / 2
    wx0, wx1 = 31.4, 34.6  # the west lane's edges (below)
    cross0, cross1 = 40.5, 43.3  # the crossing (below): the lines stop at it
    line_x(lane_x0, wx0 - w / 2, lane_n, "LaneWhite")  # (open where the west lane joins it)
    line_x(wx1 + w / 2, lane_x1, lane_n, "LaneWhite")
    line_x(lane_x0, lane_x1, lane_s, "LaneWhite")
    for dz in (-0.07, 0.07):
        line_x(lane_x0 + 0.4, cross0 - 0.3, mid + dz, "LaneYellow", 0.08)
        line_x(cross1 + 0.3, lane_x1 - 0.4, mid + dz, "LaneYellow", 0.08)
    for x in (37.0, 51.0):
        arrow(x, (lane_n + mid) / 2, -1.0, 0.0)
    for x in (47.0, 55.0):
        arrow(x, (lane_s + mid) / 2, 1.0, 0.0)
    # The west lane, up past the racks' ends to the north wall: its edges, a double line, arrows
    wmid = (wx0 + wx1) / 2
    line_z(-51.3, lane_n - w / 2, wx0, "LaneWhite")
    line_z(-51.3, lane_n - w / 2, wx1, "LaneWhite")
    for dx in (-0.07, 0.07):
        line_z(-50.9, lane_n - 0.4, wmid + dx, "LaneYellow", 0.08)
    arrow((wx0 + wmid) / 2, -46.0, 0.0, -1.0)
    arrow((wx1 + wmid) / 2, -37.0, 0.0, 1.0)
    # The crossing at the foot of the stairs to the office (x 40, z -27.2): white bars across the lane
    for i in range(6):
        x = cross0 + i * 0.5
        hall_paint(b, [(x, lane_n + 0.15), (x + 0.3, lane_n + 0.15), (x + 0.3, lane_s - 0.15), (x, lane_s - 0.15)], "LaneWhite")
    # Inside the big door (x 42 to 48): keep clear, yellow stripes on the slant in a yellow frame
    hx0, hx1, hz0, hz1 = 43.6, 47.6, -28.55, -26.45
    for a, c in ((hx0, hx1),):
        line_x(a, c, hz0, "LaneYellow")
        line_x(a, c, hz1, "LaneYellow")
    line_z(hz0 + w / 2, hz1 - w / 2, hx0 + w / 2, "LaneYellow")
    line_z(hz0 + w / 2, hz1 - w / 2, hx1 - w / 2, "LaneYellow")
    # the stripes at 45 degrees, 0.15 wide every 0.45 m, cut at the frame (0.1 m inside it: no paint on paint)
    box = (hx0 + w + 0.1, hz0 + w + 0.1, hx1 - w - 0.1, hz1 - w - 0.1)
    span = box[3] - box[1]
    x = box[0] - span
    while x < box[2]:
        stripe = clip_rect([(x, box[1]), (x + 0.15, box[1]), (x + 0.15 + span, box[3]), (x + span, box[3])], box)
        if len(stripe) >= 3:
            hall_paint(b, stripe, "LaneYellow")
        x += 0.45
    # The aisles between the racks: a dashed yellow middle line; the racks' feet: a yellow edge each side of the aisles
    (_, za), (_, zb), (_, zc) = RACKS
    for z in ((za + zb) / 2, (zb + zc) / 2):
        x = RACK_X[0] + 0.5
        while x + 1.0 <= RACK_X[1] - 0.5:
            line_x(x, x + 1.0, z, "LaneYellow")
            x += 2.0
    for _, z in RACKS:
        for side in (-1.0, 1.0):
            edge = z + side * (0.8 + 0.25)
            if (side < 0 and z == RACKS[0][1]) or (side > 0 and z == RACKS[-1][1]):
                continue  # (the rack stairs run along the outer rows' outer sides)
            line_x(RACK_X[0], RACK_X[1], edge, "LaneYellow")
    return b.finish()


def warehouse_rack_signs():
    """A red plate with the row's number at each end of each rack row, under its deck's edge"""
    b = Builder("Warehouse_RackSigns")
    size, t, y0 = 0.7, 0.03, 2.95
    for name, z in RACKS:
        for x_face, out in ((RACK_X[0], -1.0), (RACK_X[1], 1.0)):
            x_back, x_front = x_face, x_face + out * t
            hall_box(b, (min(x_back, x_front), y0, z - size / 2), (max(x_back, x_front), y0 + size, z + size / 2), "SignRed")
            # the number on its face, read from in front: its right the engine's +z when facing +x (Blender -y)
            center = hall(x_front, z, y0 + size / 2)
            right = Vector((0.0, 1.0, 0.0)) * out
            b.letter(name, size * 0.62, center, right, (0.0, 0.0, 1.0), "SignWhite")
    return b.finish()


# ---------------------------------------------------------------------------------------------------------------------
# The east gate, closed (Phase 10.2: the night's Lights Out shuts it; the day leaves it open)

GATE_LENGTH = 11.96   # between its posts' faces (the level's posts 0.8 m at 6.4 either side of the road's middle)
GATE_HEIGHT = 2.9     # a little under the 3 m fence
GATE_DEPTH = 0.12     # its frame's tube
GATE_RIB = 0.03       # the sheet's ribs stand out of it


def gate(lod=0):
    """Two steel leaves meeting in the middle: a frame of square tube, an olive sheet in it with upright ribs on both
    faces, a lock bar with a padlock across the middle, NO ENTRY on a red plate on its front (-y: the engine's +z, the
    valley's side once it's turned to the fence); lod 1: a box each leaf"""
    b = Builder("East_Gate" + (f"_LOD{lod}" if lod else ""))
    half, d = GATE_LENGTH / 2, GATE_DEPTH / 2
    for x0, x1 in ((-half, -0.02), (0.02, half)):
        if lod:
            b.box((x0, -d, 0.05), (x1, d, GATE_HEIGHT), "Olive")
            continue
        tube = 0.1
        b.box((x0, -d, GATE_HEIGHT - tube), (x1, d, GATE_HEIGHT), "Chassis")                  # top rail
        b.box((x0, -d, 0.05), (x1, d, 0.05 + tube), "Chassis")                                 # bottom rail
        for sx in (x0, x1 - tube):                                                             # the stiles
            b.box((sx, -d, 0.05 + tube), (sx + tube, d, GATE_HEIGHT - tube), "Chassis")
        b.box((x0 + tube, -d, 1.42), (x1 - tube, d, 1.52), "Chassis")                          # middle rail
        sheet = 0.015
        for z0, z1 in ((0.05 + tube, 1.42), (1.52, GATE_HEIGHT - tube)):
            b.box((x0 + tube, -sheet, z0), (x1 - tube, sheet, z1), "Olive")
            # Ribs every 0.3 m on both faces (clear of the stiles)
            n = int((x1 - x0 - 2 * tube) / 0.3)
            step = (x1 - x0 - 2 * tube) / n
            for i in range(1, n):
                rx = x0 + tube + i * step
                for y0, y1 in ((-sheet - GATE_RIB, -sheet), (sheet, sheet + GATE_RIB)):
                    b.box((rx - 0.04, y0, z0), (rx + 0.04, y1, z1), "Olive")
    if not lod:
        # The lock bar across the leaves' meeting on the front, its padlock under it
        b.box((-0.35, -d - 0.05, 1.2), (0.35, -d, 1.28), "Bar")
        b.box((-0.05, -d - 0.045, 1.06), (0.05, -d - 0.01, 1.2), "Casting")
        # NO ENTRY on the right leaf's upper sheet (on the front: its plate clear of the ribs)
        px, pz, pw, ph = half / 2, 2.15, 1.3, 0.45
        y = -0.015 - GATE_RIB - 0.012
        b.box((px - pw, y - 0.01, pz - ph), (px + pw, y, pz + ph), "SignRed")
        b.letter("NO ENTRY", 0.32, (px, y - 0.01, pz), (1.0, 0.0, 0.0), (0.0, 0.0, 1.0), "SignWhite")
    return b.finish()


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
    makers["Warehouse_Roof"] = lambda: [warehouse_roof(), warehouse_roof(1)]
    makers["Warehouse_Floor"] = lambda: [warehouse_floor()]
    makers["Warehouse_RackSigns"] = lambda: [warehouse_rack_signs()]
    makers["East_Gate"] = lambda: [gate(), gate(1)]
    shown = []
    for name, make in makers.items():
        if only in (None, name):
            objects = make()
            export(objects, name)
            shown += objects
    if folder:
        preview(shown, folder)


# (imported by make_furniture.py for its Builder: Blender runs a --python script as __main__)
if __name__ == "__main__":
    main()
