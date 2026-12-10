# Turns a tileable texture by 45 degrees (as it is seen: clockwise, or counterclockwise with --counterclockwise) and
# keeps it tileable, in Blender without its window (Blender for its image reading and writing, its numpy):
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/Textures/rotate_tileable.py -- --in <file> --out <file> [--normal] [--counterclockwise] [--size 1024]
#
# The files' paths absolute (Blender reads relative ones from its own folder). A texture repeating every 1 x 1, turned
# by 45 degrees, repeats every sqrt(2) along x and y: the output is that square, so a material showing it the same size
# as before repeats it sqrt(2) times as far (its tiling factor divided by sqrt(2)). --normal: a normal map in OpenGL's
# convention (+Y up): its vectors are turned with it. Each output pixel is the input's sampled bilinearly (wrapping).
# The user, 2026-12-10: Rock026's cracks on the cliff ran diagonally; turned upright (Rock026_Upright_*).

import math
import sys

import bpy
import numpy as np


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []

    def arg(name, default=None):
        return argv[argv.index(name) + 1] if name in argv else default
    source, target = arg("--in"), arg("--out")
    if not source or not target:
        raise SystemExit("rotate_tileable: give --in and --out")
    size = int(arg("--size", "1024"))
    normal = "--normal" in argv
    angle = math.radians(-45.0 if "--counterclockwise" in argv else 45.0)

    image = bpy.data.images.load(source)
    if normal:
        image.colorspace_settings.name = "Non-Color"
    w, h = image.size
    pixels = np.empty(w * h * 4, dtype=np.float32)
    image.pixels.foreach_get(pixels)
    src = pixels.reshape(h, w, 4)[::-1]  # (rows top down)

    # Output pixel (x, y) in input tiles (y down: a positive angle turns it clockwise as seen), turned back into the input
    span = math.sqrt(2.0)
    t = (np.arange(size, dtype=np.float64) + 0.5) / size * span
    x, y = np.meshgrid(t, t)
    c, s = math.cos(angle), math.sin(angle)
    u = (c * x + s * y) * w   # the inverse turn
    v = (-s * x + c * y) * h
    x0, y0 = np.floor(u).astype(np.int64), np.floor(v).astype(np.int64)
    fx, fy = (u - x0)[..., None], (v - y0)[..., None]
    x0, y0 = x0 % w, y0 % h
    x1, y1 = (x0 + 1) % w, (y0 + 1) % h
    out = (src[y0, x0] * (1 - fx) * (1 - fy) + src[y0, x1] * fx * (1 - fy) + src[y1, x0] * (1 - fx) * fy +
           src[y1, x1] * fx * fy)
    if normal:
        # (x right, y up in the map; in the picture's y down the turn is the one above)
        nx, ny = out[..., 0] * 2 - 1, -(out[..., 1] * 2 - 1)
        rx, ry = c * nx - s * ny, s * nx + c * ny
        out[..., 0], out[..., 1] = rx * 0.5 + 0.5, -ry * 0.5 + 0.5
    out[..., 3] = 1.0

    result = bpy.data.images.new("rotated", size, size, float_buffer=False)
    if normal:
        result.colorspace_settings.name = "Non-Color"
    result.pixels.foreach_set(out[::-1].astype(np.float32).ravel())
    result.filepath_raw = target
    result.file_format = "JPEG"
    bpy.context.scene.render.image_settings.quality = 90
    result.save(filepath=target, quality=90)
    print(f"rotate_tileable: {source} -> {target} ({size} x {size}, {'normal map' if normal else 'color'})")


main()
