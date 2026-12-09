# The valley's rock faces (the user, 2026-12-09: the cliff "too plain and simple", its brown face; the top with its trees
# good): low-poly stone blocks on every steep slope round the base, faceted as the Kenney trees are, in a few grays with
# moss on some tops, instead of the terrain's smooth ramp textured with rock. In Blender without its window (its own
# numpy; the heights from build_valley.py, the same as the terrain's .r16):
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/LevelBuilder/build_cliff_rocks.py -- Projects/Outpost/Levels/Base.level.json
#
# Where the ground is steeper than STEEP (a tangent: about 52 degrees, where the terrain's rock shows), within REACH of
# the base: points on a jittered grid, kept SPACING apart (in 3D), each a block facing down the slope: its front upright
# where the point is, from under the ground (BURY) to BLOCK_UP above it, its back into the slope, its top a ledge where
# the slope behind is lower. Each block a ring of corners (a front of four facets, a back of two) at its foot, at the
# chamfer under its top and its top (inset), the corners pushed about: no two alike. The blocks in chunks along x
# (CHUNK meters: culled apart, a few draw calls), each a model in Assets/Models/Cliff/Cliff_Rocks_<n>.glb, an entity
# from CLIFF_IDS in the scene (no collider: the terrain's is under them, the valley's walls keep the player off).
# Everything is generated (seeded): a run with the same terrain makes the same rocks.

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
STEEP = 1.3                # the slope (rise over run) a block stands on, at least
REACH = 250.0              # meters from the base's middle
GRID = 1.6                 # the candidates' grid (meters, jittered)
SPACING = 2.9              # between two blocks' points, at least (3D): they overlap into one mass of rock
BLOCK_W = (5.5, 8.5)       # across the slope
BLOCK_D = (3.0, 4.5)       # into it
BLOCK_UP = (4.0, 6.0)      # its top over its point (at most RIM over the ground behind it: the cliff's top edge stays
RIM = 0.5                  # the grass's, no block standing up over it)
LOWEST = 0.3               # none lower (the pits under the base's ground slab: the cliff's foot is at 0, at its edge)
BURY = 2.5                 # its foot under its point
CHUNK = 48.0               # meters along x a model holds
SEED = 11

# Base color, roughness: grays a little warm (the trees' greens beside them), moss as the grass
COLORS = {
    "RockLight": ((0.52, 0.50, 0.47, 1.0), 0.9),
    "RockMid": ((0.42, 0.40, 0.38, 1.0), 0.9),
    "RockWarm": ((0.47, 0.42, 0.36, 1.0), 0.9),
    "RockDark": ((0.31, 0.30, 0.29, 1.0), 0.92),
    "Moss": ((0.22, 0.33, 0.11, 1.0), 0.95),
}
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


def sampler(xs, zs, h):
    def at(x, z):
        fx = (x - xs[0]) / (xs[1] - xs[0])
        fz = (z - zs[0]) / (zs[1] - zs[0])
        j = min(max(int(fx), 0), len(xs) - 2)
        i = min(max(int(fz), 0), len(zs) - 2)
        tx, tz = fx - j, fz - i
        return float(h[i, j] * (1 - tx) * (1 - tz) + h[i, j + 1] * tx * (1 - tz) + h[i + 1, j] * (1 - tx) * tz + h[i + 1, j + 1] * tx * tz)
    return at


def block_points(xs, zs, h, rng, slab):
    """The blocks' points: (x, z, height, downhill direction (dx, dz)), on the steep ground, SPACING apart"""
    gz, gx = np.gradient(h, zs, xs)
    at = sampler(xs, zs, h)
    candidates = []
    for x in np.arange(-REACH, REACH, GRID):
        for z in np.arange(-REACH, REACH, GRID):
            px, pz = x + rng.uniform(-0.5, 0.5) * GRID, z + rng.uniform(-0.5, 0.5) * GRID
            if px * px + pz * pz > REACH * REACH:
                continue
            (sx0, sz0), (sx1, sz1) = slab
            if sx0 < px < sx1 and sz0 < pz < sz1:
                continue  # (under the base's ground)
            j = int(round((px - xs[0]) / (xs[1] - xs[0])))
            i = int(round((pz - zs[0]) / (zs[1] - zs[0])))
            sx, sz = gx[i, j], gz[i, j]
            slope = math.hypot(sx, sz)
            if slope < STEEP:
                continue
            y = at(px, pz)
            if y < LOWEST:
                continue
            candidates.append((px, pz, y, (-sx / slope, -sz / slope)))
    rng.shuffle(candidates)
    # Kept apart: a grid of SPACING cells to look up the neighbors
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


def add_block(bm, slots, x, z, y, down, rng, origin, ground):
    """A stone block at the point (x, z, its ground y), its front facing `down` (the engine's x, z), into the chunk's
    mesh (Blender's axes round `origin`: x, -z, y up)"""
    fx, fz = down
    rx, rz = -fz, fx  # across the slope
    w, d = rng.uniform(*BLOCK_W), rng.uniform(*BLOCK_D)
    up = rng.uniform(*BLOCK_UP)
    # (no higher than the ground behind it: at its back's middle, RIM over it; y is the chunk's, ground the world's)
    up = max(min(up, ground(x - fx * d, z - fz * d) - (y + ground.base) + RIM), 1.0)
    # The footprint (across u, along the front v: 0 the front, -d the back): a front of four facets, a back of two
    front = [(-w / 2, rng.uniform(-0.35, 0.0)), (-w / 6, rng.uniform(-0.2, 0.3)), (w / 6, rng.uniform(-0.2, 0.3)),
             (w / 2, rng.uniform(-0.35, 0.0))]
    back = [(w / 2 * rng.uniform(0.75, 1.0), -d), (-w / 2 * rng.uniform(0.75, 1.0), -d)]
    ring = front + back  # (its winding either way: the chunk's normals are recalculated outward)
    chamfer = rng.uniform(0.35, 0.8)
    inset = rng.uniform(0.3, 0.6)
    tops = [up + rng.uniform(-0.45, 0.45) for _ in ring]

    def point(u, v, height):
        ex, ez = x + rx * u + fx * v, z + rz * u + fz * v
        return (ex - origin[0], -(ez - origin[1]), height)

    rings = [
        [point(u, v, y - BURY) for u, v in ring],
        [point(u * rng.uniform(0.97, 1.03), v + rng.uniform(-0.1, 0.15), y + t - chamfer) for (u, v), t in zip(ring, tops)],
        [point(u * (1.0 - inset / (w / 2)), v - (inset if v > -d / 2 else -inset * 0.3), y + t) for (u, v), t in zip(ring, tops)],
    ]
    verts = [[bm.verts.new(p) for p in r] for r in rings]
    stone = rng.choice(("RockLight", "RockMid", "RockMid", "RockWarm", "RockDark"))
    top = "Moss" if rng.random() < 0.45 else stone
    n = len(ring)
    faces = []
    for a, b in ((0, 1), (1, 2)):
        for i in range(n):
            k = (i + 1) % n
            faces.append((bm.faces.new((verts[a][i], verts[a][k], verts[b][k], verts[b][i])), stone))
    faces.append((bm.faces.new(verts[2]), top))
    for f, name in faces:
        if name not in slots:
            slots.append(name)
        f.material_index = slots.index(name)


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
    points = block_points(xs, zs, h, rng, v["Slab"])
    ground = sampler(xs, zs, h)

    chunks = {}
    for p in points:
        chunks.setdefault(int(math.floor(p[0] / CHUNK)), []).append(p)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    entities = []
    written = set()
    total = 0
    for n, key in enumerate(sorted(chunks)):
        group = chunks[key]
        origin = ((key + 0.5) * CHUNK, sum(p[1] for p in group) / len(group))
        base = min(p[2] for p in group) - BURY
        bm = bmesh.new()
        slots = []
        ground.base = base
        for x, z, y, down in group:
            add_block(bm, slots, x, z, y - base, down, rng, origin, ground)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        mesh = bpy.data.meshes.new(f"Cliff_Rocks_{n + 1}")
        for name in slots:
            mesh.materials.append(material(name))
        bm.to_mesh(mesh)
        bm.free()
        for poly in mesh.polygons:
            poly.use_smooth = False
        obj = bpy.data.objects.new(mesh.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        for o in bpy.context.scene.objects:
            o.select_set(o == obj)
        bpy.context.view_layer.objects.active = obj
        name = f"Cliff_Rocks_{n + 1}"
        path = os.path.join(out_dir, f"{name}.glb")
        bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_yup=True, use_selection=True)
        written.add(f"{name}.glb")
        triangles = sum(len(p.vertices) - 2 for p in mesh.polygons)
        total += triangles
        print(f"build_cliff_rocks: {name}: {len(group)} blocks, {triangles} triangles")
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
    print(f"build_cliff_rocks: {len(points)} blocks in {len(entities)} models, {total} triangles; {scene_path}")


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
