"""Compiles MoravaCore's sources for the browser (syntax and types only, no code) and says which fail and why.

The list, the include folders and the definitions come from the Visual Studio project CMake wrote (build/MoravaCore.vcxproj).
The Vulkan backend's files are left out: WebGPU replaces them (Vulkan's headers are there, for the few others that name it). Needs the toolchain's environment (README.md).
Usage: python check_engine.py <python of emsdk> <em++.py> <work folder> [file filter]"""
import collections
import concurrent.futures
import os
import re
import subprocess
import sys

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.."))
python, emxx, work = sys.argv[1:4]
only = sys.argv[4] if len(sys.argv) > 4 else ""
project = open(os.path.join(root, "build/MoravaCore.vcxproj"), encoding="utf-8").read()
files = [f.replace("\\", "/") for f in re.findall(r'ClCompile Include="([^"]+\.cpp)"', project)]
src = root.replace("\\", "/") + "/src/"
files = [f for f in files if f.lower().startswith(src.lower())]
skipped = [f for f in files if "/Vulkan/" in f or "Vulkan" in os.path.basename(f)]
files = [f for f in files if f not in skipped and only in f]
includes = max(re.findall(r"<AdditionalIncludeDirectories>(.*?)</", project), key=len)
includes = [i for i in includes.split(";") if i[0] != "%"]
defines = [d for d in re.search(r"<PreprocessorDefinitions>(.*?)</", project).group(1).split(";")
           if d[0] != "%" and d.split("=")[0] not in ("WIN32", "_WINDOWS", "HZ_PLATFORM_WINDOWS", "NOMINMAX", "WIN32_LEAN_AND_MEAN",
                                                      "CMAKE_INTDIR", "HZ_DEBUG", "MORAVA_MONO", "JPH_FLOATING_POINT_EXCEPTIONS_ENABLED")]
defines += ["HZ_PLATFORM_LINUX", "HZ_RELEASE", "NDEBUG"]
flags = ["-std=c++17", "-fwasm-exceptions", "-sWASM_LEGACY_EXCEPTIONS=0", "-msimd128", "-msse4.2", "-w", "-ferror-limit=20"]
flags += [f"-D{d}" for d in defines] + [f"-I{i}" for i in includes]
os.makedirs(work, exist_ok=True)
rsp = os.path.join(work, "flags.rsp").replace("\\", "/")
open(rsp, "w").write("\n".join('"' + f.replace("\\", "/").replace('"', '\\"') + '"' for f in flags))
pch = os.path.join(work, "pch.pch").replace("\\", "/")
r = subprocess.run([python, emxx, "@" + rsp, "-x", "c++-header", src + "PrecompiledHeader.h", "-o", pch], capture_output=True, text=True)
if r.returncode:
    print("the precompiled header fails:\n" + r.stderr[:3000])
    sys.exit(1)


def compile_one(file):
    rtti = ["-fno-rtti"] if file.endswith("RagdollGroupFilter.cpp") else ["-include-pch", pch]
    r = subprocess.run([python, emxx, "@" + rsp, *rtti, "-fsyntax-only", file], capture_output=True, text=True)
    return file, r.returncode, r.stderr


folders = collections.defaultdict(lambda: [0, 0])
reasons = collections.Counter()
failed = []
with concurrent.futures.ThreadPoolExecutor(12) as pool:
    for file, code, text in pool.map(compile_one, files):
        name = file[len(src):]
        folders[os.path.dirname(name)][code != 0] += 1
        if code:
            errors = re.findall(r"(?m)^(\S[^\n]*?):(\d+):\d+: (?:fatal )?error: (.*)$", text)
            failed.append((name, errors or [("", "", text[:300])]))
            for where, line, what in {(e[0], e[1], e[2]) for e in errors}:
                reasons[f"{where.replace(chr(92), '/').replace(src, '')}:{line}: {what}"] += 1
print(f"{len(files)} sources, {len(files) - len(failed)} compile, {len(failed)} fail ({len(skipped)} Vulkan sources left out)")
for folder, (good, bad) in sorted(folders.items()):
    print(f"  {folder or '.':32} {good:4} ok {bad:4} fail")
print("\nReasons (how many sources):")
for reason, count in reasons.most_common(40):
    print(f"  {count:4}  {reason[:220]}")
print("\nFailed:")
for name, errors in failed:
    print(f"  {name}: {errors[0][2][:140]}")
