# Makes the base's signs (the shooter's plan, Phase 7.2.1; the user: "I need to get documents from the commander's office -
# how could I possibly know where is the commander's office and how to recognize it?"): plates with raised letters, in
# Blender without its window. Door plates for the rooms that matter, a floor directory for each landing of the
# headquarters' stairwell, and signs hung in the tunnel and the basement's corridor saying which way.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Models/make_signs.py -- [--only <Name>] [--preview <folder>]
#
# Writes Projects/Outpost/Assets/Models/Signs/<Name>.glb (SIGNS below). A wall sign's origin is the middle of its back
# (it hangs on a wall, its face to -y in Blender: +z in the engine); a hung one's the middle of its plate, its two rods
# going up from its top edge (Hang meters) to the ceiling. Text in Blender's own font (capitals, digits, a few signs).
# Everything is generated: edits by hand in Blender are lost on the next run.

import bpy
import bmesh
import os
import sys
from mathutils import Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUTPUT = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "Signs")

# Base color, metallic, roughness: matte paint (glossier, a lamp near the sign glared over it: the user, 2026-12-08)
COLORS = {
    "Plate": ((0.07, 0.16, 0.09, 1.0), 0.0, 0.85),  # military green
    "Border": ((0.75, 0.74, 0.68, 1.0), 0.0, 0.75),
    "Letters": ((0.86, 0.85, 0.8, 1.0), 0.0, 0.75),
    "Here": ((0.95, 0.62, 0.08, 1.0), 0.0, 0.75),   # the directory's "you are here" line
    "Rod": ((0.16, 0.17, 0.17, 1.0), 0.7, 0.45),
}
MATERIALS = {}

DIRECTORY = [("3", "COMMANDER'S OFFICE   MEETING ROOM"), ("2", "BRIEFING ROOM   COMMUNICATIONS"),
             ("1", "LOBBY   SECURITY   EXIT"), ("B", "SERVER ROOM   GENERATOR   TUNNEL")]

# Name: (lines (text, the letters' height, here: the "you are here" color), hang (0: on a wall), the plate's height
# at least)
SIGNS = {
    "Sign_Commander": ([("COMMANDER", 0.07, False)], 0.0),
    "Sign_ServerRoom": ([("SERVER ROOM", 0.07, False)], 0.0),
    "Sign_Generator": ([("GENERATOR", 0.07, False)], 0.0),
    "Sign_Briefing": ([("BRIEFING ROOM", 0.07, False)], 0.0),
    "Sign_Basement": ([("SERVER ROOM: LAST DOOR ON THE RIGHT", 0.075, False),
                       ("GENERATOR: FIRST DOOR ON THE RIGHT", 0.075, False)], 0.3),
    "Sign_Tunnel_West": ([("HEADQUARTERS", 0.11, False), ("SERVER ROOM   GENERATOR", 0.08, False)], 0.4),
    "Sign_Tunnel_East": ([("WAREHOUSE", 0.11, False)], 0.4),
}
for floor, _ in DIRECTORY:
    SIGNS[f"Sign_Floor_{floor}"] = ([(f"FLOOR {floor}" if floor != "B" else "BASEMENT", 0.1, False)] +
                                    [(f"{f}   {rooms}" + ("   < YOU ARE HERE" if f == floor else ""), 0.055, f == floor)
                                     for f, rooms in DIRECTORY], 0.0)


def material(name):
    if name in MATERIALS:
        return MATERIALS[name]
    color, metallic, roughness = COLORS[name]
    m = bpy.data.materials.new(f"MI_Sign_{name}")
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = color
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    m.diffuse_color = color
    MATERIALS[name] = m
    return m


def text_object(text, height, mat):
    """The text as a mesh, its letters `height` tall (a capital's), standing in the x-z plane facing -y, its left edge at
    x 0 and its baseline at z 0; returns the object and its width"""
    curve = bpy.data.curves.new("T", type="FONT")
    curve.body = text
    curve.size = height / 0.7  # (the font's capitals are about 0.7 of its size)
    curve.extrude = 0.0025
    curve.resolution_u = 3  # (the letters' curves: enough for a sign's size)
    obj = bpy.data.objects.new("T", curve)
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    for o in bpy.context.scene.objects:
        o.select_set(o == obj)
    bpy.ops.object.convert(target="MESH")
    obj = bpy.context.view_layer.objects.active
    obj.rotation_euler = (1.5707963, 0.0, 0.0)  # (stood up: its face to -y)
    bpy.ops.object.transform_apply(rotation=True)
    obj.data.materials.clear()
    obj.data.materials.append(material(mat))
    xs = [v.co.x for v in obj.data.vertices]
    return obj, (max(xs) - min(xs)) if xs else 0.0


def box(bm, lo, hi):
    result = bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector(hi) - Vector(lo), verts=result["verts"])
    bmesh.ops.translate(bm, vec=(Vector(lo) + Vector(hi)) * 0.5, verts=result["verts"])
    return result["verts"]


def sign(name, lines, hang):
    gap = 0.45  # between lines, of a line's height
    margin = 0.06
    texts = []
    for text, height, here in lines:
        obj, width = text_object(text, height, "Here" if here else "Letters")
        texts.append((obj, width, height))
    inner_h = sum(h for _, _, h in texts) + gap * sum(h for _, _, h in texts[1:])
    width = max(w for _, w, _ in texts) + 2 * margin
    height = inner_h + 2 * margin
    thick = 0.02
    # The plate (its back at y 0, its face at -thick), a light border round its face; hung: its middle at the origin
    z0 = -height / 2
    bm = bmesh.new()
    plate = box(bm, (-width / 2, -thick, z0), (width / 2, 0.0, z0 + height))
    border = []
    b = 0.012
    for lo, hi in (((-width / 2, -thick - 0.002, z0), (width / 2, -thick, z0 + b)),
                   ((-width / 2, -thick - 0.002, z0 + height - b), (width / 2, -thick, z0 + height)),
                   ((-width / 2, -thick - 0.002, z0), (-width / 2 + b, -thick, z0 + height)),
                   ((width / 2 - b, -thick - 0.002, z0), (width / 2, -thick, z0 + height))):
        border += box(bm, lo, hi)
    rods = []
    if hang:
        for x in (-width / 2 + 0.08, width / 2 - 0.08):
            rods += box(bm, (x - 0.008, -thick / 2 - 0.008, z0 + height), (x + 0.008, -thick / 2 + 0.008, z0 + height + hang))
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(material("Plate"))
    mesh.materials.append(material("Border"))
    mesh.materials.append(material("Rod"))
    count_plate, count_border = 6, 24
    for i, poly in enumerate(mesh.polygons):
        poly.material_index = 0 if i < count_plate else 1 if i < count_plate + count_border else 2
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    # The lines, centered, from the top down
    z = z0 + height - margin
    for k, (t, w, h) in enumerate(texts):
        if k:
            z -= gap * h
        z -= h
        t.location = (-w / 2, -thick - 0.0005, z)
        bpy.context.view_layer.objects.active = t
        for o in bpy.context.scene.objects:
            o.select_set(o == t)
        bpy.ops.object.transform_apply(location=True)
        # (the converted text's x starts where its first letter does)
        xs = [v.co.x for v in t.data.vertices]
        # (a directory's floors flush left under its centered title; other lines centered)
        left = len(texts) > 2 and k > 0
        widest = max(tw for _, tw, _ in texts[1:]) if left else w
        shift = -widest / 2 - min(xs)
        for v in t.data.vertices:
            v.co.x += shift
    for o in bpy.context.scene.objects:
        o.select_set(o == obj or any(o == t for t, _, _ in texts))
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = name
    for poly in obj.data.polygons:
        poly.use_smooth = False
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
    print(f"{name}: {len(obj.data.vertices)} vertices, {dims.x:.2f} x {dims.y:.2f} x {dims.z:.2f} m; wrote {path}")


def preview(objects, folder):
    os.makedirs(folder, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.light = "STUDIO"
    scene.render.resolution_x = 900
    scene.render.resolution_y = 400
    camera = bpy.data.objects.new("C", bpy.data.cameras.new("C"))
    scene.collection.objects.link(camera)
    scene.camera = camera
    for obj in objects:
        for o in objects:
            o.hide_render = o != obj
        size = max(obj.dimensions.x, obj.dimensions.z)
        target = Vector(obj.location)
        location = target + Vector((0.0, -1.0, 0.1)).normalized() * size * 1.5
        camera.location = location
        camera.rotation_euler = (target - location).to_track_quat("-Z", "Y").to_euler()
        camera.data.lens = 50
        scene.render.filepath = os.path.join(folder, f"{obj.name}.png")
        bpy.ops.render.render(write_still=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    folder = os.path.abspath(argv[argv.index("--preview") + 1]) if "--preview" in argv else None
    only = argv[argv.index("--only") + 1] if "--only" in argv else None
    bpy.ops.wm.read_factory_settings(use_empty=True)
    os.makedirs(OUTPUT, exist_ok=True)
    made = []
    for name, (lines, hang) in SIGNS.items():
        if only and name != only:
            continue
        # (each alone in the scene while it is made: the joins and the selections see only its parts)
        for o in list(bpy.context.scene.objects):
            if o not in made:
                bpy.data.objects.remove(o)
        obj = sign(name, lines, hang)
        export(obj, name)
        made.append(obj)
    if folder:
        preview(made, folder)


main()
