# Makes a soldier's ladder climb (the shooter's plan, Phase 4.2; the user, 2026-11-29: the weapon put away, both hands on
# the rungs, our own clip: the animation library has none). In Blender without its window, on the library's rig:
#
#   Climb_Loop: one cycle of climbing CYCLE meters (two rungs): the right hand and the left foot up two rungs together,
#   then the left hand and the right foot (a pause between the moves); the body upright and close to the ladder, the
#   arms reaching up; the hands grip the rungs, the balls of the feet stand on them, the body moves with them. The
#   game pins the clip's time to the height climbed (the animator state's TimeParameter: ClimbTime = height / CYCLE), so
#   the hands and the feet stay on the rungs at any speed, up or down, stopped or moving; In Place (the body's origin, the
#   character, is moved by the game: ADDING nothing of its own)
#
#   Climb_Top: the step out at the top, as in GTA V (the user's frame, 2026-11-29; a hop tried before it): from the
#   cycle's start TOP_START meters under the top, the climb goes on with the hands onto the rails, the left foot onto the
#   top rung, the right foot up onto the wall's top pushing down on the rails, the left foot onto the roof, the hands
#   let go, a step each to standing in Idle_Loop's first frame. The game plays it by itself (W held at the top);
#   backward, it gets on from the top. The character's way through it is exit_origin() below;
#   Projects/Outpost/Scripts/Ladder.cs has the same numbers
#
# The ladder is the level builder's (Tools/LevelBuilder/build_level.py, its LADDER_ settings): rungs RUNG apart (the
# ground is rung 0, the top the last), STANDOFF from the wall, square bars; rails RAIL_X out from the middle, RAIL_RISE
# straight over the top then bent over the wall and down onto the roof (a pool's ladder) (no rung at the top nor at the ground: a walk-through ladder), a gap in the parapet.
#
# Each limb follows its own path: a hand from rung to rung (pulled back off the ladder in between, its fingers opened and
# closed again), a foot the same; the legs and arms are placed onto them by two-bone IK (each bone's roll Idle_Loop's from
# its bend plane); the pelvis, the spine and the head follow key poses. The grips are measured on the skinned mannequin:
# the palm as close to the bar as it can be without going into it, each finger curled until it touches. Every frame of
# both clips the skinned mannequin is checked against the ladder, the wall and the roof: the run fails if any part goes
# into them more than TOLERANCE.
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/CharacterPoses/make_climb.py -- [--preview <folder>]
#
# Reads  Projects/Outpost/Assets/Models/QuaterniusAnimations/UAL1_Standard.glb (the rig, Idle_Loop)
# Writes Projects/Outpost/Assets/Models/SoldierAnimations/Soldier_Climb.glb (the mannequin, Climb_Loop and Climb_Top)
#
# Everything is generated: edits by hand in Blender are lost on the next run. --preview renders frames from the side,
# from behind and three quarters, with the ladder and the wall (Workbench).

import bpy
import math
import os
import sys

import numpy as np
from mathutils import Matrix, Quaternion, Vector

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ASSETS = os.path.join(ROOT, "Projects", "Outpost", "Assets", "Models")
LIBRARY = os.path.join(ASSETS, "QuaterniusAnimations", "UAL1_Standard.glb")
OUTPUT = os.path.join(ASSETS, "SoldierAnimations", "Soldier_Climb.glb")

FPS = 30
LOOP, TOP, ON = "Climb_Loop", "Climb_Top", "Climb_On"

# The ladder (the level builder's LADDER_ settings are the same)
RUNG = 0.30           # meters from one rung to the next
STANDOFF = 0.18       # from the wall's face to the rungs' middle
RUNG_HALF = 0.016     # half a rung's square bar
RAIL_X = 0.40         # a rail's middle from the ladder's (0.75 m clear: the body lands between the bent rails' legs; at
                      # 0.61 the arms touched them, at 0.51 the shoulders brushed the rails stepping through)
RAIL_HALF = (0.025, 0.03)  # half a rail across, and out from the wall
RAIL_RISE = 0.88      # the rails straight up over the top, then bent over the wall and down onto the roof (a pool's
BEND = 0.22           # ladder: the user, 2026-11-29), the bend's radius (from the rail's middle)
RAIL_ABOVE = RAIL_RISE + BEND
WALL = 0.2            # the wall's thickness under the landing
GAP = 1.0             # the parapet's gap at the top
PARAPET = 1.0         # the parapet's height (the level's Parapet setting)

# The climb
CYCLE = 4 * RUNG      # meters a cycle climbs: each hand and foot four rungs up once, in diagonal pairs, as in GTA V (the
                      # user's frame, 2026-11-29: the body upright against the ladder, the hands two rungs apart, the upper
                      # arm straight up, the lower hand at the shoulder; the feet two rungs apart, the low leg nearly
                      # straight, the raised foot a rung under the belt). Each move takes half the cycle while the body
                      # rises: a foot climbs 1.2 m but only 0.6 m against the body, from the straight leg to the high knee
SPEED = 0.9           # meters per second the clip is timed for (Ladder.cs ClimbSpeed: its time is pinned to the height)
PERIOD = CYCLE / SPEED
D = 0.48              # meters from the body's origin (the character's middle) to the rungs' plane (0.42: the knees came
                      # forward to it)
KNEE_CLEAR = -0.12    # meters the knees' joints stay behind the rungs' plane at the least (negative: past it, between two
                      # rungs, as a climber's do; the skin's check keeps them off the rungs)
U_CLIMB = STANDOFF + D  # the origin from the wall's face, climbing
HAND_X = 0.16         # the hands' grips from the ladder's middle (the rungs; at 0.20 the little fingers touched the rails)
FOOT_X = 0.12         # the feet's
HANDS_ABOVE = 4 * RUNG  # the right hand's rung over the left foot's at the cycle's start (its lowest: at the shoulder)
HAND_GAP = 2 * RUNG   # the left hand's over the right's then (the hands two rungs apart, as the feet)
FOOT_GAP = 2 * RUNG   # the right foot's over the left's
# Of a cycle: the right hand and the left foot four rungs up together in the first half, the left hand and the right
# foot in the second (the limbs always at work, as in GTA V)
FOOT_MOVES = ((0.02, 0.47), (0.52, 0.97))  # the left foot's, the right's
HAND_MOVES = ((0.04, 0.49), (0.54, 0.99))  # the right hand's, the left's: each with its diagonal foot (landing just after it)
SURGE = 0.03          # meters the body is ahead of (behind) the climb's even rise: twice a cycle, as each foot pushes
STEP_BACK = 0.06      # meters the hips go back from the ladder while a foot steps up (its knee clear of the rungs)
PULL_BACK = 0.12      # meters a moving hand comes off the ladder in the middle of its move
FOOT_PULL = 0.26      # a foot's (stepping two rungs up, the shin clear of the rung over it)
FOOT_BACK = 0.03      # the ball of the foot this far out from the rung's middle (the toes short of the wall)
LEG_REACH = 0.94      # of the leg's length, the hip to the lowest ankle (the pelvis's height comes from it; the user,
                      # 2026-11-29: the body stretched up as in the games, not crouched "like a robot dog")
PELVIS_BACK = None    # meters the pelvis is behind the origin, climbing: set in main() so the hips are a thigh's length
                      # from the rungs' plane (the user, 2026-11-29: the knees straight over their feet, up and down, the
                      # body as far from the ladder as the upper leg is long: a knee raised level just reaches the rungs)
PELVIS_LEAN = 2.0     # degrees forward, climbing
CHEST_LEAN = 14.0     # (upright, close to the ladder)
HEAD_LEAN = -18.0     # negative: looking up the ladder
# The body's own motion over a cycle (the user, 2026-11-29: "the torso can't stay completely still while limbs are
# moving", Tomb Raider 2013's and Crysis's climbs as the examples): the hips over the foot that holds the weight, the hip
# of the lifted leg hitched up, the chest turned and rolled so the reaching arm's shoulder goes up and in, the head
# looking up at the reaching hand; the body rising in a surge as each foot pushes (between the moves) and slower while
# the hand and the foot reach. All of it 0 at the cycle's start and middle (Climb_Top's first frame is the loop's)
SWAY = 0.045          # meters the hips go sideways over the foot that holds the weight
PELVIS_ROLL = 7.0     # degrees: the lifted leg's hip hitched up
PELVIS_TWIST = 4.0    # degrees: the hips turned against the chest
CHEST_ROLL = 5.0      # degrees: the reaching arm's shoulder up (8: the low hand out of reach)
CHEST_TWIST = 7.0     # degrees: and in, toward the ladder
CHEST_BREATHE = 4.0   # degrees the chest comes back off the ladder in the middle of a reach (room to look up)
HEAD_TURN = 12.0      # degrees the head turns toward the reaching hand
HEAD_REACH = 8.0      # degrees more it looks up, in the middle of a reach
FINGERS_OPEN = 0.4    # a hand moving between bars: its fingers' curl (0 the rest pose's flat hand, 1 Idle_Loop's)
FINGER_MAX = 1.8      # the most a finger may curl round a bar (Idle_Loop's turn times this)
GRIP_ALONG = 0.62     # where the bar lies in the palm: this much of the way from the wrist to the knuckles

# Climb_Top: its start under the top, its last step, where it ends (the landing past the wall)
TOP_START = 9 * RUNG  # meters under the top where Climb_Top starts (a cycle's start: the feet on the odd rungs, as from Climb_On)
ON_SECONDS = 1.6      # Climb_On: from standing at the ladder's foot to the loop halfway through its cycle, a rung up
PHASE_SHIFT = RUNG    # the loop's time is (height + PHASE_SHIFT) / CYCLE: the feet on the odd rungs (the first step onto
                      # the first rung: the user, 2026-11-29); Ladder.cs ClipAt the same
TOP_SECONDS = 3.95    # Climb_Top: the hands onto the rails, up onto the wall's top, onto the roof, standing
COPING = -WALL * 0.5  # the right foot's step on the wall's top (its middle)
ROOF_STEP = -(WALL + 0.22)  # the left foot's first step onto the roof, past the bent rails' legs
STEP_ON = 2.25        # seconds into Climb_Top: the climbing done (the left foot on the top rung), the step out starting
                      # (Ladder.cs StepOn)
U_END = -(WALL + 0.5)  # the origin past the wall's inner face (and past the rails' legs: the arms clear of them)

TOLERANCE = 0.004     # meters a part of the mesh may go into the ladder, the wall or the roof
STRETCH = 0.995

ARMS = ("upperarm", "lowerarm", "hand")
LEGS = ("thigh", "calf", "foot")
SPINE = ["spine_01", "spine_02", "spine_03"]
HEAD = ["neck_01", "Head"]
FINGERS = ("thumb", "index", "middle", "ring", "pinky")
SIDE_X = {"l": 1.0, "r": -1.0}  # the rig's x is the character's left


def args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    return os.path.abspath(argv[argv.index("--preview") + 1]) if "--preview" in argv else None


def smooth(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def minimum_jerk(t):
    t = max(0.0, min(1.0, t))
    return t * t * t * (10.0 - 15.0 * t + 6.0 * t * t)


def lerp(a, b, t):
    return a + (b - a) * t


def tilt(degrees):
    """Forward (positive) about the character's left-right axis: the up axis toward -y"""
    return Quaternion(Vector((1.0, 0.0, 0.0)), math.radians(degrees))


def rail_boxes():
    """The rails' boxes in ladder space (heights from the top): (center, halves, name). Each rail straight up from under
    the top to RAIL_RISE over it, its bend (a chain of cubes, each the rail's square) and its leg down onto the roof"""
    boxes = []
    rx, ru = RAIL_HALF
    for sx in (1.0, -1.0):
        x = sx * RAIL_X
        boxes.append(((x, STANDOFF, (RAIL_RISE - 6.0) * 0.5), (rx, ru, (RAIL_RISE + 6.0) * 0.5), "rail"))
        steps = 16
        for i in range(steps + 1):
            a = math.pi * i / steps
            boxes.append(((x, STANDOFF - BEND + BEND * math.cos(a), RAIL_RISE + BEND * math.sin(a)), (rx, ru, ru), "rail's bend"))
        boxes.append(((x, STANDOFF - 2.0 * BEND, RAIL_RISE * 0.5), (rx, ru, RAIL_RISE * 0.5), "rail's leg"))
    return boxes


def turn(axis, degrees):
    return Quaternion(Vector(axis), math.radians(degrees))


def body_motion(p, amount=1.0):
    """The body's motion at phase p of a cycle (see SWAY): (the pelvis's offset, its turn, the chest's turn, the chest's
    lean, the head's turn, the head's lean), all in ladder space (x the character's left, y out from the wall, z up;
    about +y a positive turn tips the top to the left, about +z it turns the front to the left)"""
    # The right hand and the left foot in the first half (the weight on the right foot), the left hand and the right
    # foot in the second
    legs = arms = math.sin(2.0 * math.pi * p) * amount  # positive: the right hand and the left foot moving
    reach = arms * arms
    # The body rising in a surge as each foot pushes (between the moves), slower while they reach; the hips back from
    # the ladder while a foot steps up (room for its knee)
    rise = -SURGE * math.sin(4.0 * math.pi * p)  # (behind as a foot lifts: the leg under it not stretched)
    back = STEP_BACK * reach
    offset = Vector((-SWAY * legs, amount * back, amount * rise))
    pelvis = turn((0.0, 0.0, 1.0), -PELVIS_TWIST * arms) @ turn((0.0, 1.0, 0.0), -PELVIS_ROLL * legs)
    chest = turn((0.0, 0.0, 1.0), CHEST_TWIST * arms) @ turn((0.0, 1.0, 0.0), CHEST_ROLL * arms)
    head = turn((0.0, 0.0, 1.0), -HEAD_TURN * arms) @ turn((0.0, 1.0, 0.0), 0.25 * CHEST_ROLL * arms)
    return offset, pelvis, chest, -CHEST_BREATHE * reach, head, -HEAD_REACH * reach


def exit_origin(t):
    """Climb_Top: the body's origin at t seconds, (out from the wall's face, height from the top): climbing on at the
    loop's speed until the left foot is on the top rung (STEP_ON), then up to a little over the top (an easing from that
    speed), then in onto the landing, still clear of the wall (the character's radius from it). Ladder.cs ExitOrigin is
    the same"""
    z1 = -TOP_START + SPEED * STEP_ON
    if t <= STEP_ON:
        z = -TOP_START + SPEED * t
    elif t <= STEP_ON + 0.7:
        w = (t - STEP_ON) / 0.7
        z = z1 * (2 * w ** 3 - 3 * w ** 2 + 1) + 0.7 * SPEED * (w ** 3 - 2 * w ** 2 + w) + 0.02 * (-2 * w ** 3 + 3 * w ** 2)
    else:
        z = 0.02 - 0.02 * smooth((t - STEP_ON - 0.7) / 0.4)
    u = U_CLIMB + (U_END - U_CLIMB) * smooth((t - STEP_ON - 0.6) / 1.0)
    return u, z


def on_origin(t):
    """Climb_On: the body's origin at t seconds, (out from the wall's face, height): at the ladder's foot, up a rung while
    the feet step onto the first and the third. Ladder.cs OnOrigin is the same"""
    return U_CLIMB, RUNG * smooth((t - 0.2) / (ON_SECONDS - 0.2))


def hermite(keys, t):
    """Values through keys [(t, value...)] by a smooth curve (each key's slope from its neighbors', 0 at the ends): the
    body's motion keeps going through a key instead of stopping at each"""
    if t <= keys[0][0]:
        return keys[0][1:]
    if t >= keys[-1][0]:
        return keys[-1][1:]
    i = max(k for k in range(len(keys) - 1) if keys[k][0] <= t)
    a, b = keys[i], keys[i + 1]
    h = b[0] - a[0]
    w = (t - a[0]) / h

    def slope(k, j):
        if k == 0 or k == len(keys) - 1:
            return 0.0
        return (keys[k + 1][j] - keys[k - 1][j]) / (keys[k + 1][0] - keys[k - 1][0])

    h00, h10, h01, h11 = 2 * w ** 3 - 3 * w ** 2 + 1, w ** 3 - 2 * w ** 2 + w, -2 * w ** 3 + 3 * w ** 2, w ** 3 - w ** 2
    return tuple(h00 * a[j] + h10 * h * slope(i, j) + h01 * b[j] + h11 * h * slope(i + 1, j) for j in range(1, len(a)))


# ---------------------------------------------------------------------------------------------------------------------
# Blender

def update():
    bpy.context.view_layer.update()


def load_library():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = FPS
    bpy.ops.import_scene.gltf(filepath=LIBRARY)
    armature = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    for o in list(bpy.data.objects):
        if o != armature and o.name != "Mannequin":
            bpy.data.objects.remove(o)
    return armature


def sample(armature, action_name, frame):
    armature.animation_data.action = bpy.data.actions[action_name]
    bpy.context.scene.frame_set(frame)
    pose = {pb.name: pb.matrix_basis.copy() for pb in armature.pose.bones}
    armature.animation_data.action = None
    return pose


def set_pose(armature, basis):
    for name, m in basis.items():
        armature.pose.bones[name].matrix_basis = m
    update()


def basis_of(armature):
    return {pb.name: pb.matrix_basis.copy() for pb in armature.pose.bones}


def world(armature, name):
    return armature.pose.bones[name].matrix.copy()


def set_world(armature, name, location, rotation):
    armature.pose.bones[name].matrix = Matrix.Translation(location) @ rotation.to_matrix().to_4x4()
    update()


def turn_world(armature, name, turn):
    pb = armature.pose.bones[name]
    m = pb.matrix.copy()
    pb.matrix = Matrix.Translation(m.translation) @ (turn @ m.to_quaternion()).to_matrix().to_4x4()
    update()


def lean_chain(armature, names, reference_rotation, top):
    """Turns a chain of bones (each by an equal share, in armature space) until its top bone has a rotation"""
    current = world(armature, top).to_quaternion()
    turn = reference_rotation @ current.inverted()
    axis, angle = turn.to_axis_angle()
    if angle > math.pi:
        angle -= 2.0 * math.pi
    share = Quaternion(axis, angle / len(names))
    for name in names:
        turn_world(armature, name, share)


def two_bone(root, target, upper, lower, hint):
    to_end = target - root
    d = max(1e-4, min(to_end.length, (upper + lower) * STRETCH))
    direction = to_end.normalized()
    bend = hint - direction * hint.dot(direction)
    if bend.length < 1e-6:
        bend = Vector((0.0, 0.0, 1.0)) - direction * direction.z
    bend.normalize()
    a = (upper * upper - lower * lower + d * d) / (2.0 * d)
    h = math.sqrt(max(0.0, upper * upper - a * a))
    return root + direction * a + bend * h, to_end.length / (upper + lower)


def joint_hint(root, middle, end):
    direction = (end - root).normalized()
    out = (middle - root) - direction * (middle - root).dot(direction)
    return out.normalized() if out.length > 1e-6 else Vector((0.0, 0.0, 1.0))


def bend_frame(direction, bend):
    x = direction.normalized()
    z = bend - x * bend.dot(x)
    z = z.normalized() if z.length > 1e-6 else Vector((0.0, 0.0, 1.0))
    y = z.cross(x)
    return Matrix((x, y, z)).transposed().to_quaternion()


def frame_from(across, normal, along):
    return Matrix((across, normal, along)).transposed()


class Rig:
    """The mannequin's measures in Idle_Loop's first frame, and the limbs placed by IK with Idle's rolls"""

    def __init__(self, armature):
        self.armature = armature
        bones = armature.data.bones
        self.length = {}
        for side in "lr":
            for upper, lower, end in (("thigh", "calf", "foot"), ("upperarm", "lowerarm", "hand")):
                self.length[f"{upper}_{side}"] = (bones[f"{lower}_{side}"].head_local - bones[f"{upper}_{side}"].head_local).length
                self.length[f"{lower}_{side}"] = (bones[f"{end}_{side}"].head_local - bones[f"{lower}_{side}"].head_local).length
        self.standing = sample(armature, "Idle_Loop", 0)
        set_pose(armature, self.standing)
        self.S = {name: world(armature, name) for name in armature.pose.bones.keys()}
        S = self.S
        self.roll = {}
        for side in "lr":
            for upper, lower, end in (("thigh", "calf", "foot"), ("upperarm", "lowerarm", "hand")):
                a, b, c = (S[f"{n}_{side}"].translation for n in (upper, lower, end))
                bend = joint_hint(a, b, c)
                self.roll[f"{upper}_{side}"] = bend_frame(b - a, bend).inverted() @ S[f"{upper}_{side}"].to_quaternion()
                self.roll[f"{lower}_{side}"] = bend_frame(c - b, bend).inverted() @ S[f"{lower}_{side}"].to_quaternion()
        # The ball of the foot from the ankle, standing (the foot kept as Idle's)
        self.foot_to_ball = {side: S[f"ball_{side}"].translation - S[f"foot_{side}"].translation for side in "lr"}
        # The fingers' turns in Idle_Loop (its loose fist), each an axis and an angle from the rest pose
        self.fist = {}
        for name in armature.pose.bones.keys():
            if name.split("_")[0] in FINGERS and name.endswith(("_l", "_r")):
                loc, rot, _ = self.standing[name].decompose()
                axis, angle = rot.to_axis_angle()
                self.fist[name] = (loc, axis, angle)
        # The hand's own axes (in the bone's space): along (wrist to knuckles), across (little finger to index), the
        # palm's normal (out of the palm, the thumb's side of the hand's plane)
        self.hand_axes = {}
        for side in "lr":
            m = S[f"hand_{side}"]
            r = m.to_3x3()
            along = m.col[1].to_3d().normalized()
            across = S[f"index_01_{side}"].translation - S[f"pinky_01_{side}"].translation
            across = (across - along * across.dot(along)).normalized()
            normal = along.cross(across).normalized()
            if normal.dot(S[f"thumb_01_{side}"].translation - m.translation) < 0.0:
                normal = -normal
            inverse = r.inverted()
            local = (inverse @ across, inverse @ normal, inverse @ along)
            handed = 1.0 if local[1].cross(local[2]).dot(local[0]) > 0.0 else -1.0
            knuckles = (inverse @ (S[f"middle_01_{side}"].translation - m.translation)).length
            self.hand_axes[side] = (local, handed, knuckles)

    def place_bone(self, name, head, rotation):
        self.armature.pose.bones[name].matrix = Matrix.Translation(head) @ rotation.to_matrix().to_4x4()
        update()

    def place_limb(self, upper, lower, end, root, target, hint, end_rotation):
        """Two-bone IK from root onto target (the end bone's head), bending toward hint, the bones' rolls Idle's; the end
        bone turned so. Returns how far the limb is stretched (1: straight)"""
        a = self.length[upper]
        b = self.length[lower]
        middle, stretch = two_bone(root, target, a, b, hint)
        bend = joint_hint(root, middle, target)
        self.place_bone(upper, root, bend_frame(middle - root, bend) @ self.roll[upper])
        middle_now = world(self.armature, lower).translation
        self.place_bone(lower, middle_now, bend_frame(target - middle_now, bend) @ self.roll[lower])
        end_now = world(self.armature, end).translation
        set_world(self.armature, end, end_now, end_rotation)
        return stretch

    def set_fingers(self, side, curls):
        """Each finger's curl (by its name: thumb, index...): 0 the rest pose's flat hand, 1 Idle's loose fist"""
        for name, (loc, axis, angle) in self.fist.items():
            if not name.endswith("_" + side):
                continue
            c = curls[name.split("_")[0]]
            self.armature.pose.bones[name].matrix_basis = Matrix.Translation(loc) @ Quaternion(axis, angle * c).to_matrix().to_4x4()
        update()


# ---------------------------------------------------------------------------------------------------------------------
# The skinned mesh: its vertices in armature space each frame, each vertex's bone (the one weighted most)

class Skin:
    def __init__(self):
        self.object = bpy.data.objects["Mannequin"]
        groups = {g.index: g.name for g in self.object.vertex_groups}
        self.bone = []
        for v in self.object.data.vertices:
            part = max(v.groups, key=lambda g: g.weight, default=None)
            self.bone.append(groups.get(part.group, "?") if part else "?")
        self.bone = np.array(self.bone)
        self.matrix = np.array(self.object.matrix_world)

    def points(self):
        depsgraph = bpy.context.evaluated_depsgraph_get()
        evaluated = self.object.evaluated_get(depsgraph)
        mesh = evaluated.to_mesh()
        co = np.empty(len(mesh.vertices) * 3, dtype=np.float64)
        mesh.vertices.foreach_get("co", co)
        evaluated.to_mesh_clear()
        co = co.reshape(-1, 3)
        return co @ self.matrix[:3, :3].T + self.matrix[:3, 3]

    def mask(self, parts):
        return np.isin(self.bone, list(parts))


def deepest(points, boxes):
    """How far the points go into the boxes at the most (meters, 0 none), the box, the point's index"""
    worst, which, index = 0.0, "", -1
    for center, half, name in boxes:
        d = np.abs(points - np.array(center)) - np.array(half)
        inside = np.all(d < 0.0, axis=1)
        if not inside.any():
            continue
        depth = -d.max(axis=1)
        depth[~inside] = 0.0
        i = int(depth.argmax())
        if depth[i] > worst:
            worst, which, index = float(depth[i]), name, i
    return worst, which, index


# ---------------------------------------------------------------------------------------------------------------------
# The grips: a bar across the palm, as close as the palm comes without going into it, each finger curled until it
# touches. Measured once per bar (a rung, a rail) and side, in the hand's own space

def measure_grip(rig, skin, side, half_normal, half_along):
    armature = rig.armature
    set_pose(armature, rig.standing)
    (across, normal, along), handed, knuckles = rig.hand_axes[side]
    flat = {f: 0.0 for f in FINGERS}
    rig.set_fingers(side, flat)
    hand = world(armature, f"hand_{side}")
    inverse = hand.inverted()
    hand_parts = {n for n in armature.pose.bones.keys() if n.endswith("_" + side) and n.split("_")[0] in FINGERS + ("hand",)}
    mask = skin.mask(hand_parts)

    def bar_box(offset):
        # In the bone's space: the bar's middle at GRIP_ALONG of the knuckles' distance along, offset out of the palm
        center = along * (GRIP_ALONG * knuckles) + normal * offset
        return center

    inv = np.array(inverse)

    def into_bar(offset, points):
        local = points @ inv[:3, :3].T + inv[:3, 3]
        c = bar_box(offset)
        rel = local - np.array(c)
        axes = np.array([list(across), list(normal), list(along)])
        coords = rel @ axes.T  # across, normal, along
        d = np.abs(coords) - np.array([0.07, half_normal, half_along])
        inside = np.all(d < 0.0, axis=1)
        return float((-d.max(axis=1))[inside].max()) if inside.any() else 0.0

    # The palm's place: the hand and the fingers' first bones (the thumb, flat in the rest pose, stands out of the palm:
    # it wraps on its own afterwards)
    palm = skin.mask({n for n in hand_parts if n.startswith("hand_") or (n.split("_")[0] != "thumb" and "_01_" in n)})
    points = skin.points()[palm]
    offset = 0.0
    while into_bar(offset, points) > 0.0 and offset < 0.08:
        offset += 0.001
    curls = dict(flat)
    for finger in FINGERS:
        parts = {n for n in hand_parts if n.split("_")[0] == finger}
        finger_mask = skin.mask(parts)
        # From flat, curled until it would go into the bar: the last clean curl (a finger already in the bar flat, the
        # thumb across it: the curl that goes into it least)
        steps = [0.05 * i for i in range(int(FINGER_MAX / 0.05) + 1)]
        depths = []
        for c in steps:
            trial = dict(curls)
            trial[finger] = c
            rig.set_fingers(side, trial)
            depths.append(into_bar(offset, skin.points()[finger_mask]))
        clean = [i for i, d in enumerate(depths) if d <= 0.0]
        if clean:
            i = clean[0]
            while i + 1 < len(steps) and depths[i + 1] <= 0.0:
                i += 1
        else:
            i = min(range(len(steps)), key=lambda k: depths[k])
        curls[finger] = steps[i]
        rig.set_fingers(side, curls)
    set_pose(armature, rig.standing)
    grip = bar_box(offset)
    print(f"grip {side} bar {half_normal * 200:.1f} x {half_along * 200:.1f} cm: palm {offset * 100:.1f} cm off the bar's middle, "
          f"curls " + ", ".join(f"{f} {curls[f]:.2f}" for f in FINGERS))
    return grip, curls


def hand_rotation(rig, side, along_w, normal_w):
    """The hand bone's rotation (armature space) that puts its along and palm normal so"""
    (across, normal, along), handed, _ = rig.hand_axes[side]
    along_w = along_w.normalized()
    normal_w = (normal_w - along_w * normal_w.dot(along_w)).normalized()
    across_w = normal_w.cross(along_w) * handed
    target = frame_from(across_w, normal_w, along_w)
    local = frame_from(across, normal, along)
    return (target @ local.transposed()).to_quaternion()


# ---------------------------------------------------------------------------------------------------------------------
# Limb paths: a hand or a foot holds a bar (or the landing) and moves to the next one

class Move:
    def __init__(self, t0, t1, a, b, via=None, pull=PULL_BACK, early=0.8):
        self.t0, self.t1, self.a, self.b, self.via, self.pull, self.early = t0, t1, a, b, via, pull, early


class Limb:
    """A list of holds: (place, kind) where kind is 'rung', 'rail', 'floor' or 'free' (a hand let go: Idle's), and the
    moves between them in time"""

    def __init__(self, start, moves):
        self.start = start
        self.moves = moves  # Move with a, b = (place Vector in ladder space, kind)

    def at(self, t):
        """(place, kind, the move's eased progress 0..1 or None holding, the move or None)"""
        hold = self.start
        for m in self.moves:
            if t < m.t0:
                return hold[0], hold[1], None, None
            if t <= m.t1:
                w = (t - m.t0) / (m.t1 - m.t0)
                e = minimum_jerk(w)
                if m.via is not None:
                    # Through a point on the way (the step over the wall): a curve that passes it halfway
                    c = 2.0 * m.via - 0.5 * (m.a[0] + m.b[0])
                    p = (1.0 - e) ** 2 * m.a[0] + 2.0 * (1.0 - e) * e * c + e * e * m.b[0]
                else:
                    # Up (or down) to the bar's height first, then in onto it: arriving low, the toes swept under the rung
                    p = m.a[0].lerp(m.b[0], e) + Vector((0.0, m.pull * math.sin(math.pi * w), 0.0))
                    p.z = lerp(m.a[0].z, m.b[0].z, minimum_jerk(w / m.early))
                return p, (m.a[1], m.b[1]), e, m
            hold = m.b
        return hold[0], hold[1], None, None


def main():
    preview = args()
    armature = load_library()
    rig = Rig(armature)
    skin = Skin()
    S = rig.S

    # The sole under the ball of the foot, standing
    set_pose(armature, rig.standing)
    points = skin.points()
    sole = {}
    for side in "lr":
        foot = skin.mask({f"foot_{side}", f"ball_{side}"})
        sole[side] = S[f"ball_{side}"].translation.z - points[foot][:, 2].min()
    print(f"the ball of the foot over the sole: {sole['l'] * 100:.1f} cm")

    grips = {(side, "rung"): measure_grip(rig, skin, side, RUNG_HALF, RUNG_HALF) for side in "lr"}
    # A rail held from inside the ladder (the step out at the top): the palm toward the rail, the fingers forward round it
    grips.update({(side, "rail"): measure_grip(rig, skin, side, RAIL_HALF[0], RAIL_HALF[1]) for side in "lr"})

    # The pelvis's height climbing: the lowest ankle LEG_REACH of the leg's length from the hip
    pelvis_rest = S["pelvis"].translation
    hip_from_pelvis = S["thigh_l"].translation - pelvis_rest
    # The hips a thigh's length (the hip joint to the knee's) from the rungs' plane
    global PELVIS_BACK
    PELVIS_BACK = rig.length["thigh_l"] - D - hip_from_pelvis.y
    print(f"the hips {rig.length['thigh_l'] * 100:.1f} cm from the rungs' plane (a thigh's length): the pelvis {PELVIS_BACK * 100:.1f} cm behind the origin")
    # (the left foot's lowest as its move starts)
    lift = FOOT_MOVES[0][0]
    lowest_ball = Vector((FOOT_X, -D + FOOT_BACK, -lift * CYCLE + RUNG_HALF + sole["l"]))
    lowest_ankle = lowest_ball - rig.foot_to_ball["l"]
    leg = rig.length["thigh_l"] + rig.length["calf_l"]
    lo, hi = 0.3, 1.2
    for _ in range(40):
        mid = 0.5 * (lo + hi)
        hip = Vector((0.0, PELVIS_BACK + body_motion(lift)[0].y, mid)) + hip_from_pelvis
        if (hip - lowest_ankle).length > LEG_REACH * leg:
            hi = mid
        else:
            lo = mid
    pelvis_height = lo
    print(f"climbing: the pelvis {pelvis_height:.3f} m over the origin (standing {pelvis_rest.z:.3f}), the origin {U_CLIMB:.2f} m from the wall")

    def ball_on(place, kind, side):
        """The ball of the foot's place for a hold: on a rung's top (out from its middle), on the floor"""
        if kind == "rung":
            return place + Vector((0.0, FOOT_BACK, RUNG_HALF + sole[side]))
        return place + Vector((0.0, 0.0, sole[side]))

    # ---- The pose of one moment: everything in ladder space (x the character's left, y out from the wall, z up),
    # turned into the rig's space by the origin's place
    def pose(origin, pelvis_place, pelvis_turn, chest, head, feet, hands, boxes=(), chest_turn=None, head_turn=None, hang_in=1.0, knees_out=0.0, grip_from=None):
        """feet: side -> (ball's place, foot weight); hands: side -> (grip place, kind or (from, to), progress, free target);
        chest_turn, head_turn: more turns in ladder space over the leans (body_motion's); hang_in: a let-go hand's hang
        this much of Idle's out from the middle (passing between the rails); knees_out: the knees' bend sideways;
        grip_from: side -> a place (ladder space) the rung grips are turned from instead of the shoulder's now"""
        set_pose(armature, rig.standing)
        to_rig = lambda p: p - origin
        hang_at = lambda free: to_rig(pelvis_place) + Vector((free[0].x * hang_in, free[0].y, free[0].z))
        set_world(armature, "pelvis", to_rig(pelvis_place), pelvis_turn)
        lean_chain(armature, SPINE, (chest_turn or Quaternion()) @ tilt(chest) @ S["spine_03"].to_quaternion(), "spine_03")
        lean_chain(armature, HEAD, (head_turn or Quaternion()) @ tilt(head) @ S["Head"].to_quaternion(), "Head")
        stretch = {}
        for side, ball in feet.items():
            sx = SIDE_X[side]
            target = to_rig(ball) - rig.foot_to_ball[side]
            hip = world(armature, f"thigh_{side}").translation
            stretch[f"leg_{side}"] = rig.place_limb(f"thigh_{side}", f"calf_{side}", f"foot_{side}", hip, target,
                                                    Vector((knees_out * sx, -1.0, 0.6)), S[f"foot_{side}"].to_quaternion())
        for side, (place, kind, progress, move, free) in hands.items():
            sx = SIDE_X[side]
            shoulder = world(armature, f"upperarm_{side}").translation
            idle_curls = {f: 1.0 for f in FINGERS}

            def grip_of(k, at):
                """The hand on a bar at a place (ladder space): its wrist (rig space), turn and fingers"""
                bar = to_rig(at)
                center, curls = grips[(side, k)]
                if k == "rail":
                    # The rail upright in the palm, the fingers forward round its outside, the palm out toward it
                    rotation = hand_rotation(rig, side, Vector((0.0, -1.0, -0.2)), Vector((sx, 0.0, 0.0)))
                    return bar - rotation.to_matrix() @ center, rotation, curls
                # Fingers up and over the rung, the palm toward the ladder
                reference = to_rig(grip_from[side]) if grip_from else shoulder
                # (a rung under the shoulder: the fingers still up the ladder, at most about 30 degrees off upright: the
                # grip was measured so, turned further the square bar's corners went into the palm)
                d = (bar - reference).normalized()
                along = Vector((d.x, d.y, max(d.z + 0.6, 1.6 * abs(d.y))))
                normal = Vector((0.0, -1.0, 0.0))
                rotation = hand_rotation(rig, side, along, normal)
                return bar - rotation.to_matrix() @ center, rotation, curls

            if progress is None:
                if kind == "free":
                    wrist, rotation, curls = hang_at(free), free[1], idle_curls
                else:
                    wrist, rotation, curls = grip_of(kind, place)
            else:
                k0, k1 = kind
                if k0 != "free" and k1 != "free":
                    # Bar to bar: the hand's grip follows the path (pulled back off the ladder), turned from one grip's
                    # way to the other's; the fingers open as it leaves and close again as it arrives
                    _, r0, c0 = grip_of(k0, move.a[0])
                    _, r1, c1 = grip_of(k1, move.b[0])
                    if r0.dot(r1) < 0.0:
                        r1 = -r1
                    rotation = r0.slerp(r1, progress)
                    center = grips[(side, k0)][0].lerp(grips[(side, k1)][0], progress)
                    wrist = to_rig(place) - rotation.to_matrix() @ center
                    opened = min(1.0, progress / 0.25, (1.0 - progress) / 0.25)
                    curls = {f: lerp(lerp(c0[f], c1[f], progress), FINGERS_OPEN, opened) for f in FINGERS}
                else:
                    # Letting go (or taking hold): from the grip to Idle's hang (free: from the pelvis), the
                    # fingers from the grip to Idle's
                    w0, r0, c0 = grip_of(k0, move.a[0]) if k0 != "free" else (hang_at(free), free[1], idle_curls)
                    w1, r1, c1 = grip_of(k1, move.b[0]) if k1 != "free" else (hang_at(free), free[1], idle_curls)
                    if r0.dot(r1) < 0.0:
                        r1 = -r1
                    rotation = r0.slerp(r1, progress)
                    # Back off the rung first (between the rails), then to the hang
                    bar = move.a[0] if k0 != "free" else move.b[0]
                    via = to_rig(Vector((sx * HAND_X, STANDOFF + 0.16, bar.z)))
                    c = 2.0 * via - 0.5 * (w0 + w1)
                    # The fingers open before the hand moves (letting go; taking hold, the reverse: they close last)
                    letting_go = k1 == "free"
                    held = 1.0 - progress if not letting_go else progress
                    opened = smooth(held / 0.2)
                    w = smooth((held - 0.15) / 0.85)
                    w = w if letting_go else 1.0 - w
                    wrist = (1.0 - w) ** 2 * w0 + 2.0 * (1.0 - w) * w * c + w * w * w1
                    rotation = r0.slerp(r1, w)  # (turning on the spot, the open hand swung into the rail)
                    grip_curls, hang = (c0, c1) if letting_go else (c1, c0)
                    curls = {f: lerp(lerp(grip_curls[f], FINGERS_OPEN, opened), hang[f], smooth((held - 0.3) / 0.7)) for f in FINGERS}
            # The elbows down, a little out (letting go, in: the body passes between the rails; the body close to the
            # ladder, elbows far out went into the rails)
            letting = kind == "free" or (progress is not None and "free" in kind)
            elbow = Vector((0.1 * sx, 0.6, -1.0)) if letting else Vector((0.35 * sx, 1.0, -0.8))
            reach = rig.place_limb(f"upperarm_{side}", f"lowerarm_{side}", f"hand_{side}", shoulder, wrist, elbow, rotation)
            # (only while it holds a bar or goes from one to the next: a hand let go may trail behind the body)
            if kind != "free" and (progress is None or "free" not in kind):
                stretch[f"arm_{side}"] = reach
            rig.set_fingers(side, curls)
            if boxes:
                relax_fingers(side, curls, boxes)
        return basis_of(armature), stretch

    hand_masks = {side: skin.mask({n for n in armature.pose.bones.keys() if n.endswith("_" + side) and n.split("_")[0] in FINGERS + ("hand",)})
                  for side in "lr"}
    finger_masks = {(side, finger): skin.mask({n for n in armature.pose.bones.keys() if n.endswith("_" + side) and n.split("_")[0] == finger})
                    for side in "lr" for finger in FINGERS}

    def relax_fingers(side, curls, boxes):
        """A finger that goes into a bar in this very frame (the grips were measured on square bars in the hand's own
        space; the bars here are the ladder's, turned as they are): the nearest curl that doesn't. The thumb last (each
        finger's curl sets the whole hand's: a thumb turned away first would be undone)"""
        for finger in FINGERS[1:] + FINGERS[:1]:
            mask = finger_masks[(side, finger)]
            if deepest(skin.points()[mask], boxes)[0] <= TOLERANCE * 0.5:
                continue
            base = curls[finger]
            for step in range(1, 37):
                found = False
                for c in (base - 0.05 * step, base + 0.05 * step):
                    if not 0.0 <= c <= FINGER_MAX:
                        continue
                    trial = dict(curls)
                    trial[finger] = c
                    rig.set_fingers(side, trial)
                    if deepest(skin.points()[mask], boxes)[0] <= TOLERANCE * 0.5:
                        curls[finger] = c
                        found = True
                        break
                if found:
                    break
            rig.set_fingers(side, curls)
            if finger == "thumb" and deepest(skin.points()[mask], boxes)[0] > TOLERANCE * 0.5:
                swing_thumb(side, mask, boxes)

    def swing_thumb(side, mask, boxes):
        """A thumb no curl takes out of the bar: turned at its root away from it, the least turn that does (about the
        hand's own axes, either way)"""
        hand = world(armature, f"hand_{side}").to_3x3()
        (across, normal, along), _, _ = rig.hand_axes[side]
        start = armature.pose.bones[f"thumb_01_{side}"].matrix_basis.copy()
        for degrees in range(5, 65, 5):
            for axis in (across, normal, along):
                for sign in (1.0, -1.0):
                    armature.pose.bones[f"thumb_01_{side}"].matrix_basis = start
                    update()
                    turn_world(armature, f"thumb_01_{side}", Quaternion(hand @ axis, math.radians(sign * degrees)))
                    if deepest(skin.points()[mask], boxes)[0] <= TOLERANCE * 0.5:
                        return
        armature.pose.bones[f"thumb_01_{side}"].matrix_basis = start
        update()

    # ---- Climb_Loop: phase p of a cycle, the origin at height p CYCLE (rungs at k RUNG)
    def rung(x, z):
        return Vector((x, STANDOFF, z))

    def steps(x, start, moves, climb, pull=PULL_BACK, early=0.8):
        """A limb from the rung at start up climb each move (early: of the move, when it is up at its rung's height: a
        foot's toes clear of the rung, a hand rising evenly, 1, not ahead of the body)"""
        return Limb((rung(x, start), "rung"), [Move(*m, (rung(x, start + i * climb), "rung"), (rung(x, start + (i + 1) * climb), "rung"), pull=pull, early=early)
                                              for i, m in enumerate(moves)])

    loop_limbs = {
        ("foot", "l"): steps(FOOT_X, 0.0, (FOOT_MOVES[0],), CYCLE, FOOT_PULL),
        ("foot", "r"): steps(-FOOT_X, FOOT_GAP, (FOOT_MOVES[1],), CYCLE, FOOT_PULL),
        ("hand", "r"): steps(-HAND_X, HANDS_ABOVE, (HAND_MOVES[0],), CYCLE, early=1.0),
        ("hand", "l"): steps(HAND_X, HANDS_ABOVE + HAND_GAP, (HAND_MOVES[1],), CYCLE, early=1.0),
    }
    climb_pelvis_turn = tilt(PELVIS_LEAN) @ S["pelvis"].to_quaternion()

    def limbs_at(limbs, t):
        feet, hands = {}, {}
        for (kind, side), limb in limbs.items():
            place, hold, e, move = limb.at(t)
            if kind == "foot":
                if e is None:
                    feet[side] = ball_on(place, hold, side)
                else:
                    a, b = ball_on(Vector(), hold[0], side), ball_on(Vector(), hold[1], side)
                    feet[side] = place + a.lerp(b, e)
            else:
                hands[side] = (place, hold, e, move, getattr(limb, "free", None))
        return feet, hands

    # (keyed twice as densely as the clips' frame rate: the moves are quick, about six frames each; the game pins the
    # loop's time to the height climbed, so its length in seconds is no matter)
    loop_frames = 2 * round(PERIOD * FPS)
    loop_poses, loop_stretch = [], []
    loop_boxes = []
    for f in range(loop_frames):
        p = f / loop_frames
        origin = Vector((0.0, U_CLIMB, p * CYCLE))
        feet, hands = limbs_at(loop_limbs, p)
        boxes = [((0.0, STANDOFF - U_CLIMB, k * RUNG - p * CYCLE), (RAIL_X - RAIL_HALF[0], RUNG_HALF, RUNG_HALF), f"rung {k}") for k in range(-4, 12)]
        boxes += [((sx * RAIL_X, STANDOFF - U_CLIMB, 1.0), (RAIL_HALF[0], RAIL_HALF[1], 4.0), "rail") for sx in (1.0, -1.0)]
        boxes.append(((0.0, -U_CLIMB - 1.0, 0.0), (4.0, 1.0, 6.0), "wall"))
        offset, pelvis_turn, chest_turn, chest_more, head_turn, head_more = body_motion(p)
        # (the grips turned from where the shoulders are without the body's motion: turned with the swaying shoulder, a
        # held hand rolled on its rung and went into it)
        grip_from = {side: origin + rel for side, rel in still_shoulders.items()} if f else None
        basis, stretch = pose(origin, origin + Vector((0.0, PELVIS_BACK, pelvis_height)) + offset, pelvis_turn @ climb_pelvis_turn,
                              CHEST_LEAN + chest_more, HEAD_LEAN + head_more, feet, hands, boxes, chest_turn, head_turn,
                              grip_from=grip_from)
        if not f:
            still_shoulders = {side: world(armature, f"upperarm_{side}").translation.copy() for side in "lr"}  # (p 0: no motion)
        loop_poses.append(basis)
        loop_stretch.append(stretch)
        loop_boxes.append(boxes)

    # ---- Climb_Top: the step out at the top, as in GTA V (the user's frame, 2026-11-29): from the loop's cycle start
    # TOP_START under the top (a ladder's height a whole number of cycles), heights from the top. Times in seconds: the
    # climb goes on, the right hand onto the right rail just over the top with the left foot's step, the left hand onto
    # the left rail with the right foot's; the left foot onto the top rung; the right foot up onto the wall's top, the
    # body pushing down on the rails at its hips; the left foot onto the roof past the wall, the hands letting go as
    # the body passes between the rails; a step each to standing in Idle_Loop's first frame
    def top_rung(x, z):
        return Vector((x, STANDOFF, z))

    def rail(sx, z):
        return Vector((sx * RAIL_X, STANDOFF, z))

    z0 = -TOP_START
    P = PERIOD
    final_origin = Vector((0.0, U_END, 0.0))
    idle_floor = {}
    for side in "lr":
        ball = S[f"ball_{side}"].translation + final_origin
        idle_floor[side] = Vector((ball.x, ball.y, 0.0))
    half = lambda which, k: (k * P + FOOT_MOVES[which][0] * P, k * P + FOOT_MOVES[which][1] * P)  # (the loop's moves' times)
    coping = Vector((-FOOT_X, COPING, 0.0))
    roof = Vector((FOOT_X, ROOF_STEP, 0.0))
    lf = Limb((top_rung(FOOT_X, z0), "rung"), [
        Move(*half(0, 0), (top_rung(FOOT_X, z0), "rung"), (top_rung(FOOT_X, z0 + CYCLE), "rung"), pull=FOOT_PULL),
        Move(1.36, 1.95, (top_rung(FOOT_X, z0 + CYCLE), "rung"), (top_rung(FOOT_X, -RUNG), "rung"), pull=FOOT_PULL + 0.08, early=0.6),
        Move(2.80, 3.30, (top_rung(FOOT_X, -RUNG), "rung"), (roof, "floor"), via=Vector((FOOT_X, 0.0, 0.2))),
        Move(3.55, 3.90, (roof, "floor"), (idle_floor["l"], "floor"), via=None),
    ])
    rf = Limb((top_rung(-FOOT_X, z0 + FOOT_GAP), "rung"), [
        Move(*half(1, 0), (top_rung(-FOOT_X, z0 + FOOT_GAP), "rung"), (top_rung(-FOOT_X, z0 + FOOT_GAP + CYCLE), "rung"), pull=FOOT_PULL),
        Move(1.98, 2.60, (top_rung(-FOOT_X, z0 + FOOT_GAP + CYCLE), "rung"), (coping, "floor"), via=Vector((-FOOT_X, 0.30, 0.12))),
        Move(3.25, 3.70, (coping, "floor"), (idle_floor["r"], "floor"), via=None),
    ])
    # (the hands onto the rails half a meter over the top: reached up to from the climb, pushed down on at the hips in the
    # step onto the wall's top)
    rh = Limb((top_rung(-HAND_X, z0 + HANDS_ABOVE), "rung"), [
        Move(*half(0, 0), (top_rung(-HAND_X, z0 + HANDS_ABOVE), "rung"), (top_rung(-HAND_X, -2 * RUNG), "rung"), early=1.0),
        Move(1.05, 1.45, (top_rung(-HAND_X, -2 * RUNG), "rung"), (rail(-1.0, 0.15), "rail"), via=Vector((-0.24, STANDOFF + 0.14, -0.2))),
        Move(2.02, 2.32, (rail(-1.0, 0.15), "rail"), (rail(-1.0, 0.55), "rail"), via=Vector((-0.22, STANDOFF + 0.14, 0.35))),
        Move(2.65, 3.15, (rail(-1.0, 0.55), "rail"), (Vector(), "free")),
    ])
    lh = Limb((top_rung(HAND_X, z0 + HANDS_ABOVE + HAND_GAP), "rung"), [
        Move(*half(1, 0), (top_rung(HAND_X, z0 + HANDS_ABOVE + HAND_GAP), "rung"), (rail(1.0, 0.15), "rail"), via=Vector((0.24, STANDOFF + 0.14, -0.3))),
        Move(1.70, 2.00, (rail(1.0, 0.15), "rail"), (rail(1.0, 0.55), "rail"), via=Vector((0.22, STANDOFF + 0.14, 0.35))),
        Move(2.71, 3.21, (rail(1.0, 0.55), "rail"), (Vector(), "free")),
    ])
    # (let go: Idle's hang from the pelvis: the origin lags behind the body)
    rh.free = (S["hand_r"].translation - S["pelvis"].translation, S["hand_r"].to_quaternion())
    lh.free = (S["hand_l"].translation - S["pelvis"].translation, S["hand_l"].to_quaternion())
    top_limbs = {("foot", "l"): lf, ("foot", "r"): rf, ("hand", "r"): rh, ("hand", "l"): lh}

    # The pelvis (out from the wall, height), its forward lean over Idle's, the chest's and the head's: the loop's for
    # the first cycle (its motion too), then through these keys
    climb_rel = Vector((0.0, PELVIS_BACK, pelvis_height))
    end_pelvis = S["pelvis"].translation + final_origin
    after = Vector((0.0, U_CLIMB, z0 + CYCLE)) + climb_rel
    body_keys = [
        (P, after.y, after.z, PELVIS_LEAN, CHEST_LEAN, HEAD_LEAN),
        (STEP_ON, after.y - 0.03, z0 + SPEED * STEP_ON + pelvis_height, 6.0, 14.0, -10.0),   # the left foot on the top rung
        (2.80, 0.24, 0.55, 12.0, 18.0, 0.0),       # the right foot on the wall's top, pushing down on the rails
        (3.35, -0.20, 0.80, 6.0, 8.0, 4.0),        # over the wall, the left foot onto the roof
        (TOP_SECONDS, end_pelvis.y, end_pelvis.z, 0.0, 0.0, 0.0),
    ]

    top_frames = round(TOP_SECONDS * FPS)
    top_poses, top_stretch, top_boxes = [], [], []
    grip_from = None  # (the rung grips turned as at the start)
    for f in range(top_frames + 1):
        t = f / FPS
        u, z = exit_origin(t)
        origin = Vector((0.0, u, z))
        if t <= P:
            # The loop's cycle: its pelvis, its leans and its motion
            offset, motion_pelvis, chest_turn, chest_more, head_turn, head_more = body_motion(t / P)
            pelvis_place = origin + climb_rel + offset
            pelvis_turn = motion_pelvis @ tilt(PELVIS_LEAN) @ S["pelvis"].to_quaternion()
            chest, head = CHEST_LEAN + chest_more, HEAD_LEAN + head_more
        else:
            y, h, lean, chest, head = hermite(body_keys, t)
            pelvis_place = Vector((0.0, y, h))
            pelvis_turn = tilt(lean) @ S["pelvis"].to_quaternion()
            chest_turn = head_turn = None
        feet, hands = limbs_at(top_limbs, t)
        to_rig = lambda p: tuple(p[i] - origin[i] for i in range(3))
        boxes = [(to_rig((0.0, STANDOFF, -k * RUNG)), (RAIL_X - RAIL_HALF[0], RUNG_HALF, RUNG_HALF), f"rung -{k}") for k in range(1, 12)]
        boxes += [(to_rig(center), halves, name) for center, halves, name in rail_boxes()]
        boxes.append((to_rig((0.0, -5.0, -5.0)), (10.0, 5.0, 5.0), "wall and roof"))
        boxes += [(to_rig((sx * (GAP * 0.5 + 2.0), -WALL * 0.5, 0.5)), (2.0, WALL * 0.5, 0.5), "parapet") for sx in (1.0, -1.0)]
        # (the hands let go hang in close while the body passes between the rails)
        basis, stretch = pose(origin, pelvis_place, pelvis_turn, chest, head, feet, hands, boxes, chest_turn, head_turn,
                              hang_in=lerp(0.7, 1.0, smooth((t - 3.45) / 0.4)), grip_from=grip_from,
                              knees_out=0.25 * math.sin(math.pi * min(1.0, max(0.0, (t - 1.45) / 0.5)))
                              - 0.15 * smooth((t - 1.95) / 0.2) * (1.0 - smooth((t - 2.7) / 0.3)))  # (the step onto the wall's top: the knee a little in, clear of the rail)
        if grip_from is None:
            grip_from = {side: world(armature, f"upperarm_{side}").translation + origin for side in "lr"}
        top_poses.append(basis)
        top_stretch.append(stretch)
        top_boxes.append(boxes)
    # The start is the loop's cycle start, the end Idle_Loop's first frame exactly
    top_poses[-1] = dict(rig.standing)

    # ---- Climb_On: from standing at the ladder's foot (Idle_Loop's first frame, the origin ClimbOut from the wall) to the
    # loop halfway through its cycle a rung up (the feet on the first and the third rung, the left hand on the fifth, the
    # right on the seventh): the left hand onto its rung, the right foot onto the first (the user, 2026-11-29), the right
    # hand up, the left foot onto the third. Backward, stepping off at the foot
    stand = Vector((0.0, U_CLIMB, 0.0))
    on_floor = {}
    for side in "lr":
        ball = S[f"ball_{side}"].translation + stand
        on_floor[side] = Vector((ball.x, ball.y, 0.0))
    on_limbs = {
        ("hand", "l"): Limb((Vector(), "free"), [Move(0.05, 0.55, (Vector(), "free"), (rung(HAND_X, 5 * RUNG), "rung"))]),
        ("foot", "r"): Limb((on_floor["r"], "floor"), [Move(0.20, 0.65, (on_floor["r"], "floor"), (rung(-FOOT_X, RUNG), "rung"), pull=FOOT_PULL)]),
        ("hand", "r"): Limb((Vector(), "free"), [Move(0.95, 1.58, (Vector(), "free"), (rung(-HAND_X, 7 * RUNG), "rung"))]),
        ("foot", "l"): Limb((on_floor["l"], "floor"), [Move(0.75, 1.42, (on_floor["l"], "floor"), (rung(FOOT_X, 3 * RUNG), "rung"), pull=FOOT_PULL)]),
    }
    on_limbs[("hand", "l")].free = (S["hand_l"].translation - S["pelvis"].translation, S["hand_l"].to_quaternion())
    on_limbs[("hand", "r")].free = (S["hand_r"].translation - S["pelvis"].translation, S["hand_r"].to_quaternion())
    # The loop's pose there (halfway through its cycle: none of its motion), the pelvis rising to it
    on_end_pelvis = Vector((0.0, U_CLIMB, RUNG)) + Vector((0.0, PELVIS_BACK, pelvis_height))
    on_start_pelvis = S["pelvis"].translation + stand
    on_keys = [
        (0.00, on_start_pelvis.y, on_start_pelvis.z, 0.0, 0.0, 0.0),
        (0.70, lerp(on_start_pelvis.y, on_end_pelvis.y, 0.6), on_start_pelvis.z - 0.03, 3.0, 6.0, -10.0),  # the right foot up
        (ON_SECONDS, on_end_pelvis.y, on_end_pelvis.z, PELVIS_LEAN, CHEST_LEAN, HEAD_LEAN),
    ]
    on_frames = round(ON_SECONDS * FPS)
    on_poses, on_stretch, on_boxes = [], [], []
    for f in range(on_frames + 1):
        t = f / FPS
        u, z = on_origin(t)
        origin = Vector((0.0, u, z))
        y, h, lean, chest, head = hermite(on_keys, t)
        feet, hands = limbs_at(on_limbs, t)
        to_rig = lambda p: tuple(p[i] - origin[i] for i in range(3))
        boxes = [(to_rig((0.0, STANDOFF, k * RUNG)), (RAIL_X - RAIL_HALF[0], RUNG_HALF, RUNG_HALF), f"rung {k}") for k in range(1, 12)]
        boxes += [(to_rig((sx * RAIL_X, STANDOFF, 2.0)), (RAIL_HALF[0], RAIL_HALF[1], 2.0), "rail") for sx in (1.0, -1.0)]
        boxes.append((to_rig((0.0, -1.0, 2.0)), (4.0, 1.0, 2.0), "wall"))
        boxes.append((to_rig((0.0, 0.0, -1.0)), (4.0, 4.0, 1.0), "ground"))
        basis, stretch = pose(origin, Vector((0.0, y, h)), tilt(lean) @ S["pelvis"].to_quaternion(), chest, head, feet, hands, boxes,
                              hang_in=1.0)
        on_poses.append(basis)
        on_stretch.append(stretch)
        on_boxes.append(boxes)
    # The start is Idle_Loop's first frame exactly
    on_poses[0] = dict(rig.standing)

    # ---- The checks: nothing through the ladder, the wall, the roof
    problems = []
    for clip, poses, boxes_each in ((LOOP, loop_poses, loop_boxes), (TOP, top_poses, top_boxes), (ON, on_poses, on_boxes)):
        worst = (0.0, -1, "", "")
        for f, (basis, boxes) in enumerate(zip(poses, boxes_each)):
            set_pose(armature, basis)
            depth, box, index = deepest(skin.points(), boxes)
            if depth > worst[0]:
                worst = (depth, f, box, skin.bone[index])
        print(f"{clip}: deepest into the ladder, wall or roof: {worst[0] * 100:.1f} cm (frame {worst[1]}, {worst[3]} into the {worst[2]})")
        if worst[0] > TOLERANCE:
            problems.append(f"{clip}: frame {worst[1]}: {worst[3]} goes {worst[0] * 100:.1f} cm into the {worst[2]}")
    for clip, stretches in ((LOOP, loop_stretch), (TOP, top_stretch), (ON, on_stretch)):
        most = {}
        for f, s in enumerate(stretches):
            for limb, v in s.items():
                if v > most.get(limb, (0.0, 0))[0]:
                    most[limb] = (v, f)
        print(f"{clip}: the limbs' reach at the most (of their length): " + ", ".join(f"{k} {v:.2f} (frame {f})" for k, (v, f) in sorted(most.items())))
        for limb, (v, f) in most.items():
            if v > 1.0:
                problems.append(f"{clip}: frame {f}: the {limb} can't reach ({v:.2f} of its length)")

    # The knees behind the rungs' plane while climbing (between rungs they would pass the bars' line)
    nearest = (1.0, -1, "")
    for f, basis in enumerate(loop_poses):
        set_pose(armature, basis)
        for side in "lr":
            clearance = world(armature, f"calf_{side}").translation.y - (STANDOFF - U_CLIMB)
            if clearance < nearest[0]:
                nearest = (clearance, f, side)
    print(f"{LOOP}: the knees behind the rungs' plane at the least: {nearest[0] * 100:.1f} cm (frame {nearest[1]}, {nearest[2]})")
    if nearest[0] < KNEE_CLEAR:
        problems.append(f"{LOOP}: frame {nearest[1]}: the {nearest[2]} knee {nearest[0] * 100:.1f} cm behind the rungs (at least {KNEE_CLEAR * 100:.0f})")

    loop_action = bake(armature, LOOP, loop_poses + [loop_poses[0]])
    top_action = bake(armature, TOP, top_poses)
    on_action = bake(armature, ON, on_poses)
    if preview:
        render_preview(preview, armature, on_poses, ON, 1, lambda f: on_origin(f / FPS), 2)
        render_preview(preview, armature, loop_poses, LOOP, loop_frames, lambda f: (U_CLIMB, f / loop_frames * CYCLE), 1)
        render_preview(preview, armature, top_poses, TOP, None, lambda f: exit_origin(f / FPS), 2)
    if problems:
        raise SystemExit("; ".join(problems))
    for a in list(bpy.data.actions):
        if a not in (loop_action, top_action, on_action):
            bpy.data.actions.remove(a)
    for pb in armature.pose.bones:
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
    print(f"Wrote {OUTPUT}: {LOOP} ({loop_frames} frames, {PERIOD:.3f} s for {CYCLE} m), {TOP} ({top_frames} frames, "
          f"{top_frames / FPS:.3f} s from {TOP_START:.2f} m under the top), {ON} ({on_frames} frames, {ON_SECONDS} s)")
    print(f"For Ladder.cs: Rung {RUNG}, Cycle {CYCLE}, ClipSpeed {SPEED}, Standoff {STANDOFF}, ClimbOut {U_CLIMB:.3f}, "
          f"TopStart {TOP_START:.2f}, EndIn {U_END:.3f}, TopSeconds {top_frames / FPS:.4f}, StepOn {STEP_ON}, OnSeconds {ON_SECONDS}, OnRise {RUNG}, PhaseShift {PHASE_SHIFT}, StepStarts {FOOT_MOVES[0][0]}, {FOOT_MOVES[1][0]}")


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
    return action


def render_preview(folder, armature, poses, clip, loop_frames, origin_of, every):
    """Frames from the side, from behind and three quarters, with the ladder, the wall and the roof round the body"""
    os.makedirs(folder, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.render.resolution_x = 360
    scene.render.resolution_y = 480
    camera = bpy.data.objects.new("PreviewCamera", bpy.data.cameras.new("PreviewCamera"))
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 3.0
    scene.collection.objects.link(camera)
    scene.camera = camera

    def cube(name, center, half, color):
        bpy.ops.mesh.primitive_cube_add(size=2.0, location=center)
        o = bpy.context.active_object
        o.name = name
        o.scale = half
        material = bpy.data.materials.new(name)
        material.diffuse_color = color
        o.data.materials.append(material)
        return o

    views = {"side": ((-4.0, 0.0, 1.0), (math.radians(90), 0, math.radians(-90))),
             "hand": ((1.4, 0.9, 1.9), (math.radians(76), 0, math.radians(135))),
             "behind": ((0.0, 4.0, 1.0), (math.radians(90), 0, math.radians(180))),
             "quarter": ((-3.0, 3.0, 2.2), (math.radians(70), 0, math.radians(-135)))}
    for f, pose in enumerate(poses):
        if f % every and f != len(poses) - 1:
            continue
        u, z = origin_of(f)
        props = []
        # Rig space: y = out from the wall minus the origin's, z = height minus the origin's
        oy, oz = -u, -z
        if loop_frames is not None:
            for k in range(-4, 12):
                props.append(cube("rung", (0.0, STANDOFF + oy, k * RUNG + oz), (RAIL_X, RUNG_HALF, RUNG_HALF), (0.8, 0.5, 0.1, 1)))
            for sx in (1, -1):
                props.append(cube("rail", (sx * RAIL_X, STANDOFF + oy, 1.0 + oz), (RAIL_HALF[0], RAIL_HALF[1], 4.0), (0.8, 0.5, 0.1, 1)))
            props.append(cube("wall", (0.0, -1.0 + oy, oz), (2.0, 1.0, 4.0), (0.6, 0.6, 0.65, 1)))
        else:
            for k in range(1, 12):
                props.append(cube("rung", (0.0, STANDOFF + oy, -k * RUNG + oz), (RAIL_X, RUNG_HALF, RUNG_HALF), (0.8, 0.5, 0.1, 1)))
            for sx in (1, -1):
                props.append(cube("parapet", (sx * (GAP * 0.5 + 0.6), -WALL * 0.5 + oy, 0.5 + oz), (0.6, WALL * 0.5, 0.5), (0.6, 0.6, 0.65, 1)))
            for (x, y, h), halves, _ in rail_boxes():
                props.append(cube("rail", (x, y + oy, h + oz), halves, (0.8, 0.5, 0.1, 1)))
            props.append(cube("wall", (0.0, -1.5 + oy, -2.0 + oz), (2.0, 1.5, 2.0), (0.6, 0.6, 0.65, 1)))
        set_pose(armature, pose)
        for view, (location, rotation) in views.items():
            camera.location = location
            camera.rotation_euler = rotation
            camera.data.ortho_scale = 0.6 if view == "hand" else 3.0
            scene.render.filepath = os.path.join(folder, f"{clip}_{view}_{f:03d}.png")
            bpy.ops.render.render(write_still=True)
        for o in props:
            bpy.data.objects.remove(o)
    bpy.data.objects.remove(camera)


main()
