# Dresses the soldiers' base body in a uniform (the shooter's plan, Phase 1.3), in Blender without its window. The look
# follows the user's reference (2026-11-18: combat pants in a desert three-color camouflage, a belt, ankle boots):
# - The clothes are shaped from the body's own mesh: its vertices smoothed (no muscles under cloth) and pushed out by the
#   clothes' thickness and fit, the trousers' details raised (the knee pads with their ribs, the calves' pockets), the hems worn over the boots, the feet reshaped into boots (a toe cap, a shaft, a sole's lip). The
#   vertices keep their UVs and bone weights: every clip plays on the dressed body as on the bare one.
# - The belt with its buckle and loops: meshes of their own, plain materials, weighted as the body under them.
# - The colors, seams and panels are painted into copies of the body's maps where those shapes are (the same regions).
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/CharacterPoses/make_uniform.py -- [--scheme Player] [--preview <folder>]
#
# Reads  Projects/Outpost/Assets/Models/QuaterniusCharacters/Superhero_Male_FullBody.gltf (and its .bin and maps)
# Writes Projects/Outpost/Assets/Models/QuaterniusCharacters/Soldier_<scheme>.gltf (.bin)
#        and T_Soldier_<scheme>_Color.png, _Normal.png, _Roughness.png beside it
#        and Soldier_<scheme>_Arms.gltf (.bin): the first person's arms (the view model, E2), the body cut to the arms
#
# How the paint finds its places: every triangle of the bare body is drawn into the maps by its UVs, so each texel knows
# where on the body it is (the rest pose, a T: the arms along x) and how much the head's bones move it; the clothes' regions
# are tests of that place, the same tests that shape the mesh. The camouflage is a 3D noise of the place, so it runs on
# across the UVs' seams. --preview renders the dressed body in the rest pose and in the poses where it bends most (the fast
# walk, the sprint, the crouch, the rifle's aim), to check the cloth doesn't cut into itself. Each scheme is a set of colors:
# the guards (Phase 5) wear the same uniform in theirs.
#
# The gear (Phase 8.1: the user's wish for soldiers like the Mixamo strafe's): a helmet with rails, goggles and a night
# sight's mount, a headset with its boom; a plate carrier with shoulder straps, MOLLE rows, magazine, back and radio
# pouches; a drop-leg holster with its thigh strap; the knee pads their own color. Meshes of their own (Helmet, Vest,
# Holster: three objects, four plain materials), shaped from the tailored body (see add_gear).
#
# Everything is generated: edits by hand are lost on the next run. After a run of all the schemes (Player first: the
# others share its mesh):
# - make_lods.py: the soldiers' levels of detail (its header has the command), or the guards are drawn at full detail far away
# - update_soldier_parts.py, when the meshes changed (added, removed, renamed): the scenes' and the Guard prefab's parts
#   take the meshes' new places (a mesh without a part isn't drawn)

import json
import math
import os
import sys

import bpy
import numpy as np

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
MODELS = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models")
FOLDER = os.path.join(MODELS, "QuaterniusCharacters")
SOURCE = os.path.join(FOLDER, "Superhero_Male_FullBody.gltf")
BODY_MESH = "SuperHero_Male"
BODY_MATERIAL = "MI_Superhero_Male"
POSE_FILES = [os.path.join(MODELS, "QuaterniusAnimations", "UAL1_Standard.glb"),
              os.path.join(MODELS, "SoldierAnimations", "Soldier_Locomotion.glb"),
              os.path.join(MODELS, "SoldierAnimations", "Soldier_Rifles.glb")]

# The colors (sRGB 0-255). The camouflage: a desert three-color (a pinkish sand, large tan blobs, thin wavy red-brown
# streaks); the panels: the trousers' plain stretch parts (the crotch, the back under the belt, the knees) and the hems.
# The shirt is plain, its sleeves too: the camouflage is below the waist only (the user, 2026-11-18)
SCHEMES = {
    "Player": {
        "camo": {"base": (198, 176, 152), "blob": (178, 156, 118), "streak": (126, 76, 62)},
        "panel": (178, 156, 120), "shirt": (104, 98, 72), "belt": (98, 98, 72), "buckle": (72, 72, 68),
        "loops": (178, 156, 120), "boots": (154, 118, 82), "soles": (88, 72, 54), "laces": (104, 80, 56),
        "gloves": (100, 90, 70), "balaclava": (64, 64, 50),
        # The gear (Phase 8.1): a coyote brown carrier and helmet, black straps and headset, amber lenses; the knee pads
        "helmet": (142, 120, 88), "gear": (136, 112, 80), "black": (34, 34, 32), "lens": (150, 96, 34), "pads": (92, 82, 64),
    },
    # The greybox's training dummies (Phase 2.2): grey camouflage, an orange-red shirt that stands out as a target
    "Training": {
        "camo": {"base": (150, 150, 146), "blob": (112, 112, 108), "streak": (70, 70, 68)},
        "panel": (120, 120, 116), "shirt": (176, 72, 40), "belt": (60, 60, 58), "buckle": (72, 72, 68),
        "loops": (120, 120, 116), "boots": (58, 56, 52), "soles": (36, 34, 32), "laces": (48, 46, 44),
        "gloves": (58, 56, 52), "balaclava": (52, 52, 50),
        # (the carrier orange-red as the shirt: the chest still stands out as a target)
        "helmet": (120, 120, 116), "gear": (176, 72, 40), "black": (40, 40, 38), "lens": (60, 64, 70), "pads": (70, 70, 68),
    },
    # The guards (Phase 5.1): a dark woodland camouflage (olive, deep green blobs, black streaks) and a black shirt: they
    # read as the other side against the player's desert colors, in the yard's light and in the shade
    "Guard": {
        "camo": {"base": (96, 98, 70), "blob": (52, 66, 44), "streak": (28, 28, 24)},
        "panel": (70, 74, 54), "shirt": (34, 34, 34), "belt": (30, 30, 28), "buckle": (72, 72, 68),
        "loops": (70, 74, 54), "boots": (34, 32, 30), "soles": (22, 21, 20), "laces": (30, 29, 27),
        "gloves": (38, 38, 36), "balaclava": (26, 26, 26),
        # (a ranger green carrier and helmet, smoke lenses)
        "helmet": (58, 64, 48), "gear": (52, 58, 44), "black": (24, 24, 23), "lens": (34, 40, 46), "pads": (30, 30, 29),
    },
}

# The parts, in the rest pose's meters (x to the left, -y forward, z up, the ground at z 0)
BOOT_TOP = 0.135       # the boots up to here (ankle boots); the trousers' hems over them from here on
SOLE_TOP = 0.030       # the sole
WAIST = (1.065, 1.110) # the belt between these heights (the hips' top, above the buttocks: their back is out furthest at
                       # 1.00 m, the waist narrowest at 1.17); the trousers below, the shirt above
GLOVE_FROM = 0.685     # the gloves from this far out along the arm (|x|; the wrist bone is at 0.706)
CUFF = 0.018           # the glove's cuff, a little darker, this wide
HEAD_FROM = 0.5        # the balaclava where the head's and neck's bones move the skin at least this much
EYES = (0.0, 1.700)    # the eye opening's middle (x, z), in front of the face
EYES_HALF = (0.066, 0.026)  # its half width and half height (a rounded slot over both eyes and the brows)
COLLAR = (1.532, 0.020, 0.035)  # the shirt's neckline, where the balaclava ends (it covers the whole neck, the user
                                # 2026-11-19): its height at the front and back, how much higher at the sides (the
                                # shoulders' slope), the neck's axis (y)
EARS = (0.071, 1.625, 1.730)  # the ears: out past this |x|, between these heights (behind the face); pressed flat under it
RIBS = 64              # the knit's ribs round the head
CAMO_SCALE = 4.5       # camouflage blobs per meter (about)
LEG_X, LEG_Y = 0.114, 0.036  # each leg's axis (the thigh and calf bones), for the trousers' details

# The trousers' details: regions on the legs, each a set of limits that are positive inside (meters), so the distance to
# the nearest edge is their smallest. lx: out from the leg's axis (sideways), ly: back from it (front: negative)
KNEE_RIBS = (0.49, 0.535, 0.58)  # the knee pads' grooves (heights)
RAISE = {"knee": 0.009, "calf": 0.005}  # how far each stands out of the cloth
RAMP = {"knee": 0.012, "calf": 0.006}   # over how much of its edge it rises
GROOVE = (0.005, 0.006)  # the knee pads' grooves: how deep, how wide
FLAPS = {"calf": 0.028}  # the zip or the flap's line, this far under the pocket's top
SEAM = 0.005           # a seam's width
FLY = (0.92, 1.06)     # the trousers' fly, a seam up the front's middle

# How much of the skin's maps is kept under each part: its light and shade (the creases), and its normal map's relief
SHADE = 0.25
RELIEF = {"camo": 0.10, "panel": 0.10, "shirt": 0.12, "belt": 0.1, "boots": 0.05, "soles": 0.05, "laces": 0.05,
          "gloves": 0.4, "balaclava": 0.25, "pads": 0.1}
ROUGHNESS = {"camo": 0.9, "panel": 0.85, "shirt": 0.9, "belt": 0.8, "boots": 0.75, "soles": 0.85, "laces": 0.85,
             "gloves": 0.7, "balaclava": 0.95, "pads": 0.6}

# The clothes' shape (tailor). First the cloth is smoothed (Taubin: no shrinking), then pushed out along the surface by
# its thickness and fit (meters). Little where the body bends (between the legs, the armpits), or the cloth cuts into
# itself in a stride or a crouch
SMOOTH_CLOTH = 10      # steps for the shirt
SMOOTH_TROUSERS = 16   # for the trousers (a regular fit: the legs' muscles go)
# Then the hollows are filled from outside (the surface moved only outwards, towards its neighbors): cloth spans the
# buttocks' cleft, the crotch, the spine's and the belly's grooves instead of following them. Not near the armpits (it
# would web the arm to the chest)
FILL_STEPS = 40
OFFSET = {"shirt": 0.013, "sleeve": 0.016, "trousers": 0.012, "crotch": 0.006, "armpit": 0.004, "glove": 0.002, "head": 0.004}
# The balaclava: a knit hood over the head, smoothed (no ears, no skull's bumps under it) and over the hollows (the nape,
# behind the ears), the ears first pressed flat (smoothed alone, the head round them fixed); the eyes' slot stays the skin
SMOOTH_HEAD = 14
EAR_STEPS = 60
COLLAR_BAND = (0.010, 0.0025, 0.0005, 0.003)  # the shirt's collar, a narrow band over the balaclava's bottom (a ring
                                              # mesh, the shirt's color; the user found a taller one odd, 2026-11-19): its
                                              # height, thickness, gap to what is under it, how far under the neckline it starts
LEG_SLIM = (0.92, 0.20, 0.30, 0.80, 0.95)  # the legs drawn in toward their axis (the base body's thighs are bulky; the user
                                     # 2026-11-19): by this factor between the second and third heights, from none at
                                     # the first, back to none at the fourth
ARM_SLIM = (0.92, 0.21, 0.30, 0.62, GLOVE_FROM)  # the sleeves too (along |x|: from the shoulders to the wrists)
THIGH_EXTRA = (0.004, 0.45, 0.75)  # the trousers looser over the thighs: this much more, from the first height to the second
HEM = (0.018, 0.05)    # the trousers over the boots: out this much at the hem, back to their fit this far up
HEM_CUFF = (-0.015, 0.024, 0.004, 0.002)  # the hem's cuff (a ring mesh, the panels' color): from and to (around the boots'
                                          # top), its thickness and its gap to what is under it

# The boots: meshes of their own, each the convex hull of the foot and the ankle under BOOT_TOP (a toe box and a flat sole:
# no toes, no arch), remeshed evenly (so it bends at the ball of the foot as the foot does), rounded and a little bigger; the
# foot inside is removed. Weighted as the foot under them, with three plain materials: the upper, the sole, the laces
BOOT_VOXEL = 0.009     # the remesh's size (meters)
BOOT_ROUND = (0.5, 8)  # the smoothing that rounds the hull's ridges (factor, steps)
BOOT_OUT = 0.006       # pushed out by this past the hull
SOLE_LIP = 0.010       # the sole sticks out sideways by this at the ground, less up to SOLE_TOP

# The thighs' cargo pockets: bellows pockets with a flap, meshes of their own on the thighs' outsides (the trousers' map:
# the camouflage runs over them), weighted as the cloth under them
POCKET_HEIGHTS = (0.565, 0.795)  # their bottom and top
POCKET_ANGLES = (-62.0, 38.0)    # round the leg from its outside (degrees, front: negative): their back and front edges
POCKET_DEPTH = 0.020   # how far the bellows stand out of the cloth at the middle
POCKET_ROUND = 0.014   # over how much of the edges they rise
POCKET_SINK = 0.002    # their edges sunk into the cloth (no gap shows)
FLAP = (0.062, 0.006, 0.006)  # the flap: its height (down from the top), how far past the pocket's sides, its thickness
POCKET_GRID = (14, 20) # steps across and up

# The belt, its buckle and its loops
BELT = (WAIST[0] + 0.004, WAIST[1] - 0.004)  # its bottom and top
BELT_THICKNESS = 0.006
BELT_GAP = 0.0008      # off the cloth: about 3 mm on average with the cloth's dips (half of before, the user
                       # 2026-11-19)
BUCKLE_SIZE = (0.062, 0.010, 0.050)  # width, thickness, height
LOOPS = (-150, -100, -50, 50, 100, 150)  # degrees round the waist from the front (the buckle's)
LOOP_SIZE = (0.014, 0.003, 0.012)  # width, thickness, how far past the belt's edges

# The gear (Phase 8.1, the user 2026-12-03 of the Mixamo strafe's soldier: "I also wish that our characters look more like
# this guy"): a helmet with goggles on it and rails, a headset, a plate carrier with pouches, a drop-leg holster. Each a
# mesh of its own (four plain materials: Helmet, Gear, Black, Lens), weighted as the body under it, the helmet's and the
# headset's to the head's bone alone (rigid)
HEAD_BONE = "Head"
HELMET_CENTER = (0.0, -0.004, 1.70)  # the dome's middle (the head's, front to back; at the brows' height)
HELMET_AXES = (0.094, 0.114, 0.118)  # its proportions: half its width, half its length, its height over the middle (wider than the
                       # head, whose ears are pressed flat: a helmet about 1.2 times as long as it is wide)
# The shape (the user, 2026-12-11, of a modern high-cut combat helmet's photo: "the shape is important"): roomy, a round
# dome well off the head; its front low, just over the brows; down a little at the temples, then cut high over the ears,
# and down behind them to the nape. The rim's height (m) by degrees round from the front, smooth between the points
HELMET_RIM = ((0.0, 1.737), (38.0, 1.728), (54.0, 1.728), (68.0, 1.752), (110.0, 1.752), (134.0, 1.690),
              (156.0, 1.668), (180.0, 1.668))
HELMET_GRID = (72, 12) # steps round it, rows from the rim up to the crown
HELMET_GAP = 0.026     # the shell off the balaclava (its padding: roomy, as a real one's)
HELMET_SHELL = 0.009   # the shell's thickness
HELMET_FLARE = 0.005   # the rim stands out this much more (over its first rows)
# Bands on the shell: (from, to) of its height (0 the rim, 1 the crown), (from, to) degrees round from the front (x to the
# left: positive), (from, to) out from the shell, the material
HELMET_BANDS = {
    "Rail_L": ((0.07, 0.17), (58.0, 128.0), (-0.001, 0.008), "Black"),
    "Rail_R": ((0.07, 0.17), (-128.0, -58.0), (-0.001, 0.008), "Black"),
    "Strap": ((0.25, 0.35), (32.0, 328.0), (-0.001, 0.004), "Black"),  # the goggles' strap, round the back to them
    "Goggles": ((0.20, 0.40), (-34.0, 34.0), (-0.001, 0.022), "Black"),
    "Lens": ((0.235, 0.365), (-29.0, 29.0), (0.020, 0.025), "Lens"),
    "Shroud": ((0.47, 0.60), (-11.0, 11.0), (-0.001, 0.012), "Black"),  # the night sight's mount on the front
}
CUP = (0.004, 0.0, 1.677)  # the headset's ear cups: out from the ears this much, at this y and z
CUP_PROFILE = ((0.0, 0.040), (0.006, 0.044), (0.024, 0.044), (0.032, 0.036), (0.034, 0.0))  # (out, radius) from the ear
CUP_ARM = (0.006, 0.016, 0.012)  # the arm from a cup's top up into the helmet: thickness, width, how far over the rim
BOOM = ((0.108, -0.030, 1.655), (0.092, -0.088, 1.628), (0.040, -0.128, 1.612))  # the microphone's boom on the left,
BOOM_RADIUS, MIC_RADIUS = 0.0035, 0.008  # from inside the cup round to the mouth (its points kept 1.2 cm off the face)
# The plate carrier: from the hips' top up to the chest (higher at the back), cut low under the arms; its front and back
# plates flat across (PLATE_HALF), a strap over each shoulder; MOLLE rows on its sides
VEST_CENTER_Y = 0.02
VEST_Z = (1.125, 1.405, 1.435, 1.30)  # its bottom; its top at the front, at the back, under the arms
VEST_GAP, VEST_THICKNESS = 0.006, 0.020
VEST_HUG = 0.06        # the plates stand straight: over this much up and down the body's furthest out
PLATE_HALF = 0.125     # the plates' half width (flat across, a little curved: PLATE_CURVE)
PLATE_CURVE = 0.8
VEST_GRID = (80, 10)  # steps round it, rows up
STRAP_X = (0.076, 0.118)  # the shoulder straps between these |x|
STRAP_THICKNESS = 0.010
STRAP_GAP = 0.002      # off the shirt (tight: Phase 8.2)
MOLLE = ((1.16, 1.20, 1.24), 0.022, 0.003, (55.0, 125.0))  # the webbing's rows (bottoms), height, thickness, angles
MAG_POUCHES = ((-0.085, 0.0, 0.085), (1.150, 1.275), (0.074, 0.036))  # x of each; bottom and top; width, depth
BACK_POUCH = ((1.17, 1.40), (0.20, 0.040))  # bottom and top; width, depth
RADIO = (80.0, (1.17, 1.29), (0.062, 0.040, 0.034), 0.16)  # degrees round to the left; bottom, top; width, depth, (y);
                       # its antenna's height over its top
POUCH_LID = 0.018      # the lids: this tall, 3 mm wider and deeper than the pouch
# The holster on the right thigh (x < 0), hung from the belt, and the strap round the thigh
HOLSTER = ((0.84, 1.02), (0.075, 0.040), 0.035, 0.007)  # bottom and top; width (along y), depth; y; off the leg (over
                       # the thigh's strap)
HOLSTER_HOOD = 0.028   # its hood over the gun, this tall, a little narrower
LEG_STRAP = (0.875, 0.900, 0.004)  # its bottom, top, thickness

# The first person's arms (write_arms): what the bones whose names have these parts (both sides) move at least this much
ARM_PARTS = ("upperarm", "lowerarm", "hand", "thumb", "index", "middle", "ring", "pinky")
ARMS_FROM = 0.5

PADDING = 8            # texels each UV island is grown by (so mipmaps don't bring the skin back at the seams)


def load_pixels(path):
    image = bpy.data.images.load(path)
    image.colorspace_settings.name = "Non-Color"  # the file's values as they are
    width, height = image.size
    pixels = np.empty(width * height * 4, dtype=np.float32)
    image.pixels.foreach_get(pixels)
    return pixels.reshape(height, width, 4)


def save_pixels(pixels, path):
    height, width = pixels.shape[:2]
    image = bpy.data.images.new(os.path.basename(path), width, height, alpha=True)
    image.colorspace_settings.name = "Non-Color"
    image.pixels.foreach_set(np.clip(pixels, 0.0, 1.0).astype(np.float32).ravel())
    image.filepath_raw = path
    image.file_format = "PNG"
    image.save()
    print(f"Wrote {os.path.relpath(path, ROOT)}")


def bone_weights(mesh_object, names):
    """Per vertex: the sum of the weights of the bones named."""
    indices = {group.index for group in mesh_object.vertex_groups if group.name in names}
    weights = np.zeros(len(mesh_object.data.vertices), dtype=np.float32)
    for vertex in mesh_object.data.vertices:
        weights[vertex.index] = sum(g.weight for g in vertex.groups if g.group in indices)
    return weights


def rasterize(mesh_object, size):
    """Each texel the body covers: its place in the rest pose and its head weight. Returns (covered, place, head)."""
    mesh = mesh_object.data
    mesh.calc_loop_triangles()
    positions = np.array([tuple(v.co) for v in mesh.vertices], dtype=np.float32)
    head = bone_weights(mesh_object, {"Head", "neck_01"})
    uv = mesh.uv_layers[0].data

    covered = np.zeros((size, size), dtype=bool)
    place = np.zeros((size, size, 3), dtype=np.float32)
    head_weight = np.zeros((size, size), dtype=np.float32)
    for triangle in mesh.loop_triangles:
        corners = np.array([tuple(uv[loop].uv) for loop in triangle.loops], dtype=np.float64) * size
        x0, y0 = np.floor(corners.min(axis=0) - 1).astype(int)
        x1, y1 = np.ceil(corners.max(axis=0) + 1).astype(int)
        x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, size), min(y1, size)
        if x1 <= x0 or y1 <= y0:
            continue
        xs, ys = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        (ax, ay), (bx, by), (cx, cy) = corners
        area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay)
        if abs(area) < 1e-12:
            continue
        w1 = ((xs - ax) * (cy - ay) - (cx - ax) * (ys - ay)) / area
        w2 = ((bx - ax) * (ys - ay) - (xs - ax) * (by - ay)) / area
        w0 = 1.0 - w1 - w2
        inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
        if not inside.any():
            continue
        v = triangle.vertices
        p = w0[..., None] * positions[v[0]] + w1[..., None] * positions[v[1]] + w2[..., None] * positions[v[2]]
        h = w0 * head[v[0]] + w1 * head[v[1]] + w2 * head[v[2]]
        rows, cols = ys[inside].astype(int), xs[inside].astype(int)
        covered[rows, cols] = True
        place[rows, cols] = p[inside]
        head_weight[rows, cols] = h[inside]
    return covered, place, head_weight


def value_noise(points, seed):
    """Smooth 3D noise in 0-1 at points (n x 3), one lattice cell per unit."""
    rng = np.random.default_rng(seed)
    lattice = rng.random((32, 32, 32)).astype(np.float32)
    cell = np.floor(points).astype(int)
    f = points - cell
    f = f * f * (3.0 - 2.0 * f)
    result = np.zeros(len(points), dtype=np.float32)
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                value = lattice[(cell[:, 0] + dx) % 32, (cell[:, 1] + dy) % 32, (cell[:, 2] + dz) % 32]
                weight = (f[:, 0] if dx else 1 - f[:, 0]) * (f[:, 1] if dy else 1 - f[:, 1]) * (f[:, 2] if dz else 1 - f[:, 2])
                result += value * weight
    return result


def fractal(points, seed):
    return 0.65 * value_noise(points, seed) + 0.35 * value_noise(points * 2.3 + 17.0, seed + 1)


def soft(value, width):
    """0 below -width, 1 above +width, smooth between (soft edges, no stairs)."""
    t = np.clip(value / (2.0 * width) + 0.5, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def camouflage(points, colors):
    """The desert three-color: the sand base, large tan blobs, and thin wavy red-brown streaks in some places."""
    p = points * CAMO_SCALE
    base, blob, streak = (np.array(colors[k], dtype=np.float32) for k in ("base", "blob", "streak"))
    out = np.tile(base, (len(points), 1))
    out += (blob - out) * soft(fractal(p, 11) - 0.52, 0.006)[:, None]
    stretched = p * np.array([0.9, 0.9, 2.2], dtype=np.float32)    # the streaks run across (sideways), wavy
    line = 0.024 - np.abs(fractal(stretched * 1.3 + 5.0, 23) - 0.5)  # positive near the noise's middle: a thin band
    shown = soft(fractal(p * 0.7 + 9.0, 37) - 0.5, 0.01)           # only in some places (broken streaks)
    out += (streak - out) * (soft(line, 0.004) * shown)[:, None]
    return out / 255.0


def grow(pixels, covered, steps):
    """Grows the painted texels out over their neighbors outside every island, step by step (the islands' padding)."""
    filled = covered.copy()
    for _ in range(steps):
        total = np.zeros_like(pixels)
        count = np.zeros(filled.shape, dtype=np.float32)
        for axis, shift in ((0, 1), (0, -1), (1, 1), (1, -1)):
            total += np.roll(pixels * filled[..., None], shift, axis=axis)
            count += np.roll(filled, shift, axis=axis)
        new = ~filled & (count > 0)
        pixels[new] = total[new] / count[new][:, None]
        filled |= new
    return pixels


def kinds_of(x, y, z, head):
    """Which piece of clothing each place of the rest pose is in (arrays)."""
    ax = np.abs(x)
    on_arm = (ax > 0.2) & (z > 1.3)
    kind = np.full(x.shape, "shirt", dtype=object)
    kind[(ax > 0.13) & (z > 1.30) & (z < 1.45) & (np.abs(y) < 0.06) & ~on_arm] = "armpit"
    kind[(z <= WAIST[1]) & ~on_arm] = "trousers"
    kind[(z <= 0.90) & (ax < 0.055)] = "crotch"
    kind[z < BOOT_TOP] = "boot"
    kind[on_arm] = "sleeve"
    kind[on_arm & (ax > GLOVE_FROM)] = "glove"
    # The balaclava, down to the collar (round the neck there: not the shoulders; the face, higher, all of it)
    kind[(z >= neckline(x, y)) & ((np.hypot(x, y - COLLAR[2]) < 0.14) | (z > 1.6)) & ~on_arm] = "head"
    return kind


def neckline(x, y):
    """The shirt's neckline's height round the neck (a smooth line: higher at the sides)."""
    return COLLAR[0] + COLLAR[1] * np.sin(np.arctan2(x, y - COLLAR[2])) ** 2


def in_eye_slot(x, y, z, grow=0.0):
    """The eyes' slot in the balaclava (its skin shows), grown by this much (meters)."""
    ex = np.abs(x - EYES[0]) / (EYES_HALF[0] + grow)
    ez = (z - EYES[1]) / (EYES_HALF[1] + grow)
    return (y < -0.03) & (z > 1.6 - grow) & ((ex ** 4 + ez ** 4) < 1.0)


def details(x, y, z):
    """The trousers' details: per region, how far inside it each place is (meters to its nearest edge; negative: outside)."""
    ax = np.abs(x)
    lx, ly = ax - LEG_X, y - LEG_Y
    on_leg = (z >= BOOT_TOP) & (z < 0.95) & (ax > 0.03)
    regions = {
        "knee": ([z - 0.44, 0.62 - z, -0.012 - ly, 0.08 - np.abs(lx)], on_leg),
        "calf": ([z - 0.26, 0.37 - z, lx - 0.025, ly + 0.055, 0.035 - ly], on_leg),
        "gusset": ([0.06 - ax, z - 0.74, 0.88 - z, 0.07 - np.abs(y - 0.025)], z < 0.95),
        "yoke": ([y - 0.07, z - 1.00, WAIST[0] - z, 0.2 - ax], z <= WAIST[0]),
    }
    return {name: np.where(mask, np.min(np.stack(limits), axis=0), -1.0) for name, (limits, mask) in regions.items()}


def tailor(body):
    """The clothes' shape: the body's vertices smoothed and pushed out (see OFFSET, HEM, RAISE). The glTF's vertices are
    split along the UVs' seams: they are welded by place for this, so both sides of a seam move alike (no cracks), and the
    normals are given per place too (no hard edges along the seams)."""
    mesh = body.data
    count = len(mesh.vertices)
    positions = np.empty(count * 3, dtype=np.float64)
    mesh.vertices.foreach_get("co", positions)
    positions = positions.reshape(-1, 3)
    head = bone_weights(body, {"Head", "neck_01"})

    # One place per position (the seams' copies share it)
    keys = np.round(positions * 1e5).astype(np.int64)
    _, first, place_of = np.unique(keys, axis=0, return_index=True, return_inverse=True)
    place_of = place_of.ravel()
    rest = positions[first].copy()
    x, y, z = rest[:, 0], rest[:, 1], rest[:, 2]
    kinds = kinds_of(x, y, z, head[first])
    regions = details(x, y, z)

    # The places' neighbors, from the mesh's edges
    edges = np.empty(len(mesh.edges) * 2, dtype=np.int64)
    mesh.edges.foreach_get("vertices", edges)
    edges = place_of[edges.reshape(-1, 2)]
    edges = edges[edges[:, 0] != edges[:, 1]]
    edges = np.unique(np.sort(edges, axis=1), axis=0)
    degree = np.bincount(edges.ravel(), minlength=len(rest)).astype(np.float64)
    degree[degree == 0] = 1.0

    def smooth(points, movable, steps):
        """Taubin smoothing (a step in, a slightly larger one out: the bumps go, the size stays) of the movable places."""
        for _ in range(steps):
            for factor in (0.5, -0.53):
                total = np.zeros_like(points)
                np.add.at(total, edges[:, 0], points[edges[:, 1]])
                np.add.at(total, edges[:, 1], points[edges[:, 0]])
                change = total / degree[:, None] - points
                points[movable] += factor * change[movable]
        return points

    def place_normals(points):
        """Area-weighted normals of the places, from the mesh's triangles (all copies of a place together)."""
        mesh.calc_loop_triangles()
        triangles = np.empty(len(mesh.loop_triangles) * 3, dtype=np.int64)
        mesh.loop_triangles.foreach_get("vertices", triangles)
        triangles = place_of[triangles.reshape(-1, 3)]
        a, b, c = points[triangles[:, 0]], points[triangles[:, 1]], points[triangles[:, 2]]
        face = np.cross(b - a, c - a)
        normals = np.zeros_like(points)
        for corner in range(3):
            np.add.at(normals, triangles[:, corner], face)
        return normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-12)

    places = rest.copy()
    trousers = np.isin(kinds, ["trousers", "crotch"])
    places = smooth(places, np.isin(kinds, ["shirt", "sleeve", "armpit"]), SMOOTH_CLOTH)
    places = smooth(places, trousers, SMOOTH_TROUSERS)
    # The legs and the arms drawn in toward their axis (their middle at each height, or each step along the arm), less
    # toward the hips, the hems, the shoulders and the wrists
    def slim(limb, along, across, slimming):
        factor, low, start, end, high = slimming
        for band in np.arange(low, high, 0.02):
            here = limb & (along >= band) & (along < band + 0.02)
            if not here.any():
                continue
            h = along[here]
            amount = np.clip(np.minimum((h - low) / (start - low), (high - h) / (high - end)), 0.0, 1.0)
            scale = 1.0 - (1.0 - factor) * amount
            for axis in across:
                middle = 0.5 * (places[here, axis].min() + places[here, axis].max())
                places[here, axis] = middle + (places[here, axis] - middle) * scale

    sleeves = kinds == "sleeve"
    for side in (1.0, -1.0):
        slim(trousers & (x * side > 0.0), z, (0, 1), LEG_SLIM)
        slim(sleeves & (x * side > 0.0), np.abs(x), (1, 2), ARM_SLIM)
    boot = kinds == "boot"
    # The balaclava: the ears pressed flat first (smoothed alone: they fold back onto the head round them), then the hood
    # smoothed, the eyes' slot and its rim kept
    hood = kinds == "head"
    slot = in_eye_slot(x, y, z, 0.012)
    ears = hood & (np.abs(x) > EARS[0]) & (z > EARS[1]) & (z < EARS[2]) & (y > -0.02)
    for _ in range(EAR_STEPS):
        total = np.zeros_like(places)
        np.add.at(total, edges[:, 0], places[edges[:, 1]])
        np.add.at(total, edges[:, 1], places[edges[:, 0]])
        places[ears] += 0.5 * (total / degree[:, None] - places)[ears]
    places = smooth(places, hood & ~slot, SMOOTH_HEAD)

    # The hollows filled from outside
    near_armpit = (np.abs(x) > 0.11) & (z > 1.22) & (z < 1.5)
    fillable = (np.isin(kinds, ["shirt", "trousers", "crotch"]) & ~near_armpit) | (hood & ~slot)
    for _ in range(FILL_STEPS):
        normals = place_normals(places)
        total = np.zeros_like(places)
        np.add.at(total, edges[:, 0], places[edges[:, 1]])
        np.add.at(total, edges[:, 1], places[edges[:, 0]])
        along = np.sum((total / degree[:, None] - places) * normals, axis=1)
        places += normals * (0.8 * np.where(fillable & (along > 0.0), along, 0.0))[:, None]

    normals = place_normals(places)
    offset = np.array([OFFSET.get(kind, 0.0) for kind in kinds])
    offset[in_eye_slot(x, y, z)] = 0.0  # the slot's skin: the knit's thickness is its rim
    offset[trousers] += THIGH_EXTRA[0] * np.clip((z[trousers] - THIGH_EXTRA[1]) / (THIGH_EXTRA[2] - THIGH_EXTRA[1]), 0.0, 1.0)
    # The hems over the boots: wider at once, back to the fit higher up (the cuff, a ring of its own, covers the join)
    hem = trousers & (z < BOOT_TOP + HEM[1])
    t = (z[hem] - BOOT_TOP) / HEM[1]
    offset[hem] = np.maximum(offset[hem], OFFSET["trousers"] + (HEM[0] - OFFSET["trousers"]) * (1.0 - t) ** 2)
    # The details: raised over their edge's ramp, the knee pads' grooves pressed in
    for name, inside in regions.items():
        if name in RAISE:
            offset += np.where(trousers, RAISE[name] * np.clip(inside / RAMP[name], 0.0, 1.0), 0.0)
    groove = (regions["knee"] > 0) & (np.min(np.abs(z[:, None] - np.array(KNEE_RIBS)[None, :]), axis=1) < GROOVE[1])
    offset[groove & trousers] -= GROOVE[0]
    places += normals * offset[:, None]

    mesh.vertices.foreach_set("co", places[place_of].ravel().astype(np.float32))
    mesh.update()
    normals = place_normals(places)  # the import's normals are stale now: per place, as custom normals
    mesh.normals_split_custom_set_from_vertices([tuple(n) for n in normals[place_of]])
    moved = np.linalg.norm(places - rest, axis=1)
    print(f"Tailored: {len(places)} places ({count} vertices), moved up to {moved.max() * 100:.1f} cm; "
          f"{int(trousers.sum())} trousers, {int(boot.sum())} boots")


def add_belt(body, scheme_name, scheme):
    """The belt, its buckle and its loops around the tailored waist: meshes of their own (plain materials), parented to the
    armature and weighted as the nearest body vertex."""
    from mathutils import kdtree
    mesh = body.data
    points = np.array([tuple(v.co) for v in mesh.vertices])
    bins = 96

    def radii(ring, center_x, center_y, gap):
        """How far the ring of points reaches out from its middle, per step round it (no dents), plus a gap."""
        angle = np.arctan2(ring[:, 1] - center_y, ring[:, 0] - center_x)
        radius = np.hypot(ring[:, 0] - center_x, ring[:, 1] - center_y)
        index = ((angle + np.pi) / (2 * np.pi) * bins).astype(int) % bins
        outer = np.full(bins, np.nan)
        for i in range(bins):
            if (index == i).any():
                outer[i] = radius[index == i].max()
        known = ~np.isnan(outer)
        outer = np.interp(np.arange(bins), np.arange(bins)[known], outer[known], period=bins)
        outer = np.maximum(outer, np.convolve(np.r_[outer[-2:], outer, outer[:2]], np.ones(5) / 5, "valid"))
        return outer + gap

    def tube(outer, center_x, center_y, low, high, thickness, verts, faces):
        """A band round a middle: per step four corners (outside bottom and top, inside top and bottom), joined in quads."""
        start = len(verts)
        low, high = np.broadcast_to(low, (bins,)), np.broadcast_to(high, (bins,))  # heights: one, or one per step
        for i in range(bins):
            a = (i + 0.5) / bins * 2 * np.pi - np.pi
            d = np.array([np.cos(a), np.sin(a)])
            for r, h in ((outer[i] + thickness, low[i]), (outer[i] + thickness, high[i]), (outer[i], high[i]),
                         (outer[i], low[i])):
                verts.append((center_x + d[0] * r, center_y + d[1] * r, h))
        for i in range(bins):
            j = (i + 1) % bins
            for k in range(4):
                faces.append((start + i * 4 + k, start + j * 4 + k, start + j * 4 + (k + 1) % 4, start + i * 4 + (k + 1) % 4))

    band = (points[:, 2] > BELT[0]) & (points[:, 2] < BELT[1]) & (np.abs(points[:, 0]) < 0.3)
    ring = points[band]
    center_y = 0.5 * (ring[:, 1].min() + ring[:, 1].max())
    outer = radii(ring, 0.0, center_y, BELT_GAP)
    under = np.hypot(ring[:, 0], ring[:, 1] - center_y)
    index = ((np.arctan2(ring[:, 1] - center_y, ring[:, 0]) + np.pi) / (2 * np.pi) * bins).astype(int) % bins
    print(f"Belt: off the cloth by {np.mean(outer[index] - under) * 1000:.1f} mm on average")

    tree = kdtree.KDTree(len(points))
    for i, p in enumerate(points):
        tree.insert(p, i)
    tree.balance()
    groups = {g.index: g.name for g in body.vertex_groups}
    armature = body.find_armature()

    def make(name, verts, faces, color, metallic, roughness, smooth):
        data = bpy.data.meshes.new(name)
        data.from_pydata([tuple(v) for v in verts], [], faces)
        data.update()
        plain_uvs(data)
        item = bpy.data.objects.new(name, data)
        bpy.context.scene.collection.objects.link(item)
        item.parent = armature
        item.modifiers.new("Armature", "ARMATURE").object = armature
        for v in data.vertices:  # the nearest body vertex's weights
            _, nearest, _ = tree.find(v.co)
            for g in (g for g in mesh.vertices[nearest].groups if g.weight > 0.001):  # no (nearly) empty weights: Assimp warns
                group = item.vertex_groups.get(groups[g.group]) or item.vertex_groups.new(name=groups[g.group])
                group.add([v.index], g.weight, "REPLACE")
        data.materials.append(plain_material(f"MI_Soldier_{scheme_name}_{name}", color, metallic, roughness))
        for polygon in data.polygons:
            polygon.use_smooth = smooth
        return item

    def at(degrees):
        """The belt's outside at an angle round the waist from the front: its place (x, y) and direction."""
        a = math.radians(-90.0 + degrees)
        i = int(((a + np.pi) / (2 * np.pi)) * bins) % bins
        r = outer[i] + BELT_THICKNESS
        return np.array([math.cos(a), math.sin(a)]), r

    verts, faces = [], []
    tube(outer, 0.0, center_y, BELT[0], BELT[1], BELT_THICKNESS, verts, faces)
    make("Belt", verts, faces, scheme["belt"], 0.0, 0.8, True)

    # The hems' cuffs round the boots' tops: they cover the join of the trousers and the boots and stand over the boots
    verts, faces = [], []
    low, high = BOOT_TOP + HEM_CUFF[0], BOOT_TOP + HEM_CUFF[1]
    for side in (1.0, -1.0):
        leg = points[(points[:, 2] > low - 0.005) & (points[:, 2] < high + 0.005) & (points[:, 0] * side > 0.0)]
        cx, cy = 0.5 * (leg[:, 0].min() + leg[:, 0].max()), 0.5 * (leg[:, 1].min() + leg[:, 1].max())
        tube(radii(leg, cx, cy, HEM_CUFF[3]), cx, cy, low, high, HEM_CUFF[2], verts, faces)
    make("Hems", verts, faces, scheme["panel"], 0.0, 0.85, True)

    # The shirt's collar round the neck's base, over the balaclava's bottom (tucked in under it)
    verts, faces = [], []
    line = neckline(points[:, 0], points[:, 1])
    near = ((points[:, 2] > line - COLLAR_BAND[3]) & (points[:, 2] < line - COLLAR_BAND[3] + COLLAR_BAND[0])
            & (np.hypot(points[:, 0], points[:, 1] - COLLAR[2]) < 0.14))
    angles = (np.arange(bins) + 0.5) / bins * 2 * np.pi - np.pi
    low = COLLAR[0] + COLLAR[1] * np.cos(angles) ** 2 - COLLAR_BAND[3]  # the tube's angle runs from +x: the sides at 0, pi
    collar = radii(points[near], 0.0, COLLAR[2], 0.0)  # only the cloth it covers (not the shoulders' slope under it)
    for _ in range(2):  # a smooth round edge
        collar = np.convolve(np.r_[collar[-3:], collar, collar[:3]], np.ones(7) / 7, "valid")
    tube(collar + COLLAR_BAND[2], 0.0, COLLAR[2], low, low + COLLAR_BAND[0], COLLAR_BAND[1], verts, faces)
    make("Collar", verts, faces, scheme["shirt"], 0.0, 0.9, True)

    box = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]

    def block(degrees, width, depth, low, high, inset):
        """A box on the belt's outside at an angle: width along the belt, depth out from it."""
        d, r = at(degrees)
        side = np.array([-d[1], d[0]])
        corners = []
        for s in (-1, 1):
            for out in (0, 1):
                for h in (low, high):
                    p = d * (r - inset + out * depth) + side * s * width / 2
                    corners.append((p[0], center_y + p[1], h))
        return corners

    # The buckle at the front, the loops round the waist (over the belt, from the trousers)
    zc = 0.5 * (BELT[0] + BELT[1])
    w, d, h = BUCKLE_SIZE
    make("Buckle", block(0, w, d, zc - h / 2, zc + h / 2, 0.001), box, scheme["buckle"], 0.9, 0.35, False)
    verts, faces = [], []
    for degrees in LOOPS:
        faces += [tuple(len(verts) + i for i in face) for face in box]
        verts += block(degrees, LOOP_SIZE[0], LOOP_SIZE[1], BELT[0] - LOOP_SIZE[2], BELT[1] + LOOP_SIZE[2] * 0.4, BELT_THICKNESS + 0.001)
    make("Loops", verts, faces, scheme["loops"], 0.0, 0.85, False)
    print(f"Belt: {bins} steps round the waist, {outer.min() * 100:.1f} to {outer.max() * 100:.1f} cm from its middle, "
          f"{len(LOOPS)} loops")


def add_pockets(body):
    """The thighs' cargo pockets (POCKET_*, FLAP): on each leg a patch over the tailored cloth, round the leg's middle at
    each height, standing out by a bellows' profile, and its flap over the top: a slab a little wider, its lower edge
    folded in onto the pocket, its sides and top down to the cloth. Their UVs are the cloth's under them (the nearest
    triangle's, interpolated: the thighs' outsides have no UV seams), so the camouflage runs on over them; their weights
    are the nearest body vertex's."""
    from mathutils import Vector, bvhtree, geometry, kdtree
    mesh = body.data
    points = np.array([tuple(v.co) for v in mesh.vertices])
    mesh.calc_loop_triangles()
    triangles = [tuple(t.vertices) for t in mesh.loop_triangles]
    uv_data = mesh.uv_layers.active.data
    triangle_uvs = [[Vector((*uv_data[l].uv, 0.0)) for l in t.loops] for t in mesh.loop_triangles]
    bvh = bvhtree.BVHTree.FromPolygons([tuple(p) for p in points], triangles)
    tree = kdtree.KDTree(len(points))
    for i, p in enumerate(points):
        tree.insert(p, i)
    tree.balance()

    columns, rows = POCKET_GRID
    heights = np.linspace(POCKET_HEIGHTS[0], POCKET_HEIGHTS[1], rows + 1)
    height = heights[-1] - heights[0]
    back, front = math.radians(POCKET_ANGLES[0]), math.radians(POCKET_ANGLES[1])
    verts, faces = [], []

    def grid(rows_of_points, flip):
        start = len(verts)
        width = len(rows_of_points[0])
        for row in rows_of_points:
            verts.extend(row[::-1] if flip else row)  # the faces keep facing out on the mirrored leg
        for j in range(len(rows_of_points) - 1):
            for i in range(width - 1):
                a = start + j * width + i
                faces.append((a, a + width, a + width + 1, a + 1))  # facing out of the leg

    for side in (1.0, -1.0):
        outside = 0.0 if side > 0 else math.pi
        turn = -side  # the angles' front (negative) toward -y on both legs

        def cloth(z):
            """The cloth round the leg at a height: the thigh bone's place there (straight up at LEG_X, LEG_Y) and a
            function from an angle to how far out the cloth is (a ray out to it)."""
            middle = np.array([side * LEG_X, LEG_Y])

            def reach(angle):
                direction = Vector((math.cos(angle), math.sin(angle), 0.0))
                hit, _, _, distance = bvh.ray_cast(Vector((middle[0], middle[1], z)), direction, 0.4)
                if hit is None:
                    raise RuntimeError(f"no cloth round the thigh at {z:.3f} m, {math.degrees(angle):.0f} degrees")
                return distance
            return middle, reach

        def at(middle, angle, radius, z):
            return (middle[0] + math.cos(angle) * radius, middle[1] + math.sin(angle) * radius, z)

        def angle_of(u):
            return outside + turn * (back + (front - back) * u)

        # The pocket: per height and step across, the cloth's reach plus the bellows (smoothly up from its edges)
        pocket, bulged = [], {}
        for j, z in enumerate(heights):
            middle, reach = cloth(z)
            row = []
            for i in range(columns + 1):
                u = i / columns
                radius = reach(angle_of(u))
                arc = radius * (front - back)
                edge = min(u * arc, (1.0 - u) * arc, z - heights[0], heights[-1] - z)
                t = min(max(edge / POCKET_ROUND, 0.0), 1.0)
                r = radius - POCKET_SINK + POCKET_DEPTH * t * t * (3.0 - 2.0 * t)
                bulged[j, i] = (middle, radius, r)
                row.append(at(middle, angle_of(u), r, z))
            pocket.append(row)
        grid(pocket, side < 0)

        # The flap: from its lower edge (folded in onto the pocket) up over its top; each row a step out at each side
        # (FLAP[1] past the pocket), across over the pocket by FLAP[2], and back in to the cloth
        first = next(j for j, z in enumerate(heights) if z >= heights[-1] - FLAP[0] - 1e-6)
        slab = []
        for j in [first] + list(range(first, rows + 1)) + [rows]:
            row = []
            index = len(slab)
            fold, top = index == 0, index == rows - first + 2
            z = heights[j] - (0.004 if fold else 0.0) + (0.004 if top else 0.0)
            ends = []
            for i in range(columns + 1):
                middle, radius, r = bulged[j, i]
                spread = FLAP[1] / radius if i in (0, columns) else 0.0
                angle = angle_of(i / columns) + turn * (-spread if i == 0 else spread) * (1.0 if not fold else 0.0)
                if top:
                    radius_here = radius - POCKET_SINK
                elif fold:
                    radius_here = r - 0.003
                else:
                    radius_here = r + FLAP[2]
                row.append(at(middle, angle, radius_here, z))
                if i in (0, columns):
                    ends.append(at(middle, angle, radius - POCKET_SINK, z))
            slab.append([ends[0]] + row + [ends[1]])
        grid(slab, side < 0)

    data = bpy.data.meshes.new("Pockets")
    data.from_pydata([tuple(v) for v in verts], [], faces)
    data.update()
    layer = data.uv_layers.new(name="UVMap")
    for loop in data.loops:  # the cloth's UVs under each corner
        location, _, index, _ = bvh.find_nearest(Vector(verts[loop.vertex_index]))
        a, b, c = (Vector(points[k]) for k in triangles[index])
        uv = geometry.barycentric_transform(location, a, b, c, *triangle_uvs[index])
        layer.data[loop.index].uv = (uv.x, uv.y)
    item = bpy.data.objects.new("Pockets", data)
    bpy.context.scene.collection.objects.link(item)
    armature = body.find_armature()
    item.parent = armature
    item.modifiers.new("Armature", "ARMATURE").object = armature
    groups = {g.index: g.name for g in body.vertex_groups}
    for v in data.vertices:  # the nearest body vertex's weights
        _, nearest, _ = tree.find(v.co)
        for g in (g for g in mesh.vertices[nearest].groups if g.weight > 0.001):  # no (nearly) empty weights: Assimp warns
            group = item.vertex_groups.get(groups[g.group]) or item.vertex_groups.new(name=groups[g.group])
            group.add([v.index], g.weight, "REPLACE")
    data.materials.append(body.material_slots[0].material)
    for polygon in data.polygons:
        polygon.use_smooth = True
    print(f"Pockets: {len(faces)} faces for both thighs")


BOX = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]  # a box's corners by bits


def smoothstep(edge0, edge1, x):
    t = np.clip((np.asarray(x, dtype=float) - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def gear_material(scheme_name, scheme, kind):
    """One of the gear's four plain materials, made once and shared by its parts."""
    name = f"MI_Soldier_{scheme_name}_{kind}"
    material = bpy.data.materials.get(name)
    if material is None:
        metallic, roughness = {"Helmet": (0.0, 0.6), "Gear": (0.0, 0.85), "Black": (0.0, 0.65), "Lens": (0.2, 0.1)}[kind]
        material = plain_material(name, scheme[kind.lower()], metallic, roughness)
    return material


class Piece:
    """A gear part's shapes, put together into one mesh (one object: a draw per material, not per shape)."""

    def __init__(self):
        self.verts, self.faces, self.kinds, self.bones = [], [], [], []

    def put(self, verts, faces, kind, bone=None):
        """Shapes of one material; bone: weighted to it alone (else as the nearest body vertex)."""
        start = len(self.verts)
        self.verts += [tuple(float(c) for c in v) for v in verts]
        self.faces += [tuple(start + i for i in face) for face in faces]
        self.kinds += [kind] * len(faces)
        self.bones += [bone] * len(verts)

    def box(self, corners, kind, bone=None):
        self.put(corners, BOX, kind, bone)

    def aabox(self, x, y, z, kind, bone=None):
        """A box between (x0, x1), (y0, y1), (z0, z1)."""
        self.box([(x[a], y[b], z[c]) for a in (0, 1) for b in (0, 1) for c in (0, 1)], kind, bone)

    def strip(self, sections, kind, closed=False, bone=None):
        """A solid band through its cross-sections (each four corners round): quads between them, the ends capped
        unless it closes on itself."""
        verts = [corner for section in sections for corner in section]
        count = len(sections)
        faces = []
        for k in range(count if closed else count - 1):
            a, b = k * 4, ((k + 1) % count) * 4
            faces += [(a + m, b + m, b + (m + 1) % 4, a + (m + 1) % 4) for m in range(4)]
        if not closed:
            last = (count - 1) * 4
            faces += [(0, 1, 2, 3), (last + 3, last + 2, last + 1, last)]
        self.put(verts, faces, kind, bone)

    def lathe(self, origin, axis, profile, kind, bone=None, sides=24):
        """Turned round an axis: profile (along, radius) from origin, a radius of 0 a single point."""
        axis = np.asarray(axis, dtype=float) / np.linalg.norm(axis)
        u = np.cross(axis, (0.0, 0.0, 1.0) if abs(axis[2]) < 0.9 else (1.0, 0.0, 0.0))
        u /= np.linalg.norm(u)
        v = np.cross(axis, u)
        verts, rings = [], []
        for along, radius in profile:
            middle = np.asarray(origin) + axis * along
            if radius < 1e-6:
                rings.append([len(verts)])
                verts.append(middle)
            else:
                rings.append(list(range(len(verts), len(verts) + sides)))
                verts += [middle + (u * math.cos(a) + v * math.sin(a)) * radius
                          for a in np.linspace(0.0, 2 * math.pi, sides, endpoint=False)]
        faces = []
        for a, b in zip(rings, rings[1:]):
            if len(a) == 1:
                faces += [(a[0], b[(i + 1) % sides], b[i]) for i in range(sides)]
            elif len(b) == 1:
                faces += [(a[i], a[(i + 1) % sides], b[0]) for i in range(sides)]
            else:
                faces += [(a[i], a[(i + 1) % sides], b[(i + 1) % sides], b[i]) for i in range(sides)]
        self.put(verts, faces, kind, bone)

    def tube(self, points, radius, kind, bone=None, sides=8):
        """A thin round rod along points, its ends closed."""
        points = [np.asarray(p, dtype=float) for p in points]
        verts, faces = [], []
        for k, p in enumerate(points):
            t = points[min(k + 1, len(points) - 1)] - points[max(k - 1, 0)]
            t /= np.linalg.norm(t)
            u = np.cross(t, (0.0, 0.0, 1.0))
            u /= np.linalg.norm(u)
            v = np.cross(t, u)
            verts += [p + (u * math.cos(a) + v * math.sin(a)) * radius for a in np.linspace(0, 2 * math.pi, sides, endpoint=False)]
        for k in range(len(points) - 1):
            a, b = k * sides, (k + 1) * sides
            faces += [(a + i, a + (i + 1) % sides, b + (i + 1) % sides, b + i) for i in range(sides)]
        ends = len(verts)
        verts += [points[0], points[-1]]
        last = (len(points) - 1) * sides
        faces += [(ends, (i + 1) % sides, i) for i in range(sides)]
        faces += [(ends + 1, last + i, last + (i + 1) % sides) for i in range(sides)]
        self.put(verts, faces, kind, bone)

    def ball(self, middle, radius, kind, bone=None):
        self.lathe(np.asarray(middle) - (0.0, 0.0, radius), (0.0, 0.0, 1.0),
                   [(radius * (1 - math.cos(a)), radius * math.sin(a)) for a in np.linspace(0, math.pi, 7)], kind, bone, sides=10)


class Gear:
    """Makes the gear's objects: parented to the armature, weighted as the nearest body vertex of those given (the
    torso's and the legs': never an arm's) or to one bone; four plain materials; sharp edges where faces meet at over 40
    degrees (a box's corners), smooth elsewhere."""

    def __init__(self, body, scheme_name, scheme, weight_from):
        from mathutils import kdtree
        self.body, self.scheme_name, self.scheme = body, scheme_name, scheme
        self.armature = body.find_armature()
        self.groups = {g.index: g.name for g in body.vertex_groups}
        self.tree = kdtree.KDTree(len(weight_from))
        for i in weight_from:
            self.tree.insert(body.data.vertices[int(i)].co, int(i))
        self.tree.balance()
        self.triangles = {}

    def add(self, name, piece):
        import bmesh
        data = bpy.data.meshes.new(name)
        data.from_pydata(piece.verts, [], piece.faces)
        data.update()
        order = sorted(set(piece.kinds))
        for kind in order:
            data.materials.append(gear_material(self.scheme_name, self.scheme, kind))
        for polygon, kind in zip(data.polygons, piece.kinds):
            polygon.material_index = order.index(kind)
        shaped = bmesh.new()
        shaped.from_mesh(data)
        bmesh.ops.recalc_face_normals(shaped, faces=shaped.faces[:])
        for face in shaped.faces:
            face.smooth = True
        for edge in shaped.edges:
            edge.smooth = not (edge.is_manifold and edge.calc_face_angle(0.0) > math.radians(40.0))
        shaped.to_mesh(data)
        shaped.free()
        plain_uvs(data)
        item = bpy.data.objects.new(name, data)
        bpy.context.scene.collection.objects.link(item)
        item.parent = self.armature
        item.modifiers.new("Armature", "ARMATURE").object = self.armature
        vertices = self.body.data.vertices
        for v, bone in zip(data.vertices, piece.bones):
            if bone is not None:
                (item.vertex_groups.get(bone) or item.vertex_groups.new(name=bone)).add([v.index], 1.0, "REPLACE")
                continue
            _, nearest, _ = self.tree.find(v.co)
            for g in (g for g in vertices[nearest].groups if g.weight > 0.001):  # no (nearly) empty weights: Assimp warns
                group = item.vertex_groups.get(self.groups[g.group]) or item.vertex_groups.new(name=self.groups[g.group])
                group.add([v.index], g.weight, "REPLACE")
        self.triangles[name] = sum(len(p.vertices) - 2 for p in data.polygons)


def add_gear(body, scheme_name, scheme):
    """The gear (Phase 8.1, see HELMET_*, VEST_*, HOLSTER): the helmet with its headset, the plate carrier, the holster."""
    arm_bones = {g.name for g in body.vertex_groups if any(part in g.name for part in ARM_PARTS)}
    arms = bone_weights(body, arm_bones)
    gear = Gear(body, scheme_name, scheme, np.flatnonzero(arms < 0.2))
    add_helmet(gear)
    add_vest(gear, arms)
    add_holster(gear, arms)
    print(f"Gear: {gear.triangles} triangles")


def add_helmet(gear):
    """The helmet: a dome (an ellipsoid just taking in the head it covers) off the head by its padding, its front low over
    the brows, cut up over the ears and down at the back (HELMET_RIM), a rubber trim round its rim; rails on its sides, goggles on its front with their strap round it, the night sight's mount. Then the headset: a
    cup over each ear, an arm up from each into the helmet, a microphone's boom on the left. All on the head's bone."""
    from mathutils import Vector, bvhtree
    mesh = gear.body.data
    mesh.calc_loop_triangles()
    bvh = bvhtree.BVHTree.FromPolygons([v.co.copy() for v in mesh.vertices], [tuple(t.vertices) for t in mesh.loop_triangles])
    center = Vector(HELMET_CENTER)
    columns, rows = HELMET_GRID

    def rim_height(degrees):
        """The rim's height at degrees round from the front (either way), smooth between HELMET_RIM's points."""
        a = min(abs(degrees), 180.0)
        for (a0, h0), (a1, h1) in zip(HELMET_RIM, HELMET_RIM[1:]):
            if a0 <= a <= a1:
                return h0 + (h1 - h0) * float(smoothstep(a0, a1, a))
        return HELMET_RIM[-1][1]

    def direction(phi, e):
        return Vector((math.sin(phi) * math.cos(e), -math.cos(phi) * math.cos(e), math.sin(e)))

    # The dome: an ellipsoid of HELMET_AXES' proportions round the center, as large as takes in every point of the head it
    # covers (the head's own vertices over the rim's height where they are, a little under it); off it by the padding
    points = np.array([tuple(v.co) for v in mesh.vertices])
    head = points[bone_weights(gear.body, {HEAD_BONE}) > 0.5]
    around = np.degrees(np.arctan2(head[:, 0], -(head[:, 1] - center.y)))
    covered = head[head[:, 2] > np.array([rim_height(a) for a in around]) - 0.015]
    axes = np.array(HELMET_AXES)
    scale = float(np.sqrt((((covered - np.array(center)) / axes) ** 2).sum(axis=1)).max())
    axes = axes * scale
    print(f"Helmet: the dome {tuple(round(float(a) * 200, 1) for a in axes)} cm round the head (without the padding)")

    def reach(phi, e):
        d = direction(phi, e)
        return 1.0 / math.sqrt((d.x / axes[0]) ** 2 + (d.y / axes[1]) ** 2 + (d.z / axes[2]) ** 2)

    phis = np.arange(columns) / columns * 2 * math.pi
    rims = []
    for phi in phis:
        rim = rim_height(math.degrees((phi + math.pi) % (2 * math.pi) - math.pi))
        low, high = -1.0, 1.3
        for _ in range(28):
            middle = 0.5 * (low + high)
            if center.z + math.sin(middle) * reach(phi, middle) < rim:
                low = middle
            else:
                high = middle
        rims.append(0.5 * (low + high))
    rims = np.array(rims)
    elevation = lambda e_rim, f: e_rim + (0.5 * math.pi - e_rim) * f
    raw = np.array([[reach(phis[j], elevation(rims[j], i / rows)) for j in range(columns)] for i in range(rows)])
    shaped, top = raw, reach(0.0, 0.5 * math.pi)
    flare = HELMET_FLARE * np.clip(1.0 - np.arange(rows) / 3.0, 0.0, 1.0)[:, None]
    outer, outer_top = shaped + HELMET_GAP + HELMET_SHELL + flare, top + HELMET_GAP + HELMET_SHELL
    inner, inner_top = shaped + HELMET_GAP + flare, top + HELMET_GAP

    piece = Piece()
    verts, faces, kinds = [], [], []
    for radii, crown in ((outer, outer_top), (inner, inner_top)):
        verts += [center + direction(phis[j], elevation(rims[j], i / rows)) * radii[i, j] for i in range(rows) for j in range(columns)]
        verts.append(center + Vector((0.0, 0.0, crown)))
    layer = rows * columns + 1
    for base, flip in ((0, False), (layer, True)):
        for i in range(rows):
            for j in range(columns):
                k = (j + 1) % columns
                if i < rows - 1:
                    face = (base + i * columns + j, base + i * columns + k, base + (i + 1) * columns + k, base + (i + 1) * columns + j)
                else:
                    face = (base + i * columns + j, base + i * columns + k, base + rows * columns)
                faces.append(face[::-1] if flip else face)
                kinds.append("Black" if (i == 0 and not flip) else "Helmet")
    for j in range(columns):  # the rim, outer to inner
        k = (j + 1) % columns
        faces.append((j, layer + j, layer + k, k))
        kinds.append("Black")
    for kind in sorted(set(kinds)):
        chosen = [face for face, k in zip(faces, kinds) if k == kind]
        used = sorted({i for face in chosen for i in face})
        index = {old: new for new, old in enumerate(used)}
        piece.put([verts[i] for i in used], [tuple(index[i] for i in face) for face in chosen], kind, HEAD_BONE)

    def surface(degrees, f, out):
        """A point of the shell's outside: degrees round from the front, f of the way up, out from it."""
        phi = math.radians(degrees) % (2 * math.pi)
        c = phi / (2 * math.pi) * columns
        j0 = int(c) % columns
        j1, tc = (j0 + 1) % columns, c - int(c)
        rim = rims[j0] * (1 - tc) + rims[j1] * tc
        fr = f * rows
        i0 = min(int(fr), rows - 1)
        ti = fr - i0
        row = lambda i: outer[i] if i < rows else np.full(columns, outer_top)
        r0 = row(i0)[j0] * (1 - tc) + row(i0)[j1] * tc
        r1 = row(i0 + 1)[j0] * (1 - tc) + row(i0 + 1)[j1] * tc
        return center + direction(phi, elevation(rim, f)) * ((r0 * (1 - ti) + r1 * ti) + out)

    for name, ((f0, f1), (d0, d1), (o0, o1), kind) in HELMET_BANDS.items():
        full = d1 - d0 >= 359.9
        steps = max(3, int(round((d1 - d0) / 4.0)))
        sections = [[surface(d0 + (d1 - d0) * k / steps, f, o) for f, o in ((f0, o0), (f1, o0), (f1, o1), (f0, o1))]
                    for k in range(steps if full else steps + 1)]
        piece.strip(sections, kind, closed=full, bone=HEAD_BONE)

    # The headset: a cup over each ear (out from the pressed ears), an arm from its top up into the helmet's padding
    points = np.array([tuple(v.co) for v in mesh.vertices])
    head = bone_weights(gear.body, {HEAD_BONE}) > 0.5
    ears = points[head & (points[:, 2] > EARS[1]) & (points[:, 2] < EARS[2]) & (np.abs(points[:, 1] - CUP[1]) < 0.05)]
    ear_x = float(np.abs(ears[:, 0]).max())
    for side in (1.0, -1.0):
        origin = (side * (ear_x + CUP[0]), CUP[1], CUP[2])
        piece.lathe(origin, (side, 0.0, 0.0), [(0.0, 0.0)] + list(CUP_PROFILE), "Black", HEAD_BONE)
        cup_top = CUP[2] + CUP_PROFILE[1][1] - 0.008
        x0 = side * (ear_x + CUP[0] + 0.001)
        piece.aabox(sorted((x0, x0 + side * CUP_ARM[0])), (CUP[1] - CUP_ARM[1] / 2, CUP[1] + CUP_ARM[1] / 2),
                    (cup_top, rim_height(90.0) + CUP_ARM[2]), "Black", HEAD_BONE)
    # The microphone's boom, from the left cup round to the mouth, kept off the face
    boom = []
    for x, y, z in BOOM:
        p = Vector((x, y, z))
        nearest, normal, _, distance = bvh.find_nearest(p)
        if nearest is not None and distance < 0.012 + MIC_RADIUS:
            p = nearest + normal * (0.012 + MIC_RADIUS)
        boom.append(p)
    piece.tube(boom, BOOM_RADIUS, "Black", HEAD_BONE)
    piece.ball(boom[-1], MIC_RADIUS, "Black", HEAD_BONE)
    gear.add("Helmet", piece)


def add_vest(gear, arms):
    """The plate carrier: round the torso from the hips' top up to the chest (VEST_Z), off the shirt by VEST_GAP and
    standing straight over the body's furthest out (VEST_HUG); its front and back plates flat across; a strap over each
    shoulder (round the shoulder's top, its ends under the plates' tops); MOLLE rows on its sides; three magazine pouches
    on the front, one on the back, a radio on the left side."""
    body = gear.body
    points = np.array([tuple(v.co) for v in body.data.vertices])
    head = bone_weights(body, {HEAD_BONE})
    torso = points[(arms < 0.3) & (head < 0.5)]
    bins, rows = VEST_GRID
    cy = VEST_CENTER_Y
    bottom, front_top, back_top, side_top = VEST_Z
    phis = (np.arange(bins) + 0.5) / bins * 2 * math.pi - math.pi  # round from the front, to the left (+x) positive
    zs = np.arange(bottom - VEST_HUG, max(front_top, back_top) + VEST_HUG + 1e-6, 0.005)
    profile = np.full((len(zs), bins), np.nan)
    for k, z in enumerate(zs):
        ring = torso[np.abs(torso[:, 2] - z) < 0.004]
        if len(ring) < 12:
            continue
        index = ((np.arctan2(ring[:, 0], -(ring[:, 1] - cy)) + math.pi) / (2 * math.pi) * bins).astype(int) % bins
        radius = np.hypot(ring[:, 0], ring[:, 1] - cy)
        row = np.full(bins, np.nan)
        for i in range(bins):
            if (index == i).any():
                row[i] = radius[index == i].max()
        known = ~np.isnan(row)
        profile[k] = np.interp(np.arange(bins), np.arange(bins)[known], row[known], period=bins)
    known = np.flatnonzero(~np.isnan(profile[:, 0]))
    for k in range(len(zs)):  # (heights with too few points: the nearest one's)
        if np.isnan(profile[k, 0]):
            profile[k] = profile[known[np.argmin(np.abs(known - k))]]
    window = int(round(VEST_HUG / 0.005))
    # (the most out over the window above, little below: it hangs from the chest, not out over the hips)
    inner = np.array([profile[max(0, k - window // 4):k + window + 1].max(axis=0) for k in range(len(zs))])
    for _ in range(3):
        inner = (np.roll(inner, 1, 1) + 2 * inner + np.roll(inner, -1, 1)) / 4
    inner += VEST_GAP
    # The plates: flat across (a little curved), as far out as the body's furthest
    sin, cos = np.sin(phis)[None, :], np.cos(phis)[None, :]
    x, y = sin * inner, cy - cos * inner
    # (per height: the plates lean with the body, not one plane from the shoulder blades down)
    front, back = (cos > 0.3) & (np.abs(x) < PLATE_HALF), (cos < -0.3) & (np.abs(x) < PLATE_HALF)
    y_fronts = np.where(front, y, np.inf).min(axis=1)[:, None]
    y_backs = np.where(back, y, -np.inf).max(axis=1)[:, None]
    with np.errstate(divide="ignore", invalid="ignore"):
        plate_front = np.where(cos > 0.3, (cy - (y_fronts + PLATE_CURVE * x * x)) / cos, 0.0)
        plate_back = np.where(cos < -0.3, ((y_backs - PLATE_CURVE * x * x) - cy) / -cos, 0.0)
    for plate, facing in ((plate_front, cos > 0.3), (plate_back, cos < -0.3)):
        plate = np.minimum(plate, inner + 0.03)  # (near its edges: no more than 3 cm out, no wings)
        blend = 1.0 - smoothstep(PLATE_HALF - 0.02, PLATE_HALF + 0.02, np.abs(sin * plate))  # by where the plate's point is
        inner = np.maximum(inner, np.where(facing, blend * plate + (1 - blend) * inner, inner))
    y_fronts, y_backs = y_fronts[:, 0], y_backs[:, 0]

    def radius_at(phi, z):
        """The carrier's inside: how far from its middle, at an angle (radians round from the front) and a height."""
        b = ((phi + math.pi) / (2 * math.pi) * bins - 0.5) % bins
        b0, tb = int(b) % bins, b - int(b)
        column = inner[:, b0] * (1 - tb) + inner[:, (b0 + 1) % bins] * tb
        return float(np.interp(z, zs, column))

    def at(phi, radius, z):
        return (math.sin(phi) * radius, cy - math.cos(phi) * radius, z)

    angle = np.degrees(np.abs(phis))
    tops = np.where(angle < 90.0, front_top + (side_top - front_top) * smoothstep(35.0, 60.0, angle),
                    side_top + (back_top - side_top) * smoothstep(120.0, 145.0, angle))
    piece = Piece()
    verts = []
    for layer in (0.0, VEST_THICKNESS):
        for k in range(rows):
            for j in range(bins):
                z = bottom + (tops[j] - bottom) * k / (rows - 1)
                verts.append(at(phis[j], radius_at(phis[j], z) + layer, z))
    faces = []
    grid = rows * bins
    for base in (0, grid):
        for k in range(rows - 1):
            for j in range(bins):
                n = (j + 1) % bins
                faces.append((base + k * bins + j, base + k * bins + n, base + (k + 1) * bins + n, base + (k + 1) * bins + j))
    for k in (0, rows - 1):  # the bottom's and the top's edges, outside to inside
        for j in range(bins):
            n = (j + 1) % bins
            faces.append((k * bins + j, k * bins + n, grid + k * bins + n, grid + k * bins + j))
    piece.put(verts, faces, "Gear")

    # The shoulder straps: round the shoulder's top in the plane across it (from the front, over, to the back). Tight on
    # the shoulder (Phase 8.2, the user: they stood off it): each edge follows the body under it (the strap tilts with
    # the shoulder's slope down from the neck), lifted only where the body between the edges bulges higher, STRAP_GAP off
    pivot = (cy, 1.40)
    steps = np.linspace(-0.25, math.pi + 0.25, 48)

    # (the shoulders' and the chest's: not the neck's, which the strap's inner edge would climb)
    shoulders = points[(arms < 0.3) & (head < 0.5) & (bone_weights(body, {"neck_01"}) < 0.3)]

    def envelope(side, x_, half):
        """How far the body reaches out from the pivot round the shoulder, at each step, within half of |x| x_."""
        near = shoulders[(np.abs(np.abs(shoulders[:, 0]) - x_) < half) & (shoulders[:, 0] * side > 0) & (shoulders[:, 2] > 1.33)]
        theta = np.arctan2(near[:, 2] - pivot[1], -(near[:, 1] - pivot[0]))
        radius = np.hypot(near[:, 1] - pivot[0], near[:, 2] - pivot[1])
        reach = np.array([radius[np.abs(theta - t) < 0.05].max() if (np.abs(theta - t) < 0.05).any() else np.nan for t in steps])
        known = ~np.isnan(reach)
        reach = np.interp(steps, steps[known], reach[known])
        return np.maximum(reach, np.convolve(np.r_[reach[:1], reach, reach[-1:]], np.ones(3) / 3, "valid"))  # (no dips)

    x0, x1 = STRAP_X
    for side in (1.0, -1.0):
        near_edge, far_edge = envelope(side, x0, 0.008), envelope(side, x1, 0.008)
        middle = envelope(side, 0.5 * (x0 + x1), 0.5 * (x1 - x0))  # the body anywhere between the edges
        lift = np.maximum(0.0, middle - 0.5 * (near_edge + far_edge))
        near_edge, far_edge = near_edge + lift + STRAP_GAP, far_edge + lift + STRAP_GAP
        sections = []
        for t, r0, r1 in zip(steps, near_edge, far_edge):
            dy, dz = -math.cos(t), math.sin(t)
            sections.append([(side * x_, pivot[0] + dy * o, pivot[1] + dz * o)
                             for x_, o in ((x0, r0), (x1, r1), (x1, r1 + STRAP_THICKNESS), (x0, r0 + STRAP_THICKNESS))])
        piece.strip(sections, "Gear")
    print(f"Vest: the shoulder straps {STRAP_GAP * 1000:.0f} mm off the shirt at their edges")

    # The MOLLE rows on the sides (the radio's pouch hangs on the left's)
    rows_z, height, thick, (d0, d1) = MOLLE
    for side in (1.0, -1.0):
        for z0 in rows_z:
            sections = []
            for d in np.linspace(d0, d1, 15):
                phi = side * math.radians(d)
                base = radius_at(phi, z0 + height / 2) + VEST_THICKNESS
                sections.append([at(phi, base + o, z) for z, o in ((z0, -0.001), (z0 + height, -0.001), (z0 + height, thick), (z0, thick))])
            piece.strip(sections, "Gear")

    # The pouches: their backs a little into the carrier where it is furthest back under them, a lid over each
    # (the plate's outside under a pouch: where it is furthest in, over the pouch's heights and at its edges; the lids
    # black, the magazines' elastic: they stand out of the carrier's color)
    heights = lambda lo, hi: np.linspace(lo, hi, 6)
    front_y = lambda x_, lo, hi: float(np.interp(heights(lo, hi), zs, y_fronts).max()) + PLATE_CURVE * x_ * x_ - VEST_THICKNESS
    back_y = lambda x_, lo, hi: float(np.interp(heights(lo, hi), zs, y_backs).min()) - PLATE_CURVE * x_ * x_ + VEST_THICKNESS
    xs, (z0, z1), (w, depth) = MAG_POUCHES
    for x0 in xs:
        rest = max(front_y(x0 - w / 2, z0, z1), front_y(x0 + w / 2, z0, z1)) + 0.002
        piece.aabox((x0 - w / 2, x0 + w / 2), (rest - depth, rest), (z0, z1 - POUCH_LID * 0.5), "Gear")
        piece.aabox((x0 - w / 2 - 0.0015, x0 + w / 2 + 0.0015), (rest - depth - 0.003, rest), (z1 - POUCH_LID, z1 + 0.003), "Black")
    (z0, z1), (w, depth) = BACK_POUCH
    rest = min(back_y(-w / 2, z0, z1), back_y(w / 2, z0, z1)) - 0.002
    piece.aabox((-w / 2, w / 2), (rest, rest + depth), (z0, z1 - POUCH_LID * 0.5), "Gear")
    piece.aabox((-w / 2 - 0.0015, w / 2 + 0.0015), (rest, rest + depth + 0.003), (z1 - POUCH_LID, z1 + 0.003), "Black")
    degrees, (z0, z1), (w, depth, _), antenna = RADIO
    phi = math.radians(degrees)
    base = radius_at(phi, 0.5 * (z0 + z1)) + VEST_THICKNESS + MOLLE[2] - 0.001
    out, across = np.array([math.sin(phi), -math.cos(phi)]), np.array([math.cos(phi), math.sin(phi)])
    middle = np.array([0.0, cy])
    corners = lambda r0, r1, half, lo, hi: [(*(middle + out * r + across * s * half), z)
                                            for s in (-1, 1) for r in (r0, r1) for z in (lo, hi)]
    piece.box(corners(base, base + depth, w / 2, z0, z1), "Gear")
    piece.box(corners(base + depth * 0.35, base + depth * 0.35 + 0.008, 0.004, z1, z1 + antenna), "Black")
    gear.add("Vest", piece)


def add_holster(gear, arms):
    """The holster on the right thigh's outside (on its bone: it goes with the leg), its hood over the gun; its hanger
    from the belt; the strap round the thigh under it."""
    body = gear.body
    points = np.array([tuple(v.co) for v in body.data.vertices])
    right = points[(points[:, 0] < -0.01) & (arms < 0.3)]
    (z0, z1), (w, depth), y0, off = HOLSTER
    leg = right[(right[:, 2] > z0 - 0.01) & (right[:, 2] < z1 + 0.01)]
    x_in = float(leg[:, 0].min()) - off
    piece = Piece()
    piece.aabox((x_in - depth, x_in), (y0 - w / 2, y0 + w / 2), (z0, z1), "Gear", "thigh_r")
    piece.aabox((x_in - depth + 0.004, x_in), (y0 - w / 2 + 0.006, y0 + w / 2 - 0.006), (z1, z1 + HOLSTER_HOOD), "Gear", "thigh_r")
    # The hanger: over the belt at its bottom, slanting out down to the holster's back
    hips = right[np.abs(right[:, 2] - BELT[0]) < 0.006]
    x_top = float(hips[:, 0].min()) - BELT_GAP - BELT_THICKNESS - 0.002
    top_z = BELT[1] + 0.004
    piece.box([(x - a * 0.005, y0 + s * 0.0175, z) for a in (0, 1) for s in (-1, 1)
               for x, z in ((x_in - 0.002, z1 - 0.02), (x_top, top_z))], "Black")
    # The thigh's strap: round the leg (its own ring: as far out as the leg there and a little more), under the holster
    lo, hi, thick = LEG_STRAP
    ring = right[(right[:, 2] > lo - 0.004) & (right[:, 2] < hi + 0.004)]
    cx, cy = 0.5 * (ring[:, 0].min() + ring[:, 0].max()), 0.5 * (ring[:, 1].min() + ring[:, 1].max())
    bins = 48
    index = ((np.arctan2(ring[:, 1] - cy, ring[:, 0] - cx) + math.pi) / (2 * math.pi) * bins).astype(int) % bins
    radius = np.hypot(ring[:, 0] - cx, ring[:, 1] - cy)
    outer = np.full(bins, np.nan)
    for i in range(bins):
        if (index == i).any():
            outer[i] = radius[index == i].max()
    known = ~np.isnan(outer)
    outer = np.interp(np.arange(bins), np.arange(bins)[known], outer[known], period=bins) + 0.002
    sections = []
    for i in range(bins):
        a = (i + 0.5) / bins * 2 * math.pi - math.pi
        d = np.array([math.cos(a), math.sin(a)])
        sections.append([(cx + d[0] * r, cy + d[1] * r, z) for r, z in ((outer[i], lo), (outer[i], hi), (outer[i] + thick, hi), (outer[i] + thick, lo))])
    piece.strip(sections, "Black", closed=True)
    gear.add("Holster", piece)


def plain_uvs(data):
    """UVs for a mesh of plain materials (none are read: the importer's tangents need some), projected from the side."""
    layer = data.uv_layers.new(name="UVMap")
    for loop in data.loops:
        co = data.vertices[loop.vertex_index].co
        layer.data[loop.index].uv = (co.x * 4.0 + co.y * 4.0, co.z * 4.0)


def plain_material(name, color, metallic, roughness):
    """A material of one color (sRGB 0-255), no maps."""
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    shader = material.node_tree.nodes.get("Principled BSDF")
    linear = [((c / 255.0 + 0.055) / 1.055) ** 2.4 for c in color]
    shader.inputs["Base Color"].default_value = (*linear, 1.0)
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    return material


def add_boots(body, scheme_name, scheme):
    """The boots (see BOOT_VOXEL): built round each foot, weighted as it, and the bare foot inside removed."""
    import bmesh
    from mathutils import kdtree
    mesh = body.data
    armature = body.find_armature()
    points = np.array([tuple(v.co) for v in mesh.vertices])
    groups = {g.index: g.name for g in body.vertex_groups}
    near = np.flatnonzero(points[:, 2] < BOOT_TOP + 0.03)
    tree = kdtree.KDTree(len(near))
    for i in near:
        tree.insert(points[i], int(i))
    tree.balance()
    materials = [plain_material(f"MI_Soldier_{scheme_name}_Boots", scheme["boots"], 0.0, 0.75),
                 plain_material(f"MI_Soldier_{scheme_name}_Soles", scheme["soles"], 0.0, 0.85),
                 plain_material(f"MI_Soldier_{scheme_name}_Laces", scheme["laces"], 0.0, 0.85)]
    triangles = 0
    for side, name in ((1.0, "Boot_L"), (-1.0, "Boot_R")):
        foot = np.unique(np.round(points[(points[:, 2] < BOOT_TOP + 0.004) & (points[:, 0] * side > 0.0)], 5), axis=0)
        cx, cy = 0.5 * (foot[:, 0].min() + foot[:, 0].max()), 0.5 * (foot[:, 1].min() + foot[:, 1].max())
        # The hull, then remeshed, rounded and pushed out (the modifiers, applied by evaluating them)
        hull = bmesh.new()
        for p in foot:
            hull.verts.new(tuple(p))
        result = bmesh.ops.convex_hull(hull, input=hull.verts[:])
        loose = {v for v in result["geom_interior"] + result["geom_unused"] if isinstance(v, bmesh.types.BMVert)}
        bmesh.ops.delete(hull, geom=list(loose), context="VERTS")
        data = bpy.data.meshes.new(name + "_Hull")
        hull.to_mesh(data)
        hull.free()
        shape = bpy.data.objects.new(name + "_Hull", data)
        bpy.context.scene.collection.objects.link(shape)
        remesh = shape.modifiers.new("Remesh", "REMESH")
        remesh.mode, remesh.voxel_size = "VOXEL", BOOT_VOXEL
        rounding = shape.modifiers.new("Round", "SMOOTH")
        rounding.factor, rounding.iterations = BOOT_ROUND
        out = shape.modifiers.new("Out", "DISPLACE")
        out.mid_level, out.strength = 0.0, BOOT_OUT
        evaluated = shape.evaluated_get(bpy.context.evaluated_depsgraph_get())
        boot_mesh = bpy.data.meshes.new_from_object(evaluated)
        bpy.data.objects.remove(shape, do_unlink=True)
        bpy.data.meshes.remove(data)

        # Its top open under the hem's cuff, the foot on the ground, the sole's lip
        shaped = bmesh.new()
        shaped.from_mesh(boot_mesh)
        bmesh.ops.delete(shaped, geom=[v for v in shaped.verts if v.co.z > BOOT_TOP + 0.004], context="VERTS")
        for v in shaped.verts:
            v.co.z = max(v.co.z, 0.0)
            if v.co.z < SOLE_TOP:
                d = np.array([v.co.x - cx, v.co.y - cy])
                d /= max(np.linalg.norm(d), 1e-6)
                lip = SOLE_LIP * (1.0 - v.co.z / SOLE_TOP) ** 0.5
                v.co.x += d[0] * lip
                v.co.y += d[1] * lip
        shaped.to_mesh(boot_mesh)
        shaped.free()
        for layer in list(boot_mesh.uv_layers):
            boot_mesh.uv_layers.remove(layer)
        plain_uvs(boot_mesh)
        for material in materials:
            boot_mesh.materials.append(material)
        for polygon in boot_mesh.polygons:
            c, n = polygon.center, polygon.normal
            laces = n.z > 0.35 and c.z > 0.05 and -0.09 < c.y < 0.0 and abs(c.x - cx) < 0.022
            polygon.material_index = 1 if c.z < SOLE_TOP else (2 if laces else 0)
            polygon.use_smooth = True

        item = bpy.data.objects.new(name, boot_mesh)
        bpy.context.scene.collection.objects.link(item)
        item.parent = armature
        item.modifiers.new("Armature", "ARMATURE").object = armature
        for v in boot_mesh.vertices:  # the nearest foot vertex's weights
            _, nearest, _ = tree.find(v.co)
            for g in (g for g in mesh.vertices[nearest].groups if g.weight > 0.001):  # no (nearly) empty weights: Assimp warns
                group = item.vertex_groups.get(groups[g.group]) or item.vertex_groups.new(name=groups[g.group])
                group.add([v.index], g.weight, "REPLACE")
        triangles += sum(len(p.vertices) - 2 for p in boot_mesh.polygons)

    # The bare feet inside go
    feet = bmesh.new()
    feet.from_mesh(mesh)
    hidden = [f for f in feet.faces if all(v.co.z < BOOT_TOP - 0.012 for v in f.verts)]
    bmesh.ops.delete(feet, geom=hidden, context="FACES_ONLY")
    bmesh.ops.delete(feet, geom=[v for v in feet.verts if not v.link_faces], context="VERTS")
    feet.to_mesh(mesh)
    feet.free()
    print(f"Boots: {triangles} triangles for both, {len(hidden)} faces of the feet removed")


def paint(color, normal, rough, covered, place, head, scheme):
    """The uniform's colors, roughness and flattened normals into the maps (in place)."""
    size = color.shape[0]
    x, y, z = place[..., 0], place[..., 1], place[..., 2]
    ax = np.abs(x)
    lx, ly = ax - LEG_X, y - LEG_Y
    kind = kinds_of(x, y, z, head)
    regions = details(x, y, z)

    # The parts: the trousers' camouflage and panels, the shirt, the boots (soles, laces), the gloves, the balaclava
    part = np.full((size, size), "", dtype=object)
    trousers = covered & np.isin(kind, ["trousers", "crotch"])
    part[covered & np.isin(kind, ["shirt", "sleeve", "armpit"])] = "shirt"
    part[trousers] = "camo"  # below the waist only (the user): the shirt's sleeves are the shirt's
    for name in ("gusset", "yoke"):
        part[trousers & (regions[name] > 0)] = "panel"
    part[trousers & (regions["knee"] > 0)] = "pads"  # (Phase 8.1: the knee pads their own color, harder)
    part[covered & (z >= WAIST[0]) & (z <= WAIST[1]) & (kind == "trousers")] = "belt"  # under the belt's mesh
    boots = covered & (kind == "boot")
    part[boots] = "boots"
    laces = boots & (np.abs(lx) < 0.018) & (z > 0.05) & (y > -0.085) & (y < 0.0) & ((z <= 0.085) | (ly < -0.03))
    rows = np.abs(((z + np.abs(lx) * 0.6) / 0.010) % 1.0 - 0.5) < 0.18  # crossed laces
    part[laces & rows] = "laces"
    part[boots & (z < SOLE_TOP)] = "soles"
    part[covered & (kind == "glove")] = "gloves"
    hood = covered & (kind == "head")
    part[hood] = "balaclava"
    part[covered & in_eye_slot(x, y, z)] = ""  # the eyes' slot: the skin stays

    # The skin's light and shade, relative to its average, softened: the creases stay under the cloth
    brightness = color[..., :3].mean(axis=2)
    shade = np.clip(brightness / max(float(brightness[covered].mean()), 1e-6), 0.5, 1.4)
    shade = 1.0 + SHADE * (shade - 1.0)

    # The seams: the details' edges, the pockets' zips and flaps, the knee pads' grooves, the fly, the hems' fold, the
    # boots' midsole line
    seams = np.ones((size, size), dtype=np.float32)
    for name, inside in regions.items():
        seams[trousers & (inside > 0) & (inside < SEAM)] = 0.62
    for name, below in FLAPS.items():
        top = {"calf": 0.37}[name]
        seams[trousers & (regions[name] > 0) & (np.abs(z - (top - below)) < SEAM * 0.6)] = 0.5
    ribs = np.min(np.abs(z[..., None] - np.array(KNEE_RIBS)), axis=-1)
    seams[trousers & (regions["knee"] > 0) & (ribs < GROOVE[1] * 0.6)] = 0.7
    seams[trousers & (ax < SEAM * 0.6) & (y < 0.0) & (z > FLY[0]) & (z < FLY[1])] = 0.62
    seams[boots & (np.abs(z - SOLE_TOP) < 0.003)] = 1.25
    # The balaclava's knit: ribs up and down round the head, a seam up the back's middle
    knit = 0.93 + 0.07 * np.cos(np.arctan2(x, y - 0.017) * RIBS)
    seams[hood] *= knit[hood]
    seams[hood & (ax < SEAM * 0.5) & (y > 0.0)] = 0.72
    shade = shade * seams

    flat = np.array([0.5, 0.5, 1.0], dtype=np.float32)
    weave = 0.96 + 0.08 * value_noise(place[covered] * 180.0, 5)  # the cloth's fine grain
    grain = np.ones((size, size), dtype=np.float32)
    grain[covered] = weave
    source_normal = normal.copy()
    for name in ("camo", "panel", "pads", "shirt", "belt", "boots", "soles", "laces", "gloves", "balaclava"):
        mask = part == name
        if not mask.any():
            continue
        if name == "camo":
            base = camouflage(place[mask], scheme["camo"])
        else:
            base = np.tile(np.array(scheme[name], dtype=np.float32) / 255.0, (int(mask.sum()), 1))
        if name == "gloves":
            base[(ax[mask] - GLOVE_FROM) < CUFF] *= 0.8
        color[mask, :3] = base * (shade[mask] * grain[mask])[:, None]
        rough[mask, 0] = rough[mask, 1] = ROUGHNESS[name]  # G (glTF's packing), R too (read when not packed)
        rough[mask, 2] = 0.0  # no metal
        keep = RELIEF.get(name, 0.3)
        n = source_normal[mask, :3] * 2.0 - 1.0
        n = keep * n + (1.0 - keep) * (flat * 2.0 - 1.0)
        n /= np.linalg.norm(n, axis=1, keepdims=True)
        normal[mask, :3] = n * 0.5 + 0.5

    # Grow every island out a little over the background (the original background stays further out)
    dressed = part != ""
    ring = ~covered & (grow(dressed[..., None].astype(np.float32).repeat(4, axis=2), covered, PADDING)[..., 0] > 0.5)
    for pixels in (color, normal, rough):
        grown = grow(pixels.copy(), covered, PADDING)
        pixels[ring] = grown[ring]
    counts = {name: int((part == name).sum()) for name in ("camo", "panel", "pads", "shirt", "boots", "laces", "soles", "gloves", "balaclava")}
    print(f"Painted texels {counts}, skin left {int((covered & (part == '')).sum())} (the eyes' slot)")


def export_with_materials(path, source_gltf):
    """Exports the scene's character as glTF (.gltf and .bin) without images, then gives each material the definition the
    source glTF has for it (its maps); materials it doesn't have (the belt's) keep their plain values."""
    for item in list(bpy.data.objects):
        if item.type == "MESH" and item.parent is None:
            bpy.data.objects.remove(item, do_unlink=True)  # the importer's bone shape
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLTF_SEPARATE", export_animations=False, export_skins=True,
                              export_yup=True, export_image_format="NONE")
    with open(path, "r", encoding="utf-8") as file:
        out = json.load(file)
    sources = {m["name"]: m for m in source_gltf["materials"]}
    out["images"], out["textures"] = [], []
    out["samplers"] = source_gltf.get("samplers", [{}])
    image_map = {}

    def texture_index(source_index):
        texture = source_gltf["textures"][source_index]
        image = texture["source"]
        if image not in image_map:
            image_map[image] = len(out["images"])
            out["images"].append(source_gltf["images"][image])
        out["textures"].append({"sampler": texture.get("sampler", 0), "source": image_map[image]})
        return len(out["textures"]) - 1

    for i, material in enumerate(out.get("materials", [])):
        # By its name, or without the suffix Blender gives a copy (a material the importer split: "MI_Soldier_Player.001")
        name = material["name"]
        source = sources.get(name) or sources.get(name.rsplit(".", 1)[0] if name[-4:-3] == "." and name[-3:].isdigit() else name)
        if source is None:
            for key in ("normalTexture", "occlusionTexture", "emissiveTexture"):
                material.pop(key, None)
            continue
        copy = json.loads(json.dumps(source))
        pbr = copy.get("pbrMetallicRoughness", {})
        for holder in [pbr.get("baseColorTexture"), pbr.get("metallicRoughnessTexture"), copy.get("normalTexture"),
                       copy.get("occlusionTexture"), copy.get("emissiveTexture")]:
            if holder is not None:
                holder["index"] = texture_index(holder["index"])
        out["materials"][i] = copy
    for key in ("images", "textures"):
        if not out[key]:
            out.pop(key)
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        json.dump(out, file, indent=1)
    triangles = sum(len(p.vertices) - 2 for o in bpy.data.objects if o.type == "MESH" for p in o.data.polygons)
    print(f"Wrote {os.path.relpath(path, ROOT)} ({triangles} triangles)")
    return out


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    scheme_name = argv[argv.index("--scheme") + 1] if "--scheme" in argv else "Player"
    preview = argv[argv.index("--preview") + 1] if "--preview" in argv else None
    scheme = SCHEMES[scheme_name]

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=SOURCE)
    body = bpy.data.objects[BODY_MESH]
    if not body.matrix_world.is_identity:
        raise RuntimeError("the body's mesh is expected at the armature's origin, unturned")

    with open(SOURCE, "r", encoding="utf-8") as file:
        gltf = json.load(file)
    material = next(m for m in gltf["materials"] if m["name"] == BODY_MATERIAL)
    pbr = material["pbrMetallicRoughness"]
    uri = lambda texture: gltf["images"][gltf["textures"][texture["index"]]["source"]]["uri"]
    color = load_pixels(os.path.join(FOLDER, uri(pbr["baseColorTexture"])))
    normal = load_pixels(os.path.join(FOLDER, uri(material["normalTexture"])))
    rough = load_pixels(os.path.join(FOLDER, uri(pbr["metallicRoughnessTexture"])))
    if not (color.shape == normal.shape == rough.shape):
        raise RuntimeError("the body's maps differ in size")

    # The paint's places from the bare body, then the clothes' shape (the same regions), then the belt
    covered, place, head = rasterize(body, color.shape[0])
    tailor(body)
    add_belt(body, scheme_name, scheme)
    add_boots(body, scheme_name, scheme)
    add_pockets(body)
    add_gear(body, scheme_name, scheme)
    paint(color, normal, rough, covered, place, head, scheme)

    names = {kind: f"T_Soldier_{scheme_name}_{kind}.png" for kind in ("Color", "Normal", "Roughness")}
    save_pixels(color, os.path.join(FOLDER, names["Color"]))
    save_pixels(normal, os.path.join(FOLDER, names["Normal"]))
    save_pixels(rough, os.path.join(FOLDER, names["Roughness"]))

    # The materials as the glTF gives them, the body's maps ours
    for texture, kind in ((pbr["baseColorTexture"], "Color"), (material["normalTexture"], "Normal"),
                          (pbr["metallicRoughnessTexture"], "Roughness")):
        gltf["images"].append({"mimeType": "image/png", "name": names[kind][:-4], "uri": names[kind]})
        gltf["textures"].append({"sampler": gltf["textures"][texture["index"]]["sampler"], "source": len(gltf["images"]) - 1})
        texture["index"] = len(gltf["textures"]) - 1
    material["name"] = f"MI_Soldier_{scheme_name}"
    body.material_slots[0].material.name = material["name"]
    output = os.path.join(FOLDER, f"Soldier_{scheme_name}.gltf")
    soldier = export_with_materials(output, gltf)

    if scheme_name == "Player":
        write_arms(output, soldier, scheme_name)  # only the player has a first-person view
    else:
        share_player_mesh(output)
    if preview:
        render_preview(output, preview)


def share_player_mesh(path):
    """The other schemes (the guards, the dummies) share the player's mesh (the user, 2026-11-19): they differ only by
    their maps. When the scheme's mesh data came out the same as the player's, its glTF points at Soldier_Player.bin and its
    own copy is removed; if not (the player's isn't made yet, or the shapes changed since), it keeps its own"""
    own = os.path.splitext(path)[0] + ".bin"
    player = os.path.join(FOLDER, "Soldier_Player.bin")
    if not os.path.exists(player):
        print(f"No {player} yet: {os.path.basename(own)} kept (make the Player scheme, then this one again)")
        return
    with open(own, "rb") as a, open(player, "rb") as b:
        same = a.read() == b.read()
    if not same:
        print(f"{os.path.basename(own)} differs from Soldier_Player.bin: kept (make the Player scheme again, then this one)")
        return
    with open(path, encoding="utf-8") as f:
        gltf = json.load(f)
    for buffer in gltf["buffers"]:
        if buffer.get("uri") == os.path.basename(own):
            buffer["uri"] = "Soldier_Player.bin"
    # The maps that come from the shapes, not the colors (the normals, the roughness), are the player's too when the same
    scheme = os.path.basename(path)[len("Soldier_"):-len(".gltf")]
    shared = []
    for kind in ("Normal", "Roughness"):
        mine = os.path.join(FOLDER, f"T_Soldier_{scheme}_{kind}.png")
        theirs = os.path.join(FOLDER, f"T_Soldier_Player_{kind}.png")
        if os.path.exists(mine) and os.path.exists(theirs):
            with open(mine, "rb") as a, open(theirs, "rb") as b:
                if a.read() != b.read():
                    continue
            for image in gltf.get("images", []):
                if image.get("uri") == os.path.basename(mine):
                    image["uri"] = os.path.basename(theirs)
            os.remove(mine)
            shared.append(kind)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(gltf, f, indent=2)
    os.remove(own)
    print(f"{os.path.basename(path)} shares Soldier_Player.bin (the same mesh) and the player's maps: "
          f"{', '.join(shared) or 'none'}; its own copies removed")


def write_arms(body_path, body_gltf, scheme_name):
    """The first person's arms (the view model, Shooter E2): the dressed body cut down to what the arms' bones move, on
    the same rig (the same bones and rest pose: the body's clips play on it) and with the same maps."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=body_path)
    body = bpy.data.objects[BODY_MESH]
    for item in list(bpy.data.objects):
        if item.type == "MESH" and item != body:
            bpy.data.objects.remove(item, do_unlink=True)  # the eyes, the brows, the belt, the importer's bone shape
    arm_bones = {bone.name for bone in body.find_armature().data.bones
                 if any(part in bone.name for part in ARM_PARTS) and bone.name.endswith(("_l", "_r"))}
    weights = bone_weights(body, arm_bones)
    import bmesh
    mesh = bmesh.new()
    mesh.from_mesh(body.data)
    mesh.verts.ensure_lookup_table()
    bmesh.ops.delete(mesh, geom=[v for v in mesh.verts if weights[v.index] < ARMS_FROM], context="VERTS")
    mesh.to_mesh(body.data)
    mesh.free()
    export_with_materials(os.path.join(FOLDER, f"Soldier_{scheme_name}_Arms.gltf"), body_gltf)


def find_action(name):
    """An imported clip by its name (the importer may add a suffix)."""
    for action in bpy.data.actions:
        if action.name == name or action.name.startswith(name + "_") or action.name.startswith(name + "."):
            return action
    return None


def render_preview(path, folder):
    """The dressed body in the rest pose and in the poses where it bends most, from the front and the side, and close
    ups of the boots, the knees, the belt and the balaclava: one sheet (Workbench, the maps' colors)."""
    os.makedirs(folder, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=path)
    ours = set(bpy.data.objects)
    armature = next(o for o in ours if o.type == "ARMATURE")
    for item in ours:
        if item.type == "MESH" and item.parent is None:
            item.hide_render = True  # the importer's bone shape
    for file in POSE_FILES:
        bpy.ops.import_scene.gltf(filepath=file)
    for item in bpy.data.objects:
        if item not in ours:
            item.hide_render = True
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    shading = scene.display.shading
    shading.light = "STUDIO"
    shading.color_type = "TEXTURE"
    shading.show_specular_highlight = False
    shading.background_type = "VIEWPORT"
    shading.background_color = (0.42, 0.45, 0.5)
    scene.render.resolution_x, scene.render.resolution_y = 520, 520
    camera_data = bpy.data.cameras.new("Preview")
    camera_data.type = "ORTHO"
    camera = bpy.data.objects.new("Preview", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    if armature.animation_data is None:
        armature.animation_data_create()

    def pose(clip, at):
        data = armature.animation_data
        if clip is None:
            data.action = None
            for bone in armature.pose.bones:
                bone.matrix_basis.identity()
            scene.frame_set(0)
            return
        action = find_action(clip)
        if action is None:
            raise RuntimeError(f"no clip {clip}")
        data.action = action
        if getattr(action, "slots", None) and len(action.slots):
            data.action_slot = action.slots[0]
        start, end = action.frame_range
        scene.frame_set(int(round(start + at * (end - start))))

    front = (math.radians(90), 0, 0)
    side = (math.radians(90), 0, -math.pi / 2)
    back = (math.radians(90), 0, math.pi)
    three = (math.radians(80), 0, -math.radians(35))
    behind = (math.radians(90), 0, -math.radians(145))
    level = (math.radians(90), 0, -math.radians(35))
    shots = [
        ("rest", None, 0, (0, -4, 0.62), front, 1.35), ("rest", None, 0, (0, 4, 0.62), back, 1.35),
        ("rest", None, 0, (-4, 0, 0.62), side, 1.35),
        ("walk", "Walk_Fast_Loop", 0.25, (-4, 0, 0.62), side, 1.35), ("sprint", "Sprint_Loop", 0.3, (-4, 0, 0.62), side, 1.35),
        ("crouch", "Crouch_Idle_Loop", 0.0, (-4, 0, 0.5), side, 1.2), ("crouch", "Crouch_Idle_Loop", 0.0, (0, -4, 0.5), front, 1.2),
        ("aim", "Rifle_Aim_Neutral", 0.0, (-4, 0, 0.62), side, 1.35),
        ("boots", None, 0, (-2.3, -3.3, 0.12), three, 0.45), ("knees", None, 0, (-2.3, -3.3, 0.6), three, 0.5),
        ("belt", None, 0, (0, -4, 1.05), front, 0.55), ("belt back", None, 0, (0, 4, 1.0), back, 0.6),
        ("head", None, 0, (0, -4, 1.62), front, 0.4), ("head back", None, 0, (0, 4, 1.62), back, 0.4),
        ("head side", None, 0, (-4, 0, 1.62), side, 0.4), ("head behind", None, 0, (-2.3, 3.3, 1.62), behind, 0.4),
        ("head front", None, 0, (-2.3, -3.3, 1.62), level, 0.4),
        ("head aim", "Rifle_Aim_Neutral", 0.0, (-2.3, 3.3, 1.55), behind, 0.5),
        # The gear (Phase 8.1)
        ("helmet", None, 0, (-2.3, -3.3, 1.70), level, 0.42), ("vest", None, 0, (0, -4, 1.27), front, 0.62),
        ("vest back", None, 0, (0, 4, 1.27), back, 0.62), ("radio", None, 0, (4, 0, 1.25), (math.radians(90), 0, math.pi / 2), 0.62),
        ("holster", None, 0, (-4, 0, 0.98), side, 0.5), ("crouch gear", "Crouch_Idle_Loop", 0.0, (-2.3, -3.3, 0.6), three, 1.3),
    ]
    tiles = []
    for index, (name, clip, at, location, rotation, scale) in enumerate(shots):
        pose(clip, at)
        camera.location, camera.rotation_euler = location, rotation
        camera_data.ortho_scale = scale
        scene.render.filepath = os.path.join(folder, f"{index:02d}_{name}.png")
        bpy.ops.render.render(write_still=True)
        image = bpy.data.images.load(scene.render.filepath)
        pixels = np.empty(image.size[0] * image.size[1] * 4, dtype=np.float32)
        image.pixels.foreach_get(pixels)
        tiles.append(pixels.reshape(image.size[1], image.size[0], 4))
    columns = 6
    rows = [np.concatenate(tiles[r * columns:(r + 1) * columns], axis=1) for r in range(len(tiles) // columns)]
    sheet = np.concatenate(rows[::-1], axis=0)  # Blender's rows run bottom up: the first row on top
    image = bpy.data.images.new("Sheet", sheet.shape[1], sheet.shape[0])
    image.pixels.foreach_set(sheet.ravel())
    image.filepath_raw = os.path.join(folder, "sheet.png")
    image.file_format = "PNG"
    image.save()
    print(f"Wrote the preview to {folder} (sheet.png)")


if __name__ == "__main__":
    main()
