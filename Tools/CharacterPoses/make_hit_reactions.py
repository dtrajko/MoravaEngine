# Makes the soldiers' hit reactions (the shooter's plan, Phase 8.3): short flinches of the upper body, pushed the way the
# shot went, on the animation library's rig, in Blender without its window. The animators' Hit layer (Guard.manim,
# Player.manim) adds them to whatever the body does (Additive: each clip's change from its first frame), so one set does
# for aiming, reloading, walking and crouching, with any weapon.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/CharacterPoses/make_hit_reactions.py -- [--preview <folder>]
#
# Reads  Projects/Outpost/Assets/Models/SoldierAnimations/Soldier_Rifles.glb (the rig and Rifle_Aim_Neutral: the pose the
#        clips start from and end in, so the directions are right for a body that aims, its chest turned as the aim has it)
# Writes Projects/Outpost/Assets/Models/SoldierAnimations/Soldier_Hits.glb (the mannequin and the clips below)
#
# Clips, named by the side the shot came from, as the body faces:
#   Hit_Front   the chest pushed back, the right shoulder a little more
#   Hit_Back    the chest pushed forward, the head left behind it
#   Hit_Left, Hit_Right   the chest pushed to the other side and turned
#   Hit_Head    the head snapped back, the chest a little after it
#
# Only the spine, the neck and the head turn. The arms hang from the chest, so they and the gun go with it as one: both
# hands stay on the gun (the user: no meshes through each other). The head is the only part that moves against the gun:
# every frame is checked, its skin never nearer to the gun's line (from the right hand to the left, and back to the
# shoulder) than in the aim itself.

import bpy
import math
import os
import sys
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
MODELS = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models", "SoldierAnimations")
SOURCE = os.path.join(MODELS, "Soldier_Rifles.glb")
OUTPUT = os.path.join(MODELS, "Soldier_Hits.glb")
REFERENCE = "Rifle_Aim_Neutral"
FPS = 30

# The flinch's strength by time (seconds, 0 to 1): there in two frames, held a moment, back with a little swing past
ENVELOPE = [(0.0, 0.0), (0.033, 0.6), (0.067, 1.0), (0.133, 0.92), (0.233, 0.5), (0.333, 0.12), (0.4, -0.06), (0.5, 0.0)]

# Degrees each bone turns at the full strength, against its parent: (back, to the body's left, the turn to its left).
# The body faces -y in Blender, its left is +x
CLIPS = {
    "Hit_Front": {"spine_01": (4, 0, 0), "spine_02": (5, 0, -2), "spine_03": (5, 0, -3), "neck_01": (2, 1, 0), "Head": (2, 1, 0)},
    "Hit_Back": {"spine_01": (-4, 0, 0), "spine_02": (-5, 0, 1), "spine_03": (-4, 0, 2), "neck_01": (5, 0, 0), "Head": (6, 0, 0)},
    "Hit_Left": {"spine_01": (0, -4, -1), "spine_02": (1, -4, -3), "spine_03": (1, -4, -4), "neck_01": (2, 4, 0), "Head": (2, 4, 0)},
    "Hit_Right": {"spine_01": (0, 4, 1), "spine_02": (1, 4, 3), "spine_03": (1, 4, 4), "neck_01": (2, 1, 0), "Head": (2, 1, 0)},
    "Hit_Head": {"spine_01": (1, 0, 0), "spine_02": (2, 0, 0), "spine_03": (3, 0, 0), "neck_01": (11, 2, 0), "Head": (13, 3, 4)},
}
ORDER = ["spine_01", "spine_02", "spine_03", "neck_01", "Head"]  # parents before children
HEAD_TOLERANCE = 0.002  # meters the head's skin may come nearer to the gun's line than in the aim


def update():
    bpy.context.view_layer.update()


def strength(t):
    for (a, x), (b, y) in zip(ENVELOPE, ENVELOPE[1:]):
        if t <= b:
            u = (t - a) / (b - a)
            return x + (y - x) * u * u * (3.0 - 2.0 * u)
    return 0.0


def set_pose(armature, pose):
    for pb in armature.pose.bones:
        pb.matrix_basis = pose[pb.name]
    update()


def flinch(armature, reference, turns, k):
    """The reference pose with each bone turned in the world's axes by k times its degrees (its children with it)"""
    set_pose(armature, reference)
    to_rig = armature.matrix_world.to_3x3().normalized().to_quaternion().inverted()
    for name in ORDER:
        back, left, turn = (math.radians(v * k) for v in turns[name])
        # Back: the top toward +y, about x by a negative angle; to its left: the top toward +x, about y
        world = Quaternion((0, 0, 1), turn) @ Quaternion((0, 1, 0), left) @ Quaternion((1, 0, 0), -back)
        pb = armature.pose.bones[name]
        local = to_rig @ world @ to_rig.inverted()
        m = (local @ pb.matrix.to_quaternion()).to_matrix().to_4x4()
        m.translation = pb.matrix.translation
        pb.matrix = m
        update()
    return {pb.name: pb.matrix_basis.copy() for pb in armature.pose.bones}


def head_to_gun(armature, mannequin, pose, head):
    """The head's skin's least distance to the gun's line, and to each end of it"""
    set_pose(armature, pose)
    w = armature.matrix_world
    right, left = (w @ armature.pose.bones[n].head for n in ("hand_r", "hand_l"))
    way = (left - right).normalized()
    start, length = right - way * 0.32, (left - right).length + 0.32  # (the stock behind the grip)
    evaluated = mannequin.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = evaluated.to_mesh()
    least = math.inf
    for i in head:
        p = mannequin.matrix_world @ mesh.vertices[i].co
        along = min(max((p - start).dot(way), 0.0), length)
        least = min(least, (p - (start + way * along)).length)
    evaluated.to_mesh_clear()
    return least


def bake(armature, clip, poses):
    action = bpy.data.actions.new(clip)
    armature.animation_data.action = action
    for f, pose in enumerate(poses):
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


def render_preview(folder, armature, poses, clip):
    os.makedirs(folder, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.render.resolution_x, scene.render.resolution_y = 360, 480
    camera = bpy.data.objects.new("PreviewCamera", bpy.data.cameras.new("PreviewCamera"))
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.0
    scene.collection.objects.link(camera)
    scene.camera = camera
    for f in (0, 2, 4, 7, 10):
        set_pose(armature, poses[f])
        for view, (location, turn) in {"side": ((-3.0, 0.0, 0.95), (90, 0, -90)), "front": ((0.0, -3.0, 0.95), (90, 0, 0))}.items():
            camera.location = location
            camera.rotation_euler = tuple(math.radians(v) for v in turn)
            scene.render.filepath = os.path.join(folder, f"{clip}_{view}_{f:02d}.png")
            bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(camera)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    preview = os.path.abspath(argv[argv.index("--preview") + 1]) if "--preview" in argv else None
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps, scene.render.fps_base = FPS, 1.0
    bpy.ops.import_scene.gltf(filepath=SOURCE)
    armature = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    mannequin = bpy.data.objects["Mannequin"]
    for o in list(bpy.data.objects):
        if o not in (armature, mannequin):
            bpy.data.objects.remove(o)

    # The aim: its action on the rig (muted tracks: the importer puts each clip on one), its pose kept
    armature.animation_data_create()
    for track in list(armature.animation_data.nla_tracks):
        armature.animation_data.nla_tracks.remove(track)
    action = next((a for a in bpy.data.actions if a.name.split(".")[0] == REFERENCE or a.name.startswith(REFERENCE)), None)
    if action is None:
        raise SystemExit(f"{SOURCE} has no {REFERENCE}: {[a.name for a in bpy.data.actions]}")
    armature.animation_data.action = action
    if getattr(action, "slots", None):
        armature.animation_data.action_slot = action.slots[0]
    scene.frame_set(int(action.frame_range[0]))
    update()
    reference = {pb.name: pb.matrix_basis.copy() for pb in armature.pose.bones}
    armature.animation_data.action = None
    for a in list(bpy.data.actions):
        bpy.data.actions.remove(a)

    names = {g.index: g.name for g in mannequin.vertex_groups}
    head = [v.index for v in mannequin.data.vertices
            if v.groups and names[max(v.groups, key=lambda g: g.weight).group] == "Head"]
    aiming = head_to_gun(armature, mannequin, reference, head)
    print(f"{REFERENCE}: the head's skin {aiming * 100:.1f} cm from the gun's line ({len(head)} vertices)")

    frames = round(ENVELOPE[-1][0] * FPS)
    problems = []
    for clip, turns in CLIPS.items():
        poses = [flinch(armature, reference, turns, strength(f / FPS)) for f in range(frames + 1)]
        distances = [head_to_gun(armature, mannequin, pose, head) for pose in poses]
        worst = min(range(len(poses)), key=lambda f: distances[f])
        set_pose(armature, reference)
        before = armature.matrix_world @ armature.pose.bones["Head"].tail
        set_pose(armature, poses[2])
        moved = (armature.matrix_world @ armature.pose.bones["Head"].tail) - before
        print(f"{clip}: {frames + 1} frames ({frames / FPS:.2f} s); the head moves {moved.y * 100:+.1f} cm back, "
              f"{moved.x * 100:+.1f} cm to its left; nearest the gun's line {distances[worst] * 100:.1f} cm (frame {worst})")
        if distances[worst] < aiming - HEAD_TOLERANCE:
            problems.append(f"{clip}: the head comes {(aiming - distances[worst]) * 100:.1f} cm nearer to the gun (frame {worst})")
        bake(armature, clip, poses)
        if preview:
            render_preview(preview, armature, poses, clip)
    if problems:
        raise SystemExit("\n".join(problems))

    for pb in armature.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    bpy.ops.export_scene.gltf(filepath=OUTPUT, export_format="GLB", export_animations=True,
                              export_animation_mode="ACTIONS", export_force_sampling=True, export_skins=True,
                              export_yup=True)
    print(f"Wrote {OUTPUT}: {', '.join(CLIPS)}")


main()
