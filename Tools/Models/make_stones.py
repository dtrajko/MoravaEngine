# Makes the valley's loose stones and boulders (the shooter's plan, Phase 6.6; the user: the south hill's cut banks
# "with earth and stones"): low poly rocks in the Kenney trees' look (flat colors, hard faceted faces), in Blender without
# its window. The valley's foliage scatters them (Base.level.json's Valley: Foliage: Species, near the walls and fences).
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Models/make_stones.py -- [--preview <folder>] [--only <name>]
#
# Writes Projects/Outpost/Assets/Models/Nature/:
#   Stone_A.glb, Stone_B.glb   loose stones about 1 m across (the foliage scales them down), rounded, a little flat
#   Boulder_A.glb              a boulder about 1 m across, taller and blockier (scaled up to 1-2 m)
#   RockPile_West.gltf, _East.gltf (and .bin)
#                              a pile of boulders against the base's wall, steps to climb over it (Phase 10.2's way in),
#                              in the cliff's rock texture; the player climbs its own shape (the level builder's "Mesh")
#
# Each stands on its origin with its lowest 15% under it (so it sits in the ground on a slope), x and y across, z up in
# Blender (the export turns it Y up). Everything is generated from fixed seeds: edits by hand in Blender are lost.

import bpy
import bmesh
import json
import math
import os
import random
import sys
from mathutils import Vector, noise

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUTPUT = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "Nature")

# Base color, roughness
COLORS = {
    "StoneGrey": ((0.30, 0.29, 0.27, 1.0), 0.9),
    "StoneWarm": ((0.33, 0.29, 0.24, 1.0), 0.9),
    "BoulderGrey": ((0.27, 0.27, 0.26, 1.0), 0.85),
}

# Name, color, seed, subdivisions, size (x, y, z: its proportions), jitter (how far its corners move)
STONES = [
    ("Stone_A", "StoneGrey", 11, 1, (1.0, 0.8, 0.5), 0.18),
    ("Stone_B", "StoneWarm", 23, 1, (0.9, 0.9, 0.6), 0.2),
    ("Boulder_A", "BoulderGrey", 37, 2, (1.0, 0.85, 0.8), 0.14),
]


def material(name):
    color, roughness = COLORS[name]
    m = bpy.data.materials.new(f"MI_Nature_{name}")
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = color
    bsdf.inputs["Metallic"].default_value = 0.0
    bsdf.inputs["Roughness"].default_value = roughness
    m.diffuse_color = color
    return m


def stone(name, color, seed, subdivisions, size, jitter):
    rng = random.Random(seed)
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=subdivisions, radius=0.5)
    # A few big flat facets (planes cutting the sphere), then each corner moved a little: a rock, not a ball
    for _ in range(5 + 2 * subdivisions):
        normal = Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.3, 1))).normalized()
        depth = rng.uniform(0.36, 0.46)
        for v in bm.verts:
            over = v.co.dot(normal) - depth
            if over > 0.0:
                v.co -= normal * over
    for v in bm.verts:
        v.co += Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))) * jitter * 0.25
        v.co.x *= size[0]
        v.co.y *= size[1]
        v.co.z *= size[2]
    # Flat underneath (it sits on the ground), its lowest 15% below the origin
    low = min(v.co.z for v in bm.verts)
    high = max(v.co.z for v in bm.verts)
    floor = low + 0.25 * (high - low)
    for v in bm.verts:
        v.co.z = max(v.co.z, floor)
    shift = floor + 0.15 * (high - floor)
    for v in bm.verts:
        v.co.z -= shift
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.004)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(material(color))
    for poly in mesh.polygons:
        poly.use_smooth = False
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


# The piles of boulders to climb over the base's walls (Phase 10.2's way in; 2026-12-28: natural rocks in place of the
# RockStep blocks, which looked like cut boxes: the user). A pile stands 0.5 m in the ground (its bottom at 0), against
# the wall at its x = PILE_WALL, and is climbed towards it: steps 0.65 m apart, a jump each, their tops nearly flat.
# (middle x, y; half size x, y; top's height over the ground; the player steps on it)
PILE_WALL = 2.8
PILE_BURIED = 0.5
PILE = [
    (-2.15, -0.10, 1.05, 1.55, 0.65, True),
    (-0.75, -0.25, 1.05, 1.75, 1.30, True),
    (0.70, 0.05, 1.10, 1.90, 1.95, True),
    (2.10, -0.10, 1.25, 1.95, 2.60, True),
    # At its sides: they carry the high ones, and break the outline
    (1.35, 2.45, 1.45, 1.15, 1.65, False),
    (1.55, -2.50, 1.40, 1.05, 1.25, False),
    (-0.35, 2.15, 0.80, 0.75, 0.80, False),
    (-0.10, -2.20, 0.75, 0.65, 0.55, False),
    (-1.75, 1.75, 0.55, 0.50, 0.30, False),
    (-2.05, -1.95, 0.50, 0.45, 0.25, False),
    (2.15, 3.35, 0.65, 0.55, 0.60, False),
]
# Name, seed, mirrored (climbed towards -x: the east wall's outside)
PILES = [("RockPile_West", 71, False), ("RockPile_East", 97, True)]
PILE_TEXTURES = "../../Textures/AmbientCG/Rock026/Rock026_Upright_"  # the cliff's rock, from the model's folder
PILE_TEXTURE_SIZE = 3.2   # meters its picture covers
PILE_COLOR = (0.62, 0.61, 0.58, 1.0)
PILE_TRIANGLES = 7000


def boulder(rng, x, y, half_x, half_y, top, step):
    """One boulder: the convex hull of points on a blocky ellipsoid, no two the same, its top cut nearly flat"""
    bm = bmesh.new()
    height = top + PILE_BURIED
    turn = rng.uniform(-0.25, 0.25)
    points = 26
    for i in range(points):
        # Spread over the whole ball (a golden spiral), each a little off its place and a little in or out
        up = 1.0 - 2.0 * (i + 0.5) / points
        around = i * 2.39996 + rng.uniform(-0.35, 0.35)
        ring = math.sqrt(1.0 - up * up)
        d = Vector((math.cos(around) * ring, math.sin(around) * ring, up))
        blocky = (abs(d.x) ** 3.2 + abs(d.y) ** 3.2 + abs(d.z) ** 3.2) ** (-1.0 / 3.2)
        d *= blocky * rng.uniform(0.8, 1.0)
        # Wider low down than at its top, and leaning a little
        wide = 1.06 - 0.16 * d.z
        px, py = d.x * half_x * wide, d.y * half_y * wide
        bm.verts.new((x + px * math.cos(turn) - py * math.sin(turn), y + px * math.sin(turn) + py * math.cos(turn),
                      height * 0.42 + d.z * height * 0.66))
    hull = bmesh.ops.convex_hull(bm, input=bm.verts)
    bmesh.ops.delete(bm, geom=list({g for g in hull["geom_interior"] + hull["geom_unused"] if isinstance(g, bmesh.types.BMVert)}), context="VERTS")
    # The top: a plane through its height, tilted a little (under 5 degrees where the player steps)
    tilt = 0.08 if step else 0.3
    normal = Vector((rng.uniform(-tilt, tilt), rng.uniform(-tilt, tilt), 1.0)).normalized()
    cut(bm, Vector((x, y, height)), normal)
    # Broken off at a few places: big flat faces with sharp edges (the top's middle stays)
    for _ in range(5):
        a = rng.uniform(0.0, 2.0 * math.pi)
        side = Vector((math.cos(a), math.sin(a), rng.uniform(-0.15, 0.55)))
        cut(bm, Vector((x + side.x * half_x * 0.84, y + side.y * half_y * 0.84, height * rng.uniform(0.6, 0.85))), side.normalized())
    mesh = bpy.data.meshes.new("boulder")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("boulder", mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def cut(bm, point, normal):
    """What is on the normal's side of the plane goes, and the hole is closed"""
    result = bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=point, plane_no=normal, clear_outer=True)
    edges = [g for g in result["geom_cut"] if isinstance(g, bmesh.types.BMEdge)]
    if edges:
        bmesh.ops.contextual_create(bm, geom=edges)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)


def apply(obj, modifier, **values):
    m = obj.modifiers.new("m", modifier)
    for key, value in values.items():
        setattr(m, key, value)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=m.name)


def rock_pile(name, seed, mirrored):
    """The boulders joined to one rock: edges worn round, small bumps and hollows, then as few triangles as show them"""
    rng = random.Random(seed)
    boulders = [boulder(rng, *b) for b in PILE]
    obj = boulders[0]
    for o in bpy.context.scene.objects:
        o.select_set(o in boulders)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.join()
    obj.name = obj.data.name = name
    apply(obj, "REMESH", mode="VOXEL", voxel_size=0.07)  # (its outside only: the boulders become one)
    apply(obj, "SMOOTH", factor=0.5, iterations=1)
    offset = Vector((seed * 3.7, seed * 1.3, 0.0))
    for v in obj.data.vertices:
        p = v.co + offset
        # Less on what the player steps on: the tops stay easy to stand on
        rough = 0.35 if v.normal.z > 0.9 else 1.0
        v.co += v.normal * rough * (0.05 * noise.noise(p * 1.3) + 0.035 * noise.noise(Vector((p.x * 2.0, p.y * 2.0, p.z * 5.0))) +
                                    0.02 * noise.noise(p * 7.0))
    apply(obj, "DECIMATE", ratio=PILE_TRIANGLES / max(sum(len(p.vertices) - 2 for p in obj.data.polygons), 1))
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    cut(bm, Vector((PILE_WALL, 0.0, 0.0)), Vector((1.0, 0.0, 0.0)))  # against the wall
    cut(bm, Vector((0.0, 0.0, 0.0)), Vector((0.0, 0.0, -1.0)))
    # (the flat faces nobody sees: against the wall and underneath)
    hidden = [f for f in bm.faces if all(v.co.x > PILE_WALL - 1e-3 for v in f.verts) or all(v.co.z < 1e-3 for v in f.verts)]
    bmesh.ops.delete(bm, geom=hidden, context="FACES")
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    if mirrored:
        for v in bm.verts:
            v.co.x = -v.co.x
        bmesh.ops.reverse_faces(bm, faces=bm.faces[:])
    # The picture laid on from the side each face looks to
    layer = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        n = f.normal
        for loop in f.loops:
            c = loop.vert.co
            u, w = (c.x, c.y) if abs(n.z) > max(abs(n.x), abs(n.y)) else ((c.y, c.z) if abs(n.x) > abs(n.y) else (c.x, c.z))
            loop[layer].uv = (u / PILE_TEXTURE_SIZE, w / PILE_TEXTURE_SIZE)
    bm.to_mesh(obj.data)
    bm.free()
    obj.data.materials.clear()
    obj.data.materials.append(pile_material())
    obj.data.validate()
    obj.data.shade_smooth()
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(32))
    return obj


def pile_material():
    m = bpy.data.materials.get("MI_Nature_Rock")
    if m:
        return m
    m = bpy.data.materials.new("MI_Nature_Rock")
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Metallic"].default_value = 0.0
    bsdf.inputs["Roughness"].default_value = 0.9
    return m


def export_pile(obj, name):
    """A .gltf with its .bin (the engine reads a model's textures from files), its material naming the cliff's maps"""
    for o in bpy.context.scene.objects:
        o.select_set(o == obj)
    path = os.path.join(OUTPUT, f"{name}.gltf")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLTF_SEPARATE", export_yup=True, use_selection=True, export_tangents=False)
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    data["images"] = [{"mimeType": "image/jpeg", "name": f"Rock026_{kind}", "uri": f"{PILE_TEXTURES}{kind}.jpg"} for kind in ("Color", "NormalGL")]
    data["samplers"] = [{"magFilter": 9729, "minFilter": 9987}]
    data["textures"] = [{"sampler": 0, "source": 0}, {"sampler": 0, "source": 1}]
    for m in data["materials"]:
        m["pbrMetallicRoughness"] = {"baseColorFactor": PILE_COLOR, "baseColorTexture": {"index": 0}, "metallicFactor": 0, "roughnessFactor": 0.9}
        m["normalTexture"] = {"index": 1}
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent="\t")
        f.write("\n")
    lo = [min(v.co[a] for v in obj.data.vertices) for a in range(3)]
    hi = [max(v.co[a] for v in obj.data.vertices) for a in range(3)]
    print(f"{name}: {len(obj.data.polygons)} triangles, x {lo[0]:.2f} to {hi[0]:.2f}, y {lo[1]:.2f} to {hi[1]:.2f}, z {lo[2]:.2f} to {hi[2]:.2f}; wrote {path}")


def export(obj, name):
    for o in bpy.context.scene.objects:
        o.select_set(o == obj)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project()
    bpy.ops.object.mode_set(mode="OBJECT")
    path = os.path.join(OUTPUT, f"{name}.glb")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_yup=True, use_selection=True)
    dims = obj.dimensions
    print(f"{name}: {len(obj.data.vertices)} vertices, {len(obj.data.polygons)} faces, "
          f"{dims.x:.2f} x {dims.y:.2f} x {dims.z:.2f} m; wrote {path}")


def preview(objects, folder):
    os.makedirs(folder, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.light = "STUDIO"
    scene.render.resolution_x = 500
    scene.render.resolution_y = 400
    camera = bpy.data.objects.new("C", bpy.data.cameras.new("C"))
    scene.collection.objects.link(camera)
    scene.camera = camera
    for obj in objects:
        for o in objects:
            o.hide_render = o != obj
        target = Vector((0, 0, obj.dimensions.z * 0.3))
        location = target + Vector((-1.6 if obj.name.endswith("West") else 1.6, -1.6, 0.9)).normalized() * max(2.2, 1.7 * max(obj.dimensions))
        camera.location = location
        camera.rotation_euler = (target - location).to_track_quat("-Z", "Y").to_euler()
        camera.data.lens = 40
        scene.render.filepath = os.path.join(folder, f"{obj.name}.png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    folder = os.path.abspath(argv[argv.index("--preview") + 1]) if "--preview" in argv else None
    bpy.ops.wm.read_factory_settings(use_empty=True)
    os.makedirs(OUTPUT, exist_ok=True)
    only = argv[argv.index("--only") + 1] if "--only" in argv else ""  # (a name's beginning: RockPile_West)
    objects = [stone(*s) for s in STONES if s[0].startswith(only)]
    for obj in objects:
        export(obj, obj.name)
    for name, seed, mirrored in [p for p in PILES if p[0].startswith(only)]:
        obj = rock_pile(name, seed, mirrored)
        export_pile(obj, name)
        objects.append(obj)
    if folder:
        preview(objects, folder)


main()
