"""
What the Vulkan renderer's GLSL shaders use that matters to the RHI and to WebGPU (docs/rendering/RHI_Plan.html,
sections 3.2 and 4): their descriptor sets and bindings, combined image samplers, push constants, storage images and
their formats, ray queries, bindless (non-uniform) indexing, buffer references, 64-bit types and subgroup operations.

    python Tools/RHI/ShaderInventory.py              a summary, then the shaders over WebGPU's default limits
    python Tools/RHI/ShaderInventory.py --csv FILE   also one row per shader stage

Reads Resources/Shaders/*.glsl with #version 450 or 460 (the OpenGL ones, 430, are left out), each split at its
"#type" lines into stages, with its #include files read in (from Resources/Shaders/Include). A static reading: it
counts declarations, it doesn't compile anything.
"""

import argparse
import csv
import re
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHADERS = ROOT / "Resources" / "Shaders"
INCLUDES = SHADERS / "Include"

# WebGPU's default limits (a device may ask for more: these are what every WebGPU adapter gives)
WEBGPU_MAX_BIND_GROUPS = 4
WEBGPU_MAX_SAMPLED_TEXTURES_PER_STAGE = 16
WEBGPU_MAX_SAMPLERS_PER_STAGE = 16
WEBGPU_MAX_STORAGE_BUFFERS_PER_STAGE = 8
WEBGPU_MAX_STORAGE_TEXTURES_PER_STAGE = 4
WEBGPU_MAX_UNIFORM_BUFFERS_PER_STAGE = 12
# Storage texture formats in WebGPU's core (read-write access: only r32float, r32sint, r32uint; more with a feature)
WEBGPU_STORAGE_FORMATS = {"rgba8", "rgba8_snorm", "rgba8ui", "rgba8i", "rgba16ui", "rgba16i", "rgba16f",
                          "r32ui", "r32i", "r32f", "rg32ui", "rg32i", "rg32f", "rgba32ui", "rgba32i", "rgba32f"}

STAGE_NAMES = {"vertex": "vert", "fragment": "frag", "pixel": "frag", "compute": "comp"}

LAYOUT = re.compile(r"layout\s*\(([^)]*)\)\s*((?:readonly\s+|writeonly\s+|restrict\s+|coherent\s+|volatile\s+)*)"
                    r"(uniform|buffer)\s+(\w+)", re.S)
SAMPLER_TYPES = re.compile(r"^[iu]?sampler(1D|2D|3D|Cube|2DArray|CubeArray|2DMS|2DMSArray|2DShadow|2DArrayShadow|CubeShadow)$")
TEXTURE_TYPES = re.compile(r"^[iu]?texture(1D|2D|3D|Cube|2DArray|CubeArray|2DMS)$")
IMAGE_TYPES = re.compile(r"^[iu]?image(1D|2D|3D|Cube|2DArray)$")


def read_with_includes(text, seen):
    """The source with its #include "..." lines replaced by the files (each once)."""
    def include(match):
        name = match.group(1)
        path = INCLUDES / Path(name).name
        if not path.exists():
            path = SHADERS / name
        if path in seen or not path.exists():
            return ""
        seen.add(path)
        return read_with_includes(path.read_text(encoding="utf-8", errors="replace"), seen)
    return re.sub(r'^\s*#include\s+"([^"]+)"', include, text, flags=re.M)


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def split_stages(text):
    """[(stage, source)] at the #type lines; a file without them is one stage named by nothing ("?")."""
    parts = re.split(r"^\s*#type\s+(\w+)\s*$", text, flags=re.M)
    if len(parts) == 1:
        return [("?", text)]
    return [(STAGE_NAMES.get(parts[i].lower(), parts[i].lower()), parts[i + 1]) for i in range(1, len(parts), 2)]


def layout_args(args):
    result = {}
    for item in args.split(","):
        item = item.strip()
        if "=" in item:
            key, value = item.split("=", 1)
            result[key.strip()] = value.strip()
        elif item:
            result[item] = True
    return result


def inventory_stage(source):
    source = strip_comments(source)
    info = {
        "sets": set(), "bindings": [], "combined": 0, "separate_textures": 0, "samplers": 0, "storage_images": 0,
        "storage_formats": set(), "uniform_buffers": 0, "storage_buffers": 0, "push_constants": False,
        "ray_query": False, "nonuniform": False, "buffer_reference": False, "int64": False, "subgroup": False,
        "arrays": 0, "unbound_uniforms": 0,
    }
    # Blocks: layout(...) uniform|buffer Name { ... }
    for match in LAYOUT.finditer(source):
        args = layout_args(match.group(1))
        kind, name = match.group(3), match.group(4)
        rest = source[match.end():match.end() + 1]
        if "push_constant" in args:
            info["push_constants"] = True
            continue
        if "buffer_reference" in args:
            info["buffer_reference"] = True
            continue
        set_index = int(args.get("set", 0)) if str(args.get("set", 0)).isdigit() else 0
        binding = args.get("binding")
        if binding is None:
            continue
        # A block (uniform Name {), or an opaque uniform (uniform sampler2D u_X;)
        if kind == "buffer":
            info["storage_buffers"] += 1
        elif SAMPLER_TYPES.match(name):
            info["combined"] += 1
        elif TEXTURE_TYPES.match(name):
            info["separate_textures"] += 1
        elif name in ("sampler", "samplerShadow"):
            info["samplers"] += 1
        elif IMAGE_TYPES.match(name):
            info["storage_images"] += 1
            for key in args:
                if key not in ("set", "binding") and args[key] is True:
                    info["storage_formats"].add(key)
        elif name == "accelerationStructureEXT":
            info["ray_query"] = True
        else:
            info["uniform_buffers"] += 1
        info["sets"].add(set_index)
        info["bindings"].append((set_index, binding))
        # An array of them: name[...] after the declaration
        after = source[match.end():match.end() + 80]
        if re.match(r"\s*\w+\s*\[", after):
            info["arrays"] += 1
    info["unbound_uniforms"] = len(re.findall(r"^\s*uniform\s+(?!.*layout)\w+\s+\w+\s*;", source, flags=re.M))
    info["ray_query"] |= "rayQueryEXT" in source
    info["nonuniform"] = "nonuniformEXT" in source
    info["int64"] = bool(re.search(r"\b(u?int64_t|i64vec\d|u64vec\d|double|dvec\d)\b", source))
    info["subgroup"] = bool(re.search(r"\bsubgroup\w+\s*\(", source))
    info["buffer_reference"] |= "buffer_reference" in source
    return info


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--csv", help="write one row per shader stage to this file")
    args = parser.parse_args()

    rows = []
    for path in sorted(list(SHADERS.glob("*.glsl")) + list((SHADERS / "PostProcessing").glob("*.glsl"))):
        text = path.read_text(encoding="utf-8", errors="replace")
        if not re.search(r"#version\s+4[56]0", text):
            continue
        text = read_with_includes(text, set())
        for stage, source in split_stages(text):
            info = inventory_stage(source)
            info["shader"] = str(path.relative_to(SHADERS)).replace("\\", "/")
            info["stage"] = stage
            rows.append(info)

    shaders = sorted({r["shader"] for r in rows})
    stages = Counter(r["stage"] for r in rows)

    def count(key):
        return len({r["shader"] for r in rows if r[key]})

    print(f"Vulkan shaders: {len(shaders)} files, {len(rows)} stages ({', '.join(f'{n} {s}' for s, n in sorted(stages.items()))})")
    print(f"  push constants:            {count('push_constants')} shaders")
    print(f"  combined image samplers:   {count('combined')} shaders, {sum(r['combined'] for r in rows)} declarations")
    print(f"  separate textures/samplers:{count('separate_textures'):>3} / {count('samplers')} shaders")
    print(f"  storage images:            {count('storage_images')} shaders, formats {', '.join(sorted(set().union(*(r['storage_formats'] for r in rows))))}")
    print(f"  storage buffers:           {count('storage_buffers')} shaders")
    print(f"  arrays of resources:       {count('arrays')} shaders")
    print(f"  ray queries:               {count('ray_query')} shaders")
    print(f"  non-uniform indexing:      {count('nonuniform')} shaders")
    print(f"  buffer references:         {count('buffer_reference')} shaders")
    print(f"  64-bit or double types:    {count('int64')} shaders")
    print(f"  subgroup operations:       {count('subgroup')} shaders")
    print(f"  uniforms outside a block:  {count('unbound_uniforms')} shaders (plain OpenGL-style uniforms)")
    print(f"  descriptor sets used:      {dict(sorted(Counter(len(r['sets']) for r in rows).items()))} (sets per stage: stages)")

    print("\nOver WebGPU's default limits or outside its core (per stage):")
    over = 0
    for r in rows:
        problems = []
        if r["sets"] and max(r["sets"]) >= WEBGPU_MAX_BIND_GROUPS:
            problems.append(f"set {max(r['sets'])} (max {WEBGPU_MAX_BIND_GROUPS - 1})")
        if r["combined"] + r["separate_textures"] > WEBGPU_MAX_SAMPLED_TEXTURES_PER_STAGE:
            problems.append(f"{r['combined'] + r['separate_textures']} textures")
        if r["storage_buffers"] > WEBGPU_MAX_STORAGE_BUFFERS_PER_STAGE:
            problems.append(f"{r['storage_buffers']} storage buffers")
        if r["storage_images"] > WEBGPU_MAX_STORAGE_TEXTURES_PER_STAGE:
            problems.append(f"{r['storage_images']} storage images")
        if r["uniform_buffers"] > WEBGPU_MAX_UNIFORM_BUFFERS_PER_STAGE:
            problems.append(f"{r['uniform_buffers']} uniform buffers")
        bad_formats = sorted(f for f in r["storage_formats"] if f not in WEBGPU_STORAGE_FORMATS)
        if bad_formats:
            problems.append("storage format " + ", ".join(bad_formats))
        for key, label in (("ray_query", "ray query"), ("nonuniform", "bindless"), ("buffer_reference", "buffer reference"),
                           ("int64", "64-bit"), ("subgroup", "subgroups")):
            if r[key]:
                problems.append(label)
        if problems:
            over += 1
            print(f"  {r['shader']:<40} {r['stage']:<5} {'; '.join(problems)}")
    if not over:
        print("  none")

    if args.csv:
        keys = ["shader", "stage", "sets", "combined", "separate_textures", "samplers", "storage_images", "storage_formats",
                "uniform_buffers", "storage_buffers", "push_constants", "arrays", "ray_query", "nonuniform",
                "buffer_reference", "int64", "subgroup"]
        with open(args.csv, "w", newline="", encoding="utf-8") as f:
            writer = csv.writer(f)
            writer.writerow(keys)
            for r in rows:
                writer.writerow([" ".join(sorted(map(str, r[k]))) if isinstance(r[k], set) else r[k] for k in keys])
    return 0


if __name__ == "__main__":
    sys.exit(main())
