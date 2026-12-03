# Makes the player's run with a rifle (the shooter's plan, Phase 7.1.2) from motion capture: Mixamo's "Rifle Run" (the
# user's, 2026-12-03, downloaded as FBX with its character), retargeted onto the animation library's rig, in Blender
# without its window. The user found the run with the rifle "extremely awkward" ("a little girl running with a flower":
# the library's unarmed sprint on the legs, the standing low ready stiff over it); the game plays this one on the whole
# body (Player.manim's RifleSprint, SniperSprint), its UpperBody layer faded out.
#
# Each mapped bone of our rig turns, in the world, as the clip's bone turns from its own rest pose (both rigs face -y,
# their legs hang straight down at rest), the arms and the fingers too. The hips' place is the clip's, scaled by the two
# rigs' leg lengths, with the clip's travel taken out (in place: the motor moves the body). The gun is where the game
# holds it, on the right hand's bone (the scene's Rifle, Sniper under hand_r); the left hand is put on its support by
# IK (under the handguard, palm up), following the right hand through the cycle.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/CharacterPoses/retarget_rifle_run.py -- "<Rifle Run.fbx>" [--preview <folder>]
#
# Reads  the FBX (not in the repository: Mixamo's clips are used in the game, not passed on as files),
#        Projects/Outpost/Assets/Models/QuaterniusAnimations/UAL1_Standard.glb (the rig) and the guns
#        (Projects/Outpost/Assets/Models/QuaterniusGuns/AssaultRifle_2.fbx, SniperRifle_3.fbx)
# Writes Projects/Outpost/Assets/Models/SoldierAnimations/Soldier_RifleRun.glb (the mannequin and Rifle_Run_Loop,
#        Sniper_Run_Loop), and prints the clip's speed (PlayerBody.RifleRunClipSpeed)

import bpy
import math
import os
import sys
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ASSETS = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models")
LIBRARY = os.path.join(ASSETS, "QuaterniusAnimations", "UAL1_Standard.glb")
GUNS = os.path.join(ASSETS, "QuaterniusGuns")
OUTPUT = os.path.join(ASSETS, "SoldierAnimations", "Soldier_RifleRun.glb")
FPS = 30

# The clip's bones (Mixamo's, without "mixamorig:") to ours, parents before children
BONES = [
    ("Hips", "pelvis"),
    ("Spine", "spine_01"), ("Spine1", "spine_02"), ("Spine2", "spine_03"), ("Neck", "neck_01"), ("Head", "Head"),
    ("LeftUpLeg", "thigh_l"), ("LeftLeg", "calf_l"), ("LeftFoot", "foot_l"), ("LeftToeBase", "ball_l"),
    ("RightUpLeg", "thigh_r"), ("RightLeg", "calf_r"), ("RightFoot", "foot_r"), ("RightToeBase", "ball_r"),
]
for _side, _s in (("Left", "l"), ("Right", "r")):
    BONES += [(f"{_side}Shoulder", f"clavicle_{_s}"), (f"{_side}Arm", f"upperarm_{_s}"),
              (f"{_side}ForeArm", f"lowerarm_{_s}"), (f"{_side}Hand", f"hand_{_s}")]
    for _finger, _ours in (("Thumb", "thumb"), ("Index", "index"), ("Middle", "middle"), ("Ring", "ring"), ("Pinky", "pinky")):
        BONES += [(f"{_side}Hand{_finger}{i}", f"{_ours}_0{i}_{_s}") for i in (1, 2, 3)]

# The guns as the game holds them: the gun's frame (x to the muzzle, y to its left, z up, meters; the FBX imported at
# SCALE) in the right hand's bone (the scene's Rifle and Sniper under hand_r, as make_rifle_poses.py reports them), and
# the support point under the handguard (the gun's frame) where the left palm goes
GUNS_HELD = {
    "Rifle": {"File": "AssaultRifle_2.fbx", "Scale": 0.17,
              "InHand": ((-0.024, 0.1036, -0.0243), (0.7015, 0.0889, -0.0889, 0.7015)),
              "Support": Vector((1.75, 0.0, 0.30)) * 0.17},
    "Sniper": {"File": "SniperRifle_3.fbx", "Scale": 0.17,
               "InHand": ((-0.024, 0.1238, 0.0195), (0.7015, 0.0889, -0.0889, 0.7015)),
               "Support": Vector((1.4, 0.0, 0.0)) * 0.17},
}
CLIPS = {"Rifle": "Rifle_Run_Loop", "Sniper": "Sniper_Run_Loop"}
# The gun turned from the clip's hands' line (straight across the chest: our rifle's grip and handguard are further apart
# than the clip's gun's, its arms shorter) about the vertical through the right palm, the muzzle toward the front, and
# pitched (degrees; positive: the muzzle down)
GUN_TURN = 40.0
GUN_PITCH = 10.0
PALM = 0.08  # meters from the wrist along the hand to the palm's middle (where the clip's hands hold its gun)


def args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    preview = None
    if "--preview" in argv:
        i = argv.index("--preview")
        preview = os.path.abspath(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    if len(argv) != 1:
        raise SystemExit("retarget_rifle_run.py -- <Rifle Run.fbx> [--preview <folder>]")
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


def load_gun(weapon):
    g = GUNS_HELD[weapon]
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=os.path.join(GUNS, g["File"]))
    mesh = next(o for o in set(bpy.data.objects) - before if o.type == "MESH")
    for o in set(bpy.data.objects) - before:
        if o != mesh:
            bpy.data.objects.remove(o)
    frame = bpy.data.objects.new(f"{weapon}Frame", None)
    bpy.context.scene.collection.objects.link(frame)
    mesh.parent = frame
    mesh.matrix_parent_inverse = Matrix.Identity(4)
    mesh.location = (0.0, 0.0, 0.0)
    mesh.rotation_euler = (0.0, 0.0, 0.0)
    mesh.scale = (g["Scale"],) * 3
    return frame


def retarget(target, source):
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
    for i in range(frames):
        middle += hips_at(first + i) - travel * (i / frames)
    middle /= frames

    poses = []
    for i in range(frames):
        scene.frame_set(first + i)
        for pb in tb:
            pb.matrix_basis = Matrix.Identity(4)
        update()
        for s, t in BONES:
            wanted = world_turn(s) @ source_rest[s].inverted() @ target_rest[t]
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
    print(f"the clip: {frames} frames ({seconds:.3f} s a cycle), its travel {travel.length:.3f} m, legs x{scale:.3f}: {speed:.3f} m/s")
    return poses, speed


def set_pose(armature, pose):
    for name, basis in pose.items():
        armature.pose.bones[name].matrix_basis = basis
    update()


def gun_in_hand(armature, weapon):
    t, q = GUNS_HELD[weapon]["InHand"]
    hand = armature.matrix_world @ armature.pose.bones["hand_r"].matrix
    return hand @ Matrix.Translation(t) @ Quaternion(q).to_matrix().to_4x4()


def point_bone(armature, name, direction):
    """Turns the bone (armature space) the least way so its length points along direction, its head kept"""
    pb = armature.pose.bones[name]
    m = pb.matrix.copy()
    turn = m.col[1].to_3d().normalized().rotation_difference(direction.normalized())
    r = (turn.to_matrix() @ m.to_3x3()).to_4x4()
    r.translation = m.translation
    pb.matrix = r
    update()


def two_bone_ik(armature, side, wrist, hand_turn, pole):
    """The arm's upper and lower bones turned so the wrist reaches wrist (armature space), the elbow in the plane toward
    pole (the clip's own elbow: the arm's look kept), then the hand turned to hand_turn (a 3x3)"""
    pbs = armature.pose.bones
    bones = armature.data.bones
    a = (bones[f"lowerarm_{side}"].head_local - bones[f"upperarm_{side}"].head_local).length
    b = (bones[f"hand_{side}"].head_local - bones[f"lowerarm_{side}"].head_local).length
    shoulder = pbs[f"upperarm_{side}"].head.copy()
    to = wrist - shoulder
    d = min(to.length, (a + b) * 0.999)
    u = to.normalized()
    x = (a * a - b * b + d * d) / (2.0 * d)
    h = math.sqrt(max(a * a - x * x, 0.0))
    out = (pole - shoulder) - u * (pole - shoulder).dot(u)
    out = out.normalized() if out.length > 1e-6 else Vector((0.0, 0.0, -1.0))
    elbow = shoulder + u * x + out * h
    point_bone(armature, f"upperarm_{side}", elbow - shoulder)
    point_bone(armature, f"lowerarm_{side}", shoulder + u * d - pbs[f"lowerarm_{side}"].head)
    pb = pbs[f"hand_{side}"]
    m = hand_turn.to_4x4()
    m.translation = pb.matrix.translation
    pb.matrix = m
    update()
    return (pbs[f"hand_{side}"].head - wrist).length


def left_hand_under(point):
    """Palm up under the handguard (the left hand's palm is +x), the knuckles across to the gun's right and forward
    (make_rifle_poses.py's), its wrist from point: the gun's frame"""
    x = Vector((0.0, 0.0, 1.0))
    y = Vector((0.45, -0.89, 0.0)).normalized()
    z = x.cross(y)
    hand = Matrix((x, y, z)).transposed().to_4x4()
    hand.translation = point - y * 0.07 - x * 0.035
    return hand


def hold_gun(armature, poses, weapon):
    """Each frame: the gun where the clip's hands hold its own (the grip at the right palm, the barrel toward the left
    palm, its top up the chest), then both arms put on it by IK (the right hand as the game holds the gun, the left palm
    under the handguard), the elbows toward the clip's. Returns the poses and the gun's frames (armature space)"""
    g = GUNS_HELD[weapon]
    t, q = g["InHand"]
    in_hand = Matrix.Translation(t) @ Quaternion(q).to_matrix().to_4x4()
    hand_in_gun = in_hand.inverted()          # the right hand's bone in the gun's frame
    grip = hand_in_gun @ Vector((0.0, PALM, 0.0))  # the right palm's middle in the gun's frame
    left_in_gun = left_hand_under(g["Support"])
    pbs = armature.pose.bones
    held, guns = [], []
    worst = 0.0
    frame_turn = None
    for pose in poses:
        set_pose(armature, pose)
        right_palm = pbs["hand_r"].head + pbs["hand_r"].matrix.col[1].to_3d().normalized() * PALM
        left_palm = pbs["hand_l"].head + pbs["hand_l"].matrix.col[1].to_3d().normalized() * PALM
        chest_up = pbs["spine_03"].matrix.col[1].to_3d().normalized()
        along = (left_palm - right_palm).normalized()
        if frame_turn is None:
            yaw = math.degrees(math.atan2(along.x, -along.y))
            print(f"{weapon}: the clip's hands' line {yaw:+.0f} degrees from ahead (left positive), {math.degrees(math.asin(along.z)):+.0f} up")
            frame_turn = True
        along = Quaternion(Vector((0.0, 0.0, 1.0)), math.radians(-GUN_TURN)) @ along
        side = along.cross(Vector((0.0, 0.0, 1.0))).normalized()
        along = Quaternion(side, math.radians(-GUN_PITCH)) @ along
        up = (chest_up - along * chest_up.dot(along)).normalized()
        left = up.cross(along)
        gun = Matrix((along, left, up)).transposed().to_4x4()
        gun.translation = right_palm - gun.to_3x3() @ grip
        elbows = {s: pbs[f"lowerarm_{s}"].head.copy() for s in "rl"}
        right = gun @ hand_in_gun
        left_hand = gun @ left_in_gun
        miss_r = two_bone_ik(armature, "r", right.translation, right.to_3x3(), elbows["r"])
        miss_l = two_bone_ik(armature, "l", left_hand.translation, left_hand.to_3x3(), elbows["l"])
        worst = max(worst, miss_r, miss_l)
        held.append({pb.name: pb.matrix_basis.copy() for pb in pbs})
        guns.append(gun)
    print(f"{weapon}: the hands on the gun, at most {worst * 100:.1f} cm short (an arm stretched out)")
    return held, guns


def report_hands(armature, poses, weapon):
    """How far the clip's left hand is from the gun's support (the gun on the right hand, as the game holds it)"""
    worst = 0.0
    for pose in poses:
        set_pose(armature, pose)
        gun = gun_in_hand(armature, weapon)
        support = gun @ GUNS_HELD[weapon]["Support"]
        left = armature.matrix_world @ armature.pose.bones["hand_l"].head
        worst = max(worst, (support - left).length)
    print(f"{weapon}: the left wrist up to {worst * 100:.1f} cm from the support (before the IK)")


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


def render_preview(folder, armature, poses, clip, gun_frame, guns):
    os.makedirs(folder, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.render.resolution_x = 480
    scene.render.resolution_y = 560
    camera = bpy.data.objects.new("PreviewCamera", bpy.data.cameras.new("PreviewCamera"))
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.2
    scene.collection.objects.link(camera)
    scene.camera = camera
    views = {"side": ((-3.0, 0.0, 1.0), (math.radians(90), 0, math.radians(-90))),
             "front": ((0.0, -3.0, 1.0), (math.radians(90), 0, 0)),
             "back_right": ((-2.1, 2.1, 1.35), (math.radians(82), 0, math.radians(-135)))}
    for f, pose in enumerate(poses):
        if f % 3:
            continue
        set_pose(armature, pose)
        gun_frame.matrix_world = armature.matrix_world @ guns[f]
        update()
        hips = armature.matrix_world @ armature.pose.bones["pelvis"].head
        for view, (location, rotation_) in views.items():
            camera.location = (hips.x + location[0], hips.y + location[1], location[2])
            camera.rotation_euler = rotation_
            scene.render.filepath = os.path.join(folder, f"{clip}_{view}_{f:02d}.png")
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

    source = import_clip(path)
    clip_action = source.animation_data.action
    poses, speed = retarget(target, source)
    bpy.data.objects.remove(source)
    bpy.data.actions.remove(clip_action)
    bpy.context.scene.render.fps = FPS

    actions = []
    for weapon, clip in CLIPS.items():
        gun_frame = load_gun(weapon)
        report_hands(target, poses, weapon)
        held, guns = hold_gun(target, poses, weapon)
        actions.append(bake(target, clip, held))
        if preview:
            render_preview(preview, target, held, clip, gun_frame, guns)
        for o in [gun_frame] + list(gun_frame.children):
            bpy.data.objects.remove(o)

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
    print(f"Wrote {OUTPUT}: " + ", ".join(CLIPS.values()) + f"; {speed:.3f} m/s")


main()
