# Makes the player's crouched walk every way (the shooter's plan, Phase 7.1.3) from motion capture: Mixamo's "Walk
# Crouching" set with a rifle (the user's, 2026-12-04, downloaded as FBX with its character: forward, back, the sides and
# the diagonals, each a 1 s cycle at 2.04 m/s), retargeted onto the animation library's rig, in Blender without its
# window. Until then the crouched walk was the library's one forward clip in every direction (sideways and back the feet
# slid), played at twice its pace (its feet 0.7 m/s, the crouch 1.8).
#
# Each mapped bone of our rig turns, in the world, as the clip's bone turns from its own rest pose (both rigs face -y,
# their legs hang straight down at rest), as retarget_strafe.py's. Only the hips, the spine and the legs: in the game the
# animator's UpperBody layer poses the spine up (the rifle aimed, in mesh space), the arms stay at rest here. The hips'
# place is the clip's, scaled by the two rigs' leg lengths, with the clip's travel taken out (in place: the motor moves
# the body). Player.manim's CrouchWalk blends the clips by MoveAngle.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/CharacterPoses/retarget_crouch.py -- "<folder with the FBX files>" [--preview <folder>]
#
# Reads  the FBX files (not in the repository: Mixamo's clips are used in the game, not passed on as files) and
#        Projects/Outpost/Assets/Models/QuaterniusAnimations/UAL1_Standard.glb (the rig)
# Writes Projects/Outpost/Assets/Models/SoldierAnimations/Soldier_Crouch.glb (the mannequin and the clips below), and
#        prints each clip's speed (PlayerBody.CrouchClipSpeed) and how far the standing foot slides

import bpy
import math
import os
import sys
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ASSETS = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models")
LIBRARY = os.path.join(ASSETS, "QuaterniusAnimations", "UAL1_Standard.glb")
OUTPUT = os.path.join(ASSETS, "SoldierAnimations", "Soldier_Crouch.glb")
FPS = 30

# The clips: the FBX file's name (Mixamo's) and ours
CLIPS = [
    ("Walk Crouching Forward", "Crouch_Walk_Fwd_Loop"),
    ("Walk Crouching Forward Left", "Crouch_Walk_Fwd_Left_Loop"),
    ("Walk Crouching Forward Right", "Crouch_Walk_Fwd_Right_Loop"),
    ("Walk Crouching Left", "Crouch_Walk_Left_Loop"),
    ("Walk Crouching Right", "Crouch_Walk_Right_Loop"),
    ("Walk Crouching Backward Left", "Crouch_Walk_Back_Left_Loop"),
    ("Walk Crouching Backward Right", "Crouch_Walk_Back_Right_Loop"),
    ("Walk Crouching Backward", "Crouch_Walk_Back_Loop"),
]

# How much of the actor's turn away from the aim the hips and the legs keep (the clips' hips face up to 75 degrees off
# it, the rifle's bladed stance; in the game the chest faces the aim, the UpperBody layer's in mesh space: the user, of
# the standing strafe's legs turned like that, "almost 90 degrees from the aim": retarget_strafe.py's LOWER_TURN_KEPT).
# Less turn and the steps go a little off the move: the feet slide that much (printed)
LOWER_TURN_KEPT = 0.5
LOWER = {"pelvis", "thigh_l", "calf_l", "foot_l", "ball_l", "thigh_r", "calf_r", "foot_r", "ball_r"}

# The clip's bones (Mixamo's, without "mixamorig:") to ours, parents before children
BONES = [
    ("Hips", "pelvis"),
    ("Spine", "spine_01"), ("Spine1", "spine_02"), ("Spine2", "spine_03"), ("Neck", "neck_01"), ("Head", "Head"),
    ("LeftUpLeg", "thigh_l"), ("LeftLeg", "calf_l"), ("LeftFoot", "foot_l"), ("LeftToeBase", "ball_l"),
    ("RightUpLeg", "thigh_r"), ("RightLeg", "calf_r"), ("RightFoot", "foot_r"), ("RightToeBase", "ball_r"),
]


def args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    preview = None
    if "--preview" in argv:
        i = argv.index("--preview")
        preview = os.path.abspath(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    if len(argv) != 1:
        raise SystemExit("retarget_crouch.py -- <folder with the FBX files> [--preview <folder>]")
    return argv[0], preview


def update():
    bpy.context.view_layer.update()


def rotation(m):
    return m.to_3x3().normalized().to_quaternion()


def leg_length(armature, thigh, calf, foot):
    b = armature.data.bones
    w = armature.matrix_world
    return ((w @ b[calf].head_local) - (w @ b[thigh].head_local)).length + ((w @ b[foot].head_local) - (w @ b[calf].head_local)).length


def import_clip(path):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=path)
    new = [o for o in bpy.data.objects if o not in before]
    source = next(o for o in new if o.type == "ARMATURE")
    for o in new:
        if o != source:
            bpy.data.objects.remove(o)
    return source


def retarget(target, source, clip):
    scene = bpy.context.scene
    prefix = "mixamorig:"
    sb, tb = source.pose.bones, target.pose.bones
    action = source.animation_data.action
    first, last = int(action.frame_range[0]), int(action.frame_range[1])
    frames = last - first  # the last frame is the first again (moved by the travel): the loop's length

    def world_turn(s):
        return rotation(source.matrix_world @ sb[prefix + s].matrix)

    def hips_at(f):
        scene.frame_set(f)
        return source.matrix_world @ sb[prefix + "Hips"].head

    source_rest = {s: rotation(source.matrix_world @ source.data.bones[prefix + s].matrix_local) for s, _ in BONES}
    target_rest = {t: rotation(target.matrix_world @ target.data.bones[t].matrix_local) for _, t in BONES}
    scale = leg_length(target, "thigh_l", "calf_l", "foot_l") / leg_length(source, prefix + "LeftUpLeg", prefix + "LeftLeg", prefix + "LeftFoot")

    start, end = hips_at(first), hips_at(last)
    travel = Vector((end.x - start.x, end.y - start.y, 0.0))
    seconds = frames / FPS
    speed = travel.length * scale / seconds
    target_hips_rest = target.matrix_world @ target.data.bones["pelvis"].head_local
    source_hips_rest = source.matrix_world @ source.data.bones[prefix + "Hips"].head_local
    middle = Vector()
    facing = Vector()
    for i in range(frames):
        middle += hips_at(first + i) - travel * (i / frames)
        q = world_turn("Hips") @ source_rest["Hips"].inverted()
        facing += q @ Vector((0.0, -1.0, 0.0))
    middle /= frames
    turned = math.degrees(math.atan2(facing.x, -facing.y))
    lower = Quaternion(Vector((0.0, 0.0, 1.0)), math.radians(-turned * (1.0 - LOWER_TURN_KEPT)))  # (about the hips)

    poses = []
    for i in range(frames):
        scene.frame_set(first + i)
        for pb in tb:
            pb.matrix_basis = Matrix.Identity(4)
        update()
        for s, t in BONES:
            wanted = world_turn(s) @ source_rest[s].inverted() @ target_rest[t]
            if t in LOWER:
                wanted = lower @ wanted
            pb = tb[t]
            m = (target.matrix_world.to_3x3().normalized().to_quaternion().inverted() @ wanted).to_matrix().to_4x4()
            if t == "pelvis":
                hips = hips_at(first + i) - travel * (i / frames)
                offset = Vector(((hips.x - middle.x) * scale, (hips.y - middle.y) * scale, (hips.z - source_hips_rest.z) * scale))
                m.translation = target.matrix_world.inverted() @ (target_hips_rest + offset)
            else:
                m.translation = pb.matrix.translation
            pb.matrix = m
            update()
        poses.append({pb.name: pb.matrix_basis.copy() for pb in tb})
    direction = math.degrees(math.atan2(-travel.x, -travel.y))  # (MoveAngle's: right positive, the rig's left is +x)
    print(f"{clip}: {frames} frames ({seconds:.3f} s a cycle), travel {travel.length:.3f} m toward {direction:+.0f} degrees "
          f"(MoveAngle), legs x{scale:.3f}: {speed:.3f} m/s; the actor's hips face {turned:+.0f} degrees on average, ours "
          f"{turned * LOWER_TURN_KEPT:+.0f}")
    return poses, speed, travel.normalized()


def feet_check(target, poses, clip, speed, direction):
    """How fast each foot slides while it stands (within 2 cm of its lowest), the in-place body carried at speed (0:
    planted). A crouched foot is never flat: the lower of the two isn't always the one standing"""
    worst = 0.0
    places = {s: [] for s in "lr"}
    for f, pose in enumerate(poses + [poses[0]]):
        for name, basis in pose.items():
            target.pose.bones[name].matrix_basis = basis
        update()
        for s in "lr":
            places[s].append((target.matrix_world @ target.pose.bones[f"ball_{s}"].head) + direction * speed * f / FPS)
    for s in "lr":
        lowest = min(p.z for p in places[s])
        for a, b in zip(places[s], places[s][1:]):
            if a.z < lowest + 0.02 and b.z < lowest + 0.02:
                worst = max(worst, (b - a).length * FPS)
    print(f"{clip}: a standing foot slides at most {worst:.2f} m/s")


def bake(armature, clip, poses):
    action = bpy.data.actions.new(clip)
    armature.animation_data_create()
    armature.animation_data.action = action
    for f, pose in enumerate(poses + [poses[0]]):
        for pb in armature.pose.bones:
            loc, quat, scale = pose[pb.name].decompose()
            pb.rotation_mode = "QUATERNION"
            pb.location = loc
            pb.rotation_quaternion = quat
            pb.scale = scale
            pb.keyframe_insert("location", frame=f)
            pb.keyframe_insert("rotation_quaternion", frame=f)
            pb.keyframe_insert("scale", frame=f)
    action.use_fake_user = True
    armature.animation_data.action = None
    return action


def render_preview(folder, armature, poses, clip):
    os.makedirs(folder, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.render.resolution_x = 360
    scene.render.resolution_y = 480
    camera = bpy.data.objects.new("PreviewCamera", bpy.data.cameras.new("PreviewCamera"))
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.0
    scene.collection.objects.link(camera)
    scene.camera = camera
    for f, pose in enumerate(poses):
        if f % 5:
            continue
        for name, basis in pose.items():
            armature.pose.bones[name].matrix_basis = basis
        update()
        for view, (location, rot) in {"side": ((-3.0, 0.0, 0.8), (90, 0, -90)), "front": ((0.0, -3.0, 0.8), (90, 0, 0))}.items():
            camera.location = location
            camera.rotation_euler = tuple(math.radians(v) for v in rot)
            scene.render.filepath = os.path.join(folder, f"{clip}_{view}_{f:02d}.png")
            bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(camera)


def main():
    folder, preview = args()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = FPS
    bpy.ops.import_scene.gltf(filepath=LIBRARY)
    target = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    for o in list(bpy.data.objects):
        if o != target and o.name != "Mannequin":
            bpy.data.objects.remove(o)
    library_actions = list(bpy.data.actions)
    target.animation_data_create()
    target.animation_data.action = None

    made = []
    missing = [name for name, _ in CLIPS if not os.path.exists(os.path.join(folder, name + ".fbx"))]
    if missing:
        raise SystemExit("missing: " + ", ".join(f"{m}.fbx" for m in missing))
    speeds = []
    for name, clip in CLIPS:
        source = import_clip(os.path.join(folder, name + ".fbx"))
        clip_action = source.animation_data.action
        poses, speed, direction = retarget(target, source, clip)
        bpy.data.objects.remove(source)
        bpy.data.actions.remove(clip_action)
        bpy.context.scene.render.fps = FPS
        feet_check(target, poses, clip, speed, direction)
        made.append(bake(target, clip, poses))
        speeds.append(speed)
        if preview:
            render_preview(preview, target, poses, clip)

    for a in library_actions:
        bpy.data.actions.remove(a)
    for pb in target.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    mannequin = bpy.data.objects["Mannequin"]
    for group in mannequin.vertex_groups:
        empty = [v.index for v in mannequin.data.vertices for g in v.groups if g.group == group.index and g.weight <= 0.0]
        if empty:
            group.remove(empty)
    os.makedirs(os.path.dirname(OUTPUT), exist_ok=True)
    bpy.context.scene.render.fps = FPS
    bpy.context.scene.render.fps_base = 1.0
    bpy.ops.export_scene.gltf(filepath=OUTPUT, export_format="GLB", export_animations=True,
                              export_animation_mode="ACTIONS", export_force_sampling=True, export_skins=True,
                              export_yup=True)
    print(f"Wrote {OUTPUT}: {len(made)} clips, {sum(speeds) / len(speeds):.3f} m/s on average")


main()
