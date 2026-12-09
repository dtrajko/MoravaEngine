# The valley's rock faces (the user, 2026-12-09: first the cliff "too plain and simple", then stone blocks "too
# blocky"; a picture of a sandstone cliff: tall columns, deep vertical cracks, a few horizontal joints low down, bushes
# on its ledges; the trees and grass on top kept). In Blender without its window (its own numpy; the heights from
# build_valley.py, the same as the terrain's .r16):
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/LevelBuilder/build_cliff_rocks.py -- Projects/Outpost/Levels/Base.level.json
#
# Each face of rock (ground steeper than STEEP, a tangent: about 52 degrees, where the terrain's rock shows, within
# REACH of the base) is found by its foot: where the ground below it is gentle for FLAT meters. From feet kept SPACING
# apart, a column stands on each, facing down the slope: its front upright at the foot (leaning back a little), from
# under the ground (BURY) to over the face's top (the first stretch of gentle ground uphill: a ledge or the plateau),
# its back into the slope behind, its top LIP over the ground everywhere on it (no top flush with the terrain: the
# terrain's level of detail would flicker through it). Each column a footprint of six corners (a front of three facets
# with a ridge, a back of two) in rings up its height, pushed about a little at each; low on tall ones a joint or two:
# the column above it set back (a horizontal crack). Columns overlap their neighbors, their fronts at different depths:
# the cracks between them. Sandstone colors, darker low down, their sides darker; low-poly bushes on some ledges and
# joints. The columns in chunks (CHUNK meters along x, north and south apart: culled apart, a few draw calls), each a
# model in Assets/Models/Cliff/Cliff_Rocks_<n>.glb, an entity from CLIFF_IDS in the scene (no collider: the terrain's
# is under them, the valley's walls keep the player off). Everything is generated (seeded): a run with the same terrain
# makes the same rocks.

import json
import math
import os
import random
import re
import sys

import bmesh
import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_valley  # noqa: E402  (the terrain's heights)

CLIFF_IDS = 72000          # the scene's entities: CLIFF_IDS to CLIFF_IDS_END
CLIFF_IDS_END = 72099
STEEP = 1.3                # the slope (rise over run) of a face, at least
FLAT = 0.8                 # meters of gentler ground below a face's foot (above its top: a ledge, the plateau)
REACH = 250.0              # meters from the base's middle
SPACING = 1.3              # between two columns' feet, at least (3D)
LOWEST_FACE = 1.2          # meters a face rises at the least (lower: no column)
COLUMN_W = (1.3, 4.0)      # across the face
FRONT = (-0.15, 0.6)       # the front out from the foot (meters: the cracks' depth between neighbors; on the walkable
FRONT_LOW = (-0.15, 0.15)  # ground's edge less: the valley's walls are 0.3 m out from it)
SKIRT = 0.5                # the buried foot out from the front (over the terrain's foot, its level of detail's too)
RIDGE = (0.1, 0.6)         # the front's middle facet out from its corners
LEAN = (0.01, 0.035)       # the front set back per meter up
BACK = (0.8, 1.6)          # meters the column reaches behind the face's top (at most 0.7 of the ledge there)
LIP = (0.4, 2.2)           # its top over the ground (the highest under it)
RING = (2.5, 4.5)          # meters between the rings up a column
JOINT = (0.2, 0.5)         # a joint's setback
BURY = 1.5                 # its foot under the ground
CHUNK = 48.0               # meters along x a model holds
BUSHES = 0.35              # the share of columns with a bush on their top (with a face above it), on a joint
SEED = 12

# Base color, roughness (linear, as glTF's): sandstone, tan to ochre; its sides (the cracks) and its foot darker; the
# bushes the low-poly trees' greens
COLORS = {
    "SandLight": ((0.50, 0.36, 0.20, 1.0), 0.88),
    "SandMid": ((0.42, 0.30, 0.17, 1.0), 0.9),
    "SandPale": ((0.54, 0.43, 0.28, 1.0), 0.88),
    "SandWarm": ((0.47, 0.29, 0.14, 1.0), 0.9),
    "SandBase": ((0.31, 0.24, 0.16, 1.0), 0.92),
    "SandSide": ((0.22, 0.16, 0.10, 1.0), 0.93),
    "Leaf": ((0.07, 0.25, 0.05, 1.0), 0.85),
    "LeafDark": ((0.045, 0.16, 0.03, 1.0), 0.85),
    "LeafLight": ((0.11, 0.32, 0.06, 1.0), 0.85),
}
STONES = ("SandLight", "SandMid", "SandMid", "SandPale", "SandWarm")
LEAVES = ("Leaf", "Leaf", "LeafDark", "LeafLight")
MATERIALS = {}


def material(name):
    if name not in MATERIALS:
        color, roughness = COLORS[name]
        m = bpy.data.materials.new(f"MI_Cliff_{name}")
        m.use_nodes = True
        bsdf = m.node_tree.nodes["Principled BSDF"]
        bsdf.inputs["Base Color"].default_value = color
        bsdf.inputs["Roughness"].default_value = roughness
        bsdf.inputs["Metallic"].default_value = 0.0
        m.diffuse_color = color
        MATERIALS[name] = m
    return MATERIALS[name]


def sampler(xs, zs, grid):
    """Bilinear lookup of a grid (a row per z) at (x, z)"""
    def at(x, z):
        fx = (x - xs[0]) / (xs[1] - xs[0])
        fz = (z - zs[0]) / (zs[1] - zs[0])
        j = min(max(int(fx), 0), len(xs) - 2)
        i = min(max(int(fz), 0), len(zs) - 2)
        tx, tz = fx - j, fz - i
        return float(grid[i, j] * (1 - tx) * (1 - tz) + grid[i, j + 1] * tx * (1 - tz) + grid[i + 1, j] * (1 - tx) * tz +
                     grid[i + 1, j + 1] * tx * tz)
    return at


class Ground:
    """The terrain's heights and slopes (the slab's inside counts as flat ground)"""

    def __init__(self, xs, zs, h, slab):
        gz, gx = np.gradient(h, zs, xs)
        self.xs, self.zs, self.h = xs, zs, h
        self.height = sampler(xs, zs, h)
        self.gx, self.gz = sampler(xs, zs, gx), sampler(xs, zs, gz)
        self.slab = slab

    def in_slab(self, x, z):
        (sx0, sz0), (sx1, sz1) = self.slab
        return sx0 < x < sx1 and sz0 < z < sz1

    def slope(self, x, z):
        return 0.0 if self.in_slab(x, z) else math.hypot(self.gx(x, z), self.gz(x, z))

    def downhill(self, x, z):
        sx, sz = self.gx(x, z), self.gz(x, z)
        s = math.hypot(sx, sz)
        return (-sx / s, -sz / s) if s > 1e-6 else (0.0, 0.0)

    def flat_along(self, x, z, d, start, length=FLAT, step=0.2):
        """Gentle ground from `start` to `start + length` meters along d from (x, z)"""
        t = start
        while t <= start + length + 1e-6:
            if self.slope(x + d[0] * t, z + d[1] * t) >= STEEP:
                return False
            t += step
        return True


def find_feet(ground, rng):
    """The faces' feet: (x, z, height, downhill direction), SPACING apart (3D)"""
    xs, zs = ground.xs, ground.zs
    candidates = []
    for i, z in enumerate(zs):
        if abs(z) > REACH:
            continue
        for j, x in enumerate(xs):
            if abs(x) > REACH or x * x + z * z > REACH * REACH or ground.in_slab(x, z):
                continue
            if ground.slope(x, z) < STEEP:
                continue
            d = ground.downhill(x, z)
            # (at the bottom of the face: the ground below gentle; the foot where it starts to rise)
            if not ground.flat_along(x, z, d, 1.0):
                continue
            t = 0.0
            while t < 1.0 and ground.slope(x + d[0] * t, z + d[1] * t) >= STEEP:
                t += 0.1
            fx, fz = x + d[0] * (t - 0.1), z + d[1] * (t - 0.1)
            candidates.append((fx, fz, ground.height(fx, fz), d))
    rng.shuffle(candidates)
    cells = {}
    kept = []
    for c in candidates:
        key = (int(c[0] // SPACING), int(c[1] // SPACING))
        near = (cells.get((key[0] + a, key[1] + b), []) for a in (-1, 0, 1) for b in (-1, 0, 1))
        if any((c[0] - o[0]) ** 2 + (c[1] - o[1]) ** 2 + (c[2] - o[2]) ** 2 < SPACING * SPACING for group in near for o in group):
            continue
        cells.setdefault(key, []).append(c)
        kept.append(c)
    return kept


def climb(ground, x, z, d):
    """Up the face from its foot: (meters to its top, the ledge's length there (3 at most), its direction averaged)"""
    t = 0.0
    sx, sz = d
    while t < 40.0:
        px, pz = x - d[0] * t, z - d[1] * t
        if ground.slope(px, pz) < STEEP and ground.flat_along(px, pz, (-d[0], -d[1]), 0.0):
            ledge = FLAT
            while ledge < 3.0 and ground.slope(px - d[0] * ledge, pz - d[1] * ledge) < STEEP:
                ledge += 0.2
            s = math.hypot(sx, sz)
            return t, ledge, (sx / s, sz / s)
        e = ground.downhill(px, pz)
        sx, sz = sx + e[0], sz + e[1]
        t += 0.2
    return None


def ccw(points):
    """Counterclockwise seen from above (Blender's x, y)"""
    area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(points, points[1:] + points[:1]))
    return area > 0


class Mesh:
    def __init__(self, origin, base):
        self.bm = bmesh.new()
        self.slots = []
        self.origin, self.base = origin, base

    def point(self, x, z, y):
        """Engine (x, z, world y) to the chunk's Blender coordinates"""
        return (x - self.origin[0], -(z - self.origin[1]), y - self.base)

    def face(self, verts, name):
        if name not in self.slots:
            self.slots.append(name)
        f = self.bm.faces.new(verts)
        f.material_index = self.slots.index(name)
        return f


def add_column(mesh, ground, foot, rng):
    x, z, y, d0 = foot
    up = climb(ground, x, z, d0)
    if up is None:
        return None
    run, ledge, (fx, fz) = up
    rx, rz = -fz, fx  # across the face
    top_ground = ground.height(x - fx * run, z - fz * run)
    if top_ground - y < LOWEST_FACE:
        return None
    w = rng.uniform(*COLUMN_W)
    depth = run + min(rng.uniform(*BACK), 0.7 * ledge)
    front = rng.uniform(*(FRONT_LOW if y < 1.0 else FRONT))
    ridge = rng.uniform(*RIDGE) * (0.4 if y < 1.0 else 1.0)
    lean = rng.uniform(*LEAN)
    narrow = rng.uniform(0.7, 0.95)
    # The footprint (across u, out v): the front's corners, its ridge's two, the back's two
    shape = [(-w / 2, front)]
    shape += [(w * (k / 4.0 - 0.5) + rng.uniform(-0.1, 0.1) * w, front + ridge * rng.uniform(0.3, 1.0)) for k in (1, 2, 3)]
    shape += [(w / 2, front), (w / 2 * narrow, -depth), (-w / 2 * narrow, -depth)]
    FRONT_VERTS = (0, 1, 2, 3, 4)

    def world(u, v):
        return x + rx * u + fx * v, z + rz * u + fz * v

    # Its top: LIP over the highest ground under its top (the back half and the middle)
    highest = max(ground.height(*world(u, v)) for u in (-w / 2, 0.0, w / 2) for v in (-depth, -depth * 0.75, -run, -run * 0.5))
    top = max(highest, top_ground) + rng.uniform(*LIP)
    bottom = y - BURY
    height = top - y

    # The rings' heights: from the foot up, a joint or two low on a tall one (a ring twice: the second set back)
    levels = [(bottom, 0.0, False)]
    joints = []
    if height > 5.0:
        count = 2 if (height > 10.0 and rng.random() < 0.4) else (1 if rng.random() < 0.75 else 0)
        joints = sorted(rng.uniform(0.12, 0.45) * height + y for _ in range(count))
    h = y + rng.uniform(0.3, 1.2)
    setback = 0.0
    while h < top - 1.2:
        if joints and joints[0] < h:
            j = joints.pop(0)
            levels.append((j, setback, False))
            setback += rng.uniform(*JOINT)
            levels.append((j, setback, True))
            continue
        levels.append((h, setback, False))
        h += rng.uniform(*RING)
    chamfer = rng.uniform(0.25, 0.7) if rng.random() < 0.75 else rng.uniform(0.8, 1.6)
    levels.append((top - chamfer, setback, False))

    # (the rings counterclockwise from above: the faces' normals outward)
    order = list(range(len(shape)))
    if not ccw([mesh.point(*world(u, v), 0.0)[:2] for u, v in shape]):
        order.reverse()
    rings = []
    for k, (level, back, _) in enumerate(levels):
        ring = []
        for n in order:
            u, v = shape[n]
            if n in FRONT_VERTS and k == 0:
                v = v + SKIRT
            elif n in FRONT_VERTS:
                ju = rng.uniform(-0.08, 0.08) if k else 0.0
                jv = rng.uniform(-0.1, 0.1) + (rng.uniform(-0.15, 0.15) if n in (1, 2, 3) else 0.0) if k else 0.0
                v = v - back - lean * (level - y) + jv
                u = u + ju
            ring.append(mesh.point(*world(u, v), level))
        rings.append(ring)
    # The top: the front set back, each corner a little higher or lower
    inset = rng.uniform(0.2, 0.45)
    cap = []
    for n in order:
        u, v = shape[n]
        if n in FRONT_VERTS:
            v = v - setback - lean * (top - y) - inset
            u = u * 0.9
        cap.append(mesh.point(*world(u, v), top + rng.uniform(-0.2, 0.2)))
    rings.append(cap)
    verts = [[mesh.bm.verts.new(p) for p in r] for r in rings]
    n = len(shape)
    stone = rng.choice(STONES)
    # Which ring edges are which (by the footprint's corners)
    names = {}
    for e in range(n):
        a, b = order[e], order[(e + 1) % n]
        pair = {a, b}
        names[e] = "back" if pair == {5, 6} else ("side" if pair in ({4, 5}, {6, 0}) else "front")
    lowest = y + 0.22 * height
    for k in range(len(verts) - 1):
        lo, hi = verts[k], verts[k + 1]
        joint = levels[k + 1][2] if k + 1 < len(levels) else False
        if k and levels[k][2] and rng.random() < 0.5:
            stone = rng.choice(STONES)  # (a joint: the rock above it another tone)
        for e in range(n):
            kind = names[e]
            if kind == "back":
                continue
            m = (e + 1) % n
            if kind == "side":
                name = "SandSide"
            elif joint:
                name = "SandSide"
            elif (levels[k][0] + (levels[k + 1][0] if k + 1 < len(levels) else top)) / 2 < lowest:
                name = "SandBase"
            else:
                name = stone
            mesh.face((lo[e], lo[m], hi[m], hi[e]), name)
    mesh.face(verts[-1], stone)
    # Where a bush could grow: on its top, on a joint's step
    u = rng.uniform(-w / 3, w / 3)
    spots = [(*world(u, -run * 0.6), top + 0.1)]
    if ledge > 2.9:
        spots.append((*world(-u, -run * 0.8), top + 0.1))  # (the top's rim: more of them)
    for level, back, is_joint in levels:
        if is_joint:
            u = rng.uniform(-w / 3, w / 3)
            spots.append((*world(u, front - back - lean * (level - y) + 0.15), level))
    return spots


def add_bush(mesh, x, z, y, rng):
    """A few low-poly blobs (icosahedrons, their corners pushed about), half sunk where they grow"""
    for _ in range(rng.randint(3, 5)):
        r = rng.uniform(0.45, 1.0)
        ox, oz = rng.uniform(-0.9, 0.9), rng.uniform(-0.9, 0.9)
        made = bmesh.ops.create_icosphere(mesh.bm, subdivisions=1, radius=r)
        name = rng.choice(LEAVES)
        cx, cy, cz = mesh.point(x + ox, z + oz, y + r * 0.35 + rng.uniform(-0.1, 0.15))
        for vert in made["verts"]:
            s = rng.uniform(0.8, 1.15)
            vert.co.x = cx + vert.co.x * s * 1.15
            vert.co.y = cy + vert.co.y * s * 1.15
            vert.co.z = cz + vert.co.z * s * 0.75
        faces = {f for v in made["verts"] for f in v.link_faces}
        if name not in mesh.slots:
            mesh.slots.append(name)
        for f in faces:
            f.material_index = mesh.slots.index(name)


def build(level_path):
    with open(level_path, encoding="utf-8") as f:
        data = json.load(f)
    v = data["Valley"]
    level_dir = os.path.dirname(os.path.abspath(level_path))
    project_dir = os.path.normpath(os.path.join(level_dir, ".."))
    scene_path = os.path.normpath(os.path.join(level_dir, data["Scene"]))
    out_dir = os.path.join(project_dir, "Assets", "Models", "Cliff")
    os.makedirs(out_dir, exist_ok=True)

    xs, zs, h, _ = build_valley.build_heights(v)
    rng = random.Random(SEED)
    ground = Ground(xs, zs, h, v["Slab"])
    feet = find_feet(ground, rng)

    chunks = {}
    for p in feet:
        chunks.setdefault((int(math.floor(p[0] / CHUNK)), p[1] > 0), []).append(p)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    entities = []
    written = set()
    total = columns = bushes = 0
    for key in sorted(chunks):
        group = chunks[key]
        origin = ((key[0] + 0.5) * CHUNK, sum(p[1] for p in group) / len(group))
        base = min(p[2] for p in group) - BURY
        mesh = Mesh(origin, base)
        made = 0
        for foot in group:
            spots = add_column(mesh, ground, foot, rng)
            if spots is None:
                continue
            made += 1
            for spot in spots:
                if rng.random() < BUSHES:
                    add_bush(mesh, *spot, rng)
                    bushes += 1
        if not made:
            mesh.bm.free()
            continue
        columns += made
        n = len(entities)
        name = f"Cliff_Rocks_{n + 1}"
        data_mesh = bpy.data.meshes.new(name)
        for slot in mesh.slots:
            data_mesh.materials.append(material(slot))
        uv = mesh.bm.loops.layers.uv.new("UVMap")  # (planar: the importer's tangents want UVs)
        for f in mesh.bm.faces:
            nx, ny, nz = (abs(c) for c in f.normal)
            for loop in f.loops:
                co = loop.vert.co
                loop[uv].uv = ((co.y, co.z) if nx >= max(ny, nz) else (co.x, co.z) if ny >= nz else (co.x, co.y))
                loop[uv].uv = (loop[uv].uv[0] * 0.25, loop[uv].uv[1] * 0.25)
        mesh.bm.to_mesh(data_mesh)
        mesh.bm.free()
        for poly in data_mesh.polygons:
            poly.use_smooth = False
        obj = bpy.data.objects.new(name, data_mesh)
        bpy.context.scene.collection.objects.link(obj)
        for o in bpy.context.scene.objects:
            o.select_set(o == obj)
        bpy.context.view_layer.objects.active = obj
        path = os.path.join(out_dir, f"{name}.glb")
        bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_yup=True, use_selection=True)
        written.add(f"{name}.glb")
        triangles = sum(len(p.vertices) - 2 for p in data_mesh.polygons)
        total += triangles
        print(f"build_cliff_rocks: {name}: {len(group)} feet, {triangles} triangles")
        bpy.data.objects.remove(obj)
        entities.append(f"""  - ID: {CLIFF_IDS + n}
    Name: Cliff Rocks {n + 1}
    Parent: {build_valley.VALLEY_IDS}
    Transform:
      Translation: [{build_valley.num(origin[0])}, {build_valley.num(base)}, {build_valley.num(origin[1])}]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Model:
      File: Assets/Models/Cliff/{name}.glb
""")
    if CLIFF_IDS + len(entities) - 1 > CLIFF_IDS_END:
        raise SystemExit("build_cliff_rocks: too many chunks for the IDs")
    # Old chunks' files no longer made
    for old in os.listdir(out_dir):
        if re.fullmatch(r"Cliff_Rocks_\d+\.glb(\.meta)?", old) and old.replace(".meta", "") not in written:
            os.remove(os.path.join(out_dir, old))
    update_scene(scene_path, entities)
    print(f"build_cliff_rocks: {columns} columns, {bushes} bushes in {len(entities)} models, {total} triangles; {scene_path}")


def update_scene(scene_path, entities):
    """The scene's entities from CLIFF_IDS to CLIFF_IDS_END replaced by these (build_valley.update_scene's way)"""
    saved = build_valley.VALLEY_IDS, build_valley.VALLEY_IDS_END
    build_valley.VALLEY_IDS, build_valley.VALLEY_IDS_END = CLIFF_IDS, CLIFF_IDS_END
    try:
        build_valley.update_scene(scene_path, entities)
    finally:
        build_valley.VALLEY_IDS, build_valley.VALLEY_IDS_END = saved


if __name__ == "__main__":
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if not argv:
        raise SystemExit("build_cliff_rocks: give the level's data file")
    build(argv[0])
