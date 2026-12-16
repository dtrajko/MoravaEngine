# Makes the valley's loose stones and boulders (the shooter's plan, Phase 6.6; the user: the south hill's cut banks
# "with earth and stones"): low poly rocks in the Kenney trees' look (flat colors, hard faceted faces), in Blender without
# its window. The valley's foliage scatters them (Base.level.json's Valley: Foliage: Species, near the walls and fences).
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Models/make_stones.py -- [--preview <folder>]
#
# Writes Projects/Outpost/Assets/Models/Nature/:
#   Stone_A.glb, Stone_B.glb   loose stones about 1 m across (the foliage scales them down), rounded, a little flat
#   Boulder_A.glb              a boulder about 1 m across, taller and blockier (scaled up to 1-2 m)
#   RockStep_A.glb, _B.glb     a flat-topped block of rock filling a 1 m cube (its bottom at 0, its top flat at 1 m):
#                              the level builder scales it to a cover's box ("Fit"), steps to climb (Phase 10.2, the west
#                              rocks); its sides lean in a little, never out, so it stays inside its collider
#
# Each stands on its origin with its lowest 15% under it (so it sits in the ground on a slope), x and y across, z up in
# Blender (the export turns it Y up). Everything is generated from fixed seeds: edits by hand in Blender are lost.

import bpy
import bmesh
import math
import os
import random
import sys
from mathutils import Vector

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


# Name, color, seed (Phase 10.2)
ROCK_STEPS = [
    ("RockStep_A", "BoulderGrey", 41),
    ("RockStep_B", "StoneWarm", 53),
]


def rock_step(name, color, seed):
    """A block of rock in a 1 m cube: a cube cut into 4 x 4 x 3, its side corners moved inward (up to 9 cm) and a
    little up and down, its top's corners only down (up to 3 cm) and its top edge's corners a little more (a worn edge); the
    bottom flat at 0. Nothing comes out of the cube, so the box under the player's feet is never smaller than the rock"""
    rng = random.Random(seed)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=2, use_grid_fill=True)
    for v in bm.verts:
        v.co.z += 0.5  # (0 to 1)
    e = 1e-4
    for v in bm.verts:
        x, y, z = v.co
        top, bottom = z > 1.0 - e, z < e
        side_x, side_y = abs(abs(x) - 0.5) < e, abs(abs(y) - 0.5) < e
        inward = rng.uniform(0.0, 0.09)
        if side_x:
            v.co.x -= math.copysign(inward, x)
        if side_y:
            v.co.y -= math.copysign(rng.uniform(0.0, 0.09), y)
        if top:
            v.co.z -= rng.uniform(0.0, 0.03)
            if side_x or side_y:  # (the top's edge worn round)
                v.co.z -= rng.uniform(0.02, 0.05)
                v.co.x *= 0.97
                v.co.y *= 0.97
        elif not bottom:
            v.co.z += rng.uniform(-0.06, 0.06)
    # A few big facets (planes cutting off the corners and the upper edges, as the stones' are): a rock, not a box. Each
    # plane only takes away, mostly from the sides: the top stays flat (the feet stand on it)
    center = Vector((0.0, 0.0, 0.5))
    for _ in range(9):
        a = rng.uniform(0.0, 2.0 * math.pi)
        normal = Vector((math.cos(a), math.sin(a), rng.uniform(-0.3, 0.45))).normalized()
        depth = rng.uniform(0.56, 0.66)
        for v in bm.verts:
            over = (v.co - center).dot(normal) - depth
            if over > 0.0:
                v.co -= normal * over
                v.co.z = max(v.co.z, 0.0)
    # Stretched to fill the cube exactly (the level builder scales it from its bounds to the box, centered)
    lo = [min(v.co[a] for v in bm.verts) for a in range(3)]
    hi = [max(v.co[a] for v in bm.verts) for a in range(3)]
    for v in bm.verts:
        for a, (low, high) in enumerate(((-0.5, 0.5), (-0.5, 0.5), (0.0, 1.0))):
            v.co[a] = low + (v.co[a] - lo[a]) / (hi[a] - lo[a]) * (high - low)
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
        location = target + Vector((0.9, -1.6, 0.9)).normalized() * 2.2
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
    objects = [stone(*s) for s in STONES] + [rock_step(*s) for s in ROCK_STEPS]
    for obj in objects:
        export(obj, obj.name)
    if folder:
        preview(objects, folder)


main()
