# Brings the soldiers' mesh parts in scenes and prefabs up to date with their models (the shooter's plan, Phase 8.1), after
# make_uniform.py changed which meshes a soldier has (the gear added a helmet, a vest and a holster).
#
#   python Tools/CharacterPoses/update_soldier_parts.py [files...]
#
# (default: Projects/Outpost's Guard prefab, its Base, Greybox and MainMenu scenes, Tools/Testing/Outpost_Dummies.mscene-part)
#
# Why: a model's entity in a scene has a part (MeshPart) per mesh, by its index in the model (SourceMeshIndex), with its
# material. The scene loader takes the parts as they are: a mesh no part uses is left out (taken as removed in the
# scene), and a part keeps its index even when the model's meshes moved. Opening a scene in the editor brings untouched
# prefab instances up to date, but the game's player doesn't, and the player's body isn't a prefab: so the files.
#
# What: for each entity whose Model is a soldier's glTF (Soldier_<scheme>.gltf), its parts are matched to the model's
# meshes by name (a part is named after its mesh: the glTF mesh's name, "-<n>" after it when it has several primitives),
# each gets its mesh's index now; a part whose mesh is gone is removed; a mesh without a part gets one (named after it, no
# material of its own: the model's, as a new model's part has; an ID after the others of its root entity's, free in the
# file). The meshes' order is the engine's: the glTF's nodes depth first, the levels of detail (*_LOD<n>) not counted.
# The files' line ends are kept. Running it again changes nothing.

import json
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
PROJECT = os.path.join(ROOT, "Projects", "Outpost")
DEFAULT_FILES = [os.path.join(PROJECT, "Assets", "Prefabs", "Guard.mprefab")] + \
    [os.path.join(PROJECT, "Scenes", name) for name in ("Base.mscene", "Greybox.mscene", "MainMenu.mscene")] + \
    [os.path.join(ROOT, "Tools", "Testing", "Outpost_Dummies.mscene-part")]
SOLDIER = re.compile(r"(?m)^    Model:\n      File: (Assets/Models/QuaterniusCharacters/Soldier_\w+\.gltf)$")


def mesh_names(gltf_path):
    """The model's meshes as the engine has them, in its order: (name, material name)."""
    with open(gltf_path, encoding="utf-8-sig") as f:
        g = json.load(f)
    meshes = []

    def walk(index):
        node = g["nodes"][index]
        if "mesh" in node and not re.search(r"_LOD\d+$", node.get("name", "")):
            mesh = g["meshes"][node["mesh"]]
            primitives = mesh["primitives"]
            for k, primitive in enumerate(primitives):
                material = g["materials"][primitive["material"]]["name"] if "material" in primitive else None
                meshes.append((mesh["name"] if len(primitives) == 1 else f"{mesh['name']}-{k}", material))
        for child in node.get("children", []):
            walk(child)

    for index in g["scenes"][g.get("scene", 0)]["nodes"]:
        walk(index)
    return meshes


def blocks_of(text):
    """The file split into its head and its entities' blocks (each from its '  - ID: ' line)."""
    parts = re.split(r"(?m)^(?=  - ID: )", text)
    return parts[0], parts[1:]


def field(block, pattern):
    match = re.search(pattern, block, re.M)
    return match.group(1) if match else None


def update(path):
    with open(path, "rb") as f:
        raw = f.read().decode("utf-8")
    crlf = "\r\n" in raw
    text = raw.replace("\r\n", "\n")
    head, blocks = blocks_of(text)
    ids = [int(field(b, r"^  - ID: (\d+)")) for b in blocks]
    parents = [int(field(b, r"^    Parent: (\d+)") or 0) for b in blocks]
    by_id = {i: k for k, i in enumerate(ids)}
    used = set(ids)
    models_dir = os.path.join(PROJECT)
    changes = []
    inserts = {}  # block index after which new blocks go
    removed = set()

    def root_of(k):
        while parents[k] and parents[k] in by_id:
            k = by_id[parents[k]]
        return k

    def subtree_ids(root):
        result, todo = [], [ids[root]]
        while todo:
            current = todo.pop()
            result.append(current)
            todo += [ids[k] for k in range(len(blocks)) if parents[k] == current]
        return result

    for k, block in enumerate(blocks):
        match = SOLDIER.search(block)
        if not match:
            continue
        meshes = mesh_names(os.path.join(models_dir, match.group(1)))
        index_of = {name: i for i, (name, _) in enumerate(meshes)}
        parts = [p for p in range(len(blocks)) if parents[p] == ids[k] and "\n    MeshPart:\n" in blocks[p]]
        if not parts:
            continue  # (no parts in the file: the loader makes one per mesh)
        have = set()
        for p in parts:
            name = field(blocks[p], r"^    Name: (.*)$")
            if name not in index_of:
                removed.add(p)
                changes.append(f"removed part '{name}'")
                continue
            have.add(name)
            old = int(field(blocks[p], r"^      SourceMeshIndex: (\d+)$"))
            if old != index_of[name]:
                blocks[p] = re.sub(r"(?m)^      SourceMeshIndex: \d+$", f"      SourceMeshIndex: {index_of[name]}", blocks[p])
                changes.append(f"'{name}' {old} -> {index_of[name]}")
        missing = [(i, name) for i, (name, _) in enumerate(meshes) if name not in have]
        if not missing:
            continue
        next_id = max(subtree_ids(root_of(k))) + 1
        new_blocks = []
        for i, name in missing:
            while next_id in used:
                next_id += 1
            used.add(next_id)
            new_blocks.append(f"  - ID: {next_id}\n    Name: {name}\n    Parent: {ids[k]}\n    Transform:\n"
                              f"      Translation: [0, 0, 0]\n      Rotation: [0, -0, 0]\n      Scale: [1, 1, 1]\n"
                              f"    MeshPart:\n      SourceMeshIndex: {i}\n")
            changes.append(f"added part '{name}' ({i}, ID {next_id})")
        inserts.setdefault(max(parts), []).extend(new_blocks)

    if not changes:
        print(f"{os.path.relpath(path, ROOT)}: up to date")
        return
    out = [head]
    for k, block in enumerate(blocks):
        if k not in removed:
            out.append(block)
        out += inserts.get(k, [])
    text = "".join(out)
    if crlf:
        text = text.replace("\n", "\r\n")
    with open(path, "wb") as f:
        f.write(text.encode("utf-8"))
    print(f"{os.path.relpath(path, ROOT)}: {len(changes)} changes, e.g. {'; '.join(changes[:4])}")


def main():
    files = sys.argv[1:] or DEFAULT_FILES
    for path in files:
        if os.path.exists(path):
            update(os.path.abspath(path))


if __name__ == "__main__":
    main()
