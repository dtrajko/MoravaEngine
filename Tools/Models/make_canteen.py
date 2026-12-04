# Makes the base's canteen furniture (the shooter's plan, Phase 6.5; the user: "better prefabs for canteen tables and
# benches ... with more details"): a mess hall table and its bench, low poly in the pickups' look (flat colors, bevelled
# hard edges), in Blender without its window.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Models/make_canteen.py -- [--preview <folder>]
#
# Writes Projects/Outpost/Assets/Models/Furniture/:
#   Canteen_Table.glb   2.4 x 0.9 m, its top at 0.75 m: a laminate top (bevelled, a dark edge band) on a steel tube
#                       frame: aprons under the top, four square legs with rubber feet, the end frames' low rails and a
#                       stretcher between them
#   Canteen_Bench.glb   2.2 x 0.32 m, its seat at 0.45 m: a wooden seat on a steel frame: legs with feet, a rail
#                       under the seat each end, and a foot rail along it
#
# Each stands on its origin (the floor), x along its length, y across, z up in Blender (the export turns it Y up).
# The prefabs (Projects/Outpost/Assets/Prefabs/Canteen_Table.mprefab, Canteen_Bench.mprefab) give each one Box collider
# round it; the level builder places them ("Props"). Everything is generated: edits by hand in Blender are lost.

import bpy
import bmesh
import os
import sys
from mathutils import Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUTPUT = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "Furniture")

# Base color, metallic, roughness
COLORS = {
    "Laminate": ((0.56, 0.53, 0.46, 1.0), 0.0, 0.45),   # a pale grey-beige top
    "EdgeBand": ((0.09, 0.08, 0.07, 1.0), 0.0, 0.5),    # its dark edge
    "Steel": ((0.16, 0.17, 0.17, 1.0), 0.7, 0.45),      # the frames: dark painted steel
    "Rubber": ((0.02, 0.02, 0.02, 1.0), 0.0, 0.8),
    "Wood": ((0.36, 0.22, 0.11, 1.0), 0.0, 0.6),        # the bench's seat
}
MATERIALS = {}


def material(name):
    if name in MATERIALS:
        return MATERIALS[name]
    color, metallic, roughness = COLORS[name]
    m = bpy.data.materials.new(f"MI_Canteen_{name}")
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

    def box(self, lo, hi, mat, bevel=0.0):
        """A box from lo to hi (x, y, z), its edges bevelled by `bevel` meters"""
        lo, hi = Vector(lo), Vector(hi)
        before = set(self.bm.faces)
        result = bmesh.ops.create_cube(self.bm, size=1.0)
        verts = result["verts"]
        bmesh.ops.scale(self.bm, vec=hi - lo, verts=verts)
        bmesh.ops.translate(self.bm, vec=(lo + hi) * 0.5, verts=verts)
        if bevel > 0.0:
            edges = list({e for v in verts for e in v.link_edges})
            bmesh.ops.bevel(self.bm, geom=edges, offset=bevel, segments=2, affect="EDGES", profile=0.5)
        # (every face this part added: the bevel makes its sides' faces again, not only the strips between them)
        index = self.slot(mat)
        for f in self.bm.faces:
            if f not in before:
                f.material_index = index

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


def tube_x(b, x0, x1, y, z, s, mat="Steel"):
    """A square tube along x, s across, its middle at (y, z)"""
    b.box((x0, y - s / 2, z - s / 2), (x1, y + s / 2, z + s / 2), mat, bevel=0.004)


def tube_y(b, x, y0, y1, z, s, mat="Steel"):
    b.box((x - s / 2, y0, z - s / 2), (x + s / 2, y1, z + s / 2), mat, bevel=0.004)


def leg(b, x, y, z0, z1, s):
    """A square leg from z0 to z1 with a rubber foot under it"""
    b.box((x - s / 2, y - s / 2, z0 + 0.015), (x + s / 2, y + s / 2, z1), "Steel", bevel=0.004)
    b.box((x - s / 2 - 0.006, y - s / 2 - 0.006, z0), (x + s / 2 + 0.006, y + s / 2 + 0.006, z0 + 0.015), "Rubber", bevel=0.003)


def table():
    b = Builder("Canteen_Table")
    L, W, H = 2.4, 0.9, 0.75
    top = 0.03
    # The top: laminate over a dark edge band (the band a few millimeters proud all round, the laminate on it)
    # (the laminate 12 mm thick, bevelled 2.5 mm: a bevel near half a part's thickness collapses its face)
    b.box((-L / 2, -W / 2, H - top), (L / 2, W / 2, H - 0.01), "EdgeBand", bevel=0.006)
    b.box((-L / 2 + 0.004, -W / 2 + 0.004, H - 0.012), (L / 2 - 0.004, W / 2 - 0.004, H), "Laminate", bevel=0.0025)
    # The frame: aprons under the top (long and short), legs in from the corners, the end frames' low rails, a stretcher
    s, inset_x, inset_y = 0.045, 0.16, 0.08
    za = H - top - 0.025
    lx, ly = L / 2 - inset_x, W / 2 - inset_y
    for y in (-ly, ly):
        tube_x(b, -lx, lx, y, za, 0.04)
    for x in (-lx, lx):
        tube_y(b, x, -ly, ly, za, 0.04)
        for y in (-ly, ly):
            leg(b, x, y, 0.0, za - 0.02, s)
        tube_y(b, x, -ly, ly, 0.14, 0.035)          # the end frame's low rail
    tube_x(b, -lx, lx, 0.0, 0.14, 0.04)              # the stretcher between the end frames
    return b.finish()


def bench():
    b = Builder("Canteen_Bench")
    L, W, H = 2.2, 0.32, 0.45
    seat = 0.035
    b.box((-L / 2, -W / 2, H - seat), (L / 2, W / 2, H), "Wood", bevel=0.008)
    s = 0.04
    lx, ly = L / 2 - 0.18, W / 2 - 0.05
    za = H - seat - 0.02
    for x in (-lx, lx):
        tube_y(b, x, -ly, ly, za, 0.035)             # the rail under the seat
        for y in (-ly, ly):
            leg(b, x, y, 0.0, za - 0.0175, s)
        tube_y(b, x, -ly, ly, 0.1, 0.03)             # the end's low rail
    tube_x(b, -lx, lx, 0.0, 0.1, 0.035)              # the foot rail along it
    return b.finish()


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
    scene.render.resolution_x = 700
    scene.render.resolution_y = 450
    camera = bpy.data.objects.new("C", bpy.data.cameras.new("C"))
    scene.collection.objects.link(camera)
    scene.camera = camera
    for obj in objects:
        for o in objects:
            o.hide_render = o != obj
        dims = obj.dimensions
        radius = max(dims.x, dims.y, dims.z)
        target = Vector((0, 0, dims.z * 0.4))
        location = target + Vector((0.9, -1.6, 0.8)).normalized() * radius * 1.6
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
    objects = [table(), bench()]
    for obj in objects:
        export(obj, obj.name)
    if folder:
        preview(objects, folder)


main()
