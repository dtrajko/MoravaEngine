# Makes the player's side walks (the shooter's plan, Phase 5.5) from motion capture: a Mixamo walk strafing left with a
# pistol aimed (the user's, 2026-12-03, downloaded as FBX with its character), retargeted onto the animation library's
# rig, in Blender without its window; the right one is it played backwards (RIGHT_FROM; or its mirror image). Our
# generated side walks (a step-together, then a walk in place carried sideways) never looked right: a strafe's weight
# shift and its legs passing each other come from real movement.
#
# Each mapped bone of our rig turns, in the world, as the clip's bone turns from its own rest pose (both rigs face -y,
# their legs hang straight down at rest). The actor's hips and chest face about 56 degrees away from the move, the arms
# alone aiming ahead. Ours: the chest loses that average turn (it faces the aim; in the game the animator's UpperBody
# layer poses it, in mesh space, so the hips may turn under it), the hips and the legs keep LOWER_TURN_KEPT of it
# together (the glutes move with the legs), their sway kept; the steps pass each other as captured. The hips' place is the clip's, scaled by the two rigs' leg lengths,
# with the clip's travel taken out (in place, as the engine plays our walks: the motor moves the body); the clip's loop
# (its last frame its first, moved by the travel) is kept frame for frame. The arms and the fingers stay at rest: the
# UpperBody layer poses them.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/CharacterPoses/retarget_strafe.py -- "<Strafe Left.fbx>" [--preview <folder>]
#
# Reads  the FBX (not in the repository: Mixamo's clips are used in the game, not passed on as files) and
#        Projects/Outpost/Assets/Models/QuaterniusAnimations/UAL1_Standard.glb (the rig)
# Writes Projects/Outpost/Assets/Models/SoldierAnimations/Soldier_Strafe.glb (the mannequin and Strafe_Left_Loop,
#        Strafe_Right_Loop), and prints the clips' speed (PlayerMotor.SideSpeedScale, PlayerBody.MoveSideClipSpeed) and
#        how far the standing foot slides

import bpy
import math
import os
import sys
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ASSETS = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models")
LIBRARY = os.path.join(ASSETS, "QuaterniusAnimations", "UAL1_Standard.glb")
OUTPUT = os.path.join(ASSETS, "SoldierAnimations", "Soldier_Strafe.glb")
FPS = 30

# The clip's bones (Mixamo's, without "mixamorig:") to ours, parents before children
BONES = [
    ("Hips", "pelvis"),
    ("Spine", "spine_01"), ("Spine1", "spine_02"), ("Spine2", "spine_03"), ("Neck", "neck_01"), ("Head", "Head"),
    ("LeftUpLeg", "thigh_l"), ("LeftLeg", "calf_l"), ("LeftFoot", "foot_l"), ("LeftToeBase", "ball_l"),
    ("RightUpLeg", "thigh_r"), ("RightLeg", "calf_r"), ("RightFoot", "foot_r"), ("RightToeBase", "ball_r"),
]
LEGS = {"thigh_l", "calf_l", "foot_l", "ball_l", "thigh_r", "calf_r", "foot_r", "ball_r"}
# How much of the actor's turn away from the move the hips and the legs keep (the user, 2026-12-03: the legs turned
# almost 90 degrees from the aim, the glutes still: the hips turn with the legs now, both less than the actor's 56
# degrees). Less turn and the steps go a little off the move: the feet slide that much (printed). Each side its own
# (the user, 2026-12-03: the left one almost perfect, the right turned a little too much; the rifle is on the right)
LOWER_TURN_KEPT = {"Strafe_Left_Loop": 0.6, "Strafe_Right_Loop": 0.45}
# The right one: the left played backwards ("reversed": the user's idea, 2026-12-03: the legs as the left's, stepping the
# other way, as the back walk is the forward one reversed) or the left's mirror image ("mirrored", its own turn above)
RIGHT_FROM = "reversed"
CLIPS = ["Strafe_Left_Loop", "Strafe_Right_Loop"]


def args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    preview = None
    if "--preview" in argv:
        i = argv.index("--preview")
        preview = os.path.abspath(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    if len(argv) != 1:
        raise SystemExit("retarget_strafe.py -- <Strafe Left.fbx> [--preview <folder>]")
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


def mirrored(q):
    """A turn seen in a mirror across x (the character's left and right swapped)"""
    return Quaternion((q.w, q.x, -q.y, -q.z))


def side_swapped(name):
    return name.replace("Left", "@").replace("Right", "Left").replace("@", "Right")


def retarget(target, source, clip, mirror):
    scene = bpy.context.scene
    prefix = "mixamorig:"
    sb, tb = source.pose.bones, target.pose.bones
    action = source.animation_data.action
    first, last = int(action.frame_range[0]), int(action.frame_range[1])
    frames = last - first  # the last frame is the first again (moved by the travel): the loop's length
    flip = Vector((-1.0, 1.0, 1.0)) if mirror else Vector((1.0, 1.0, 1.0))

    def bone_of(s):
        return prefix + (side_swapped(s) if mirror else s)

    def world_turn(s):
        """The clip's bone s in the world (its mirror image's other side when mirrored)"""
        q = rotation(source.matrix_world @ sb[bone_of(s)].matrix)
        return mirrored(q) if mirror else q

    def rest_turn(s):
        q = rotation(source.matrix_world @ source.data.bones[bone_of(s)].matrix_local)
        return mirrored(q) if mirror else q

    def hips_at(f):
        scene.frame_set(f)
        p = source.matrix_world @ sb[prefix + "Hips"].head
        return Vector((p.x * flip.x, p.y, p.z))

    # The rests in the world (rotations), and the scale from the clip's legs to ours
    source_rest = {s: rest_turn(s) for s, _ in BONES}
    target_rest = {t: rotation(target.matrix_world @ target.data.bones[t].matrix_local) for _, t in BONES}
    scale = leg_length(target, "thigh_l", "calf_l", "foot_l") / leg_length(source, prefix + "LeftUpLeg", prefix + "LeftLeg", prefix + "LeftFoot")

    # The travel: the hips from the first frame to the last, taken out evenly (the loop's drift)
    start, end = hips_at(first), hips_at(last)
    travel = Vector((end.x - start.x, end.y - start.y, 0.0))
    seconds = frames / FPS
    speed = travel.length * scale / seconds
    target_hips_rest = target.matrix_world @ target.data.bones["pelvis"].head_local
    source_hips_rest = source.matrix_world @ source.data.bones[prefix + "Hips"].head_local

    # The hips' middle over the cycle (the travel taken out: our hips sway round their rest place), and their turn about
    # the vertical on average: the actor's hips and chest face away from the move, the arms alone aiming ahead; the chest
    # loses that average turn, the hips and the legs keep part of it (their sway kept)
    middle = Vector()
    facing = Vector()
    for i in range(frames):
        middle += hips_at(first + i) - travel * (i / frames)
        q = world_turn("Hips") @ source_rest["Hips"].inverted()
        facing += q @ Vector((0.0, -1.0, 0.0))
    middle /= frames
    turned = math.atan2(facing.x, -facing.y)  # (about z from facing -y; positive toward +x)
    straighten = Quaternion(Vector((0.0, 0.0, 1.0)), -turned)  # (turned back: the chest faces the aim)
    kept = LOWER_TURN_KEPT[clip]
    lower = Quaternion(Vector((0.0, 0.0, 1.0)), -turned * (1.0 - kept))  # (the hips and the legs, part way)

    poses = []
    for i in range(frames):
        scene.frame_set(first + i)
        for pb in tb:
            pb.matrix_basis = Matrix.Identity(4)
        update()
        for s, t in BONES:
            delta = world_turn(s) @ source_rest[s].inverted()
            delta = (lower if t in LEGS or t == "pelvis" else straighten) @ delta
            wanted = delta @ target_rest[t]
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
    print(f"{clip}: {frames} frames ({seconds:.3f} s a cycle), the clip's travel {travel.length:.3f} m, legs x{scale:.3f}: "
          f"{speed:.3f} m/s; the actor's hips turned {math.degrees(turned):+.0f} degrees on average, ours "
          f"{math.degrees(turned) * kept:+.0f} (the chest 0); "
          f"{'mirrored' if mirror else 'as captured'}")
    return poses, speed


def feet_check(target, poses, clip, speed, direction):
    """How fast the lower foot slides on the ground, the in-place body carried at speed (0: planted)"""
    worst = 0.0
    previous = None
    for f, pose in enumerate(poses + [poses[0]]):
        for name, basis in pose.items():
            target.pose.bones[name].matrix_basis = basis
        update()
        feet = {s: target.matrix_world @ target.pose.bones[f"foot_{s}"].head for s in "lr"}
        low = min(feet, key=lambda s: feet[s].z)
        carried = feet[low] + direction * speed * f / FPS
        if previous is not None and previous[0] == low:
            worst = max(worst, (carried - previous[1]).length * FPS)
        previous = (low, carried)
    print(f"{clip}: the standing foot slides at most {worst:.2f} m/s")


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
    scene.render.resolution_y = 560
    camera = bpy.data.objects.new("PreviewCamera", bpy.data.cameras.new("PreviewCamera"))
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.1
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.location = (0.0, -3.0, 0.95)
    camera.rotation_euler = (math.radians(90), 0, 0)
    for f, pose in enumerate(poses):
        if f % 3:
            continue
        for name, basis in pose.items():
            armature.pose.bones[name].matrix_basis = basis
        update()
        scene.render.filepath = os.path.join(folder, f"{clip}_front_{f:02d}.png")
        bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(camera)


def main():
    path, preview = args()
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

    actions = []
    source = import_clip(path)
    clip_action = source.animation_data.action
    left = retarget(target, source, CLIPS[0], mirror=False)
    if RIGHT_FROM == "reversed":
        poses, speed = left
        right = ([poses[(len(poses) - f) % len(poses)] for f in range(len(poses))], speed)
        print(f"{CLIPS[1]}: {CLIPS[0]} played backwards, {len(poses)} frames")
    else:
        right = retarget(target, source, CLIPS[1], mirror=True)
    results = [(CLIPS[0], left), (CLIPS[1], right)]
    bpy.data.objects.remove(source)
    bpy.data.actions.remove(clip_action)
    for clip, (poses, speed) in results:
        direction = Vector((1.0, 0.0, 0.0)) if "Left" in clip else Vector((-1.0, 0.0, 0.0))
        feet_check(target, poses, clip, speed, direction)
        actions.append(bake(target, clip, poses))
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
    bpy.ops.export_scene.gltf(filepath=OUTPUT, export_format="GLB", export_animations=True,
                              export_animation_mode="ACTIONS", export_force_sampling=True, export_skins=True,
                              export_yup=True)
    print(f"Wrote {OUTPUT}: " + ", ".join(CLIPS))


main()
