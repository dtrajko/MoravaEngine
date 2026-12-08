# Imports ambientCG material sets (https://ambientcg.com, CC0 1.0: public domain) for the engine, in Blender without
# its window (Blender for its image reading and writing: no other Python packages needed).
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Textures/import_ambientcg.py -- --out Projects/Outpost/Assets/Textures/AmbientCG `
#       --set Concrete031 --set CorrugatedSteel006A [--zips <folder of downloaded zips>] [--res 1K] [--quality 90] `
#       [--used-by "the base's walls (Outpost dressing)"]
#
# For each set: downloads its <res>-JPG zip (ambientcg.com/get?file=<Set>_<res>-JPG.zip; or takes it from --zips) and
# writes into <out>/<Set>/:
#   <Set>_Color.jpg     the color (sRGB)
#   <Set>_NormalGL.jpg  the normal map, OpenGL's convention (+Y up), as glTF and the engine read it
#   <Set>_ORM.jpg       glTF's packed data map: R the ambient occlusion (white when the set has none), G the roughness,
#                       B the metalness (black when it has none): a glTF material's occlusion and metallicRoughness
#   License.txt         the set, its page and its license
# re-encoded at --quality (90: about half the size of the set's own files, no difference to see at a wall's distance).
# The rest of the zip (DirectX normals, displacement, the .blend, .usdc, .mtlx) isn't kept.

import os
import shutil
import sys
import tempfile
import urllib.request
import zipfile

import bpy
import numpy as np


def fail(message):
    print("import_ambientcg: FAILED: " + message)
    sys.exit(1)


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    args = {"out": None, "sets": [], "zips": None, "res": "1K", "quality": 90, "used_by": ""}
    i = 0
    while i < len(argv):
        key, value = argv[i], argv[i + 1] if i + 1 < len(argv) else None
        if key == "--out":
            args["out"] = value
        elif key == "--set":
            args["sets"].append(value)
        elif key == "--zips":
            args["zips"] = value
        elif key == "--res":
            args["res"] = value
        elif key == "--quality":
            args["quality"] = int(value)
        elif key == "--used-by":
            args["used_by"] = value
        else:
            fail("unknown argument '%s'" % key)
        i += 2
    if not args["out"] or not args["sets"]:
        fail("give --out and at least one --set")
    return args


def get_zip(name, res, zips, scratch):
    file = "%s_%s-JPG.zip" % (name, res)
    if zips and os.path.exists(os.path.join(zips, file)):
        return os.path.join(zips, file)
    if zips and os.path.exists(os.path.join(zips, name + ".zip")):
        return os.path.join(zips, name + ".zip")
    path = os.path.join(scratch, file)
    request = urllib.request.Request("https://ambientcg.com/get?file=" + file, headers={"User-Agent": "import_ambientcg"})
    with urllib.request.urlopen(request) as response, open(path, "wb") as out:
        shutil.copyfileobj(response, out)
    return path


def load(path, data):
    image = bpy.data.images.load(path)
    image.colorspace_settings.name = "Non-Color" if data else "sRGB"
    pixels = np.empty(image.size[0] * image.size[1] * 4, dtype=np.float32)
    image.pixels.foreach_get(pixels)
    return image, pixels.reshape(image.size[1], image.size[0], 4)


def save(image, pixels, path, quality):
    image.pixels.foreach_set(pixels.ravel())
    image.file_format = "JPEG"
    image.save(filepath=path, quality=quality)


def import_set(name, args, scratch):
    archive = get_zip(name, args["res"], args["zips"], scratch)
    folder = os.path.join(scratch, name)
    with zipfile.ZipFile(archive) as z:
        z.extractall(folder)
    maps = {}
    for file in os.listdir(folder):
        for kind in ("Color", "NormalGL", "Roughness", "AmbientOcclusion", "Metalness"):
            if file.endswith("_%s.jpg" % kind):
                maps[kind] = os.path.join(folder, file)
    for kind in ("Color", "NormalGL", "Roughness"):
        if kind not in maps:
            fail("%s has no %s map" % (name, kind))
    out = os.path.join(args["out"], name)
    os.makedirs(out, exist_ok=True)

    color, pixels = load(maps["Color"], data=False)
    save(color, pixels, os.path.join(out, name + "_Color.jpg"), args["quality"])
    normal, pixels = load(maps["NormalGL"], data=True)
    save(normal, pixels, os.path.join(out, name + "_NormalGL.jpg"), args["quality"])

    rough_image, rough = load(maps["Roughness"], data=True)
    orm = np.ones_like(rough)
    orm[:, :, 1] = rough[:, :, 0]
    orm[:, :, 2] = 0.0
    for kind, channel in (("AmbientOcclusion", 0), ("Metalness", 2)):
        if kind in maps:
            _, values = load(maps[kind], data=True)
            if values.shape != rough.shape:
                fail("%s: its %s map isn't the roughness map's size" % (name, kind))
            orm[:, :, channel] = values[:, :, 0]
    # (a new RGB image: the roughness map's own is gray, and saved gray it would lose the packing)
    height, width = rough.shape[:2]
    orm_image = bpy.data.images.new(name + "_ORM", width, height, alpha=False)
    orm_image.colorspace_settings.name = "Non-Color"
    save(orm_image, orm, os.path.join(out, name + "_ORM.jpg"), args["quality"])

    kept = ["Color", "NormalGL (OpenGL convention, +Y up)", "an ORM map packed from its " +
            ", ".join(k for k in ("AmbientOcclusion", "Roughness", "Metalness") if k in maps)]
    with open(os.path.join(out, "License.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("%s by ambientCG (https://ambientcg.com/view?id=%s), CC0 1.0 Universal: public domain.\n" % (name, name))
        f.write("The %s JPG set, imported by Tools/Textures/import_ambientcg.py: %s.\n" % (args["res"], "; ".join(kept)))
        if args["used_by"]:
            f.write("Used for %s.\n" % args["used_by"])
    sizes = sum(os.path.getsize(os.path.join(out, f)) for f in os.listdir(out))
    print("import_ambientcg: %s: %s, %d KB" % (name, ", ".join(sorted(maps)), sizes // 1024))


def main():
    args = parse_args()
    scratch = tempfile.mkdtemp(prefix="ambientcg_")
    try:
        for name in args["sets"]:
            import_set(name, args, scratch)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


main()
