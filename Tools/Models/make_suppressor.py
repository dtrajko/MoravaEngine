# Makes the pistol's suppressor (the shooter's plan, Phase 11.2: the silenced pistol; no CC0 suppressor in the packs we
# use), a low poly model in the guns' look (flat colors, hard edges), in Blender without its window.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Models/make_suppressor.py -- [--preview <folder>]
#
# Writes Projects/Outpost/Assets/Models/OutpostWeapons/Suppressor.glb
#
# Its frame: x along the barrel, forward; the bore's axis is the x axis; its back face (the collar threaded on the
# barrel) at x = 0. In meters. In the scenes it is a child of the player's pistols (Pistol_1.fbx, the pistol entity's
# scale 0.00125: the suppressor's scale 800 makes it meters again) at the barrel's tip (148.4, 58, 0 in the pistol's
# units: the tip is at x 148.0, the bore's middle at y 58, z 0; 0.5 mm off it so the faces don't touch), and the
# SilencedPistol's Muzzle is its front: 148.4 + LENGTH / 0.00125.
#
# Everything is generated: edits by hand in Blender are lost on the next run.

import bpy
import bmesh
import math
import os
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUTPUT = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "OutpostWeapons", "Suppressor.glb")

SIDES = 20
LENGTH = 0.156          # meters, the back face to the front face
RADIUS = 0.015          # the body's (the pistol's slide stands 1.5 cm over the bore: the tube no higher than it)
COLLAR = (0.010, 0.0105)  # the collar's length and radius (the barrel's tip is 8 mm in radius)
BORE = (0.0045, 0.006)  # the bore's radius and how deep its dark end is in the front face
CHAMFER = 0.006         # the body's front edge: down to RADIUS - 0.0025 over this length

COLORS = {
    "Body": ((0.075, 0.078, 0.082, 1.0), 0.6, 0.55),   # base color, metallic, roughness
    "Ring": ((0.13, 0.135, 0.14, 1.0), 0.8, 0.4),
    "Bore": ((0.01, 0.01, 0.01, 1.0), 0.0, 0.9),
}


def material(name):
    color, metallic, roughness = COLORS[name]
    m = bpy.data.materials.new(f"MI_Suppressor_{name}")
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = color
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    m.diffuse_color = color  # (the previews' Workbench shows this one)
    return m


def lathe(bm, profile, back_mat, end_mat):
    """Turns the profile, (x, radius, material of the band to the next point), about the x axis; the first point's
    ring closed by a disc (back_mat), the last's too (end_mat): a closed tube"""
    rings = []
    for x, r, _ in profile:
        rings.append([bm.verts.new((x, r * math.cos(2.0 * math.pi * i / SIDES), r * math.sin(2.0 * math.pi * i / SIDES)))
                      for i in range(SIDES)])
    for k in range(len(rings) - 1):
        a, b = rings[k], rings[k + 1]
        for i in range(SIDES):
            j = (i + 1) % SIDES
            bm.faces.new((a[i], a[j], b[j], b[i])).material_index = profile[k][2]
    bm.faces.new(list(reversed(rings[0]))).material_index = back_mat
    bm.faces.new(rings[-1]).material_index = end_mat


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    preview = os.path.abspath(argv[argv.index("--preview") + 1]) if "--preview" in argv else None
    bpy.ops.wm.read_factory_settings(use_empty=True)

    mesh = bpy.data.meshes.new("Suppressor")
    for name in COLORS:
        mesh.materials.append(material(name))
    m = {name: i for i, name in enumerate(COLORS)}
    bm = bmesh.new()
    # The collar, a step up to the body, the body with two rings round it, the chamfered front, the bore going in
    body_end = LENGTH - CHAMFER
    profile = [
        (0.0, COLLAR[1], m["Ring"]),
        (COLLAR[0], COLLAR[1], m["Ring"]),
        (COLLAR[0] + 0.004, RADIUS, m["Body"]),
        (0.050, RADIUS, m["Ring"]),
        (0.054, RADIUS, m["Body"]),
        (body_end - 0.010, RADIUS, m["Ring"]),
        (body_end - 0.006, RADIUS, m["Body"]),
        (body_end, RADIUS, m["Ring"]),
        (LENGTH, RADIUS - 0.0025, m["Ring"]),     # the front face, to the bore
        (LENGTH, BORE[0], m["Bore"]),             # into the bore
        (LENGTH - BORE[1], BORE[0], m["Bore"]),
    ]
    lathe(bm, profile, m["Ring"], m["Bore"])
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    for poly in mesh.polygons:
        poly.use_smooth = False
    suppressor = bpy.data.objects.new("Suppressor", mesh)
    bpy.context.scene.collection.objects.link(suppressor)
    # UVs (one map; the materials are flat colors): the engine's importer wants them for its tangents
    bpy.context.view_layer.objects.active = suppressor
    suppressor.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project()
    bpy.ops.object.mode_set(mode="OBJECT")

    print(f"Suppressor: {len(mesh.vertices)} vertices, {len(mesh.polygons)} faces; {LENGTH * 100:.1f} cm long, "
          f"{RADIUS * 200:.1f} cm across; the muzzle {LENGTH / 0.00125:.1f} pistol units ahead of its back")
    os.makedirs(os.path.dirname(OUTPUT), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=OUTPUT, export_format="GLB", export_yup=True, use_selection=False)
    print(f"Wrote {OUTPUT}")

    if preview:
        os.makedirs(preview, exist_ok=True)
        scene = bpy.context.scene
        scene.render.engine = "BLENDER_WORKBENCH"
        scene.display.shading.color_type = "MATERIAL"
        scene.render.resolution_x = 700
        scene.render.resolution_y = 300
        camera = bpy.data.objects.new("C", bpy.data.cameras.new("C"))
        camera.data.type = "ORTHO"
        camera.data.ortho_scale = 0.2
        scene.collection.objects.link(camera)
        scene.camera = camera
        for view, (location, rotation) in {"side": ((LENGTH * 0.5, -1.0, 0.0), (math.radians(90), 0, 0)),
                                           "front": ((1.0, 0.0, 0.0), (math.radians(90), 0, math.radians(90)))}.items():
            camera.location = location
            camera.rotation_euler = rotation
            scene.render.filepath = os.path.join(preview, f"suppressor_{view}.png")
            bpy.ops.render.render(write_still=True)


main()
