# Makes a model's levels of detail (the engine's model LODs, Model::GetLodCount): lower-detail copies of its meshes,
# written into its glTF beside the full-detail ones, in Blender without its window. The engine draws a model's level n
# (its meshes named <name>_LODn) when the model is far from the camera; level 0 is the model as it is.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/CharacterPoses/make_lods.py -- --model <file.gltf> [--model <another .gltf on the same geometry>] `
#       --lod "triangles=6000 drop=Buckle,Loops tolerance=0.01" --lod "triangles=1500 drop=... tolerance=0.025" `
#       [--preview <file.png>]
#
# Any glTF model, skinned or not (the first --model is read; the others must be the same geometry with other materials,
# as the soldiers' schemes are). Each --lod is a level, from 1:
#   triangles=N   how many triangles the level has in all (its parts decimated by the same ratio)
#   drop=A,B      parts left out of the level: an object (a glTF node with a mesh) or a material, by name
#   keep=A,B      parts taken as they are, not decimated (counted in N)
#   tolerance=M   meters: how far a part that lies on another (clothes on a body) may sink into it (see below)
#   name=S        the level's node and mesh name (default: the geometry's .bin name, then _LOD<n>: Soldier_Player_LOD1)
#
# How a level is made: each part (an object of the model) is copied, the dropped materials' faces removed, decimated
# (Blender's Decimate, collapse: the bone weights and UVs are carried over), its normals made again from its shape. All
# of a level's parts go into one mesh with a primitive per material, so the level is a draw per material, not per part.
# It is weighted to the file's own skin (the joints by name): every clip plays on it as on the full model.
#
# Meshes must not cut into each other (the shooter's rule): a part lying outside another (a pocket, a hem, a boot over the
# body) may sink into it after decimating, the larger part's surface now flatter. For each level, every vertex of a part
# that was outside the largest part (the body) is measured against the decimated body; one inside it by more than the
# level's tolerance (about a pixel at the level's distance: 1 cm at 15 m) is moved out, along the body's normal, to just
# outside it. The bake fails if any is still inside after that.
#
# Writes into each --model: the levels' meshes and nodes (children of the skinned meshes' parent), their geometry in
# <first model's .bin name>_LODs.bin beside it. Run again, it replaces the levels it wrote (the counts before them are kept
# in the file's extras.make_lods). Run it again after anything that writes the model (make_uniform.py writes the soldiers).
# --preview renders the levels side by side in the rest pose (level 0 on the left).
#
# The soldiers (Phase 7, model LODs):
#   --model Soldier_Guard.gltf --model Soldier_Training.gltf
#   --lod "triangles=7500 drop=Buckle,Loops tolerance=0.01"
#   --lod "triangles=1800 drop=Buckle,Loops,MI_Soldier_Guard_Laces,MI_Soldier_Guard_Lens,Belt tolerance=0.025"
#   and Soldier_Player.gltf by itself, with the same two levels (2027-01-02: its shadow and mirror image on a phone)
#   (Phase 8.1: 6000 and 1500 before the gear: a level's parts share its ratio, the gear's share taken from the body's)

import json
import math
import os
import re
import struct
import sys

import bmesh
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
DEFAULT_FOLDER = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "QuaterniusCharacters")
MARKER = "make_lods"


def fail(message):
    print("make_lods: FAILED: " + message)
    sys.exit(1)


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    models, lods, preview = [], [], None
    i = 0
    while i < len(argv):
        if argv[i] == "--model":
            models.append(argv[i + 1])
        elif argv[i] == "--lod":
            level = {"triangles": 0, "drop": [], "keep": [], "tolerance": 0.01, "name": None}
            for item in argv[i + 1].split():
                key, _, value = item.partition("=")
                if key == "triangles":
                    level["triangles"] = int(value)
                elif key in ("drop", "keep"):
                    level[key] = [v for v in value.split(",") if v]
                elif key == "tolerance":
                    level["tolerance"] = float(value)
                elif key == "name":
                    level["name"] = value
                else:
                    fail("unknown --lod setting '%s'" % key)
            if level["triangles"] <= 0:
                fail("a --lod needs triangles=N")
            lods.append(level)
        elif argv[i] == "--preview":
            preview = argv[i + 1]
        else:
            fail("unknown argument '%s'" % argv[i])
        i += 2
    if not models or not lods:
        fail("give --model and at least one --lod")
    models = [m if os.path.isabs(m) else (m if os.path.exists(m) else os.path.join(DEFAULT_FOLDER, m)) for m in models]
    return models, lods, preview


# ---- The glTF file, without the levels an earlier run wrote ----

INDENTS = {}  # each file's indentation (its writer's), kept when it is written again


def load_gltf(path):
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    g = json.loads(text)
    lines = text.splitlines()
    INDENTS[path] = len(lines[1]) - len(lines[1].lstrip(" ")) if len(lines) > 1 and lines[1].startswith(" ") else 2
    before = g.get("extras", {}).get(MARKER)
    if before:
        for key in ("meshes", "nodes", "accessors", "bufferViews", "buffers"):
            g[key] = g[key][:before[key]]
        g["nodes"][before["parent"]]["children"] = before["children"]
        del g["extras"][MARKER]
        if not g["extras"]:
            del g["extras"]
    return g


def save_gltf(path, g, indent=2):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(g, f, indent=indent)  # no newline at the end: as Blender's exporter writes it


# ---- Blender: the model's parts ----

def import_model(g, path):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    # The file as it is without the levels (an earlier run's are left out), beside it so its .bin and maps are found
    scratch = os.path.join(os.path.dirname(path), ".make_lods_source.gltf")
    save_gltf(scratch, g)
    existing = set(bpy.data.objects)
    try:
        # Not merged: a UV seam stays an edge of the mesh, which the decimation keeps (merged, it collapses across seams and
        # smears one side's map onto the other: a hand's skin onto the sleeve). The normals are made across them (welded_normals)
        bpy.ops.import_scene.gltf(filepath=scratch, merge_vertices=False)
    finally:
        os.remove(scratch)
    # The model's meshes (the importer adds a mesh of its own too: the bones' display shape)
    mesh_nodes = {n.get("name") for n in g["nodes"] if "mesh" in n}
    parts = [o for o in bpy.data.objects if o.type == "MESH" and o not in existing and o.name in mesh_nodes]
    for obj in existing:
        bpy.data.objects.remove(obj)  # whatever the empty start has (not the model's)
    if not parts:
        fail("no meshes in " + path)
    return parts


def to_gltf(v):
    return (v[0], v[2], -v[1])  # Blender's Z up to glTF's Y up (as the importer turned it)


def check_space(g, parts):
    # The parts' vertices, turned back, must be where the file has them: the levels are written in the same space
    for obj in parts:
        node = next((n for n in g["nodes"] if n.get("name") == obj.name and "mesh" in n), None)
        if node is None:
            fail("part '%s' has no node of that name in the file" % obj.name)
        lo, hi = [1e9] * 3, [-1e9] * 3
        for p in g["meshes"][node["mesh"]]["primitives"]:
            a = g["accessors"][p["attributes"]["POSITION"]]
            lo = [min(x, y) for x, y in zip(lo, a["min"])]
            hi = [max(x, y) for x, y in zip(hi, a["max"])]
        co = [to_gltf(obj.matrix_world @ v.co) for v in obj.data.vertices]
        mine_lo = [min(c[i] for c in co) for i in range(3)]
        mine_hi = [max(c[i] for c in co) for i in range(3)]
        if max(abs(x - y) for x, y in zip(lo + hi, mine_lo + mine_hi)) > 1e-3:
            fail("part '%s' isn't in the file's space after importing (%s %s, file %s %s)" % (obj.name, mine_lo, mine_hi, lo, hi))


def material_index(g, name):
    names = [m.get("name") for m in g.get("materials", [])]
    if name in names:
        return names.index(name)
    base = re.sub(r"\.\d{3}$", "", name)  # the importer's copy of a material used with other vertex data
    if base in names:
        return names.index(base)
    fail("material '%s' isn't in the file" % name)


def triangles_of(obj):
    return sum(len(p.vertices) - 2 for p in obj.data.polygons)


def copy_part(obj, drop_materials):
    dup = obj.copy()
    dup.data = obj.data.copy()
    dup.modifiers.clear()
    bpy.context.scene.collection.objects.link(dup)
    bm = bmesh.new()
    bm.from_mesh(dup.data)
    dropped = {i for i, m in enumerate(dup.data.materials) if m and (m.name in drop_materials or re.sub(r"\.\d{3}$", "", m.name) in drop_materials)}
    if dropped:
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index in dropped], context="FACES")
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.to_mesh(dup.data)
    bm.free()
    return dup


def decimate(obj, ratio):
    if ratio >= 0.999:
        return
    mod = obj.modifiers.new("Decimate", "DECIMATE")
    mod.decimate_type = "COLLAPSE"
    mod.ratio = max(ratio, 0.002)
    mod.use_collapse_triangulate = True
    with bpy.context.temp_override(object=obj, active_object=obj, selected_objects=[obj]):
        bpy.ops.object.modifier_apply(modifier=mod.name)


def remake_normals(obj):
    mesh = obj.data
    if mesh.has_custom_normals:
        with bpy.context.temp_override(object=obj, active_object=obj, selected_objects=[obj]):
            bpy.ops.mesh.customdata_custom_splitnormals_clear()
    mesh.shade_smooth()
    mesh.set_sharp_from_angle(angle=math.radians(60.0))


def bvh_of(obj):
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.transform(obj.matrix_world)
    tree = BVHTree.FromBMesh(bm)
    bm.free()
    return tree


def signed_distance(tree, point):
    location, normal, _, distance = tree.find_nearest(point)
    if location is None:
        return 1e9, Vector((0, 0, 1))
    return (point - location).dot(normal), normal


NEAR = 0.03  # meters: a body vertex this near a part, under it, is covered by it


def fix_intersections(body_before, body, pairs, tolerance):
    # Both ways: a vertex of a part that lay outside the full body and sinks into the decimated one by more than the
    # tolerance is moved out of it; a vertex of the decimated body that lay under a part (within NEAR of it) and comes out
    # through the decimated part by more than the tolerance is moved back under it. pairs: (the full part, its copy)
    before = bvh_of(body_before)
    parts_before = [(bvh_of(full), copy) for full, copy in pairs]
    moved, deepest = 0, 0.0
    where = {}
    for attempt in range(4):
        after = bvh_of(body)
        found = 0
        for _, part in pairs:
            world = part.matrix_world
            inverse = world.inverted()
            for v in part.data.vertices:
                p = world @ v.co
                outside, _ = signed_distance(before, p)
                if outside < 0.0:
                    continue  # inside the body already (eyes in their sockets)
                depth, normal = signed_distance(after, p)
                if -NEAR <= depth < -tolerance:  # deeper: not this part's place on the body (an edge decimated away)
                    found += 1
                    where[part.name] = where.get(part.name, 0) + 1
                    deepest = max(deepest, -depth)
                    v.co = inverse @ (p + normal * (-depth + tolerance * 0.25))
        world = body.matrix_world
        inverse = world.inverted()
        for full_tree, part in parts_before:
            part_tree = bvh_of(part)
            for v in body.data.vertices:
                p = world @ v.co
                under, _ = signed_distance(full_tree, p)
                if under >= 0.0 or under < -NEAR:
                    continue  # not covered by the part
                out, normal = signed_distance(part_tree, p)
                if tolerance < out <= NEAR:
                    found += 1
                    where["body under " + part.name] = where.get("body under " + part.name, 0) + 1
                    deepest = max(deepest, out)
                    v.co = inverse @ (p - normal * (out + tolerance * 0.25))
        if found == 0:
            print("make_lods:   moved: " + (", ".join("%s %d" % item for item in sorted(where.items())) or "none"))
            return moved, deepest
        moved += found
        for _, part in pairs:
            part.data.update()
        body.data.update()
    fail("parts and the body still cut into each other by more than %.3f m after moving %d vertices" % (tolerance, moved))


# ---- The levels' geometry into glTF buffers ----

class Writer:
    def __init__(self, g, joints):
        self.g = g
        self.data = bytearray()
        self.buffer = len(g["buffers"])
        self.joints = joints  # joint name -> index in the skin (None: not skinned)

    def view(self, payload, target):
        while len(self.data) % 4:
            self.data.append(0)
        self.g["bufferViews"].append({"buffer": self.buffer, "byteLength": len(payload), "byteOffset": len(self.data), "target": target})
        self.data += payload
        return len(self.g["bufferViews"]) - 1

    def accessor(self, values, component, kind, target, minmax=False):
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[kind]
        code = {5126: "f", 5123: "H", 5125: "I"}[component]
        flat = [x for v in values for x in (v if width > 1 else (v,))]
        entry = {"bufferView": self.view(struct.pack("<%d%s" % (len(flat), code), *flat), target), "componentType": component,
                 "count": len(values), "type": kind}
        if minmax:
            entry["min"] = [min(v[i] for v in values) for i in range(width)]
            entry["max"] = [max(v[i] for v in values) for i in range(width)]
        self.g["accessors"].append(entry)
        return len(self.g["accessors"]) - 1


SHARP_ANGLE = 60.0  # degrees: faces meeting at more than this keep their own normals (a sole's rim)


def welded_normals(obj):
    # Each corner's normal: the area-weighted normals of the faces around its vertex's place, the faces of every vertex
    # there (the seams' split vertices too), less those turned by more than SHARP_ANGLE from the corner's own face
    mesh = obj.data
    place = [tuple(round(c * 1e5) for c in v.co) for v in mesh.vertices]
    around = {}
    for poly in mesh.polygons:
        for vertex in poly.vertices:
            around.setdefault(place[vertex], []).append(poly.index)
    limit = math.cos(math.radians(SHARP_ANGLE))
    normals = [None] * len(mesh.loops)
    for poly in mesh.polygons:
        own = poly.normal
        for loop in poly.loop_indices:
            total = Vector((0.0, 0.0, 0.0))
            for other in around[place[mesh.loops[loop].vertex_index]]:
                face = mesh.polygons[other]
                if face.normal.dot(own) >= limit:
                    total += face.normal * face.area
            normals[loop] = total.normalized() if total.length > 1e-12 else own.copy()
    return normals


def level_primitives(g, parts, joints):
    # Every triangle of the level's parts, by material: its vertices (position, normal, UV, joints, weights), each once
    groups = {}
    for obj in parts:
        mesh = obj.data
        world = obj.matrix_world
        turn = world.to_3x3().inverted().transposed()
        uv = mesh.uv_layers[0].data if mesh.uv_layers else None
        names = {vg.index: vg.name for vg in obj.vertex_groups}
        normals = welded_normals(obj)
        for poly in mesh.polygons:
            material = material_index(g, mesh.materials[poly.material_index].name)
            group = groups.setdefault(material, {"keys": {}, "vertices": [], "indices": []})
            for loop in poly.loop_indices:
                vertex = mesh.vertices[mesh.loops[loop].vertex_index]
                position = to_gltf(world @ vertex.co)
                normal = to_gltf((turn @ normals[loop]).normalized())
                texcoord = (uv[loop].uv[0], 1.0 - uv[loop].uv[1]) if uv else (0.0, 0.0)
                key = (obj.name, vertex.index, round(normal[0], 4), round(normal[1], 4), round(normal[2], 4), round(texcoord[0], 5), round(texcoord[1], 5))
                index = group["keys"].get(key)
                if index is None:
                    weights = []
                    if joints is not None:
                        weights = sorted(((e.weight, joints[names[e.group]]) for e in vertex.groups
                                          if e.weight > 0.0 and names.get(e.group) in joints), reverse=True)[:4]
                        if not weights:
                            fail("a vertex of '%s' has no bone weights" % obj.name)
                    total = sum(w for w, _ in weights) or 1.0
                    weights = [(w / total, j) for w, j in weights] + [(0.0, 0)] * (4 - len(weights))
                    index = len(group["vertices"])
                    group["keys"][key] = index
                    group["vertices"].append((position, normal, texcoord, tuple(j for _, j in weights), tuple(w for w, _ in weights)))
                group["indices"].append(index)
    return groups


def write_level(writer, groups, name, skinned):
    g = writer.g
    primitives = []
    for material in sorted(groups):
        vertices, indices = groups[material]["vertices"], groups[material]["indices"]
        attributes = {
            "POSITION": writer.accessor([v[0] for v in vertices], 5126, "VEC3", 34962, minmax=True),
            "NORMAL": writer.accessor([v[1] for v in vertices], 5126, "VEC3", 34962),
            "TEXCOORD_0": writer.accessor([v[2] for v in vertices], 5126, "VEC2", 34962),
        }
        if skinned:
            attributes["JOINTS_0"] = writer.accessor([v[3] for v in vertices], 5123, "VEC4", 34962)
            attributes["WEIGHTS_0"] = writer.accessor([v[4] for v in vertices], 5126, "VEC4", 34962)
        component = 5123 if len(vertices) < 65536 else 5125
        primitives.append({"attributes": attributes, "indices": writer.accessor(indices, component, "SCALAR", 34963), "material": material})
    g["meshes"].append({"name": name, "primitives": primitives})
    node = {"name": name, "mesh": len(g["meshes"]) - 1}
    if skinned:
        node["skin"] = 0
    g["nodes"].append(node)
    return len(g["nodes"]) - 1


def parent_of_meshes(g):
    for i, n in enumerate(g["nodes"]):
        for child in n.get("children", []):
            if "mesh" in g["nodes"][child]:
                return i
    fail("the file's meshes have no parent node (a scene root): not supported")


# ---- Preview ----

def render_preview(path, levels):
    scene = bpy.context.scene
    for obj in bpy.data.objects:
        if obj.type == "MESH":
            obj.hide_render = True
    for mat in bpy.data.materials:
        if mat.node_tree:
            bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
            if bsdf:
                mat.diffuse_color = tuple(bsdf.inputs["Base Color"].default_value)
    width = 0.0
    for column, parts in enumerate(levels):
        for obj in parts:
            obj.hide_render = False
            obj.location.x += column * 2.2
        width = column * 2.2
    camera = bpy.data.objects.new("PreviewCamera", bpy.data.cameras.new("PreviewCamera"))
    scene.collection.objects.link(camera)
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = width + 2.4
    camera.location = (width * 0.5, -6.0, 0.95)
    camera.rotation_euler = (math.radians(90.0), 0.0, 0.0)
    scene.camera = camera
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.world = bpy.data.worlds.new("PreviewWorld")
    scene.world.color = (0.55, 0.6, 0.65)
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.display.shading.show_cavity = False
    scene.render.resolution_x = int(700 * len(levels))
    scene.render.resolution_y = int(700 * len(levels) * 2.0 / (width + 2.4))
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    print("make_lods: preview " + path)


def main():
    models, lods, preview = parse_args()
    files = [load_gltf(m) for m in models]
    g = files[0]
    for other, path in zip(files[1:], models[1:]):
        if [b["uri"] for b in other["buffers"]] != [b["uri"] for b in g["buffers"]] or len(other["meshes"]) != len(g["meshes"]) or \
                len(other.get("materials", [])) != len(g.get("materials", [])):
            fail("'%s' isn't the same geometry as '%s'" % (path, models[0]))
    parts = import_model(g, models[0])
    check_space(g, parts)
    skinned = bool(g.get("skins"))
    joints = {g["nodes"][j]["name"]: i for i, j in enumerate(g["skins"][0]["joints"])} if skinned else None
    body = max(parts, key=triangles_of)
    full = sum(triangles_of(p) for p in parts)
    print("make_lods: '%s': %d parts, %d triangles; the body: '%s'" % (os.path.basename(models[0]), len(parts), full, body.name))

    stem = os.path.splitext(g["buffers"][0]["uri"])[0]  # the geometry's name, shared by the models written
    lod_bin = stem + "_LODs.bin"
    built = []
    for number, level in enumerate(lods, start=1):
        copies = [copy_part(p, level["drop"]) for p in parts if p.name not in level["drop"]]
        copies = [c for c in copies if len(c.data.polygons) > 0]
        source = {c: p for c, p in zip(copies, [p for p in parts if p.name not in level["drop"]])}
        kept = [c for c in copies if source[c].name in level["keep"]]
        reduce = [c for c in copies if c not in kept]
        kept_count = sum(triangles_of(c) for c in kept)
        reduce_count = sum(triangles_of(c) for c in reduce)
        ratio = max(level["triangles"] - kept_count, 0) / max(reduce_count, 1)
        for c in reduce:
            decimate(c, ratio)
        for c in copies:
            remake_normals(c)
        body_copy = next((c for c in copies if source[c] is body), None)
        moved, deepest = (0, 0.0)
        if body_copy is not None:
            moved, deepest = fix_intersections(body, body_copy, [(source[c], c) for c in copies if c is not body_copy], level["tolerance"])
            for c in copies:
                remake_normals(c)
        level["parts"] = copies
        level["count"] = sum(triangles_of(c) for c in copies)
        print("make_lods: LOD%d: %d triangles (asked %d), %s; %d vertices moved where parts and the body cut into each other (deepest %.1f mm)" % (
            number, level["count"], level["triangles"], ", ".join("%s %d" % (source[c].name, triangles_of(c)) for c in copies), moved, deepest * 1000.0))
        built.append(level)

    # Each model: the levels' meshes and nodes, their geometry in one .bin (written once, the same for every model)
    folder = os.path.dirname(models[0])
    payload = None
    for gltf, path in zip(files, models):
        counts = {key: len(gltf[key]) for key in ("meshes", "nodes", "accessors", "bufferViews", "buffers")}
        parent = parent_of_meshes(gltf)
        children = list(gltf["nodes"][parent].get("children", []))
        writer = Writer(gltf, joints)
        gltf["buffers"].append({"byteLength": 0, "uri": lod_bin})
        for number, level in enumerate(built, start=1):
            groups = level_primitives(g, level["parts"], joints)
            node = write_level(writer, groups, level["name"] or "%s_LOD%d" % (stem, number), skinned)
            gltf["nodes"][parent].setdefault("children", []).append(node)
            print("make_lods: %s LOD%d: %d draws (materials)" % (os.path.basename(path), number, len(groups)))
        gltf["buffers"][writer.buffer]["byteLength"] = len(writer.data)
        if payload is not None and payload != writer.data:
            fail("the levels' geometry came out different for '%s'" % path)
        payload = writer.data
        counts["parent"], counts["children"] = parent, children
        gltf.setdefault("extras", {})[MARKER] = counts
        save_gltf(path, gltf, INDENTS.get(path, 2))
        print("make_lods: wrote " + path)
    with open(os.path.join(folder, lod_bin), "wb") as f:
        f.write(payload)
    print("make_lods: wrote %s (%d KB)" % (os.path.join(folder, lod_bin), len(payload) // 1024))

    if preview:
        render_preview(preview, [parts] + [level["parts"] for level in built])


main()
