"""Converts the engine's Vulkan shaders to WGSL: glslc (SPIR-V 1.3, for Vulkan 1.1) and Dawn's tint. The page
shaders.html then gives each to the browser's own compiler. The draw constants (push constants on Vulkan, 128 bytes) become a
uniform buffer: WebGPU's immediates hold 64 bytes.
Usage: python convert_shaders.py <tint.exe> <output folder>"""
import concurrent.futures
import json
import os
import re
import subprocess
import sys

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../Resources/Shaders"))
tint, out = sys.argv[1], os.path.abspath(sys.argv[2])
os.makedirs(out, exist_ok=True)
stages = []
constants = lambda text: re.sub(r"\blayout\s*\(\s*push_constant\s*\)", "layout (std140, set = 3, binding = 15)", text)
include = os.path.join(out, "Include")
os.makedirs(include, exist_ok=True)
for file in os.listdir(os.path.join(root, "Include")):
    open(os.path.join(include, file), "w", encoding="utf-8").write(constants(open(os.path.join(root, "Include", file), encoding="utf-8", errors="replace").read()))
for file in sorted(os.listdir(root)):
    if file.endswith(".glsl"):
        text = open(os.path.join(root, file), encoding="utf-8", errors="replace").read()
        parts = re.split(r"(?m)^#type\s+(\w+).*$", text)
        stages += [(file[:-5], parts[i], parts[i + 1]) for i in range(1, len(parts) - 1, 2)]


def convert(stage):
    name, kind, text = stage
    kind = {"pixel": "fragment"}.get(kind, kind)
    base = os.path.join(out, f"{name}.{kind}")
    open(base + ".glsl", "w", encoding="utf-8").write(constants(text.lstrip("\r\n")))
    r = subprocess.run(["glslc", f"-fshader-stage={kind}", "--target-env=vulkan1.1", "-I", out, "-I", include, base + ".glsl",
                        "-o", base + ".spv"], capture_output=True, text=True)
    if r.returncode:
        return base, kind, "glslc", r.stderr
    r = subprocess.run([tint, "--format", "wgsl", "--allow-non-uniform-derivatives", base + ".spv", "-o", base + ".wgsl"], capture_output=True, text=True)
    if r.returncode or not os.path.exists(base + ".wgsl"):
        return base, kind, "tint", r.stderr + r.stdout
    return base, kind, "", ""


with concurrent.futures.ThreadPoolExecutor(10) as pool:
    results = list(pool.map(convert, stages))
good = [{"file": os.path.basename(b) + ".wgsl", "stage": k} for b, k, step, _ in results if not step]
json.dump(good, open(os.path.join(out, "index.json"), "w"))
print(f"{len(results)} stages, {len(good)} converted to WGSL")
for base, kind, step, text in results:
    if step:
        errors = [l for l in text.splitlines() if "error" in l.lower()] or text.splitlines()
        print(f"  {os.path.basename(base):44} {step}: {(errors or ['?'])[0][-170:]}")
