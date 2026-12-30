"""
A scene made from another (docs/games/Shooter_Plan.html, Phase 10.1: the base by night from the base by day): the base
scene with a few changes, written again whenever the base changes, so the two stay one level.

    python Tools/LevelBuilder/make_variant.py Projects/Outpost/Levels/BaseNight.variant.json

The variant's data file:

    {
      "Base": "../Scenes/Base.mscene",        the scene it is made from
      "Scene": "../Scenes/BaseNight.mscene",  the scene it writes
      "Own": [1002, 1003, [1900, 1999]],      its own entities (IDs, or [first, last]), each with its children: kept from
                                              the variant's scene as edited in the editor (taken from the base the first
                                              time); one that the base hasn't, made in the variant, kept too (at the end)
      "OwnSections": ["EditorCamera"],        the scene file's sections (before Entities) kept from the variant's scene
      "Remove": [4400, "Exit Road"],          the base's entities (and their children) the variant hasn't: IDs, or
                                              names (* and ? as in file names)
      "Set": [                                fields changed on the base's entities, by name (* and ? as in file names)
        { "Match": "Floodlight *", "Values": { "SpotLight.Enabled": true } }   (only those with the component)
        { "Match": "Mission", "Values": { "Script.ParSeconds": { "Float": 480 } } }   a script's field: its type and
                                              value as the scene writes them (added if the entity hasn't it yet)
        { "Match": "Server Terminal", "Values": { "Script": null } }   a component taken off (the model stays)
      ]
    }

Everything else is the base's, as it is: an edit in the editor to one of the variant's entities that isn't its own is
lost on the next run (the script lists the entities it changed). Also: the variant's navmesh is the base's (its .mnav
copied: the same level), its .meta made once (a new asset ID), and the project's Build list gets it. The level builder
runs a level's variants itself after writing its scene (the level's "Variants"). The scene keeps the base's line ends.
"""

import fnmatch
import json
import os
import random
import re
import shutil
import sys


def read_scene(path):
    with open(path, "rb") as f:
        raw = f.read().decode("utf-8")
    newline = "\r\n" if "\r\n" in raw else "\n"
    text = raw.replace("\r\n", "\n")
    head, sep, body = text.partition("Entities:\n")
    if not sep:
        raise SystemExit(f"make_variant: {path} has no Entities")
    blocks = [b for b in re.split(r"(?m)^(?=  - ID: )", body) if b]
    if blocks and not blocks[0].startswith("  - ID: "):
        raise SystemExit(f"make_variant: {path}: something before the first entity")
    return head, blocks, newline


def block_id(block):
    return int(block.split()[2])


def block_parent(block):
    m = re.search(r"(?m)^    Parent: (\d+)$", block)
    return int(m.group(1)) if m else 0


def block_name(block):
    m = re.search(r"(?m)^    Name: (.*)$", block)
    return m.group(1) if m else ""


def with_children(roots, blocks):
    """The IDs and all their children's, down the tree"""
    children = {}
    for b in blocks:
        children.setdefault(block_parent(b), []).append(block_id(b))
    found, stack = set(), list(roots)
    while stack:
        i = stack.pop()
        if i not in found:
            found.add(i)
            stack.extend(children.get(i, []))
    return found


def id_set(items):
    ids = set()
    for item in items:
        if isinstance(item, list):
            ids.update(range(item[0], item[1] + 1))
        else:
            ids.add(item)
    return ids


def sections(head):
    """The scene file's top-level sections before Entities, by name: (name, text)"""
    parts = re.split(r"(?m)^(?=[A-Za-z]\w*:)", head)
    return [(p.split(":", 1)[0], p) for p in parts if p]


def value_text(value):
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, int):
        return str(value)  # (an asset's ID: 19 digits)
    if isinstance(value, float):
        return f"{value:g}"
    if isinstance(value, list):
        return "[" + ", ".join(value_text(v) for v in value) + "]"
    return str(value)


def script_value_text(value):
    """A script field's value as the scene writes it: {"String": "..."} -> {String: "..."}; a prefab's two keys,
    {"Prefab": "Assets/Prefabs/X.mprefab", "PrefabID": 123} -> {Prefab: Assets/Prefabs/X.mprefab, PrefabID: 123}"""
    if not isinstance(value, dict) or not value:
        raise SystemExit(f"make_variant: a script field's value is {{\"Type\": value}}, not {value!r}")
    parts = []
    for kind, v in value.items():
        if kind == "String":
            text = '"' + str(v).replace("\\", "\\\\").replace('"', '\\"') + '"'
        else:
            text = value_text(v)
        parts.append(f"{kind}: {text}")
    return "{" + ", ".join(parts) + "}"


def set_script_field(block, field, value):
    """A script's field set (or added at the end of its Fields); None where the entity has no Script"""
    lines = block.split("\n")
    try:
        start = lines.index("    Script:")
    except ValueError:
        return None
    end = start + 1
    while end < len(lines) and lines[end].startswith("      "):
        end += 1
    line = f"        {field}: {script_value_text(value)}"
    for k in range(start + 1, end):
        if lines[k].startswith(f"        {field}: "):
            lines[k] = line
            return "\n".join(lines)
    if "      Fields:" not in lines[start + 1:end]:
        lines.insert(end, "      Fields:")
        end += 1
    lines.insert(end, line)
    return "\n".join(lines)


def remove_component(block, component):
    """A component taken off an entity (its line and the lines under it); None where it has none"""
    lines = block.split("\n")
    for k, line in enumerate(lines):
        if line == f"    {component}:" or line.startswith(f"    {component}: "):
            end = k + 1
            while end < len(lines) and lines[end].startswith("      "):
                end += 1
            return "\n".join(lines[:k] + lines[end:])
    return None


# A component's fields that a scene leaves out while they have their usual value: set, they are added
OPTIONAL_FIELDS = {"Model": {"CastShadows", "Visible", "HiddenInMainView"}}


def set_field(block, path, value):
    """A component's field (Component.Field, a line of its own) set in an entity's text; None where it has none. An
    asset's File set (Model.File): its FileID goes, the engine finds the asset by its file (the editor's save writes the
    new one's)"""
    component, _, field = path.partition(".")
    if value is None and not field:
        return remove_component(block, component)
    if component == "Script":
        return set_script_field(block, field, value)
    lines = block.split("\n")
    try:
        start = lines.index(f"    {component}:")
    except ValueError:
        return None
    end = start + 1
    for k in range(start + 1, len(lines)):
        line = lines[k]
        if not line.startswith("      "):
            break
        end = k + 1
        if line.startswith(f"      {field}: "):
            lines[k] = f"      {field}: {value_text(value)}"
            if field == "File" and k + 1 < len(lines) and lines[k + 1].startswith("      FileID: "):
                del lines[k + 1]
            return "\n".join(lines)
    if field in OPTIONAL_FIELDS.get(component, ()):
        lines.insert(end, f"      {field}: {value_text(value)}")
        return "\n".join(lines)
    return None


def make_variant(spec_path):
    with open(spec_path, encoding="utf-8") as f:
        spec = json.load(f)
    folder = os.path.dirname(os.path.abspath(spec_path))
    base_path = os.path.normpath(os.path.join(folder, spec["Base"]))
    scene_path = os.path.normpath(os.path.join(folder, spec["Scene"]))
    name = os.path.splitext(os.path.basename(scene_path))[0]

    head, blocks, newline = read_scene(base_path)
    old_head, old_blocks = "", []
    if os.path.exists(scene_path):
        old_head, old_blocks, _ = read_scene(scene_path)
    old = {block_id(b): b for b in old_blocks}

    own_roots = id_set(spec.get("Own", []))
    own = with_children(own_roots, blocks) | with_children(own_roots, old_blocks)
    remove = spec.get("Remove", [])
    names = [r for r in remove if isinstance(r, str)]
    remove_ids = id_set([r for r in remove if not isinstance(r, str)])
    for pattern in names:
        found = {block_id(b) for b in blocks if fnmatch.fnmatchcase(block_name(b), pattern)}
        if not found:
            print(f"make_variant: Remove {pattern}: no entity of that name")
        remove_ids |= found
    removed = with_children(remove_ids, blocks) - own
    rules = spec.get("Set", [])
    matched = [0] * len(rules)

    out, changed = [], []
    for b in blocks:
        i = block_id(b)
        if i in removed:
            continue
        if i in own:
            out.append(old.get(i, b))
            continue
        new = b
        for r, rule in enumerate(rules):
            if fnmatch.fnmatchcase(block_name(b), rule["Match"]):
                # (an entity of the name without the component is passed over: a floodlight's head, its light's parent)
                edits = [(path, set_field(new, path, value)) for path, value in rule["Values"].items()]
                if all(edited is None for _, edited in edits):
                    continue
                for path, value in rule["Values"].items():
                    edited = set_field(new, path, value)
                    if edited is None:
                        raise SystemExit(f"make_variant: '{block_name(b)}' ({i}) has no {path} (Set {rule['Match']})")
                    new = edited
                matched[r] += 1
        if i in old and old[i] != new:
            changed.append(f"{block_name(b)} ({i})")
        out.append(new)
    base_ids = {block_id(b) for b in blocks}
    made = [b for b in old_blocks if block_id(b) in own and block_id(b) not in base_ids]
    out.extend(made)
    for r, rule in enumerate(rules):
        if matched[r] == 0:
            print(f"make_variant: Set {rule['Match']}: no entity of that name with its component")

    # The head: the base's, its scene's name the variant's, the sections it owns from the variant's scene
    kept = dict(sections(old_head)) if old_head else {}
    head_parts = []
    for section, text in sections(head):
        if section in spec.get("OwnSections", []) and section in kept:
            text = kept[section]
        if section == "Scene":
            text = re.sub(r"(?m)^  Name: .*$", f"  Name: {name}", text)
        head_parts.append(text)
    text = "".join(head_parts) + "Entities:\n" + "".join(out)
    before = None
    if os.path.exists(scene_path):
        with open(scene_path, "rb") as f:
            before = f.read()
    after = text.replace("\n", newline).encode("utf-8")
    if after != before:
        with open(scene_path, "wb") as f:
            f.write(after)
    print(f"make_variant: {scene_path}: {len(out)} entities ({len(own & {block_id(b) for b in out})} its own, "
          f"{len(made)} of them its alone, {len(removed)} of the base's left out, {sum(matched)} set)"
          + (", unchanged" if after == before else ""))
    if changed:
        print(f"make_variant: {len(changed)} entities not its own changed (the base's, or an edit in the variant lost): "
              + ", ".join(changed[:20]) + (" ..." if len(changed) > 20 else ""))

    # The navmesh: the base's
    base_nav = os.path.splitext(base_path)[0] + ".mnav"
    nav = os.path.splitext(scene_path)[0] + ".mnav"
    if os.path.exists(base_nav):
        same = os.path.exists(nav) and open(base_nav, "rb").read() == open(nav, "rb").read()
        if not same:
            shutil.copyfile(base_nav, nav)
            print(f"make_variant: {os.path.basename(nav)}: the base's navmesh")

    # Its asset ID (made once), and the project's Build list
    meta = scene_path + ".meta"
    if not os.path.exists(meta):
        asset_id = random.SystemRandom().getrandbits(64) or 1
        with open(meta, "wb") as f:
            f.write(f"Asset:\n  Version: 1\n  ID: {asset_id}\n  Type: Scene\n".replace("\n", newline).encode("utf-8"))
        print(f"make_variant: {os.path.basename(meta)}: asset ID {asset_id}")
    with open(meta, encoding="utf-8") as f:
        asset_id = re.search(r"(?m)^  ID: (\d+)", f.read()).group(1)
    project_dir = os.path.normpath(os.path.join(folder, spec.get("ProjectDirectory", "..")))
    projects = [p for p in os.listdir(project_dir) if p.endswith(".mproject")]
    if len(projects) == 1:
        project = os.path.join(project_dir, projects[0])
        with open(project, "rb") as f:
            raw = f.read().decode("utf-8")
        relative = os.path.relpath(scene_path, project_dir).replace(os.sep, "/")
        base_relative = os.path.relpath(base_path, project_dir).replace(os.sep, "/")
        if f"File: {relative}," not in raw:
            line = re.search(rf"(?m)^(\s*- \{{File: {re.escape(base_relative)}, FileID: \d+\}})(\r?\n|$)", raw)
            if line:
                indent = line.group(1)[:len(line.group(1)) - len(line.group(1).lstrip())]
                entry = f"{indent}- {{File: {relative}, FileID: {asset_id}}}"
                end = line.end(1)
                raw = raw[:end] + (line.group(2) or newline) + entry + raw[end:]
                with open(project, "wb") as f:
                    f.write(raw.encode("utf-8"))
                print(f"make_variant: {projects[0]}: {relative} in the Build's scenes")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("make_variant.py: give the variant's data file (.variant.json)")
    for spec_file in sys.argv[1:]:
        make_variant(spec_file)
