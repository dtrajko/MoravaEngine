# Builds a level's greybox models from a data file, in Blender without its window (the shooter's plan,
# docs/games/Shooter_Plan.html, Phase 0.3: the level builder, version 1).
#
#   & "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
#       --python Tools/LevelBuilder/build_level.py -- Projects/Outpost/Levels/Greybox.level.json
#
# The data file is the source: change it and run the script again (Tools/LevelBuilder/README.md describes it). It
# writes, for a level <Level>:
#   <ModelsDirectory>/<Level>/Level_<Level>_<Building>_F<n>.gltf   a building's floor n: its slab, its walls, its stairs up
#   <ModelsDirectory>/<Level>/Level_<Level>_<Building>_Roof.gltf   the roof (a model of its own: hidden to look inside)
#   <ModelsDirectory>/<Level>/Level_<Level>_Ground.gltf            the ground around the buildings
#   <ModelsDirectory>/<Level>/Level_<Level>_<Catwalk>.gltf         a catwalk between buildings (its deck, steps, railings)
#   <ModelsDirectory>/Textures/Greybox_<Material>.png              the greybox materials' grid (1 m), shared by levels
# and puts them in the scene named by the data (Scene): one entity per model under an entity named Level_<Level>, each
# with a TriangleMesh collider (the greybox's surfaces are its colliders). The scene's other entities are kept; the
# level's entities (IDs from LEVEL_IDS) are replaced on each run.

import json
import math
import os
import re
import sys

import bmesh
import bpy
import numpy as np

LEVEL_IDS = 60000          # the level's entities in the scene: 60000 and up (one level per scene in version 1)
LEVEL_IDS_END = 69999
DOOR_IDS = LEVEL_IDS + 500  # the doors' leaves and their Nav Areas (after the models')
LADDER_IDS = LEVEL_IDS + 800  # the ladders and their Nav Links
LIFT_IDS = LEVEL_IDS + 900    # the lifts: frames, platforms, railings, call panels, Nav Links
PLACE_IDS = LEVEL_IDS + 1100  # the places' notices: a trigger round each labeled building (Shooter Phase 6.5)
PROP_IDS = LEVEL_IDS + 1200   # the props: prefab instances (Shooter Phase 6.5)
PROP_IDS_END = LEVEL_IDS + 1999
SECTION_IDS = LEVEL_IDS + 2000  # the guards' sections (Shooter Phase 7.2.2)
SECTION_IDS_END = LEVEL_IDS + 2099
LAMP_IDS = LEVEL_IDS + 2100     # the rooms' lamps: a point light each (the base's dressing, lights)
LAMP_IDS_END = LEVEL_IDS + 2499
COVER_MODEL_IDS = LEVEL_IDS + 2500  # the cover's models: a model on a box, the box its collider (the dressing, props)
COVER_MODEL_IDS_END = LEVEL_IDS + 2699
MESH_OVER = 0.6  # meters a cover model with its own shape as collider ("Mesh") may come out of its box
FLOOD_IDS = LEVEL_IDS + 2700  # the yard's floodlights and searchlights: heads, their spot lights (Shooter Phase 10.1)
FLOOD_IDS_END = LEVEL_IDS + 2799
POWER_IDS = LEVEL_IDS + 2800  # the breaker's (Shooter Phase 10.2): the lamps' panels lit and unlit, the heads unlit, the
POWER_IDS_END = LEVEL_IDS + 2899  # emergency lights

# A ladder (Phase 4.2 of the shooter's plan): the climb's clips are made for these numbers
# (Tools/CharacterPoses/make_climb.py: RUNG, STANDOFF, RUNG_HALF, RAIL_X, RAIL_HALF, RAIL_RISE, BEND, GAP; the game's
# Projects/Outpost/Scripts/Ladder.cs the same). The ground is rung 0 and the roof the last: the rungs stop under the top
# (a walk-through ladder; the rails go on RAIL_RISE over it, then bend over the wall and come down onto the roof, as a
# pool's ladder: the user, 2026-11-29), a gap of LADDER_GAP in the parapet between them
LADDER_RUNG = 0.30
LADDER_STANDOFF = 0.18      # the wall's face to the rungs' middle
LADDER_RUNG_HALF = 0.016    # half a rung's square bar
LADDER_RAIL_X = 0.40        # a rail's middle from the ladder's (0.75 m clear: the climber lands between the bent rails' legs)
LADDER_RAIL_HALF = (0.025, 0.03)
LADDER_RAIL_RISE = 0.88     # the rails straight up over the top
LADDER_BEND = 0.22          # the bend's radius (the rail's middle): over the wall, down onto the roof 0.26 m past its face
LADDER_BEND_STEPS = 12
LADDER_GAP = 1.0
LADDER_CYCLE = 4 * LADDER_RUNG  # the climb's cycle (each hand and foot four rungs up): a ladder's height is a whole number of them
LADDER_BRACKETS = 1.5       # meters between the brackets holding the rails to the wall
LADDER_LINK_OUT = 0.66      # the Nav Link's foot out from the wall (where a climber stands: Ladder.cs ClimbOut)
LADDER_LINK_IN = 0.75       # its top in from the wall's outer face, on the landing (past the wall by a character's radius)

DEFAULTS = {
    "StoryHeight": 3.5,    # from one floor's top to the next
    "FloorThickness": 0.3,
    "WallThickness": 0.2,
    "DoorWidth": 1.0,
    "DoorHeight": 2.2,
    "WindowWidth": 1.6,
    "WindowSill": 1.0,     # the window's bottom above its floor
    "WindowHeight": 1.2,
    "StairWidth": 1.2,
    "StairRiser": 0.18,    # at most: a stair's steps are its rise divided evenly
    "StairTread": 0.28,
    "GroundThickness": 0.5,
    "Parapet": 0.0,        # a low wall around the roof, this high (0: none); its gaps are the roof's Openings
    "CatwalkWidth": 1.2,
    "CatwalkThickness": 0.15,
    "RailingHeight": 1.0,  # a catwalk's railings above its deck and steps (0: none)
    "RailingThickness": 0.05,
    "RailingStyle": "Solid",  # a catwalk's railings: Solid (a panel from the deck up) or Open (posts, a top and a mid rail)
    "DoorLeafThickness": 0.05,  # a door's leaf (an opening with a Leaf), in the wall's middle
    "DoorScript": "",      # the script class of a door's leaves (Outpost.Door), "" none: the leaves only collide
    "LadderScript": "",    # the script class of a ladder (Outpost.Ladder), "" none: it only collides
    "LiftScript": "",      # the script class of a lift's platform (Outpost.Lift), "" none: it stays at the foot
    "LiftCallScript": "",  # the script class of a lift's call panels (Outpost.LiftCall)
    "NoticeScript": "",    # the script class of a place's notice (Outpost.AreaNotice), "" none: no places' triggers
    "SectionScript": "",   # the script class of the guards' sections (Outpost.GuardSection), "" none: no sections
    "PlaceMargin": 2.0,    # meters round a building its place's trigger reaches (the name shows at its doors)
}

# The greybox materials: a base color (sRGB) under a grid of 1 m lines; the floor's lines are darker every 5 m
MATERIALS = {
    "Ground": ((0.42, 0.45, 0.38), 0.95),
    "Floor": ((0.55, 0.55, 0.55), 0.85),
    "Wall": ((0.78, 0.75, 0.70), 0.9),
    "WallOutside": ((0.62, 0.64, 0.68), 0.9),
    "WallInside": ((0.78, 0.75, 0.70), 0.9),   # an outer wall's inner face, where its building's Surfaces give one
    "Stairs": ((0.85, 0.52, 0.22), 0.8),
    "Roof": ((0.36, 0.37, 0.40), 0.9),
    "Catwalk": ((0.30, 0.42, 0.55), 0.6),
    "Door": ((0.46, 0.33, 0.22), 0.7),
    "Handle": ((0.12, 0.12, 0.13), 0.4),
    "Ladder": ((0.80, 0.62, 0.12), 0.55),
    "Panel": ((0.14, 0.15, 0.16), 0.45),
    # The lifts' panels (Shooter Phase 5.2, the user's reference: a lift's steel plate with square dark buttons and
    # arrows, the arrow of the way it goes lit): one color each, no grid (a few centimeters across); ArrowLit glows
    "PanelPlate": ((0.78, 0.80, 0.82), 0.38, {"Grid": False, "Metallic": 0.3}),  # (a brushed steel's look: mostly metal would show the greybox's dark sky)
    "ButtonRim": ((0.86, 0.87, 0.88), 0.35, {"Grid": False, "Metallic": 0.3}),
    "Button": ((0.10, 0.10, 0.11), 0.5, {"Grid": False}),
    "Arrow": ((0.78, 0.78, 0.76), 0.5, {"Grid": False}),
    "ArrowLit": ((0.72, 1.0, 0.22), 0.5, {"Grid": False, "Emission": 1.0}),
    # Cover (Shooter Phase 5.3): crates and low concrete walls in the yards, to crouch behind
    "Crate": ((0.55, 0.42, 0.26), 0.8),
    "Barrier": ((0.66, 0.66, 0.64), 0.95),  # (1.1 m high: a crouched guard's head, about 1.05, under it)
    # The dressing: a Barrier outside the level's Ground (the platforms in the valley: lighter than the base's own, the
    # user 2026-12-08)
    "BarrierOutside": ((0.74, 0.74, 0.72), 0.95),
    # Shooter Phase 6.1, the base: shipping containers (2.6 m, stacked two high) and vehicles (boxes for now)
    "Container": ((0.62, 0.30, 0.18), 0.75),
    "Vehicle": ((0.30, 0.36, 0.26), 0.6),
    # Shooter Phase 6.2, the rooms' furniture: desks, tables, beds, lockers, racks (Furniture); toilets, sinks, showers'
    # partitions (Fixture)
    "Furniture": ((0.42, 0.45, 0.50), 0.7),
    "Fixture": ((0.86, 0.87, 0.89), 0.35),
    # Shooter Phase 7.2.3, a stairwell's railings (balusters and a handrail): painted steel
    "Railing": ((0.24, 0.26, 0.28), 0.45, {"Metallic": 0.3}),
    # The base's dressing, lights: a room's ceiling lamp, a panel that glows (its light: a point light, see room_lamps)
    "Lamp": ((1.0, 0.94, 0.84), 0.5, {"Grid": False, "Emission": 6.0}),
    # Shooter Phase 10.1: a floodlight's lens while its light is off (the day's scene): gray glass, no glow
    "LampOff": ((0.52, 0.54, 0.56), 0.2, {"Grid": False}),
    # A searchlight's drum, yoke and motor box (the user's reference, 2026-12-28): light gray painted metal
    "LampHousing": ((0.70, 0.72, 0.73), 0.45, {"Grid": False, "Metallic": 0.2}),
    # The dressing: a floor's or a roof's slab, its edges (the bands outside between the floors; in a greybox level the
    # slab is its Floor or Roof all round)
    "SlabEdge": ((0.60, 0.60, 0.58), 0.9),
    # The dressing: a slab's underside (the ceiling of the floor under it; in a greybox level its Floor or Roof)
    "Ceiling": ((0.85, 0.85, 0.83), 0.9),
}
DRESSED = False  # the level has a Dressing (main): its slabs' edges are SlabEdge, their undersides Ceiling
COVER_KINDS = ("Crate", "Barrier", "Container", "Vehicle", "Furniture", "Fixture")

DIRECTIONS = {  # the engine's: Y up, North is -Z
    "North": (0.0, -1.0),
    "South": (0.0, 1.0),
    "East": (1.0, 0.0),
    "West": (-1.0, 0.0),
}


# ---------------------------------------------------------------------------------------------------------------------
# Geometry: boxes and rectangles in the engine's space (meters, Y up)

# The solid boxes of the level's models (Shooter Phase 6.2: the narrow gaps' check): (lo, hi, material)
SOLIDS = []
HEADROOM_PROBLEMS = []  # a stairwell's steps or landings with too little over them (Shooter Phase 7.2.3)
LAMPS = []  # the rooms' lamps: (name, position (x, y, z), the box its light stays in (lo, hi), intensity, range)
LAMP_PANELS = []  # their panels (lo, hi): a model of their own, lit and unlit (Shooter Phase 10.2: the breaker turns them)
FLOODLIGHTS = []  # the yard's lights (Shooter Phase 10.1): (name, head position, aim direction, searchlight sweep or None)
COVER_MODELS = []  # the cover's boxes shown by a model: (kind, the model's file, the box (lo, hi), yaw, the cover's number, tilt, fit, its own shape as collider)
GAP_EXEMPT = {"Floor", "Roof", "Ground", "Handle", "Panel", "PanelPlate", "ButtonRim", "Button", "Arrow", "ArrowLit",
              "Door", "Ladder", "Fixture", "Railing", "Lamp", "LampHousing"}
# (Fixture: a toilet stall's partitions, a toilet: their small gaps are a stall's; Railing: a stairwell's balusters,
# 10 cm apart)


class MeshBuilder:
    """Boxes for one model, by material; each face gets UVs in meters, projected along its axis (the grid lines up
    across faces and boxes)"""

    def __init__(self, record=True):
        self.record = record
        self.parts = {}  # material -> (vertices, faces, uvs)
        self.smooth = None  # degrees: edges that turn by less are shaded smooth (round parts: see lathe); None: all flat

    def box(self, material, lo, hi, sides=None, bottom=None, face=None):
        if self.record and material not in GAP_EXEMPT:
            SOLIDS.append((tuple(lo), tuple(hi), material))
        """An axis-aligned box from its low corner to its high corner, (x, y, z) each; sides: the material of its four
        upright faces, when not its own (a slab's edges); bottom: its underside's (a slab's ceiling); face: (the index
        of one upright face: 0 +Z, 1 -Z, 2 +X, 3 -X, its material) (an outer wall's inner face)"""
        if any(hi[i] - lo[i] < 1e-4 for i in range(3)):
            return
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        # Each face: four corners counterclockwise seen from outside, and the axes its UVs come from
        quads = [
            ((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1), (0, 1)),   # +Z
            ((x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (0, 1)),   # -Z
            ((x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (2, 1)),   # +X
            ((x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0), (2, 1)),   # -X
            ((x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0), (0, 2)),   # +Y
            ((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1), (0, 2)),   # -Y
        ]
        for index, (a, b, c, d, (u, v)) in enumerate(quads):
            own = sides if sides and index < 4 else (bottom if bottom and index == 5 else material)
            if face and face[0] == index:
                own = face[1]
            vertices, faces, uvs = self.parts.setdefault(own, ([], [], []))
            start = len(vertices)
            for p in (a, b, c, d):
                vertices.append(p)
                uvs.append((p[u], p[v]))
            faces.append((start, start + 1, start + 2, start + 3))

    def sweep(self, material, rings):
        """A tube along rings of four corners each (the same order round every ring): the quads between each ring and the
        next, turned to face out from the tube's middle (no caps: its ends meet other parts); UVs in meters, projected
        along each quad's main axis"""
        vertices, faces, uvs = self.parts.setdefault(material, ([], [], []))
        for r0, r1 in zip(rings, rings[1:]):
            middle = [sum(p[i] for p in r0 + r1) / 8.0 for i in range(3)]
            for k in range(4):
                quad = [r0[k], r0[(k + 1) % 4], r1[(k + 1) % 4], r1[k]]
                e1 = [quad[1][i] - quad[0][i] for i in range(3)]
                e2 = [quad[3][i] - quad[0][i] for i in range(3)]
                n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
                center = [sum(p[i] for p in quad) / 4.0 for i in range(3)]
                if sum(n[i] * (center[i] - middle[i]) for i in range(3)) < 0.0:
                    quad.reverse()
                    n = tuple(-c for c in n)
                axis = max(range(3), key=lambda i: abs(n[i]))
                u, v = [i for i in range(3) if i != axis]
                start = len(vertices)
                for p in quad:
                    vertices.append(tuple(p))
                    uvs.append((p[u], p[v]))
                faces.append((start, start + 1, start + 2, start + 3))

    def lathe(self, material, profile, center=(0.0, 0.0, 0.0), axis="Y", segments=32):
        """A round part: a profile of (radius, height) points turned round the axis (Y or X) through center. The faces look
        to the right of the profile's way: outside going up, up going in, inside going down. UVs: round it and along it"""
        vertices, faces, uvs = self.parts.setdefault(material, ([], [], []))

        def point(r, h, k):
            a = 2.0 * math.pi * (k % segments) / segments
            p = (r * math.cos(a), h, r * math.sin(a))
            p = p if axis == "Y" else (p[1], p[2], p[0])
            return tuple(p[i] + center[i] for i in range(3))

        along = 0.0
        for (r0, h0), (r1, h1) in zip(profile, profile[1:]):
            length = math.hypot(r1 - r0, h1 - h0)
            for k in range(segments):
                ring = [(r0, h0, k, along), (r1, h1, k, along + length), (r1, h1, k + 1, along + length), (r0, h0, k + 1, along)]
                if r0 <= 0.0:
                    ring.pop(3)  # (at the axis: a triangle)
                elif r1 <= 0.0:
                    ring.pop(2)
                start = len(vertices)
                for r, h, step, v in ring:
                    vertices.append(point(r, h, step))
                    uvs.append((step / segments, v))
                faces.append(tuple(range(start, start + len(ring))))
            along += length

    def quad(self, material, corners):
        """One flat face of four corners (a bar's end: its cap), both ways round (seen from either side); UVs projected
        along its main axis"""
        vertices, faces, uvs = self.parts.setdefault(material, ([], [], []))
        e1 = [corners[1][i] - corners[0][i] for i in range(3)]
        e2 = [corners[3][i] - corners[0][i] for i in range(3)]
        n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
        axis = max(range(3), key=lambda i: abs(n[i]))
        u, v = [i for i in range(3) if i != axis]
        for order in (corners, list(reversed(corners))):
            start = len(vertices)
            for p in order:
                vertices.append(tuple(p))
                uvs.append((p[u], p[v]))
            faces.append((start, start + 1, start + 2, start + 3))

    def prism(self, material, corners):
        """A closed solid of two faces of three corners each (corners: the six points, the first face's three, then the
        second's in the same order): its faces turned to face out from its middle; UVs projected along each face's axis"""
        vertices, faces, uvs = self.parts.setdefault(material, ([], [], []))
        middle = [sum(p[i] for p in corners) / 6.0 for i in range(3)]
        a, b = corners[:3], corners[3:]
        polygons = [list(a), list(b)] + [[a[k], a[(k + 1) % 3], b[(k + 1) % 3], b[k]] for k in range(3)]
        for poly in polygons:
            e1 = [poly[1][i] - poly[0][i] for i in range(3)]
            e2 = [poly[2][i] - poly[0][i] for i in range(3)]
            n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
            center = [sum(p[i] for p in poly) / len(poly) for i in range(3)]
            if sum(n[i] * (center[i] - middle[i]) for i in range(3)) < 0.0:
                poly.reverse()
                n = tuple(-c for c in n)
            axis = max(range(3), key=lambda i: abs(n[i]))
            u, v = [i for i in range(3) if i != axis]
            start = len(vertices)
            for p in poly:
                vertices.append(tuple(p))
                uvs.append((p[u], p[v]))
            faces.append(tuple(range(start, start + len(poly))))

    def triangles(self):
        return sum(len(face) - 2 for _, faces, _ in self.parts.values() for face in faces)

    def empty(self):
        return not self.parts


def subtract_rects(rect, holes):
    """A rectangle (x0, z0, x1, z1) without the holes, as rectangles: cut along every hole's edges, keep the cells
    outside the holes, join the cells of a row and then equal rows"""
    x0, z0, x1, z1 = rect
    xs = sorted({x0, x1} | {h[i] for h in holes for i in (0, 2) if x0 < h[i] < x1})
    zs = sorted({z0, z1} | {h[i] for h in holes for i in (1, 3) if z0 < h[i] < z1})

    def inside(cx, cz):
        return any(h[0] <= cx <= h[2] and h[1] <= cz <= h[3] for h in holes)

    rows = []
    for j in range(len(zs) - 1):
        spans = []
        for i in range(len(xs) - 1):
            if inside((xs[i] + xs[i + 1]) / 2, (zs[j] + zs[j + 1]) / 2):
                continue
            if spans and spans[-1][1] == xs[i]:
                spans[-1][1] = xs[i + 1]
            else:
                spans.append([xs[i], xs[i + 1]])
        rows.append((zs[j], zs[j + 1], spans))
    result = []
    open_spans = {}  # (xa, xb) -> z start: a span carried down equal rows
    for za, zb, spans in rows:
        keys = {(a, b) for a, b in spans}
        for key in list(open_spans):
            if key not in keys:
                result.append((key[0], open_spans.pop(key), key[1], za))
        for key in keys:
            open_spans.setdefault(key, za)
    for key, start in open_spans.items():
        result.append((key[0], start, key[1], zs[-1]))
    return result


def wall(builder, material, start, end, axis, thickness, bottom, top, openings, settings, face=None):
    """A straight wall along x (axis 0) or z (axis 2) between start and end (its center line, (x, y, z)), with its
    openings: each {"Offset": from the wall's west or north end (the smaller coordinate) to the opening's middle,
    "Kind": Door or Window, optional Width, Height, Sill}; face: one side's own material (Builder.box's face)"""
    a = min(start[axis], end[axis])
    b = max(start[axis], end[axis])
    other = 2 - axis
    middle = start[other]
    cuts = []
    for o in openings:
        kind = o.get("Kind", "Door")
        width = o.get("Width", settings["DoorWidth"] if kind == "Door" else settings["WindowWidth"])
        sill = 0.0 if kind == "Door" else o.get("Sill", settings["WindowSill"])
        height = o.get("Height", settings["DoorHeight"] if kind == "Door" else settings["WindowHeight"])
        center = a + o["Offset"]
        lo, hi = center - width / 2, center + width / 2
        if lo < a - 1e-6 or hi > b + 1e-6:
            raise SystemExit(f"build_level: an opening at {o['Offset']} m doesn't fit its wall ({b - a:.2f} m long)")
        cuts.append((lo, hi, bottom + sill, min(top, bottom + sill + height)))
    cuts.sort()

    def piece(u0, u1, y0, y1):
        lo = [0.0, y0, 0.0]
        hi = [0.0, y1, 0.0]
        lo[axis], hi[axis] = u0, u1
        lo[other], hi[other] = middle - thickness / 2, middle + thickness / 2
        builder.box(material, lo, hi, face=face)

    u = a
    for lo, hi, y0, y1 in cuts:
        if lo < u - 1e-6:
            raise SystemExit("build_level: two openings in one wall overlap")
        piece(u, lo, bottom, top)          # the wall up to the opening
        piece(lo, hi, bottom, y0)          # under it (a window's sill)
        piece(lo, hi, y1, top)             # over it
        u = hi
    piece(u, b, bottom, top)


# A level's "Lamps" (the base's dressing, lights): the rooms' ceiling lamps, these settings unless it gives its own
LAMP_DEFAULTS = {
    "LampSpacing": 5.0,     # a lamp per this many meters of a room, each way
    "LampIntensity": 8.0,   # a lamp's point light (its Intensity, at a room's height: a tall hall's are brighter)
    "LampRange": 7.0,       # and its Range (a tall hall's reach its floor)
    "LampColor": [1.0, 0.9, 0.78],
    "LampMinArea": 2.0,     # square meters: a smaller room gets no lamp
}
LAMP_CELL = 0.1    # the raster rooms are found in (meters)
LAMP_PANEL = 0.6   # a lamp's panel, this square, 4 cm thick under the ceiling
LAMP_DROP = 0.6    # its light this far under the ceiling (closer, the ceiling round the panel would glare)
LAMP_CLEAR = 1.2   # a lamp nearer a wall than this is dimmed, as the square of it (a stairwell's over its landing: the
                   # sign over the door was washed out, the user 2026-12-08), to LAMP_MIN_DIM at the most
LAMP_MIN_DIM = 0.4
SIGN_CLEAR = 2.0   # meters a lamp keeps from a sign the scene hangs in its room (the tunnel's: a lamp 0.35 m behind it
                   # washed it out, the user 2026-12-09); where the room has no spot that far (a stairwell's landing), dimmed
SIGNS = []         # the scene's signs (x, y, z): its entities with a model from SIGNS_FOLDER, read before the build
SIGNS_FOLDER = "Assets/Models/Signs/"


def scene_signs(scene_path):
    """The signs' positions in the scene (hand-placed entities, not the builder's: kept across builds)"""
    signs = []
    if not os.path.exists(scene_path):
        return signs
    at = None
    with open(scene_path, encoding="utf-8") as f:
        for line in f:
            t = line.strip()
            if t.startswith("- ID:"):
                at = None
            elif t.startswith("Translation:") and at is None:
                at = tuple(float(c) for c in t[len("Translation:"):].strip(" []").split(","))
            elif t.startswith("File:") and SIGNS_FOLDER in t and at is not None:
                signs.append(at)
    return signs


def room_lamps(name, f, rect, floor_y, ceiling, walls, dark, lamps, s):
    """The base's dressing, lights: the ceiling lamps of a building's floor. The rooms are the floor's inside (rect: x0,
    z0, x1, z1 within the outer walls) cut by its walls (boxes (x0, z0, x1, z1), their doors closed), found on a raster of
    LAMP_CELL; a room gets a lamp per Spacing meters each way, at the middles of its box's equal parts (moved onto the room
    where it is no rectangle), none over dark (the holes in the ceiling: stairs). Each lamp: a glowing panel (in
    LAMP_PANELS: the level's lamp panels are a model of their own, see power_entities), and in LAMPS a point light under it whose light stays in its room's box (the light's Bounds: no light
    through the walls, the floor above or out of the windows). Rooms under MinArea square meters get none (a closet)."""
    x0, z0, x1, z1 = rect
    nx, nz = int(round((x1 - x0) / LAMP_CELL)), int(round((z1 - z0) / LAMP_CELL))
    if nx <= 0 or nz <= 0:
        return 0

    def center(i, k):
        return x0 + (i + 0.5) * LAMP_CELL, z0 + (k + 0.5) * LAMP_CELL

    def inside(boxes, x, z, margin=0.0):
        return any(bx0 - margin <= x <= bx1 + margin and bz0 - margin <= z <= bz1 + margin for bx0, bz0, bx1, bz1 in boxes)

    free = [[not inside(walls, *center(i, k)) for k in range(nz)] for i in range(nx)]
    seen = [[False] * nz for _ in range(nx)]
    height = ceiling - floor_y
    # A tall hall's lamps light from higher up: brighter and farther. At most three times a room's: what is up near them
    # (a mezzanine's roof) would glare, and a hall's lamps overlap more on its floor
    scale = min(max(1.0, (height / 2.9) ** 2), 3.0)
    intensity = s["LampIntensity"] * scale
    reach = max(s["LampRange"], height + 3.0)
    count = 0
    for si in range(nx):
        for sk in range(nz):
            if not free[si][sk] or seen[si][sk]:
                continue
            cells = []
            stack = [(si, sk)]
            seen[si][sk] = True
            while stack:
                i, k = stack.pop()
                cells.append((i, k))
                for a, b in ((i + 1, k), (i - 1, k), (i, k + 1), (i, k - 1)):
                    if 0 <= a < nx and 0 <= b < nz and free[a][b] and not seen[a][b]:
                        seen[a][b] = True
                        stack.append((a, b))
            if len(cells) * LAMP_CELL * LAMP_CELL < s["LampMinArea"]:
                continue
            i0, i1 = min(c[0] for c in cells), max(c[0] for c in cells)
            k0, k1 = min(c[1] for c in cells), max(c[1] for c in cells)
            (rx0, rz0), (rx1, rz1) = center(i0, k0), center(i1, k1)
            rx0, rz0, rx1, rz1 = rx0 - LAMP_CELL / 2, rz0 - LAMP_CELL / 2, rx1 + LAMP_CELL / 2, rz1 + LAMP_CELL / 2
            # Where a lamp may hang: in the room, its panel clear of the walls and of the holes
            room = set(cells)
            spots = [c for c in cells if not inside(walls, *center(*c), LAMP_PANEL / 2 + 0.05) and
                     not inside(dark, *center(*c), LAMP_PANEL / 2 + 0.3)]
            if not spots:
                continue
            # (away from the signs hanging in this room: a light behind or over one washes it out)
            near = [(sx, sz) for sx, sy, sz in SIGNS if floor_y - 0.1 <= sy <= ceiling + 0.1 and
                    rx0 <= sx <= rx1 and rz0 <= sz <= rz1]
            clear_of_signs = [c for c in spots if all(math.hypot(center(*c)[0] - sx, center(*c)[1] - sz) >= SIGN_CLEAR
                                                      for sx, sz in near)]
            spots = clear_of_signs or spots
            ax = max(1, round((rx1 - rx0) / s["LampSpacing"]))
            az = max(1, round((rz1 - rz0) / s["LampSpacing"]))
            placed = []
            for a in range(ax):
                for b in range(az):
                    want = (rx0 + (a + 0.5) * (rx1 - rx0) / ax, rz0 + (b + 0.5) * (rz1 - rz0) / az)
                    best = min(spots, key=lambda c: (center(*c)[0] - want[0]) ** 2 + (center(*c)[1] - want[1]) ** 2)
                    p = center(*best)
                    if all((p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 > (s["LampSpacing"] * 0.5) ** 2 for q in placed):
                        placed.append(p)
            for px, pz in placed:
                # The nearest wall: the floor's outer walls (rect) and its inner ones
                clear = min(px - x0, x1 - px, pz - z0, z1 - pz,
                            *(math.hypot(max(bx0 - px, 0.0, px - bx1), max(bz0 - pz, 0.0, pz - bz1)) for bx0, bz0, bx1, bz1 in walls))
                dim = max(LAMP_MIN_DIM, min(1.0, (clear / LAMP_CLEAR) ** 2))
                half = LAMP_PANEL / 2
                LAMP_PANELS.append(((px - half, ceiling - 0.04, pz - half), (px + half, ceiling, pz + half)))
                # The box: the room's, a little into its walls (the raster finds their faces to half a cell: the box
                # reaches past them, never through a wall), from just under its floor to just over its ceiling
                lo = (rx0 - 0.07, floor_y - 0.05, rz0 - 0.07)
                hi = (rx1 + 0.07, ceiling + 0.05, rz1 + 0.07)
                lamps.append((f"Lamp {name} F{f} {len(lamps) + 1}", (px, ceiling - LAMP_DROP, pz), (lo, hi), intensity * dim, reach))
                count += 1
    return count


def stairs(builder, material, at, direction, width, bottom, rise, settings):
    """Straight stairs: at is the middle of the first step's front edge (x, z); they climb rise along direction.
    Returns the rectangle they cover (x0, z0, x1, z1): the floor above gets a hole there"""
    steps = max(1, math.ceil(rise / settings["StairRiser"] - 1e-6))
    riser = rise / steps
    tread = settings["StairTread"]
    run = steps * tread
    dx, dz = DIRECTIONS[direction]
    side = (-dz, dx)

    def rect(u0, u1):
        # From u0 to u1 along the climb, the stairs' width across
        corners = [(at[0] + dx * u + side[0] * s, at[1] + dz * u + side[1] * s)
                   for u in (u0, u1) for s in (-width / 2, width / 2)]
        xs = [c[0] for c in corners]
        zs = [c[1] for c in corners]
        return min(xs), min(zs), max(xs), max(zs)

    # Each step is a slab from its front to the top of the stairs, stacked: a solid staircase without overlaps (the gaps'
    # check sees the stairs whole: one solid)
    record, builder.record = builder.record, False
    for i in range(steps):
        x0, z0, x1, z1 = rect(i * tread, run)
        builder.box(material, (x0, bottom + i * riser, z0), (x1, bottom + (i + 1) * riser, z1))
    builder.record = record
    if record:
        x0, z0, x1, z1 = rect(0.0, run)
        SOLIDS.append(((x0, bottom, z0), (x1, bottom + rise, z1), material))
    return rect(0.0, run), steps, riser, run


# ---------------------------------------------------------------------------------------------------------------------
# A stairwell (Shooter Phase 7.2.3; the user's reference photo: a classic U-shaped stairwell): in a room of its own
# behind a door on every floor, two half flights a floor side by side (half a story each), a landing halfway at the far
# end where one turns round, an open steel railing (balusters and a handrail) along each flight's inner edge; from the
# lowest floor to the roof, where it ends in a hut with a door. Each step is a slab of its own, its underside stepped
# (Under under its top step's), so a flight has headroom under the one above it

STAIRWELL_UNDER = 0.25     # a step's slab under its riser: the flight's thickness
RAILING_HEIGHT = 0.9       # the handrail's top over the steps' nosings
BALUSTER = 0.02            # a baluster's square bar
BALUSTER_STEP = 0.12       # from one baluster to the next (a 10 cm gap: nobody passes)
HANDRAIL = 0.045           # the handrail's square bar
HEADROOM = 2.1             # over a step or a landing, at least (the check)


def stairwell_plan(building, s):
    """A building's Stairwell: {Min, Size: its inside (the building's space, meters; its far end against the outer
    wall), Up: the way the first flight climbs from a floor's landing (its door at the other end, the half landing at the
    far one), Landing: the floor landing's depth, Door: the door's opening (its Leaf, Width), Hut: the roof hut's height
    (0: none)}. Returns its walls (each a building's Walls entry: a floor's sides and the end wall with its door; the
    hut's on the floor over the top one), its holes ({floor: [rect in the level's space]}), and a function adding a
    floor's flights to a model"""
    sw = building["Stairwell"]
    floors = building.get("Floors", 1)
    story = s["StoryHeight"]
    slab = s["FloorThickness"]
    t = s["WallThickness"]
    mx, mz = building["Min"]
    (x0, z0), (sx, sz) = sw["Min"], sw["Size"]
    up = sw.get("Up", "West")
    landing = sw.get("Landing", 1.5)
    half = story / 2.0
    steps = max(1, math.ceil(half / s["StairRiser"] - 1e-6))
    riser = half / steps
    tread = s["StairTread"]
    run = steps * tread
    dx, dz = DIRECTIONS[up]
    length, width = (sx, sz) if dx else (sz, sx)
    turn = length - landing - run
    name = building["Name"]
    if turn < 1.0 - 1e-6:
        raise SystemExit(f"build_level: {name}'s stairwell: {length:.2f} m long, its half landing {turn:.2f} m (1 m at least: "
                         f"the floor landing {landing} m and the flights {run:.2f} m)")
    if width / 2.0 < 1.0 - 1e-6:
        raise SystemExit(f"build_level: {name}'s stairwell: {width:.2f} m wide, its flights {width / 2:.2f} m (1 m at least)")
    # The middle of the end where the floors' landings are (u 0), u toward the far end, v to the right of the way up
    start = {"West": (x0 + sx, z0 + sz / 2), "East": (x0, z0 + sz / 2), "North": (x0 + sx / 2, z0 + sz),
             "South": (x0 + sx / 2, z0)}[up]
    right = (-dz, dx)

    def point(u, v):
        return (start[0] + dx * u + right[0] * v, start[1] + dz * u + right[1] * v)

    def rect(u0, u1, v0, v1):
        # (the building's space)
        ps = [point(u, v) for u in (u0, u1) for v in (v0, v1)]
        return (min(p[0] for p in ps), min(p[1] for p in ps), max(p[0] for p in ps), max(p[1] for p in ps))

    def level_rect(r):
        return (mx + r[0], mz + r[1], mx + r[2], mz + r[3])

    door = dict(sw.get("Door", {"Leaf": "Hinged"}), Kind="Door", Offset=width / 2)
    walls = []
    for f in range(floors + 1):
        if f == floors and not sw.get("Hut", 0.0):
            break
        # The sides (from the end wall's outer face to the far end), the end wall between them with the door
        for side in (-1.0, 1.0):
            v = side * (width / 2 + t / 2)
            a, b = point(-t, v), point(length, v)
            walls.append({"Floor": f, "From": [a[0], a[1]], "To": [b[0], b[1]]})
        a, b = point(-t / 2, -width / 2), point(-t / 2, width / 2)
        walls.append({"Floor": f, "From": [a[0], a[1]], "To": [b[0], b[1]], "Openings": [door]})
        if f == floors:
            # The hut's far wall: on the outer wall's line, over the parapet (its corners: the sides')
            a, b = point(length + t / 2, -width / 2 - t), point(length + t / 2, width / 2 + t)
            walls.append({"Floor": f, "From": [a[0], a[1]], "To": [b[0], b[1]], "Over": s["Parapet"]})
    holes = {f: [level_rect(rect(landing, length, -width / 2, width / 2))] for f in range(1, floors + 1)}

    def flights(builder, f, base):
        """Floor f's two half flights and its half landing (and the railings), into its model"""
        y0 = base + f * story
        for i in range(steps):
            # The first flight (on the right): from the floor's landing to the far end
            top = y0 + (i + 1) * riser
            x_0, z_0, x_1, z_1 = level_rect(rect(landing + i * tread, landing + (i + 1) * tread, 0.0, width / 2))
            builder.box("Stairs", (x_0, max(y0, top - riser - STAIRWELL_UNDER), z_0), (x_1, top, z_1))
            # The second (on the left): from the half landing back to the next floor's
            top = y0 + half + (i + 1) * riser
            u1 = landing + run - i * tread
            x_0, z_0, x_1, z_1 = level_rect(rect(u1 - tread, u1, -width / 2, 0.0))
            builder.box("Stairs", (x_0, top - riser - STAIRWELL_UNDER, z_0), (x_1, top, z_1))
        x_0, z_0, x_1, z_1 = level_rect(rect(landing + run, length, -width / 2, width / 2))
        builder.box("Floor", (x_0, y0 + half - slab, z_0), (x_1, y0 + half, z_1))

        # The railings along the flights' inner edges (the middle line): balusters on the steps, a handrail over the
        # nosings' line. A flight's: from u_start, its steps climbing along way (+1: away from the floor's landing)
        def railing(u_start, way, bottom, v):
            def surface(u):
                k = min(steps - 1, max(0, int(math.floor((u - u_start) * way / tread + 1e-6))))
                return bottom + (k + 1) * riser

            def rail(u):
                return bottom + riser + (u - u_start) * way * riser / tread + RAILING_HEIGHT

            n = int(math.floor((run - BALUSTER) / BALUSTER_STEP))
            for k in range(n + 1):
                u = u_start + way * (BALUSTER_STEP / 2 + k * BALUSTER_STEP)
                if (u - u_start) * way > run - BALUSTER / 2:
                    break
                xa, za, xb, zb = level_rect(rect(u - BALUSTER / 2, u + BALUSTER / 2, v - BALUSTER / 2, v + BALUSTER / 2))
                builder.box("Railing", (xa, surface(u), za), (xb, rail(u) - HANDRAIL, zb))
            # The handrail: a bar along the slope, its top at rail(u)
            rings = []
            for u in (u_start, u_start + way * run):
                top_y = rail(u)
                ring = []
                for dv, dy in ((-1, 0), (1, 0), (1, -1), (-1, -1)):
                    p = point(u, v + dv * HANDRAIL / 2)
                    ring.append((mx + p[0], top_y + dy * HANDRAIL, mz + p[1]))
                rings.append(ring)
            builder.sweep("Railing", rings)
            for ring in rings:
                builder.quad("Railing", ring)  # (its ends' caps)

        railing(landing, 1.0, y0, BALUSTER)
        railing(landing + run, -1.0, y0 + half, -BALUSTER)

    def check_headroom(base):
        """Every step's and landing's top: nothing of the stairwell (its steps, its landings, the floors' slabs) less than
        HEADROOM over it"""
        tops, bodies = [], []
        for f in range(floors):
            y0 = base + f * story
            for i in range(steps):
                r1 = rect(landing + i * tread, landing + (i + 1) * tread, 0.0, width / 2)
                y = y0 + (i + 1) * riser
                tops.append((r1, y))
                bodies.append((r1, max(y0, y - riser - STAIRWELL_UNDER), y))
                u1 = landing + run - i * tread
                r2 = rect(u1 - tread, u1, -width / 2, 0.0)
                y = y0 + half + (i + 1) * riser
                tops.append((r2, y))
                bodies.append((r2, y - riser - STAIRWELL_UNDER, y))
            r = rect(landing + run, length, -width / 2, width / 2)
            tops.append((r, y0 + half))
            bodies.append((r, y0 + half - slab, y0 + half))
        for f in range(floors + 1):
            r = rect(0.0, landing, -width / 2, width / 2)
            y = base + f * story
            tops.append((r, y))
            bodies.append((r, y - slab, y))
        if sw.get("Hut", 0.0):
            r = rect(-t, length, -width / 2, width / 2)
            y = base + floors * story + sw["Hut"]
            bodies.append((r, y, y + slab))
        low = []
        for ra, ya in tops:
            for rb, b0, b1 in bodies:
                if rb[0] < ra[2] - 1e-6 and rb[2] > ra[0] + 1e-6 and rb[1] < ra[3] - 1e-6 and rb[3] > ra[1] + 1e-6 and \
                        ya + 1e-6 < b0 < ya + HEADROOM - 1e-6:
                    low.append(f"{name}'s stairwell: {b0 - ya:.2f} m over the top at {ya:.2f} m "
                               f"({mx + ra[0]:.2f}, {mz + ra[1]:.2f})-({mx + ra[2]:.2f}, {mz + ra[3]:.2f})")
        return low

    def top(builder, base):
        """The top's landing (the roof's): a railing along its edge over the first flight's half, where no flight goes
        on up and the landing drops onto the flight below (the user's screenshot, 2026-12-06), from the middle line's
        railing to the side wall; and the hut's roof over its walls"""
        y = base + floors * story
        u = landing - BALUSTER  # (on the slab's edge)
        n = int(math.floor((width / 2 - BALUSTER) / BALUSTER_STEP))
        for k in range(n + 1):
            v = BALUSTER / 2 + BALUSTER_STEP / 2 + k * BALUSTER_STEP
            if v > width / 2 - BALUSTER:
                break
            xa, za, xb, zb = level_rect(rect(u - BALUSTER / 2, u + BALUSTER / 2, v - BALUSTER / 2, v + BALUSTER / 2))
            builder.box("Railing", (xa, y, za), (xb, y + RAILING_HEIGHT + 0.1 - HANDRAIL, zb))
        xa, za, xb, zb = level_rect(rect(u - HANDRAIL / 2, u + HANDRAIL / 2, 0.0, width / 2))
        builder.box("Railing", (xa, y + RAILING_HEIGHT + 0.1 - HANDRAIL, za), (xb, y + RAILING_HEIGHT + 0.1, zb))
        if sw.get("Hut", 0.0):
            x_0, z_0, x_1, z_1 = level_rect(rect(-t, length + t, -width / 2 - t, width / 2 + t))
            y = base + floors * story + sw["Hut"]
            builder.box("Roof", (x_0, y, z_0), (x_1, y + slab, z_1))

    report = (f"stairwell: {floors} floors of two half flights, {steps} steps of {riser * 100:.1f} cm, {run:.2f} m long, "
              f"{width / 2:.2f} m wide; landings {landing:.2f} m and {turn:.2f} m" +
              (f"; a hut of {sw['Hut']:g} m on the roof" if sw.get("Hut", 0.0) else ""))
    return walls, holes, flights, top, check_headroom, report


def catwalk(builder, name, c, s):
    """A catwalk: a deck along x or z from From to To ([x, y, z] each: the deck's top at that end, on its middle line),
    Width wide, with railings along both sides. Ends at different heights: flat at the higher one, and steps down at the
    lower end (each at most StairRiser), as long as they need. Returns the report's line"""
    a, b = c["From"], c["To"]
    width = c.get("Width", s["CatwalkWidth"])
    deck = s["CatwalkThickness"]
    railing = s["RailingHeight"]
    rail = s["RailingThickness"]
    if abs(a[0] - b[0]) > 1e-6 and abs(a[2] - b[2]) > 1e-6:
        raise SystemExit(f"build_level: the catwalk {name} from {a} to {b} isn't along x or z")
    axis = 0 if abs(a[2] - b[2]) < 1e-6 else 2
    other = 2 - axis
    high, low = (a, b) if a[1] >= b[1] else (b, a)
    length = abs(b[axis] - a[axis])
    sign = 1.0 if low[axis] > high[axis] else -1.0  # from the high end towards the low end along the axis

    def span(u0, u1):
        # From u0 to u1 along the catwalk (measured from the high end), its width across: (lo, hi) corners without y
        p0 = high[axis] + sign * u0
        p1 = high[axis] + sign * u1
        lo, hi = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0]
        lo[axis], hi[axis] = min(p0, p1), max(p0, p1)
        lo[other], hi[other] = high[other] - width / 2, high[other] + width / 2
        return lo, hi

    rise = high[1] - low[1]
    run, steps = 0.0, 0
    if rise > 1e-6:
        # The steps climb from the low end towards the high one
        direction = {(0, 1.0): "West", (0, -1.0): "East", (2, 1.0): "North", (2, -1.0): "South"}[(axis, sign)]
        _, steps, _, run = stairs(builder, "Catwalk", (low[0], low[2]), direction, width, low[1], rise, s)
        if run > length + 1e-6:
            raise SystemExit(f"build_level: the catwalk {name} is {length:.2f} m long, its steps need {run:.2f} m")
    if length - run > 1e-6:
        lo, hi = span(0.0, length - run)
        builder.box("Catwalk", (lo[0], high[1] - deck, lo[2]), (hi[0], high[1], hi[2]))
    if steps:
        LANDINGS.append((name, length - run))  # (Shooter Phase 6.5: MinLanding checks them)
    if railing > 0.0 and s.get("RailingStyle", "Solid") == "Open":
        # Shooter Phase 6.5 (the user: no thin walls): posts at the ends and the middle, a top rail and a mid rail; the
        # gaps (half the railing's height) too low for a character to pass
        if steps:
            raise SystemExit(f"build_level: the catwalk {name}: open railings on a flat catwalk only")
        for side in (-1.0, 1.0):
            edge = high[other] + side * (width / 2 - rail / 2)
            for u in (0.0, length / 2, length):
                u0, u1 = min(max(u - rail / 2, 0.0), length - rail), min(max(u + rail / 2, rail), length)
                lo, hi = span(u0, u1)
                lo[other], hi[other] = edge - rail / 2, edge + rail / 2
                builder.box("Catwalk", (lo[0], high[1], lo[2]), (hi[0], high[1] + railing, hi[2]))
            for y in (railing - rail, railing / 2 - rail / 2):
                lo, hi = span(0.0, length)
                lo[other], hi[other] = edge - rail / 2, edge + rail / 2
                builder.box("Catwalk", (lo[0], high[1] + y, lo[2]), (hi[0], high[1] + y + rail, hi[2]))
    elif railing > 0.0:
        for side in (-1.0, 1.0):
            edge = high[other] + side * (width / 2 - rail / 2)
            for u0, u1, bottom in ((0.0, length - run, high[1] - deck), (length - run, length, low[1])):
                if u1 - u0 < 1e-6:
                    continue
                lo, hi = span(u0, u1)
                lo[other], hi[other] = edge - rail / 2, edge + rail / 2
                builder.box("Catwalk", (lo[0], bottom, lo[2]), (hi[0], high[1] + railing, hi[2]))
    return (f"{name}: {length:.2f} m from {a} to {b}, {width} m wide" +
            (f", {steps} steps down {rise:.2f} m over {run:.2f} m" if steps else ""))


LANDINGS = []  # (catwalk, its flat part at the top) of the catwalks with steps
CALL_PANELS = []  # (name, its back's middle (x, y, z), yaw: its face's way) of the lifts' call panels (CheckOpenings)


def panels_in_walls():
    """The lifts' call panels that stick into a wall (the user, 2026-12-06: the HQ's, half in the corridor's side wall):
    the panel's plate (its width, from 1 cm off the wall it hangs on to its face) against the walls' solid boxes"""
    problems = []
    half_width, half_height, depth = PANEL_HALF_WIDTH + 0.006, 0.2, 0.0235
    for name, (x, y, z), yaw in CALL_PANELS:
        c, sn = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        corners = [(x + u * c + v * sn, z - u * sn + v * c) for u in (-half_width, half_width) for v in (0.01, depth)]
        lo = (min(p[0] for p in corners), y - half_height, min(p[1] for p in corners))
        hi = (max(p[0] for p in corners), y + half_height, max(p[1] for p in corners))
        for slo, shi, material in SOLIDS:
            if material.startswith("Wall") and all(lo[i] < shi[i] - 1e-4 and hi[i] > slo[i] + 1e-4 for i in (0, 1, 2)):
                problems.append(f"the call panel {name} at ({x:.2f}, {y:.2f}, {z:.2f}) is in a wall "
                                f"({slo[0]:.2f}, {slo[1]:.2f}, {slo[2]:.2f})-({shi[0]:.2f}, {shi[1]:.2f}, {shi[2]:.2f})")
                break
    return problems


def opening_spans(data):
    """Each outer wall opening as (building, opening, wall, the wall's line (axis, at), from, to along it, bottom, top)"""
    settings = dict(DEFAULTS)
    settings.update(data.get("Settings", {}))
    out = []
    for b in data.get("Buildings", []):
        s = dict(settings)
        s.update(b.get("Settings", {}))
        mx, mz = b["Min"]
        width, depth = b["Size"]
        base = b.get("Base", 0.0)
        for o in b.get("Openings", []):
            wall = o["Wall"]
            w = o.get("Width", s["DoorWidth"] if o["Kind"] == "Door" else s["WindowWidth"])
            floor_y = base + o.get("Floor", 0) * s["StoryHeight"]
            if o["Kind"] == "Door":
                bottom, top = floor_y, floor_y + o.get("Height", s["DoorHeight"])
            else:
                bottom = floor_y + o.get("Sill", s["WindowSill"])
                top = bottom + o.get("Height", s["WindowHeight"])
            if wall in ("North", "South"):
                line = ("z", mz if wall == "North" else mz + depth)
                a = mx + o["Offset"] - w / 2
            else:
                line = ("x", mx + width if wall == "East" else mx)
                a = mz + o["Offset"] - w / 2
            out.append((b["Name"], o, wall, line, a, a + w, bottom, top))
    return out


def blocked_windows(data, reach=1.0):
    """Shooter Phase 6.5 (the user: a cabinet in front of a window): the windows a Furniture or Fixture box stands in
    front of: within `reach` of the wall, across the window's width and over its sill"""
    found = []
    for name, o, wall, (axis, at), a0, a1, bottom, top in opening_spans(data):
        if o["Kind"] != "Window":
            continue
        for c in data.get("Cover", []):
            if c["Kind"] not in ("Furniture", "Fixture"):
                continue
            x, z = c["At"]
            sx, sz = c["Size"]
            lo, hi = (x - sx / 2, z - sz / 2), (x + sx / 2, z + sz / 2)
            if c["Height"] <= bottom + 0.02 or c.get("Bottom", 0.0) >= top:
                continue
            near, along = (0, 1) if axis == "x" else (1, 0)
            # (touching a window's edge isn't in front of it: the barracks' bunks either side)
            if min(abs(lo[near] - at), abs(hi[near] - at)) < reach and lo[along] < a1 - 0.02 and hi[along] > a0 + 0.02:
                found.append(f"{name}'s window ({wall}, offset {o['Offset']}, floor {o.get('Floor', 0)}) behind the {c['Kind']} at {c['At']}")
    return found


DOOR_OPEN = 100.0   # degrees a door's leaf swings open (Outpost.Door's OpenAngle)
DOOR_CLEAR = 0.85   # meters clear past an open leaf, at least: a character's width (0.7) and a little


def blocked_doors(data, doors):
    """Shooter Phase 7.2.3 (the user: "I can't enter the commander room through the door on the west side. There's
    enough space between the open door and the large object by the wall"): a door opens away from whoever opens it, to
    either side, so on each side its leaf, open, needs DOOR_CLEAR meters of floor past it on the doorway's side (where one
    walks in and turns), and nothing in the way of its swing. The furniture and the other cover boxes at a door's
    heights that are closer, or in the leaf's way"""
    found = []
    open_c, open_s = math.cos(math.radians(DOOR_OPEN)), math.sin(math.radians(DOOR_OPEN))

    def segment_to_rect(p, q, lo, hi):
        # The least distance from the segment p-q to the rectangle lo-hi (both in one plane: (a, n)), sampled
        best = float("inf")
        for k in range(41):
            x = p[0] + (q[0] - p[0]) * k / 40.0
            y = p[1] + (q[1] - p[1]) * k / 40.0
            dx = max(lo[0] - x, 0.0, x - hi[0])
            dy = max(lo[1] - y, 0.0, y - hi[1])
            best = min(best, math.hypot(dx, dy))
        return best

    for door_name, leaves, area, locked in doors:
        for (hx, hy, hz), yaw, w, h, _ in leaves:
            along = (math.cos(math.radians(yaw)), -math.sin(math.radians(yaw)))  # the closed leaf, hinge to latch
            normal = (-along[1], along[0])
            for c in data.get("Cover", []):
                top, bottom = c.get("Height", 1.0), c.get("Bottom", 0.0)
                if top <= hy + 0.1 or bottom >= hy + 2.0:
                    continue
                (x, z), (sx, sz) = c["At"], c["Size"]
                corners = [(x + ex * sx / 2 - hx, z + ez * sz / 2 - hz) for ex in (-1, 1) for ez in (-1, 1)]
                for side in (1.0, -1.0):
                    # The box in the door's space: a along the leaf (from the hinge), n out to this side
                    pts = [(px * along[0] + pz * along[1], side * (px * normal[0] + pz * normal[1])) for px, pz in corners]
                    lo = (min(p[0] for p in pts), min(p[1] for p in pts))
                    hi = (max(p[0] for p in pts), max(p[1] for p in pts))
                    if hi[1] <= 0.0:
                        continue  # (on the other side)
                    # The swing: the leaf at every angle up to open
                    hit = any(segment_to_rect((0.0, 0.0), (w * math.cos(math.radians(deg)), w * math.sin(math.radians(deg))),
                                              lo, hi) < 0.02 for deg in range(5, int(DOOR_OPEN) + 1, 5))
                    # The way in past it: the box's part on the doorway's side of the open leaf
                    clear_lo = (max(lo[0], 0.0), max(lo[1], 0.0))
                    narrow = clear_lo[0] < hi[0] and clear_lo[1] < hi[1] and \
                        segment_to_rect((0.0, 0.0), (w * open_c, w * open_s), clear_lo, hi) < DOOR_CLEAR
                    if hit or narrow:
                        found.append(f"{door_name}: the {c['Kind'].lower()} at {c['At']} " +
                                     ("is in its leaf's swing" if hit else
                                      f"is less than {DOOR_CLEAR} m past its open leaf (the way in)"))
                        break
    return found


def lifts_over_openings(data):
    """Shooter Phase 6.5 (the user: a lift in front of a door): the doors and windows a lift's platform or frame covers on
    its wall, on any floor it passes (its own doorways at its stops aren't in the data: the builder adds them)"""
    settings = dict(DEFAULTS)
    settings.update(data.get("Settings", {}))
    spans = opening_spans(data)
    found = []
    for b in data.get("Buildings", []):
        s = dict(settings)
        s.update(b.get("Settings", {}))
        base = b.get("Base", 0.0)
        for l in b.get("Lifts", []):
            stops = lift_stops(b, l, s)
            half = LIFT_POST_X + 0.1
            for name, o, wall, line, a0, a1, bottom, top in spans:
                if name != b["Name"] or wall != l["Wall"]:
                    continue
                mid = (b["Min"][0] if wall in ("North", "South") else b["Min"][1]) + l["Offset"]
                if a0 < mid + half - 0.02 and a1 > mid - half + 0.02 and bottom < base + stops[-1] + 2.3 and top > base + stops[0]:
                    found.append(f"{name}'s lift ({wall}, offset {l['Offset']}) over its {o['Kind'].lower()} (offset {o['Offset']}, floor {o.get('Floor', 0)})")
    return found


def outer_walls(model, building, floor, bottom, top, s, inside=False):
    """The four outer walls of a building's floor (or its roof's parapet), in the footprint's edge, from bottom to top,
    with the openings of that floor: North and South run its whole width, East and West between them. Inside (a floor's,
    not the parapet's) and the building's Surfaces giving a WallInside: their inner faces in it (the warehouse's hall:
    light walls inside its rusty orange; without it, a building's outer walls are its WallOutside through)"""
    mx, mz = building["Min"]
    width, depth = building["Size"]
    t = s["WallThickness"]
    openings = {side: [] for side in WALL_SIDES}
    for o in building.get("Openings", []):
        if o.get("Floor", 0) == floor:
            openings[o["Wall"]].append(o)
    outside = "WallOutside"
    inner = inside and "WallInside" in building.get("Surfaces", {})

    def face(index):
        return (index, "WallInside") if inner else None
    wall(model, outside, (mx, 0, mz + t / 2), (mx + width, 0, mz + t / 2), 0, t, bottom, top, openings["North"], s,
         face(0))
    wall(model, outside, (mx, 0, mz + depth - t / 2), (mx + width, 0, mz + depth - t / 2), 0, t, bottom, top,
         openings["South"], s, face(1))
    # East and West: their openings' offsets count from the footprint's north edge, as the walls' own start
    east = [dict(o, Offset=o["Offset"] - t) for o in openings["East"]]
    west = [dict(o, Offset=o["Offset"] - t) for o in openings["West"]]
    wall(model, outside, (mx + width - t / 2, 0, mz + t), (mx + width - t / 2, 0, mz + depth - t), 2, t, bottom, top, east, s,
         face(3))
    wall(model, outside, (mx + t / 2, 0, mz + t), (mx + t / 2, 0, mz + depth - t), 2, t, bottom, top, west, s, face(2))


# ---------------------------------------------------------------------------------------------------------------------
# Doors: an opening of Kind Door with a Leaf gets one (Hinged) or two (Double) leaves on hinges, models of their own,
# and a Nav Area (Door) in the doorway, closed while the door is locked

LEAF_GAP = 0.01  # between a leaf and its frame, the floor and the other leaf


def leaf_model(width, height, s):
    """A leaf from its hinge (the model's origin) along +X, the floor at y 0: its slab and a handle on each side near
    its free end"""
    builder = MeshBuilder(record=False)
    half = s["DoorLeafThickness"] / 2
    builder.box("Door", (LEAF_GAP, LEAF_GAP, -half), (width - LEAF_GAP, height - LEAF_GAP, half))
    for side in (-1, 1):
        z0, z1 = sorted((side * half, side * (half + 0.035)))
        builder.box("Handle", (width - 0.16, 0.98, z0), (width - 0.04, 1.02, z1))
    return builder


def outer_doors(building, floor, bottom, s):
    """The doors of a building's floor: (name, leaves, area, locked); a leaf is (its hinge, its yaw in degrees: the
    leaf's +X along the wall, its width, its height), the area (its middle, yaw, half extents)"""
    mx, mz = building["Min"]
    width, depth = building["Size"]
    t = s["WallThickness"]
    doors = []
    for o in building.get("Openings", []):
        if o.get("Floor", 0) != floor or o.get("Kind") != "Door" or not o.get("Leaf"):
            continue
        side = o["Wall"]
        w = o.get("Width", s["DoorWidth"])
        h = o.get("Height", s["DoorHeight"])
        if side in ("North", "South"):
            middle = (mx + o["Offset"], mz + t / 2 if side == "North" else mz + depth - t / 2)
            along, yaw = (1.0, 0.0), 0.0       # the hinge at the west end, the leaf east of it
        else:
            middle = (mx + width - t / 2 if side == "East" else mx + t / 2, mz + o["Offset"])
            along, yaw = (0.0, 1.0), -90.0     # the hinge at the north end, the leaf south of it
        low = (middle[0] - along[0] * w / 2, bottom, middle[1] - along[1] * w / 2)
        high = (middle[0] + along[0] * w / 2, bottom, middle[1] + along[1] * w / 2)
        if o["Leaf"] == "Hinged":
            leaves = [(low, yaw, w, h)]
        elif o["Leaf"] == "Double":
            leaves = [(low, yaw, w / 2, h), (high, yaw + 180.0, w / 2, h)]
        else:
            raise SystemExit(f"build_level: {building['Name']}: a door's Leaf is Hinged or Double, not {o['Leaf']}")
        name = f"Door_{building['Name']}_{side}" + (f"_F{floor}" if floor else "")
        area = ((middle[0], bottom + 1.0, middle[1]), 0.0 if side in ("North", "South") else 90.0, (w / 2, 1.0, 0.45))
        doors.append((name, leaves, area, bool(o.get("Locked", False))))
    return doors


def inner_doors(building_name, floor, count, a, b, axis, w, bottom, s):
    """The doors in a room's wall (Shooter Phase 6.1): as outer_doors, from the wall's openings of Kind Door with a Leaf;
    the hinge at the opening's west (a wall along x) or north end (along z). Named by the building, the floor and the
    level's count of doors so far"""
    doors = []
    start = min(a[0], b[0]) if axis == 0 else min(a[1], b[1])  # (the wall's west or north end)
    for o in w.get("Openings", []):
        if o.get("Kind", "Door") != "Door" or not o.get("Leaf"):
            continue
        dw = o.get("Width", s["DoorWidth"])
        dh = o.get("Height", s["DoorHeight"])
        if axis == 0:
            middle = (start + o["Offset"], a[1])
            along, yaw = (1.0, 0.0), 0.0
        else:
            middle = (a[0], start + o["Offset"])
            along, yaw = (0.0, 1.0), -90.0
        low = (middle[0] - along[0] * dw / 2, bottom, middle[1] - along[1] * dw / 2)
        high = (middle[0] + along[0] * dw / 2, bottom, middle[1] + along[1] * dw / 2)
        if o["Leaf"] == "Hinged":
            leaves = [(low, yaw, dw, dh)]
        elif o["Leaf"] == "Double":
            leaves = [(low, yaw, dw / 2, dh), (high, yaw + 180.0, dw / 2, dh)]
        else:
            raise SystemExit(f"build_level: {building_name}: a door's Leaf is Hinged or Double, not {o['Leaf']}")
        name = f"Door_{building_name}_F{floor}_{count + len(doors) + 1}"
        area = ((middle[0], bottom + 1.0, middle[1]), 0.0 if axis == 0 else 90.0, (dw / 2, 1.0, 0.45))
        doors.append((name, leaves, area, bool(o.get("Locked", False))))
    return doors


# ---------------------------------------------------------------------------------------------------------------------
# Ladders: on an outer wall's outside from the building's ground floor to its roof (Phase 4.2), a model of their own in
# the ladder's space (x along the wall, y up from the ground floor, z out from the wall's face), an entity with the
# Ladder script and a Nav Link from its foot onto the roof

# A lift (the user, 2026-11-29: instead of the ladder's climb): an open platform on an outer wall's outside, in a frame of
# two guide posts, from the ground to the roof; railings on its two sides and outside (a gap in the outside one to step
# on), open toward the wall (stepping off onto the roof through the parapet's gap); its control panel on the right
# railing; a call panel beside it at the foot and on the parapet's inside at the top. LiftScript moves it
LIFT_WIDTH = 1.4        # along the wall
LIFT_DEPTH = 1.3        # out from it
LIFT_STANDOFF = 0.04    # the wall's face to the platform
LIFT_FLOOR = 0.12       # the platform's thickness: a slab, its top the floor the rider stands on
LIFT_CLEAR = 0.015      # its underside over the ground at the foot, its top over the roof at the top (the user,
                        # 2026-11-29: flush with the ground, the two surfaces fought to be drawn)
LIFT_RAIL = 1.0         # the railings' height
LIFT_RAIL_HALF = 0.025  # half a railing's bar
LIFT_ENTRY = 0.9        # the gap in the outside railing
LIFT_GAP = 1.6          # the parapet's gap at the top
LIFT_POST_X = LIFT_WIDTH / 2 + 0.1  # the guide posts' middle from the lift's
LIFT_BEAM_ABOVE = 2.3   # the frame's top beam over the roof (well over a head)
LIFT_LINK_OUT = 0.9     # the Nav Link's foot out from the wall (in front of the platform's entry)
LIFT_LINK_IN = 0.75     # its top in from the wall's outer face, on the landing

OUTWARD = {"North": ((0.0, -1.0), 180.0), "South": ((0.0, 1.0), 0.0), "East": ((1.0, 0.0), 90.0), "West": ((-1.0, 0.0), -90.0)}


def ladder_model(height):
    """Two rails from the ground to RAIL_RISE over the top, bent over the wall (a half circle of BEND) and down onto
    the roof; a rung every RUNG between (not at the ground nor at the top), brackets to the wall every BRACKETS"""
    builder = MeshBuilder(record=False)
    rx, ru = LADDER_RAIL_HALF
    top = height + LADDER_RAIL_RISE
    far = LADDER_STANDOFF - 2.0 * LADDER_BEND  # the leg's middle (behind the wall's face: on the roof)
    for side in (-1.0, 1.0):
        x = side * LADDER_RAIL_X
        builder.box("Ladder", (x - rx, 0.0, LADDER_STANDOFF - ru), (x + rx, top, LADDER_STANDOFF + ru))
        rings = []
        for i in range(LADDER_BEND_STEPS + 1):
            a = math.pi * i / LADDER_BEND_STEPS
            c, s_ = math.cos(a), math.sin(a)
            ring = []
            for px, pr in ((-rx, -ru), (rx, -ru), (rx, ru), (-rx, ru)):
                r = LADDER_BEND + pr
                ring.append((x + px, top + r * s_, LADDER_STANDOFF - LADDER_BEND + r * c))
            rings.append(ring)
        builder.sweep("Ladder", rings)
        builder.box("Ladder", (x - rx, height, far - ru), (x + rx, top, far + ru))
        y = LADDER_BRACKETS * 0.5
        while y < height:
            builder.box("Ladder", (x - 0.02, y - 0.02, 0.0), (x + 0.02, y + 0.02, LADDER_STANDOFF - ru))
            y += LADDER_BRACKETS
    inner = LADDER_RAIL_X - rx
    for k in range(1, round(height / LADDER_RUNG)):
        y = k * LADDER_RUNG
        builder.box("Ladder", (-inner, y - LADDER_RUNG_HALF, LADDER_STANDOFF - LADDER_RUNG_HALF),
                    (inner, y + LADDER_RUNG_HALF, LADDER_STANDOFF + LADDER_RUNG_HALF))
    return builder


def outer_ladders(building, s):
    """A building's ladders: (name, foot (x, y, z) on the wall's face, yaw (the ladder's +z out), height, outward (x, z))"""
    mx, mz = building["Min"]
    width, depth = building["Size"]
    base = building.get("Base", 0.0)
    height = building.get("Floors", 1) * s["StoryHeight"]
    ladders = []
    for i, l in enumerate(building.get("Ladders", [])):
        side = l["Wall"]
        (ox, oz), yaw = OUTWARD[side]
        if abs(height / LADDER_CYCLE - round(height / LADDER_CYCLE)) > 1e-6:
            raise SystemExit(f"build_level: {building['Name']}'s ladder: the climb's clips need a height that is a whole number of "
                             f"{LADDER_CYCLE:.1f} m (four rungs), not {height:g} m")
        if side in ("North", "South"):
            foot = (mx + l["Offset"], base, mz if side == "North" else mz + depth)
        else:
            foot = (mx + width if side == "East" else mx, base, mz + l["Offset"])
        name = f"Ladder_{building['Name']}_{side}" + (f"_{i + 1}" if len(building["Ladders"]) > 1 else "")
        ladders.append((name, foot, yaw, height, (ox, oz)))
    return ladders


def ladder_gaps(building):
    """The parapet's gaps over a building's ladders (the roof's openings): where the climber steps through"""
    floors = building.get("Floors", 1)
    return [{"Floor": floors, "Wall": l["Wall"], "Offset": l["Offset"], "Kind": "Door", "Width": LADDER_GAP}
            for l in building.get("Ladders", [])]


def lift_frame_model(height):
    """Two guide posts against the wall from the ground to BEAM_ABOVE over the roof, a beam across their tops"""
    builder = MeshBuilder(record=False)
    top = height + LIFT_BEAM_ABOVE
    for side in (-1.0, 1.0):
        x = side * LIFT_POST_X
        builder.box("Ladder", (x - 0.05, 0.0, 0.0), (x + 0.05, top, 0.12))
    builder.box("Ladder", (-LIFT_POST_X - 0.05, top - 0.12, 0.0), (LIFT_POST_X + 0.05, top, 0.12))
    return builder


def lift_platform_model():
    """The platform (its top at 0), its railings (two sides and outside, a gap to step on) and its control panel"""
    builder = MeshBuilder(record=False)
    w, d, r = LIFT_WIDTH / 2, LIFT_DEPTH, LIFT_RAIL_HALF
    z0, z1 = LIFT_STANDOFF, LIFT_STANDOFF + d
    builder.box("Stairs", (-w, -LIFT_FLOOR, z0), (w, 0.0, z1))
    for side in (-1.0, 1.0):
        x = side * (w - r)
        for z in (z0 + r, z1 - r):  # posts
            builder.box("Ladder", (x - r, 0.0, z - r), (x + r, LIFT_RAIL, z + r))
        for y in (LIFT_RAIL - r, LIFT_RAIL / 2):  # top and middle bars
            builder.box("Ladder", (x - r, y - r, z0), (x + r, y + r, z1))
    half_gap = LIFT_ENTRY / 2
    for x0, x1 in ((-w, -half_gap), (half_gap, w)):  # the outside railing, either side of the entry
        builder.box("Ladder", (x0 + (r if x0 > -w else 0), 0.0, z1 - 2 * r), (x1, LIFT_RAIL, z1))  # (a solid low panel: a kick plate
        # and the bars in one: simple, and nothing to step through)
    # The control panel on the right railing (the platform's -x: its right facing the wall), near the entry: both buttons
    lift_panel(builder, PANEL_ON_PLATFORM, ("Up", "Down"))
    return builder


# The lifts' panels (Shooter Phase 5.2, the user's reference picture: a lift's panel): a steel plate on a dark back, a
# square dark button with a light rim for each way, a pale arrow on it; the arrow of the way the lift goes lit (a model of
# its own, the lit arrows, over the pale one: the Lift and LiftCall scripts show it). Meters, in the panel's space: x to
# the right, y up, z out of its face (its back at 0)
PANEL_HALF_WIDTH = 0.065
PANEL_BUTTON = 0.088      # a button's rim, square (the user: twice the first one's)
PANEL_BUTTON_FACE = 0.068
PANEL_BUTTON_STEP = 0.112  # one button's middle to the next's
PANEL_ARROW = 0.024       # an arrow's half width (its height: 1.6 times)


def panel_buttons(ways):
    """The buttons' middles (y) for the ways ("Up", "Down"), the up one on top"""
    n = len(ways)
    return [((n - 1) / 2.0 - i) * PANEL_BUTTON_STEP for i in range(n)]


def lift_panel(builder, place, ways):
    """A panel's plate and buttons (place: the panel's space to the model's, a point at a time)"""
    half_height = PANEL_HALF_WIDTH + (len(ways) - 1) * PANEL_BUTTON_STEP / 2 + 0.02
    panel_box(builder, place, "Panel", (-PANEL_HALF_WIDTH - 0.006, -half_height - 0.006, 0.0), (PANEL_HALF_WIDTH + 0.006, half_height + 0.006, 0.006))
    panel_box(builder, place, "PanelPlate", (-PANEL_HALF_WIDTH, -half_height, 0.006), (PANEL_HALF_WIDTH, half_height, 0.012))
    for way, y in zip(ways, panel_buttons(ways)):
        b, f = PANEL_BUTTON / 2, PANEL_BUTTON_FACE / 2
        panel_box(builder, place, "ButtonRim", (-b, y - b, 0.012), (b, y + b, 0.017))
        panel_box(builder, place, "Button", (-f, y - f, 0.017), (f, y + f, 0.021))
        panel_arrow(builder, place, "Arrow", way, y, 0.021, 0.0235, 0.0)


def panel_arrow(builder, place, material, way, y, z0, z1, grow):
    """A triangle pointing up or down on a button (grow: meters larger all round: the lit one over the pale one)"""
    a, h = PANEL_ARROW + grow, PANEL_ARROW * 0.8 + grow
    tip = h if way == "Up" else -h
    triangle = [(0.0, y + tip), (-a, y - tip), (a, y - tip)]
    builder.prism(material, [place((x, yy, z0)) for x, yy in triangle] + [place((x, yy, z1)) for x, yy in triangle])


def panel_box(builder, place, material, lo, hi):
    corners = [place((x, y, z)) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]
    builder.box(material, tuple(min(c[i] for c in corners) for i in range(3)), tuple(max(c[i] for c in corners) for i in range(3)))


def lift_lit_model(place, ways, lit):
    """The lit arrow of one way (lit) of a panel with these ways, over its pale one"""
    builder = MeshBuilder(record=False)
    y = panel_buttons(ways)[ways.index(lit)]
    panel_arrow(builder, place, "ArrowLit", lit, y, 0.0205, 0.0245, 0.0012)
    return builder


# The platform's panel: on the right railing's inside (x = -w + 2r, facing +x: the panel's right is the platform's -z),
# its middle at the railing's top, LIFT_PANEL_Z from the wall (the Lift script's PanelLocal)
LIFT_PANEL_Z = 1.05


def PANEL_ON_PLATFORM(p):
    return (-LIFT_WIDTH / 2 + 2 * LIFT_RAIL_HALF + p[2], LIFT_RAIL + p[1], LIFT_PANEL_Z - p[0])


def PANEL_ON_WALL(p):
    return p


def lift_call_model(way):
    """A call panel on a wall (its face +z): one button, the way the caller goes (at the foot up, at the top down); both
    ways (a tuple: a stop between, Shooter Phase 6.2)"""
    builder = MeshBuilder(record=False)
    lift_panel(builder, PANEL_ON_WALL, way if isinstance(way, tuple) else (way,))
    return builder


def lift_stops(building, l, s):
    """A lift's stops, meters over the building's Base, lowest first (Shooter Phase 6.2: "Stops"; without them the ground
    floor's and the roof's)"""
    stops = l.get("Stops") or [0.0, building.get("Floors", 1) * s["StoryHeight"]]
    stops = sorted(float(v) for v in stops)
    if len(stops) < 2:
        raise SystemExit(f"build_level: {building['Name']}'s lift: two stops at least")
    return stops


def outer_lifts(building, s):
    """A building's lifts: (name, foot (x, y, z) on the wall's face, yaw (the lift's +z out), stops (meters over the
    foot), outward (x, z), inside, the call panels' side (1: the frame's right seen from the platform, -1 its left),
    calls (a stop's index: its call panel's place (x, y, z) and yaw, where one is given)).
    Inside (Shooter Phase 6.2): on the wall's inner face, the platform into the building (a catwalk's end). Calls (Phase
    6.3): a stop's call panel on another wall's inner face (where the rider waits: beside a catwalk's end)"""
    mx, mz = building["Min"]
    width, depth = building["Size"]
    base = building.get("Base", 0.0)
    t = s["WallThickness"]
    lifts = []
    for i, l in enumerate(building.get("Lifts", [])):
        side = l["Wall"]
        inside = bool(l.get("Inside", False))
        (ox, oz), yaw = OUTWARD[side]
        stops = lift_stops(building, l, s)
        y = base + stops[0]
        inset = t if inside else 0.0
        if side in ("North", "South"):
            foot = (mx + l["Offset"], y, mz + inset if side == "North" else mz + depth - inset)
        else:
            foot = (mx + width - inset if side == "East" else mx + inset, y, mz + l["Offset"])
        if inside:
            ox, oz, yaw = -ox, -oz, yaw + 180.0
        # (numbered when another of its lifts is on the same wall: Phase 7.2.3, the HQ's east and west lifts are named
        # by their walls)
        same = [k for k, o in enumerate(building["Lifts"]) if o["Wall"] == side and bool(o.get("Inside", False)) == inside]
        name = f"Lift_{building['Name']}_{side}" + ("_Inside" if inside else "") + \
            (f"_{same.index(i) + 1}" if len(same) > 1 else "")
        panels = -1.0 if l.get("PanelSide", "Right") == "Left" else 1.0
        calls = {}
        for c in l.get("Calls", []):
            k = int(c["Stop"])
            if not 0 <= k < len(stops):
                raise SystemExit(f"build_level: {name}'s call panel for stop {k}: it has {len(stops)} stops")
            cy = base + stops[k] + 1.2
            if "At" in c:
                # (the user, 2026-12-06: the HQ's panels were half in the corridor's side wall) anywhere on a wall's face:
                # At (x, z) in the building's space, the face's point; Facing, the way the panel looks
                calls[k] = ((mx + c["At"][0], cy, mz + c["At"][1]), OUTWARD[c["Facing"]][1])
                continue
            wall_side = c["Wall"]
            if wall_side in ("North", "South"):
                at = (mx + c["Offset"], cy, mz + t if wall_side == "North" else mz + depth - t)
            else:
                at = (mx + width - t if wall_side == "East" else mx + t, cy, mz + c["Offset"])
            calls[k] = (at, OUTWARD[wall_side][1] + 180.0)
        lifts.append((name, foot, yaw, [v - stops[0] for v in stops], (ox, oz), inside, panels, calls))
    return lifts


def free_lift(l, s):
    """A lift of the level's own Lifts (Shooter Phase 7.2): on the face of something not a building (a stack of
    containers), {Name, At: [x, z] (the frame's middle on that face), Wall (the face's side: North, South, East, West),
    Base (the ground, 0), Stops ([0, its top]), PanelSide}. As a building's outer lift (outer_lifts' tuple, without
    inside), but its top call panel on the frame's post (nothing to put it on: no parapet), facing in"""
    side = l["Wall"]
    (ox, oz), yaw = OUTWARD[side]
    base = l.get("Base", 0.0)
    stops = sorted(float(v) for v in l.get("Stops", []))
    if len(stops) != 2:
        raise SystemExit(f"build_level: the lift {l['Name']}: two stops (its foot and its top)")
    foot = (l["At"][0], base + stops[0], l["At"][1])
    panels = -1.0 if l.get("PanelSide", "Right") == "Left" else 1.0
    height = stops[1] - stops[0]
    c, sn = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    lx, lz = -panels * LIFT_POST_X, 0.0
    at = (foot[0] + lx * c + lz * sn, foot[1] + height + 1.2, foot[2] - lx * sn + lz * c)
    return f"Lift_{l['Name']}", foot, yaw, [0.0, height], (ox, oz), panels, {1: (at, yaw + 180.0)}


def lift_gaps(building, s):
    """The openings a building's outer lifts need: the parapet's gap over one that goes to the roof, a doorway on each
    floor it stops at above its lowest stop (Shooter Phase 6.2): where the rider steps off"""
    floors = building.get("Floors", 1)
    story = s["StoryHeight"]
    gaps = []
    for l in building.get("Lifts", []):
        if l.get("Inside"):
            continue
        for stop in lift_stops(building, l, s)[1:]:
            floor = stop / story
            if abs(floor - round(floor)) > 1e-6:
                raise SystemExit(f"build_level: {building['Name']}'s lift stops at {stop} m: not a floor's height")
            floor = round(floor)
            if floor >= floors:
                gaps.append({"Floor": floors, "Wall": l["Wall"], "Offset": l["Offset"], "Kind": "Door", "Width": LIFT_GAP})
            else:
                gaps.append({"Floor": floor, "Wall": l["Wall"], "Offset": l["Offset"], "Kind": "Door", "Width": LIFT_GAP,
                             "Height": 2.4})
    return gaps


# ---------------------------------------------------------------------------------------------------------------------
# The level

WALL_SIDES = ("North", "South", "East", "West")


def build_level(data):
    settings = dict(DEFAULTS)
    settings.update(data.get("Settings", {}))

    def s_of(building):
        merged = dict(settings)
        merged.update(building.get("Settings", {}))
        return merged
    models = {}       # model name -> MeshBuilder
    leaves = {}       # the doors' leaf models, by name
    doors = []        # (name, leaves: (hinge, yaw, width, height, model name), area, locked)
    ladders = []      # (name, foot, yaw, height, outward, model name)
    ladder_models = {}  # the ladders' models, by name (one per height)
    lifts = []          # (name, foot, yaw, height, outward, frame model name)
    report = []

    def add_lift(lift_name, foot, yaw, stops, outward, inside, panels, calls, note):
        height = stops[-1]
        frame = f"LiftFrame_{round(height * 100)}"
        if frame not in ladder_models:
            ladder_models[frame] = lift_frame_model(height)
        ladder_models.setdefault("LiftPlatform", lift_platform_model())
        ladder_models.setdefault("LiftCallUp", lift_call_model("Up"))
        ladder_models.setdefault("LiftCallDown", lift_call_model("Down"))
        # The lit arrows (shown by the scripts): the platform's two, each call panel's one
        ladder_models.setdefault("LiftLitUp", lift_lit_model(PANEL_ON_PLATFORM, ("Up", "Down"), "Up"))
        ladder_models.setdefault("LiftLitDown", lift_lit_model(PANEL_ON_PLATFORM, ("Up", "Down"), "Down"))
        ladder_models.setdefault("LiftCallLitUp", lift_lit_model(PANEL_ON_WALL, ("Up",), "Up"))
        ladder_models.setdefault("LiftCallLitDown", lift_lit_model(PANEL_ON_WALL, ("Down",), "Down"))
        if len(stops) > 2:
            ladder_models.setdefault("LiftCallBoth", lift_call_model(("Up", "Down")))
            ladder_models.setdefault("LiftCallLitBoth", lift_lit_model(PANEL_ON_WALL, ("Up", "Down"), "Up"))
        lifts.append((lift_name, foot, yaw, stops, outward, frame, inside, panels, calls))
        report.append(f"{lift_name}: {height:g} m, stops at " + ", ".join(f"{v:g}" for v in stops) + " m" + note)

    footprints = []
    for building in data.get("Buildings", []):
        name = building["Name"]
        s = dict(settings)
        s.update(building.get("Settings", {}))
        # A ladder's gap in the parapet: one of the roof's openings
        if building.get("Ladders"):
            building = dict(building, Openings=building.get("Openings", []) + ladder_gaps(building))
        # A lift's gap in the parapet: one of the roof's openings too
        if building.get("Lifts"):
            building = dict(building, Openings=building.get("Openings", []) + lift_gaps(building, s_of(building)))
        for lift_name, foot, yaw, stops, outward, inside, panels, calls in outer_lifts(building, s):
            add_lift(lift_name, foot, yaw, stops, outward, inside, panels, calls,
                     ", inside" if inside else f", a {LIFT_GAP:g} m gap in the parapet")
        for ladder_name, foot, yaw, height, outward in outer_ladders(building, s):
            model_name = f"Ladder_{round(height * 100)}"
            if model_name not in ladder_models:
                ladder_models[model_name] = ladder_model(height)
            ladders.append((ladder_name, foot, yaw, height, outward, model_name))
            report.append(f"{ladder_name}: {height:g} m, {round(height / LADDER_RUNG) - 1} rungs, a {LADDER_GAP:g} m gap in the parapet")
        mx, mz = building["Min"]
        width, depth = building["Size"]
        floors = building.get("Floors", 1)
        story = s["StoryHeight"]
        slab = s["FloorThickness"]
        t = s["WallThickness"]
        base = building.get("Base", 0.0)  # the ground floor's top above the level's origin
        # (Shooter Phase 6.1: Underground, a tunnel's: the ground isn't cut over it, and it has no roof: the ground's
        # underside is its ceiling, its walls' tops in the ground)
        underground = bool(building.get("Underground", False))
        if not underground:
            footprints.append((mx, mz, mx + width, mz + depth))

        def local(p):
            return (mx + p[0], mz + p[1])

        # Stairs first: the floors above get their holes
        holes = {f: [] for f in range(floors + 1)}
        for h in building.get("Holes", []):
            x0, z0 = local(h["Min"])
            holes[h["Floor"]].append((x0, z0, x0 + h["Size"][0], z0 + h["Size"][1]))
        # Shooter Phase 7.2.3: a stairwell's walls (each floor's and the roof hut's), the floors' holes over its flights
        building_walls = list(building.get("Walls", []))
        stairwell = None
        if building.get("Stairwell"):
            sw_walls, sw_holes, sw_flights, sw_hut, sw_check, sw_report = stairwell_plan(building, s)
            building_walls += sw_walls
            for f, rects in sw_holes.items():
                holes[f] += rects
            stairwell = (sw_flights, sw_hut, sw_check, sw_report)
        stair_parts = []
        for st in building.get("Stairs", []):
            f = st["From"]
            if not 0 <= f < floors:
                raise SystemExit(f"build_level: {name}'s stairs from floor {f}: the building has floors 0 to {floors - 1}")
            builder = models.setdefault(f"{name}_F{f}", MeshBuilder())
            covered, steps, riser, run = stairs(builder, "Stairs", local(st["At"]), st.get("Direction", "North"),
                                                st.get("Width", s["StairWidth"]), base + f * story, story, s)
            holes[f + 1].append(covered)
            stair_parts.append(f"floor {f} to {f + 1}: {steps} steps of {riser * 100:.1f} cm, {run:.2f} m long")

        lamp_settings = None
        lamp_count = 0
        if data.get("Lamps") and building.get("Lamps", True) is not False:
            lamp_settings = dict(LAMP_DEFAULTS)
            lamp_settings.update(data["Lamps"])
            lamp_settings.update(building.get("Lamps", {}) if isinstance(building.get("Lamps"), dict) else {})

        def room_walls(model, f, bottom, wall_top):
            # The rooms' walls of floor f (Over: its bottom that much over the floor, a roof hut's wall over the parapet)
            for w in building_walls:
                if w.get("Floor", 0) != f:
                    continue
                a, b = local(w["From"]), local(w["To"])
                if abs(a[0] - b[0]) > 1e-6 and abs(a[1] - b[1]) > 1e-6:
                    raise SystemExit(f"build_level: {name}: a wall from {w['From']} to {w['To']} isn't along x or z")
                axis = 0 if abs(a[1] - b[1]) < 1e-6 else 2
                wall(model, "Wall", (a[0], 0.0, a[1]), (b[0], 0.0, b[1]), axis, w.get("Thickness", t),
                     bottom + w.get("Over", 0.0), wall_top, w.get("Openings", []), s)
                for door_name, door_leaves, area, locked in inner_doors(name, f, len(doors), a, b, axis, w, bottom, s):
                    named = []
                    for hinge, yaw, dw, dh in door_leaves:
                        model_name = f"DoorLeaf_{round(dw * 100)}x{round(dh * 100)}"
                        if model_name not in leaves:
                            leaves[model_name] = leaf_model(dw, dh, s)
                        named.append((hinge, yaw, dw, dh, model_name))
                    doors.append((door_name, named, area, locked))
                    report.append(f"{door_name}: {len(named)} leaf(s) of {named[0][2]:.2f} x {named[0][3]:.2f} m, inside" +
                                  (", locked" if locked else ""))

        for f in range(floors + 1):
            top = base + f * story
            if f == floors and underground:
                break
            model = models.setdefault(f"{name}_Roof" if f == floors else f"{name}_F{f}", MeshBuilder())
            material = "Roof" if f == floors else "Floor"
            for x0, z0, x1, z1 in subtract_rects((mx, mz, mx + width, mz + depth), holes[f]):
                model.box(material, (x0, top - slab, z0), (x1, top, z1), "SlabEdge" if DRESSED else None,
                          "Ceiling" if DRESSED and f > 0 else None)  # (the lowest slab's underside is in the ground)
            if f == floors:
                if s["Parapet"] > 0.0:
                    outer_walls(model, building, f, top, top + s["Parapet"], s)
                if stairwell:
                    # The stairwell's top: the railing at its landing's edge; its hut on the roof, its walls and its
                    # door, its roof (the roof's model)
                    if building["Stairwell"].get("Hut", 0.0):
                        room_walls(model, f, top, top + building["Stairwell"]["Hut"])
                    stairwell[1](model, base)
                break
            if stairwell:
                stairwell[0](model, f, base)

            # The outer walls, in the footprint's edge
            bottom, wall_top = top, top + story - slab
            outer_walls(model, building, f, bottom, wall_top, s, inside=True)
            for door_name, door_leaves, area, locked in outer_doors(building, f, bottom, s):
                named = []
                for hinge, yaw, w, h in door_leaves:
                    model_name = f"DoorLeaf_{round(w * 100)}x{round(h * 100)}"
                    if model_name not in leaves:
                        leaves[model_name] = leaf_model(w, h, s)
                    named.append((hinge, yaw, w, h, model_name))
                doors.append((door_name, named, area, locked))
                report.append(f"{door_name}: {len(named)} leaf(s) of {named[0][2]:.2f} x {named[0][3]:.2f} m" +
                              (", locked" if locked else ""))

            # The rooms' walls
            room_walls(model, f, bottom, wall_top)

            # The base's dressing, lights: the rooms' ceiling lamps (a level's "Lamps", a building's own "Lamps" over them,
            # false: none)
            if lamp_settings is not None:
                ceiling = wall_top
                if underground:  # (its ceiling the ground's underside)
                    ceiling = min(wall_top, -data.get("Ground", {}).get("Thickness", settings["GroundThickness"]))
                inner = []
                for w in building_walls:
                    if w.get("Floor", 0) != f:
                        continue
                    a, b = local(w["From"]), local(w["To"])
                    half = w.get("Thickness", t) / 2
                    inner.append((min(a[0], b[0]) - half, min(a[1], b[1]) - half, max(a[0], b[0]) + half, max(a[1], b[1]) + half))
                lamp_count += room_lamps(name, f, (mx + t, mz + t, mx + width - t, mz + depth - t), top, ceiling,
                                         inner, holes[f + 1], LAMPS, lamp_settings)

        report.append(f"{name}: {width} x {depth} m, {floors} floor(s) of {story} m" +
                      ("; stairs " + "; ".join(stair_parts) if stair_parts else "") +
                      (f"; {stairwell[3]}" if stairwell else "") +
                      (f"; a parapet of {s['Parapet']} m" if s["Parapet"] > 0.0 else "") +
                      (f"; {lamp_count} lamp(s)" if lamp_count else ""))
        if stairwell:
            HEADROOM_PROBLEMS.extend(stairwell[2](base))

    # Shooter Phase 7.2 (the user: "the highest red blocks could have lifts instead" of stairs): a lift of its own on a
    # face of something that isn't a building (a stack of containers): its top call panel on the frame's post
    for l in data.get("Lifts", []):
        lift_name, foot, yaw, stops, outward, panels, calls = free_lift(l, settings)
        add_lift(lift_name, foot, yaw, stops, outward, False, panels, calls, ", on its own")

    for i, c in enumerate(data.get("Catwalks", [])):
        name = c.get("Name", f"Catwalk{i + 1}")
        s = dict(settings)
        s.update(c.get("Settings", {}))
        report.append(catwalk(models.setdefault(name, MeshBuilder()), name, c, s))

    # Cover (Shooter Phase 5.3): boxes on the ground, one model for all; Kind Crate (wood) or Barrier (a low concrete wall)
    for i, c in enumerate(data.get("Cover", [])):
        kind = c.get("Kind", "Crate")
        if kind not in COVER_KINDS:
            raise SystemExit(f"build_level: cover {i + 1}: Kind {kind} ({', '.join(COVER_KINDS)})")
        (x, z), (w, d) = c["At"], c["Size"]
        height = c.get("Height", 1.0)
        bottom = c.get("Bottom", 0.0)  # (Shooter Phase 7.1: above the ground, a gate's beam)
        if bottom >= height:
            raise SystemExit(f"build_level: cover {i + 1}: Bottom {bottom} not under Height {height}")
        # Dressed, a barrier outside the Ground (out in the valley) is BarrierOutside: lighter than the base's
        ground = data.get("Ground")
        if DRESSED and kind == "Barrier" and ground and not (ground["Min"][0] <= x <= ground["Min"][0] + ground["Size"][0] and
                                                            ground["Min"][1] <= z <= ground["Min"][1] + ground["Size"][1]):
            kind = "BarrierOutside"
        lo, hi = (x - w / 2, bottom, z - d / 2), (x + w / 2, height, z + d / 2)
        # Dressed, a box with a model (its own Model, or its Kind's in Dressing's CoverModels, in turn): the model at its
        # place, the box its collider (cover_model_entities), out of the cover's mesh
        choices = c.get("Model") or (data["Dressing"].get("CoverModels", {}).get(kind) if DRESSED else None)
        if choices:
            choices = [choices] if isinstance(choices, str) else choices
            used = sum(1 for m in COVER_MODELS if m[0] == kind)
            yaw = c.get("Yaw", 0.0 if w >= d else 90.0)
            # (a piece of furniture or a fixture: its front, its model's +z, away from the wall behind it: facing())
            if kind in ("Furniture", "Fixture"):
                yaw = ("Face", yaw)
            COVER_MODELS.append((kind, choices[used % len(choices)], lo, hi, yaw, i + 1, c.get("Tilt", [0.0, 0.0]), c.get("Fit", False), c.get("Mesh", False)))
            if kind not in GAP_EXEMPT:
                SOLIDS.append((lo, hi, kind))
            continue
        # (the model named to sort after the others: their entities keep their IDs)
        models.setdefault("Yard_Cover", MeshBuilder()).box(kind, lo, hi)
    if data.get("Cover"):
        report.append(f"Cover: {len(data['Cover'])} boxes" + (f", {len(COVER_MODELS)} of them models" if COVER_MODELS else ""))

    flood = data.get("Floodlights")
    if flood:
        report.append(floodlights(flood, models.setdefault("Yard_Floodlights", MeshBuilder()), ladder_models))

    ground = data.get("Ground")
    if ground:
        gx, gz = ground["Min"]
        gw, gd = ground["Size"]
        thickness = ground.get("Thickness", settings["GroundThickness"])
        model = models.setdefault("Ground", MeshBuilder())
        for x0, z0, x1, z1 in subtract_rects((gx, gz, gx + gw, gz + gd), footprints):
            model.box("Ground", (x0, -thickness, z0), (x1, 0.0, z1))
    return models, leaves, doors, ladders, ladder_models, lifts, report


def narrow_gaps(walkable):
    """Gaps between solid boxes that a character can't walk through but that are there (the user, 2026-12-04: "no
    spaces on the scene too narrow that I can't walk through, like space between the wall and the staircase"): two
    boxes at heights that overlap, apart across (or at a corner) by more than 2 cm and less than walkable. A 2 m grid
    finds the neighbors"""
    cells = {}
    for i, (lo, hi, _) in enumerate(SOLIDS):
        for gx in range(math.floor((lo[0] - walkable) / 2.0), math.floor((hi[0] + walkable) / 2.0) + 1):
            for gz in range(math.floor((lo[2] - walkable) / 2.0), math.floor((hi[2] + walkable) / 2.0) + 1):
                cells.setdefault((gx, gz), []).append(i)
    seen, found = set(), []
    for members in cells.values():
        for a in range(len(members)):
            for b in range(a + 1, len(members)):
                i, j = members[a], members[b]
                if (i, j) in seen:
                    continue
                seen.add((i, j))
                (lo1, hi1, m1), (lo2, hi2, m2) = SOLIDS[i], SOLIDS[j]
                if min(hi1[1], hi2[1]) - max(lo1[1], lo2[1]) <= 0.05:
                    continue  # (one over the other: a step, a slab)
                gx = max(lo1[0] - hi2[0], lo2[0] - hi1[0], 0.0)
                gz = max(lo1[2] - hi2[2], lo2[2] - hi1[2], 0.0)
                gap = math.hypot(gx, gz)
                if not 0.02 < gap < walkable:
                    continue
                # The gap's space between them (at the heights both have): another box in it fills it (a wall's piece
                # beside a window, the step between two steps)
                span = []
                for axis in (0, 2):
                    a0, a1 = max(lo1[axis], lo2[axis]), min(hi1[axis], hi2[axis])
                    if a0 > a1:
                        span.append((min(hi1[axis], hi2[axis]), max(lo1[axis], lo2[axis])))
                    elif a1 - a0 < 0.01:
                        span.append((a0 - 0.05, a1 + 0.05))  # (touching along this axis: the strip either side)
                    else:
                        span.append((a0, a1))
                y0, y1 = max(lo1[1], lo2[1]), min(hi1[1], hi2[1])
                filled = False
                for k in cells.get((math.floor((span[0][0] + span[0][1]) / 4.0), math.floor((span[1][0] + span[1][1]) / 4.0)), []):
                    if k in (i, j):
                        continue
                    lo3, hi3, _ = SOLIDS[k]
                    if (lo3[0] < span[0][1] - 1e-6 and hi3[0] > span[0][0] + 1e-6 and lo3[2] < span[1][1] - 1e-6 and
                            hi3[2] > span[1][0] + 1e-6 and lo3[1] < y1 - 1e-6 and hi3[1] > y0 + 1e-6):
                        filled = True
                        break
                if not filled:
                    found.append((gap, lo1, hi1, m1, lo2, hi2, m2))
    return found


# ---------------------------------------------------------------------------------------------------------------------
# Blender: textures, materials, objects, files

def to_blender(p):
    # engine (x, y up, z) -> Blender (x, y = -z, z up): a rotation, so faces keep their winding
    return (p[0], -p[2], p[1])


def grid_texture(path, color, size=256, grid=True):
    """The material's base color with a line along two edges: tiled once per meter, a grid of 1 m (grid False: the color
    alone, a small texture)"""
    if not grid:
        size = 4
    image = np.empty((size, size, 4), dtype=np.float32)
    image[:, :, :3] = color
    image[:, :, 3] = 1.0
    if grid:
        line = max(2, size // 64)
        shade = np.array(color) * 0.72
        image[:line, :, :3] = shade
        image[:, :line, :3] = shade
    img = bpy.data.images.new(os.path.basename(path), size, size, alpha=True)
    img.colorspace_settings.name = "Non-Color"  # the values as they are (sRGB in the file)
    img.pixels.foreach_set(image.ravel())
    img.filepath_raw = path
    img.file_format = "PNG"
    img.save()
    return img


def make_material(name, texture_dir):
    """A greybox material: its color in a texture (with the 1 m grid, unless its options say Grid False), its roughness,
    its options' Metallic, and Emission (the texture glows that strong too: the engine's emission is a texture's)"""
    color, roughness = MATERIALS[name][:2]
    options = MATERIALS[name][2] if len(MATERIALS[name]) > 2 else {}
    mat = bpy.data.materials.new(f"Greybox_{name}")
    if mat.node_tree is None:  # Blender 5 gives a new material its nodes
        mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = options.get("Metallic", 0.0)
    mat.use_backface_culling = True  # one-sided in the glTF: the boxes are closed
    image = grid_texture(os.path.join(texture_dir, f"Greybox_{name}.png"), color, grid=options.get("Grid", True))
    node = mat.node_tree.nodes.new("ShaderNodeTexImage")
    node.image = image
    mat.node_tree.links.new(node.outputs["Color"], bsdf.inputs["Base Color"])
    if options.get("Emission", 0.0) > 0.0:
        mat.node_tree.links.new(node.outputs["Color"], bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = options["Emission"]
    return mat


# ---------------------------------------------------------------------------------------------------------------------
# The dressing (Shooter, the base's dressing): a level's real materials instead of the greybox's. The data's "Dressing"
# names the texture sets (Tools/Textures/import_ambientcg.py: <Set>_Color, _NormalGL, _ORM in a folder each) with the
# meters one repeat of each covers, the set of each surface (the greybox material names: WallOutside, Wall, Floor, Roof,
# Stairs, Ground, Catwalk, Door, Crate, Barrier, Container...), and a building's own surfaces in its "Surfaces". A surface
# without a set keeps its greybox material (the lifts' panels, the railings, the furniture: until the props).
# A set of the level's own: "Source" (an imported set) and "Tint" (its color times this, in linear light: a paint's color
# on the source's look; the user 2026-12-08: the doors light olive), its color map written by the builder into
# <TextureDirectory>/<Set>/<Set>_Color.jpg, its normal and ORM maps the source's. "Metallic": its material's metalness,
# times its ORM map's (point_at_sources; 0: paint over a metal set).

class Dressing:
    def __init__(self, data, data_dir):
        d = data["Dressing"]
        self.folder = os.path.normpath(os.path.join(data_dir, d.get("TextureDirectory", "../Assets/Textures/AmbientCG")))
        self.sets = d["Sets"]            # set -> {"Tile": meters}
        self.surfaces = d.get("Surfaces", {})
        self.buildings = {b["Name"]: b.get("Surfaces", {}) for b in data.get("Buildings", [])}
        for where, table in [("Surfaces", self.surfaces)] + [(f"{b}'s Surfaces", t) for b, t in self.buildings.items()]:
            for surface, name in table.items():
                if surface not in MATERIALS:
                    raise SystemExit(f"build_level: Dressing: {where} names '{surface}', not a surface (one of {', '.join(MATERIALS)})")
                if name not in self.sets:
                    raise SystemExit(f"build_level: Dressing: {where} names the set '{name}', not in Dressing's Sets")
        for name, entry in self.sets.items():
            if "Source" in entry:
                self.tint(name, entry)
            for kind in ("Color", "NormalGL", "ORM"):
                if not os.path.exists(self.file(name, kind)):
                    raise SystemExit(f"build_level: Dressing: {self.file(name, kind)} doesn't exist (Tools/Textures/import_ambientcg.py)")
        self.materials = {}

    def file(self, name, kind):
        source = self.sets.get(name, {}).get("Source")
        if source and kind != "Color":
            return self.file(source, kind)
        return os.path.join(self.folder, name, f"{name}_{kind}.jpg")

    def tint(self, name, entry):
        """A set of the level's own: its color map, the source's times its Tint (in linear light)"""
        source = entry["Source"]
        if source not in self.sets or "Source" in self.sets[source]:
            raise SystemExit(f"build_level: Dressing: the set {name}'s Source {source} isn't an imported set in Sets")
        image = bpy.data.images.load(self.file(source, "Color"))
        pixels = np.empty(len(image.pixels), dtype=np.float32)
        image.pixels.foreach_get(pixels)
        pixels = pixels.reshape(-1, 4)
        linear = np.power(np.clip(pixels[:, :3], 0.0, 1.0), 2.2) * np.array(entry.get("Tint", [1.0, 1.0, 1.0]), dtype=np.float32)
        pixels[:, :3] = np.power(np.clip(linear, 0.0, 1.0), 1.0 / 2.2)
        image.pixels.foreach_set(pixels.ravel())
        path = os.path.join(self.folder, name, f"{name}_Color.jpg")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        image.file_format = "JPEG"
        image.save(filepath=path, quality=90)  # (as Tools/Textures/import_ambientcg.py writes the sets)
        bpy.data.images.remove(image)

    def set_of(self, model_name, surface):
        """The set a model's surface is dressed in (None: the greybox's): its building's, else the level's"""
        building = re.sub(r"_(F\d+|Roof)$", "", model_name)
        return self.buildings.get(building, {}).get(surface) or self.surfaces.get(surface)

    def material(self, name):
        """A set's material: its color, its normal map (OpenGL's convention, as glTF's), its ORM map's roughness (G) and
        metalness (B); the ORM's occlusion (R) is added to the file after the export (point_at_sources)"""
        if name not in self.materials:
            mat = bpy.data.materials.new(f"Dressed_{name}")
            if mat.node_tree is None:
                mat.use_nodes = True
            nodes, links = mat.node_tree.nodes, mat.node_tree.links
            bsdf = nodes.get("Principled BSDF")
            mat.use_backface_culling = True

            def image(kind, data):
                node = nodes.new("ShaderNodeTexImage")
                node.image = bpy.data.images.load(self.file(name, kind), check_existing=True)
                node.image.colorspace_settings.name = "Non-Color" if data else "sRGB"
                return node
            links.new(image("Color", False).outputs["Color"], bsdf.inputs["Base Color"])
            split = nodes.new("ShaderNodeSeparateColor")
            links.new(image("ORM", True).outputs["Color"], split.inputs["Color"])
            links.new(split.outputs["Green"], bsdf.inputs["Roughness"])
            links.new(split.outputs["Blue"], bsdf.inputs["Metallic"])
            normal = nodes.new("ShaderNodeNormalMap")
            links.new(image("NormalGL", True).outputs["Color"], normal.inputs["Color"])
            links.new(normal.outputs["Normal"], bsdf.inputs["Normal"])
            self.materials[name] = mat
        return self.materials[name]

    def sources(self):
        """The sets' files by name: the exported models point at them (not at copies)"""
        return {os.path.basename(self.file(n, k)): self.file(n, k) for n in self.sets for k in ("Color", "NormalGL", "ORM")}


def point_at_sources(path, sources, texture_dir, metallic=None):
    """A dressed model's file: its images at the sets' own files (the exporter copied them beside the greybox's), its
    ORM map as its occlusion too (glTF's occlusionTexture reads R, the exporter writes none), and a set's "Metallic"
    (metallic: set -> factor) as its material's metallicFactor (times the map's B: 0 paints a metal set's look on, the
    doors: a full metal shows only its dim reflections, the user 2026-12-08 found them too dark)"""
    with open(path, encoding="utf-8") as f:
        g = json.load(f)
    copies = []
    for image in g.get("images", []):
        base = os.path.basename(image.get("uri", ""))
        if base in sources:
            copies.append(os.path.join(texture_dir, base))
            image["uri"] = os.path.relpath(sources[base], os.path.dirname(path)).replace("\\", "/")
    for material in g.get("materials", []):
        orm = material.get("pbrMetallicRoughness", {}).get("metallicRoughnessTexture")
        if orm and g["images"][g["textures"][orm["index"]]["source"]].get("uri", "").endswith("_ORM.jpg"):
            material["occlusionTexture"] = {"index": orm["index"]}
        factor = (metallic or {}).get(material.get("name", "").removeprefix("Dressed_"))
        if factor is not None:
            material.setdefault("pbrMetallicRoughness", {})["metallicFactor"] = factor
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(g, f, indent="\t", separators=(",", ":"))
        f.write("\n")  # as the exporter writes it
    return copies


def make_object(name, builder, materials, dressing=None):
    vertices, faces, uvs, face_materials = [], [], [], []
    slots = sorted(builder.parts)
    slot_materials = []
    for slot, material in enumerate(slots):
        v, f, uv = builder.parts[material]
        dressed = dressing.set_of(name.split("_", 2)[-1], material) if dressing else None
        tile = dressing.sets[dressed].get("Tile", 1.0) if dressed else 1.0
        slot_materials.append(dressing.material(dressed) if dressed else materials[material])
        offset = len(vertices)
        vertices.extend(to_blender(p) for p in v)
        faces.extend(tuple(i + offset for i in face) for face in f)
        uvs.extend((u / tile, w / tile) for u, w in uv)  # one repeat of a set's texture across its Tile meters
        face_materials.extend([slot] * len(f))
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    for material in slot_materials:
        mesh.materials.append(material)
    mesh.polygons.foreach_set("material_index", face_materials)
    layer = mesh.uv_layers.new(name="UVMap")
    for loop in mesh.loops:
        layer.data[loop.index].uv = uvs[loop.vertex_index]
    mesh.update()
    if builder.smooth is not None:
        work = bmesh.new()  # (each face has corners of its own: joined, so that a normal can go across an edge)
        work.from_mesh(mesh)
        bmesh.ops.remove_doubles(work, verts=work.verts, dist=1e-5)
        work.to_mesh(mesh)
        work.free()
        mesh.shade_smooth()
        mesh.set_sharp_from_angle(angle=math.radians(builder.smooth))
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def export_model(path, obj, texture_dir):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    # .gltf with its .bin and the textures beside it in their own folder: the engine reads textures from files, not
    # embedded in a .glb; every model of every level names the same few grid textures
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLTF_SEPARATE", use_selection=True, export_yup=True,
                              export_apply=True, export_materials="EXPORT",
                              export_texture_dir=os.path.relpath(texture_dir, os.path.dirname(path)))


# ---------------------------------------------------------------------------------------------------------------------
# The scene

def door_entities(project_dir, doors, leaf_files, settings):
    """A door's leaves (a model on its hinge, a Box collider, a Kinematic body: the navmesh's bake leaves them out; the
    door script, its fields the Area, the other leaf, Locked) and its Nav Area (Door: closed while locked)"""
    entities = []
    next_id = DOOR_IDS
    script = settings["DoorScript"]
    half = settings["DoorLeafThickness"] / 2
    for name, leaves, (middle, area_yaw, extents), locked in doors:
        area_id = next_id + len(leaves)
        ids = [next_id + i for i in range(len(leaves))]
        for i, (hinge, yaw, w, h, model) in enumerate(leaves):
            relative = os.path.relpath(leaf_files[model], project_dir).replace("\\", "/")
            fields = f"        Area: {{Entity: {area_id}}}\n        Width: {{Float: {w:g}}}\n"
            if len(leaves) > 1:
                fields += f"        Partner: {{Entity: {ids[1 - i]}}}\n"
            if locked:
                fields += "        Locked: {Bool: true}\n"
            behavior = (f"    Script:\n      Class: {script}\n      Fields:\n{fields}") if script else ""
            leaf_name = name if len(leaves) == 1 else f"{name}_{'AB'[i]}"
            entities.append(f"""  - ID: {ids[i]}
    Name: {leaf_name}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{hinge[0]:g}, {hinge[1]:g}, {hinge[2]:g}]
      Rotation: [0, {yaw:g}, 0]
      Scale: [1, 1, 1]
    Model:
      File: {relative}
    Collider:
      Shape: Box
      Offset: [{w / 2:g}, {h / 2:g}, 0]
      HalfExtents: [{w / 2 - LEAF_GAP:g}, {h / 2 - LEAF_GAP:g}, {half:g}]
      Radius: 0.5
      HalfHeight: 0.5
      Friction: 0.5
      Restitution: 0
      IsTrigger: false
    RigidBody:
      Type: Kinematic
      Mass: 1
      LinearDamping: 0.05
      AngularDamping: 0.05
      GravityFactor: 1
      LockRotation: [false, false, false]
      ContinuousCollision: false
{behavior}""")
        entities.append(f"""  - ID: {area_id}
    Name: {name} Area
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{middle[0]:g}, {middle[1]:g}, {middle[2]:g}]
      Rotation: [0, {area_yaw:g}, 0]
      Scale: [1, 1, 1]
    NavArea:
      Type: Door
      HalfExtents: [{extents[0]:g}, {extents[1]:g}, {extents[2]:g}]
      Cost: 1
      Open: {"false" if locked else "true"}
""")
        next_id = area_id + 1
    if next_id > LEVEL_IDS_END:
        raise SystemExit("build_level: too many doors for the level's IDs")
    return entities


def ladder_entities(project_dir, ladders, ladder_files, settings):
    """A ladder: its model on the wall's face (its +z out), a Box collider between the wall and the rungs' front up to
    the top (Not Walkable: the navmesh's bake makes nothing of its top), the ladder script (LadderScript: Height, Link);
    then its Nav Link (Ladder, both ways) from where a climber stands at its foot to the landing past the wall"""
    entities = []
    next_id = LADDER_IDS
    script = settings.get("LadderScript", "")
    depth = LADDER_STANDOFF + LADDER_RAIL_HALF[1]
    for name, foot, yaw, height, (ox, oz), model in ladders:
        ladder_id, link_id = next_id, next_id + 1
        relative = os.path.relpath(ladder_files[model], project_dir).replace(os.sep, "/")
        behavior = (f"    Script:\n      Class: {script}\n      Fields:\n        Height: {{Float: {height:g}}}\n"
                    f"        Link: {{Entity: {link_id}}}\n") if script else ""
        entities.append(f"""  - ID: {ladder_id}
    Name: {name}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{foot[0]:g}, {foot[1]:g}, {foot[2]:g}]
      Rotation: [0, {yaw:g}, 0]
      Scale: [1, 1, 1]
    Model:
      File: {relative}
    Collider:
      Shape: Box
      Offset: [0, {height / 2:g}, {depth / 2:g}]
      HalfExtents: [{LADDER_RAIL_X + LADDER_RAIL_HALF[0]:g}, {height / 2:g}, {depth / 2:g}]
      Radius: 0.5
      HalfHeight: 0.5
      Friction: 0.5
      Restitution: 0
      IsTrigger: false
      NotWalkable: true
{behavior}""")
        start = (foot[0] + ox * LADDER_LINK_OUT, foot[1], foot[2] + oz * LADDER_LINK_OUT)
        end = (-ox * (LADDER_LINK_OUT + LADDER_LINK_IN), height, -oz * (LADDER_LINK_OUT + LADDER_LINK_IN))
        entities.append(f"""  - ID: {link_id}
    Name: {name} Link
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{start[0]:g}, {start[1]:g}, {start[2]:g}]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    NavLink:
      Type: Ladder
      End: [{round(end[0], 4) + 0.0:g}, {round(end[1], 4) + 0.0:g}, {round(end[2], 4) + 0.0:g}]
      Bidirectional: true
      Radius: 0.5
      Enabled: true
""")
        next_id += 2
    if next_id > LEVEL_IDS_END:
        raise SystemExit("build_level: too many ladders for the level's IDs")
    return entities


def lift_entities(project_dir, lifts, model_files, settings):
    """A lift: its frame (a model on the wall's face, its +z out), its platform (a Box collider for the floor, a Kinematic
    body: the navmesh's bake leaves it out; LiftScript: Height, Link), its railings (children, each a Box and a Kinematic
    body: they go with it), a call panel at the foot and at the top (LiftCallScript: Lift, Level), and its Nav Link
    (Ladder: straight up, both ways) from in front of it to the landing past the wall"""
    entities = []
    next_id = LIFT_IDS
    script = settings.get("LiftScript", "")
    call_script = settings.get("LiftCallScript", "")
    rel = lambda name: os.path.relpath(model_files[name], project_dir).replace(os.sep, "/")
    body = """    RigidBody:
      Type: Kinematic
      Mass: 1
      LinearDamping: 0.05
      AngularDamping: 0.05
      GravityFactor: 1
      LockRotation: [false, false, false]
      ContinuousCollision: false
"""

    def box(offset, half, walkable=True):
        return (f"    Collider:\n      Shape: Box\n      Offset: [{offset[0]:g}, {offset[1]:g}, {offset[2]:g}]\n"
                f"      HalfExtents: [{half[0]:g}, {half[1]:g}, {half[2]:g}]\n      Radius: 0.5\n      HalfHeight: 0.5\n"
                f"      Friction: 0.5\n      Restitution: 0\n      IsTrigger: false\n" + ("" if walkable else "      NotWalkable: true\n"))

    def entity(id_, name, parent, at, yaw, rest):
        return (f"  - ID: {id_}\n    Name: {name}\n    Parent: {parent}\n    Transform:\n"
                f"      Translation: [{round(at[0], 4) + 0.0:g}, {round(at[1], 4) + 0.0:g}, {round(at[2], 4) + 0.0:g}]\n"
                f"      Rotation: [0, {yaw:g}, 0]\n      Scale: [1, 1, 1]\n" + rest)

    w, d, r = LIFT_WIDTH / 2, LIFT_DEPTH, LIFT_RAIL_HALF
    z0, z1 = LIFT_STANDOFF, LIFT_STANDOFF + d
    # Its motor's sound while it moves (the lift script plays and stops it)
    motor = """    AudioSource:
      Clip: Assets/Audio/Lift_Motor.wav
      Bus: Effects
      Volume: 0.45
      Pitch: 1
      Loop: true
      PlayOnStart: false
      Stream: false
      Spatial: true
      MinDistance: 2
      MaxDistance: 20
"""
    for name, foot, yaw, stops, (ox, oz), frame, inside, panels, wall_calls in lifts:
        height = stops[-1]
        frame_id, platform_id = next_id, next_id + 1
        rails = [next_id + 2 + i for i in range(4)]
        bottom_id, top_id, link_id = next_id + 6, next_id + 7, next_id + 8
        # The lit arrows (Shooter Phase 5.2): the platform panel's up and down, the call panels' (children: they go with them)
        lit_up_id, lit_down_id, bottom_lit_id, top_lit_id = next_id + 9, next_id + 10, next_id + 11, next_id + 12
        # (Shooter Phase 6.2: a stop between: its call panel and its lit arrow, and a Nav Link more, after them)
        middle = len(stops) - 2
        middle_ids = [(next_id + 13 + 2 * i, next_id + 14 + 2 * i) for i in range(middle)]
        link_ids = [link_id] + [next_id + 13 + 2 * middle + i for i in range(middle)]
        entities.append(entity(frame_id, name, LEVEL_IDS, foot, yaw, f"    Model:\n      File: {rel(frame)}\n"))
        # (its travel: from the slab over the ground to its top a little over the roof; its stops' the same way)
        travel = [0.0] + [round(v - LIFT_FLOOR, 4) for v in stops[1:]]
        behavior = (f"    Script:\n      Class: {script}\n      Fields:\n        Height: {{Float: {travel[-1]:g}}}\n"
                    f"        Link: {{Entity: {link_id}}}\n        LitUp: {{Entity: {lit_up_id}}}\n"
                    f"        LitDown: {{Entity: {lit_down_id}}}\n" +
                    (f"        Stops: {{String: \"{' '.join(f'{v:g}' for v in travel)}\"}}\n" if middle else "")) if script else ""
        rest = (foot[0], foot[1] + LIFT_FLOOR + LIFT_CLEAR, foot[2])  # (the slab resting on the ground, a little over it)
        entities.append(entity(platform_id, f"{name} Platform", LEVEL_IDS, rest, yaw,
                               f"    Model:\n      File: {rel('LiftPlatform')}\n" +
                               box((0.0, -LIFT_FLOOR / 2, (z0 + z1) / 2), (w, LIFT_FLOOR / 2, d / 2)) + body + behavior + motor))
        # The railings: the two sides, the outside either side of the entry (in the platform's space)
        half_gap = LIFT_ENTRY / 2
        pieces = [((-(w - r), LIFT_RAIL / 2, (z0 + z1) / 2), (r, LIFT_RAIL / 2, d / 2), "Right"),
                  (((w - r), LIFT_RAIL / 2, (z0 + z1) / 2), (r, LIFT_RAIL / 2, d / 2), "Left"),
                  ((-(w + half_gap) / 2, LIFT_RAIL / 2, z1 - r), ((w - half_gap) / 2, LIFT_RAIL / 2, r), "Outside Right"),
                  (((w + half_gap) / 2, LIFT_RAIL / 2, z1 - r), ((w - half_gap) / 2, LIFT_RAIL / 2, r), "Outside Left")]
        # (Not Walkable: the navmesh is baked around the sides, a way along the wall doesn't go into them. The outside's two
        # not: with the characters' radius off either side of the entry, nothing of it would be left)
        for rail_id, (offset, half, label) in zip(rails, pieces):
            entities.append(entity(rail_id, f"{name} Railing {label}", platform_id, (0.0, 0.0, 0.0), 0.0,
                                   box(offset, half, walkable=label.startswith("Outside")) + body))
        for lit_id, way in ((lit_up_id, "Up"), (lit_down_id, "Down")):
            entities.append(entity(lit_id, f"{name} Lit {way}", platform_id, (0.0, 0.0, 0.0), 0.0,
                                   f"    Model:\n      File: {rel('LiftLit' + way)}\n"))
        # The call panels: on the wall beside the lift at the foot, on the parapet's inside at the top, beside the doorway
        # on a floor between (the level's space); an inside lift's all beside its frame (Shooter Phase 6.2)
        def place(local):
            c, sn = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
            return (foot[0] + local[0] * c + local[2] * sn, foot[1] + local[1], foot[2] - local[0] * sn + local[2] * c)
        calls = [(bottom_id, bottom_lit_id, 0)] + [(c, l_, i + 1) for i, (c, l_) in enumerate(middle_ids)] + \
            [(top_id, top_lit_id, len(stops) - 1)]
        for call_id, lit_id, level_index in calls:
            stop = stops[level_index]
            last = level_index == len(stops) - 1
            way = "Up" if level_index == 0 else "Down" if last else "Both"
            reach = ""
            if level_index in wall_calls:
                at, turn = wall_calls[level_index]  # (Phase 6.3: on the wall it was asked on)
            elif level_index == 0 or inside:
                local, turn = (-panels * (LIFT_POST_X + 0.35), stop + 1.2, 0.0), yaw
                if inside and level_index > 0:
                    reach = "        Reach: {Float: 2.6}\n"  # (from the catwalk beside the lift's frame)
            elif last and abs(stop - height) < 1e-6 and not inside:
                local, turn = (-panels * (LIFT_GAP / 2 + 0.35), height + 0.75, -settings["WallThickness"]), yaw + 180.0
            else:
                local, turn = (-panels * (LIFT_GAP / 2 + 0.35), stop + 1.2, -settings["WallThickness"]), yaw + 180.0
            call = (f"    Script:\n      Class: {call_script}\n      Fields:\n        Lift: {{Entity: {platform_id}}}\n"
                    f"        Level: {{Int: {level_index}}}\n        Lit: {{Entity: {lit_id}}}\n" + reach) if call_script else ""
            label = "Bottom" if level_index == 0 else "Top" if last else f"Stop {level_index + 1}"
            model_way = "Both" if way == "Both" else way
            CALL_PANELS.append((f"{name} Call {label}", at if level_index in wall_calls else place(local), turn))
            entities.append(entity(call_id, f"{name} Call {label}", LEVEL_IDS,
                                   at if level_index in wall_calls else place(local), turn,
                                   f"    Model:\n      File: {rel('LiftCall' + model_way)}\n" + call))
            entities.append(entity(lit_id, f"{name} Call {label} Lit", call_id, (0.0, 0.0, 0.0), 0.0,
                                   f"    Model:\n      File: {rel('LiftCallLit' + ('Both' if way == 'Both' else way))}\n"))

        # The Nav Links (Ladder, both ways): from each stop's landing to the next's. An outer lift's: at the foot out in
        # front of it, above inside past the wall; an inside lift's: in front of its platform at each stop
        def landing(k):
            up = stops[k]
            if inside:
                out = LIFT_STANDOFF + LIFT_DEPTH + 0.45
                return (foot[0] + ox * out, foot[1] + up, foot[2] + oz * out)
            if k == 0:
                return (foot[0] + ox * LIFT_LINK_OUT, foot[1], foot[2] + oz * LIFT_LINK_OUT)
            return (foot[0] - ox * LIFT_LINK_IN, foot[1] + up, foot[2] - oz * LIFT_LINK_IN)
        for k, this_link in enumerate(link_ids):
            a, b = landing(k), landing(k + 1)
            end = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
            entities.append(f"""  - ID: {this_link}
    Name: {name} Link{'' if k == 0 else f' {k + 1}'}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{round(a[0], 4) + 0.0:g}, {round(a[1], 4) + 0.0:g}, {round(a[2], 4) + 0.0:g}]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    NavLink:
      Type: Ladder
      End: [{round(end[0], 4) + 0.0:g}, {round(end[1], 4) + 0.0:g}, {round(end[2], 4) + 0.0:g}]
      Bidirectional: true
      Radius: 0.5
      Enabled: true
""")
        next_id += 13 + 3 * middle
    if next_id > PLACE_IDS:
        raise SystemExit(f"build_level: too many lifts for the level's IDs (to {next_id}, the places' from {PLACE_IDS})")
    return entities


def prop_entities(project_dir, props):
    """Shooter Phase 6.5: the props (`"Props"`: `Prefab`, `At` [x, z], optional `Y` and `Yaw`): each an instance of a
    one-entity prefab (its root's components as the prefab has them, and its link: `Prefab: {File}`), at its place"""
    entities = []
    cache = {}
    for i, p in enumerate(props):
        prefab = p["Prefab"]
        if prefab not in cache:
            path = os.path.join(project_dir, prefab)
            with open(path, encoding="utf-8") as f:
                text = f.read().replace("\r\n", "\n")
            blocks = re.split(r"(?m)^(?=  - ID: )", text.partition("Entities:\n")[2])
            roots = [b for b in blocks if b.startswith("  - ID: ") and re.search(r"(?m)^    Parent: 0$", b)]
            if len(roots) != 1 or len([b for b in blocks if b.startswith("  - ID: ")]) != 1:
                raise SystemExit(f"build_level: the prop {prefab}: one entity in the prefab, please (it has {len(blocks) - 1})")
            lines = roots[0].rstrip("\n").split("\n")
            # its components: everything after the Transform's three lines
            start = next(k for k, line in enumerate(lines) if line == "    Transform:") + 4
            cache[prefab] = ("\n".join(lines[start:]) + "\n", re.search(r"(?m)^    Name: (.*)$", roots[0]).group(1))
        components, name = cache[prefab]
        x, z = p["At"]
        entities.append(f"""  - ID: {PROP_IDS + i}
    Name: {name} {i + 1}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{round(x, 4) + 0.0:g}, {round(p.get('Y', 0.0), 4) + 0.0:g}, {round(z, 4) + 0.0:g}]
      Rotation: [0, {p.get('Yaw', 0.0):g}, 0]
      Scale: [1, 1, 1]
    Prefab: {{File: {prefab}}}
""" + components)
    if PROP_IDS + len(props) > PROP_IDS_END:
        raise SystemExit("build_level: too many props for the level's IDs")
    return entities


def place_entities(data, settings):
    """Shooter Phase 6.5 (the user: a message with a place's name as one gets in or close): a building's `"Label"`
    (`Title`, `Line`) gives a trigger round it (PlaceMargin out from its footprint, from its base to over its roof) with
    the NoticeScript (Kind Place): the HUD shows the name and the line as the player comes in"""
    script = settings.get("NoticeScript", "")
    if not script:
        return []
    entities = []
    places = []  # (name, label, the box's middle at its bottom (x, y, z), its half sizes)
    for b in data.get("Buildings", []):
        s = dict(settings)
        s.update(b.get("Settings", {}))
        mx, mz = b["Min"]
        w, d = b["Size"]
        base = b.get("Base", 0.0)
        label = b.get("Label")
        if label:
            top = max(base + b.get("Floors", 1) * s["StoryHeight"] + 1.5, 3.0)
            bottom = min(base, 0.0)
            m = s["PlaceMargin"]
            places.append((b["Name"], label, (mx + w / 2, bottom, mz + d / 2), (w / 2 + m, (top - bottom) / 2, d / 2 + m)))
        # Shooter Phase 7.2.1 (the user: where is the commander's office?): a room's name as the player comes in, its
        # trigger the room's rectangle (in the building's coordinates) on its floor, from the floor up a story
        for r in b.get("Rooms", []):
            (x0, z0), (rw, rd) = r["Min"], r["Size"]
            y = base + r["Floor"] * s["StoryHeight"]
            places.append((f"{b['Name']}_{r['Title'].replace(' ', '').replace(chr(39), '')}", r,
                           (mx + x0 + rw / 2, y, mz + z0 + rd / 2), (rw / 2, s["StoryHeight"] / 2, rd / 2)))
    for name, label, (cx, bottom, cz), (hx, hy, hz) in places:
        i = len(entities)
        if PLACE_IDS + i >= PROP_IDS:
            raise SystemExit("build_level: too many places for the level's IDs")
        quote = lambda text: text.replace("\\", "\\\\").replace('"', '\\"')
        entities.append(f"""  - ID: {PLACE_IDS + i}
    Name: Place {name}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{cx:g}, {bottom:g}, {cz:g}]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Collider:
      Shape: Box
      Offset: [0, {hy:g}, 0]
      HalfExtents: [{hx:g}, {hy:g}, {hz:g}]
      Radius: 0.5
      HalfHeight: 0.5
      Friction: 0.5
      Restitution: 0
      IsTrigger: true
    Script:
      Class: {script}
      Fields:
        Title: {{String: "{quote(label['Title'])}"}}
        Line: {{String: "{quote(label.get('Line', ''))}"}}
        Kind: {{Enum: Place}}
""")
    return entities


def section_entities(data, settings):
    """Shooter Phase 7.2.2 (the user: not all the guards at one place): the level's `"Sections"`, each a `Name` and a
    rectangle on the ground (`Min` [x, z], `Size` [x, z], all floors), an entity "Section <Name>" at its middle with the
    SectionScript (HalfX, HalfZ): the guards answer for their section and go only half into a neighbor's. Checked: no
    two overlap"""
    script = settings.get("SectionScript", "")
    sections = data.get("Sections", [])
    if not script or not sections:
        return []
    if SECTION_IDS + len(sections) > SECTION_IDS_END:
        raise SystemExit("build_level: too many sections for the level's IDs")
    for i, a in enumerate(sections):
        for b in sections[i + 1:]:
            (ax, az), (aw, ad) = a["Min"], a["Size"]
            (bx, bz), (bw, bd) = b["Min"], b["Size"]
            if min(ax + aw, bx + bw) - max(ax, bx) > 0.01 and min(az + ad, bz + bd) - max(az, bz) > 0.01:
                raise SystemExit(f"build_level: the sections {a['Name']} and {b['Name']} overlap")
    entities = []
    for i, sec in enumerate(sections):
        (x, z), (w, d) = sec["Min"], sec["Size"]
        entities.append(f"""  - ID: {SECTION_IDS + i}
    Name: Section {sec['Name']}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{x + w / 2:g}, 0, {z + d / 2:g}]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Script:
      Class: {script}
      Fields:
        HalfX: {{Float: {w / 2:g}}}
        HalfZ: {{Float: {d / 2:g}}}
""")
    return entities


def lamp_entities(data):
    """The base's dressing, lights: the rooms' lamps (LAMPS, from room_lamps), a point light each under its panel, its
    light in its room's box (Bounds, relative to the light), without shadows"""
    if LAMP_IDS + len(LAMPS) > LAMP_IDS_END:
        raise SystemExit("build_level: too many lamps for the level's IDs")
    color = dict(LAMP_DEFAULTS, **data.get("Lamps", {}))["LampColor"]
    v = lambda p: "[" + ", ".join(f"{round(c, 4) + 0.0:g}" for c in p) + "]"
    entities = []
    for i, (name, (x, y, z), (lo, hi), intensity, reach) in enumerate(LAMPS):
        entities.append(f"""  - ID: {LAMP_IDS + i}
    Name: {name}
    Parent: {LEVEL_IDS}
    Tags: [Powered]
    Transform:
      Translation: {v((x, y, z))}
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    PointLight:
      Enabled: true
      Color: {v(color)}
      Intensity: {intensity:g}
      Range: {reach:g}
      CastShadows: false
      Bounds:
        Min: {v((lo[0] - x, lo[1] - y, lo[2] - z))}
        Max: {v((hi[0] - x, hi[1] - y, hi[2] - z))}
""")
    return entities

# Shooter Phase 10.1, the night: the yard's floodlights (a lamp's head on a pole, aimed at a point on the ground) and the
# towers' searchlights (a head on a pedestal, turning to and fro: SearchlightScript). A head is a model of its own (its
# beam along its -y, as a spot light's), the light a child of it, behind its lens: a head turned turns its light.
FLOOD_DEFAULTS = {
    "Intensity": 250.0,   # the spot light's (inverse square: a surface 16 m off gets about 1)
    "Range": 45.0,
    "InnerAngle": 24.0,
    "OuterAngle": 38.0,
    "Color": [0.88, 0.93, 1.0],  # (a metal halide lamp's cold white)
    "Enabled": True,      # a scene of the level by day turns them off (a variant: make_variant.py)
    "CastShadows": True,  # (the ones nearest the camera get the shadow maps)
    "Height": 9.0,        # a pole's: its head's middle above the ground
    "Sweep": 45.0,        # a searchlight: degrees either way of its aim
    "Period": 16.0,       # seconds there and back
}
FLOOD_POLE = 0.11      # a pole's half width
# A lamp's light is inside its head, behind the glass: its cone (38 degrees to each side) is as wide as the glass where it
# leaves it. The head would shade its own light, so by night it casts no shadow (Model.CastShadows, BaseNight.variant.json)
FLOOD_LIGHT = 0.06     # the light's place over the head's middle, away from its beam
# A searchlight's head this high over the roof: the whole cone of its light (38 degrees round its middle) passes over a
# parapet of 1 m over its whole sweep from 2.25 m on, and the drum stands clear of it
SEARCHLIGHT_HEIGHT = 2.4
SEARCHLIGHT_RADIUS = 0.34  # its drum's
SEARCHLIGHT_FRONT = 0.36   # the drum's rim under the head's middle, along its beam
SEARCHLIGHT_LIGHT = 0.04   # the light's place, behind the head's middle (as FLOOD_LIGHT)
SEARCHLIGHT_YOKE = 0.5     # the yoke's foot under the head's middle; under it the turntable, then the motor's box
SEARCHLIGHT_TABLE = 0.08


def floodlight_head_model(lit):
    """A lamp's head round its pivot (the origin): its housing behind, the lens at its front (glowing when lit), the beam
    along -y. Two models: a light that is off has the unlit one (a variant of the scene that turns it on sets its file)"""
    builder = MeshBuilder(record=False)
    builder.box("Railing", (-0.3, -0.22, -0.3), (0.3, 0.42, 0.3))
    builder.box("Lamp" if lit else "LampOff", (-0.25, -0.26, -0.25), (0.25, -0.22, 0.25))
    return builder


def searchlight_head_model(lit):
    """A searchlight's drum round its pivot (the user's reference, 2026-12-28: a round tower light), its beam along -y as
    floodlight_head_model's: a rounded back, a rim standing out past a round plate with seven round lamps, and the two
    pins it tilts on, along x"""
    builder = MeshBuilder(record=False)
    builder.smooth = 40.0
    r, front, plate = SEARCHLIGHT_RADIUS, -SEARCHLIGHT_FRONT, -SEARCHLIGHT_FRONT + 0.12
    builder.lathe("LampHousing", [(0.0, plate), (r - 0.025, plate), (r - 0.025, front), (r, front), (r, front + 0.02), (r, 0.24),
                                  (r - 0.02, 0.30), (r - 0.07, 0.345), (r - 0.16, 0.37), (0.0, 0.38)], segments=48)
    builder.lathe("LampHousing", [(r, 0.05), (r + 0.012, 0.055), (r + 0.012, 0.085), (r, 0.09)], segments=48)  # a band round it
    for k in range(7):
        a = math.radians(60.0 * k)
        center = (0.0, 0.0, 0.0) if k == 6 else (0.207 * math.cos(a), 0.0, 0.207 * math.sin(a))
        builder.lathe("Railing", [(0.084, plate - 0.02), (0.097, plate - 0.02), (0.097, plate)], center, segments=24)  # its dark ring
        builder.lathe("Lamp" if lit else "LampOff", [(0.0, plate - 0.012), (0.084, plate - 0.012), (0.084, plate - 0.02)], center, segments=24)
    for side in (-1.0, 1.0):
        pin = [(0.03, r - 0.01), (0.03, r + 0.10), (0.0, r + 0.10)]
        builder.lathe("Railing", pin if side > 0.0 else [(0.0, -r - 0.10), (0.03, -r - 0.10), (0.03, -r + 0.01)], axis="X", segments=16)
    return builder


def searchlight_yoke_model():
    """What turns with a searchlight but doesn't tilt, round its head's middle: a bent flat bar that holds the drum's pins,
    and the turntable under it"""
    builder = MeshBuilder(record=False)
    builder.smooth = 40.0
    x, foot, thick, wide = SEARCHLIGHT_RADIUS + 0.055, -SEARCHLIGHT_YOKE, 0.022, 0.04
    side = [(x, 0.06), (x, -0.20), (0.15, foot)]
    path = side + [(-px, py) for px, py in reversed(side)]
    rings = []
    for i, (px, py) in enumerate(path):
        # The bar's thickness across its way (a corner: across the middle of the two ways, as wide as both ask)
        ways = []
        for a, b in ((i - 1, i), (i, i + 1)):
            if a >= 0 and b < len(path):
                dx, dy = path[b][0] - path[a][0], path[b][1] - path[a][1]
                ways.append((-dy / math.hypot(dx, dy), dx / math.hypot(dx, dy)))
        nx, ny = sum(w[0] for w in ways) / len(ways), sum(w[1] for w in ways) / len(ways)
        scale = thick / 2 / (nx * nx + ny * ny)
        nx, ny = nx * scale, ny * scale
        rings.append([(px + nx, py + ny, -wide), (px - nx, py - ny, -wide), (px - nx, py - ny, wide), (px + nx, py + ny, wide)])
    builder.sweep("LampHousing", rings)
    for ring in (rings[0], rings[-1]):
        builder.quad("LampHousing", ring)
    builder.lathe("LampHousing", [(0.13, foot - SEARCHLIGHT_TABLE), (0.13, foot - 0.02), (0.12, foot - 0.01), (0.0, foot - 0.01)], segments=32)
    builder.lathe("Railing", [(0.03, foot - 0.01), (0.03, foot + 0.05), (0.0, foot + 0.05)], segments=16)  # its bolt
    return builder


def aim_rotation(direction):
    """A Transform's Rotation (as euler_text's) that turns a head's beam (its -y) along a direction"""
    dx, dy, dz = direction
    length = math.sqrt(dx * dx + dy * dy + dz * dz)
    dx, dy, dz = dx / length, dy / length, dz / length
    tilt = math.acos(max(-1.0, min(1.0, -dy)))  # round x: -y towards -z
    yaw = math.atan2(-dx, -dz)                  # round y: -z towards the direction
    c, s = math.cos(tilt), math.sin(tilt)
    rx = ((1, 0, 0), (0, c, -s), (0, s, c))
    c, s = math.cos(yaw), math.sin(yaw)
    ry = ((c, 0, s), (0, 1, 0), (-s, 0, c))
    m = tuple(tuple(sum(ry[i][k] * rx[k][j] for k in range(3)) for j in range(3)) for i in range(3))
    b = -math.asin(max(-1.0, min(1.0, m[2][0])))
    a = math.atan2(m[2][1], m[2][2])
    cz = math.atan2(m[1][0], m[0][0])
    return [round(math.degrees(v), 3) + 0.0 for v in (a, b, cz)]


def floodlights(flood, builder, head_models):
    """The level's "Floodlights": a light's `Name`, `At` [x, z] (a pole's foot, or a searchlight's pedestal), `Aim` [x, z]
    (on the ground) or [x, y, z]; a pole's `Height`; a searchlight (`Searchlight`: true) stands on `Base` (a tower's
    roof) with its `Sweep` and `Period`. The poles and pedestals go into the model; FLOODLIGHTS gets the heads"""
    head_models.setdefault("FloodlightHead", floodlight_head_model(True))
    head_models.setdefault("FloodlightHeadOff", floodlight_head_model(False))
    s = dict(FLOOD_DEFAULTS, **{k: v for k, v in flood.items() if k != "Lights"})
    for light in flood.get("Lights", []):
        x, z = light["At"]
        aim = light["Aim"] if len(light["Aim"]) == 3 else [light["Aim"][0], 0.0, light["Aim"][1]]
        if light.get("Searchlight"):
            base = light["Base"]
            # What stands still: a post, the motor's box on its wider plate; the yoke and the drum turn on it
            top = base + SEARCHLIGHT_HEIGHT - SEARCHLIGHT_YOKE - SEARCHLIGHT_TABLE
            for material, r, low, high in (("Railing", 0.2, base, top - 0.46), ("LampHousing", 0.31, top - 0.46, top - 0.42),
                                           ("LampHousing", 0.24, top - 0.42, top)):
                builder.box(material, (x - r, low, z - r), (x + r, high, z + r))
            head = (x, base + SEARCHLIGHT_HEIGHT, z)
            if "SearchlightHead" not in head_models:
                head_models["SearchlightHead"] = searchlight_head_model(True)
                head_models["SearchlightHeadOff"] = searchlight_head_model(False)
                head_models["SearchlightYoke"] = searchlight_yoke_model()
            sweep = (light.get("Sweep", s["Sweep"]), light.get("Period", s["Period"]))
        else:
            height = light.get("Height", s["Height"])
            r = FLOOD_POLE
            builder.box("Railing", (x - r, 0.0, z - r), (x + r, height - 0.2, z + r))
            # the head a little out from the pole, towards its aim
            hx, hz = aim[0] - x, aim[2] - z
            reach = math.hypot(hx, hz) or 1.0
            head = (x + hx / reach * 0.35, height, z + hz / reach * 0.35)
            builder.box("Railing", (min(x, head[0]) - 0.05, height - 0.3, min(z, head[2]) - 0.05),
                        (max(x, head[0]) + 0.05, height - 0.2, max(z, head[2]) + 0.05))  # its arm
            sweep = None
        direction = tuple(aim[i] - head[i] for i in range(3))
        FLOODLIGHTS.append((light["Name"], head, direction, sweep, dict(s, **{k: v for k, v in light.items() if k in FLOOD_DEFAULTS})))
    searchlights = sum(1 for f in FLOODLIGHTS if f[3])
    return f"Floodlights: {len(FLOODLIGHTS) - searchlights} on poles, {searchlights} searchlight(s)"


def floodlight_entities(project_dir, model_files, settings):
    """The heads (a model each, turned to its aim) and their spot lights (children, behind the lens); a searchlight's head is
    the child of a pivot turned round y (SearchlightScript: Sweep, Period), its tilt its own"""
    if not FLOODLIGHTS:
        return []
    if FLOOD_IDS + 3 * len(FLOODLIGHTS) > FLOOD_IDS_END:
        raise SystemExit("build_level: too many floodlights for the level's IDs")
    file = lambda name: os.path.relpath(model_files[name], project_dir).replace(os.sep, "/")
    v = lambda p: "[" + ", ".join(f"{round(c, 4) + 0.0:g}" for c in p) + "]"
    script = settings.get("SearchlightScript", "")
    # Shooter Phase 11.1, lights shot out: a head's box (the model's, round its pivot) on the head (a searchlight's on its
    # pivot: a collider follows its own entity's moves, and the pivot is what turns), and the script that breaks it, which
    # knows its light, its lit model (the head) and its unlit one (power_entities' "<Head> Off")
    breakable = settings.get("BreakableLightScript", "")
    collider = lambda offset, half: f"""    Collider:
      Shape: Box
      Offset: {v(offset)}
      HalfExtents: {v(half)}
      Radius: 1
      HalfHeight: 0
      Friction: 0.5
      Restitution: 0
      IsTrigger: false
"""
    parts = lambda i: (f"""        Light: {{Entity: {FLOOD_IDS + 3 * i + 2}}}
        Lit: {{Entity: {FLOOD_IDS + 3 * i + 1}}}
        Unlit: {{Entity: {head_off_id(i)}}}
""" if breakable else "")
    entities = []
    for i, (name, head, direction, sweep, s) in enumerate(FLOODLIGHTS):
        pivot_id, head_id, light_id = FLOOD_IDS + 3 * i, FLOOD_IDS + 3 * i + 1, FLOOD_IDS + 3 * i + 2
        if sweep:
            yaw = math.degrees(math.atan2(-direction[0], -direction[2]))
            level = math.hypot(direction[0], direction[2])
            local = aim_rotation((0.0, direction[1], -level))  # (its tilt alone: the pivot turns it to its aim)
            entities.append(f"""  - ID: {pivot_id}
    Name: Searchlight {name} Pivot
    Parent: {LEVEL_IDS}
""" + ("    Tags: [Metal]\n" if breakable else "") + f"""    Transform:
      Translation: {v(head)}
      Rotation: [0, {round(yaw, 3) + 0.0:g}, 0]
      Scale: [1, 1, 1]
    Model:
      File: {file("SearchlightYoke")}
""" + (collider((0.0, 0.0, 0.0), (0.42, 0.4, 0.42)) if breakable else "") + (f"""    Script:
      Class: {script}
      Fields:
        Sweep: {{Float: {sweep[0]:g}}}
        Period: {{Float: {sweep[1]:g}}}
""" + parts(i) if script else ""))
            parent, translation, rotation = pivot_id, (0.0, 0.0, 0.0), local
        else:
            parent, translation, rotation = LEVEL_IDS, head, aim_rotation(direction)
        entities.append(f"""  - ID: {head_id}
    Name: {"Searchlight" if sweep else "Floodlight"} {name} Head
    Parent: {parent}
    Tags: [Powered{", Metal" if breakable and not sweep else ""}]
    Transform:
      Translation: {v(translation)}
      Rotation: {v(rotation)}
      Scale: [1, 1, 1]
    Model:
      File: {file(("SearchlightHead" if sweep else "FloodlightHead") + ("" if s["Enabled"] else "Off"))}
""" + (collider((0.0, 0.08, 0.0), (0.3, 0.34, 0.3)) + f"""    Script:
      Class: {breakable}
      Fields:
""" + parts(i) if breakable and not sweep else ""))
        entities.append(f"""  - ID: {light_id}
    Name: {"Searchlight" if sweep else "Floodlight"} {name}
    Parent: {head_id}
    Tags: [Powered]
    Transform:
      Translation: [0, {SEARCHLIGHT_LIGHT if sweep else FLOOD_LIGHT:g}, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    SpotLight:
      Enabled: {"true" if s["Enabled"] else "false"}
      Color: {v(s["Color"])}
      Intensity: {s["Intensity"]:g}
      Range: {s["Range"]:g}
      InnerAngle: {s["InnerAngle"]:g}
      OuterAngle: {s["OuterAngle"]:g}
      CastShadows: {"true" if s["CastShadows"] else "false"}
""")
    return entities


# Shooter Phase 10.2, the breaker: the generator's breaker thrown (the game's Power script), what is tagged Powered goes
# dark (the lamps' and floodlights' lights off, the models lit hidden), what is tagged Unpowered shows (the same models
# unlit, hidden until then), and the Emergency lights come on: dim red, one in each building's floor that has lamps
EMERGENCY_COLOR = [1.0, 0.12, 0.06]
EMERGENCY_SHARE = 0.3  # of its floor's first lamp's intensity (that lamp's place, room box and range)


def lamp_panel_models(models):
    """The level's lamps' panels (LAMP_PANELS) as two models, lit (LampPanels) and unlit (LampPanelsOff)"""
    if not LAMP_PANELS:
        return
    for lit in (True, False):
        builder = MeshBuilder(record=False)
        for lo, hi in LAMP_PANELS:
            builder.box("Lamp" if lit else "LampOff", lo, hi)
        models["LampPanels" if lit else "LampPanelsOff"] = builder


def head_off_id(i):
    """The ID power_entities gives the i-th floodlight's unlit head (after the lamps' two panels, if any)"""
    return POWER_IDS + (2 if LAMP_PANELS else 0) + i


def power_entities(project_dir, model_files):
    """The breaker's entities: the lamps' panels lit (Powered) and unlit (Unpowered, hidden), each floodlight's and
    searchlight's head unlit (a child of its head: Unpowered, hidden), and the emergency lights (Emergency, off)"""
    v = lambda p: "[" + ", ".join(f"{round(c, 4) + 0.0:g}" for c in p) + "]"
    file = lambda name: os.path.relpath(model_files[name], project_dir).replace(os.sep, "/")
    entities = []
    next_id = POWER_IDS

    def add(text):
        nonlocal next_id
        entities.append(f"  - ID: {next_id}\n" + text)
        next_id += 1

    if LAMP_PANELS:
        for lit in (True, False):
            add(f"""    Name: Lamp Panels{"" if lit else " Off"}
    Parent: {LEVEL_IDS}
    Tags: [{"Powered" if lit else "Unpowered"}]
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Model:
      File: {file("LampPanels" if lit else "LampPanelsOff")}
""" + ("" if lit else "      Visible: false\n"))
    for i, (name, head, direction, sweep, s) in enumerate(FLOODLIGHTS):
        add(f"""    Name: {"Searchlight" if sweep else "Floodlight"} {name} Head Off
    Parent: {FLOOD_IDS + 3 * i + 1}
    Tags: [Unpowered]
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Model:
      File: {file("SearchlightHeadOff" if sweep else "FloodlightHeadOff")}
      Visible: false
""")
    floors = {}
    for lamp in LAMPS:
        floors.setdefault(lamp[0].rsplit(" ", 1)[0], lamp)  # (a floor's first: "Lamp <building> F<floor>")
    for floor, (name, (x, y, z), (lo, hi), intensity, reach) in floors.items():
        add(f"""    Name: Emergency {floor[len("Lamp "):]}
    Parent: {LEVEL_IDS}
    Tags: [Emergency]
    Transform:
      Translation: {v((x, y, z))}
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    PointLight:
      Enabled: false
      Color: {v(EMERGENCY_COLOR)}
      Intensity: {intensity * EMERGENCY_SHARE:g}
      Range: {reach:g}
      CastShadows: false
      Bounds:
        Min: {v((lo[0] - x, lo[1] - y, lo[2] - z))}
        Max: {v((hi[0] - x, hi[1] - y, hi[2] - z))}
""")
    if next_id > POWER_IDS_END + 1:
        raise SystemExit("build_level: too many of the breaker's entities for the level's IDs")
    return entities


def model_bounds(path):
    """A glTF model's bounds, .glb or .gltf (its meshes' POSITION accessors' min and max; the nodes without transforms, as Blender's
    export of one object at the origin writes them)"""
    with open(path, "rb") as f:
        raw = f.read()
    g = json.loads(raw[20:20 + int.from_bytes(raw[12:16], "little")] if raw[:4] == b"glTF" else raw)
    lo, hi = [math.inf] * 3, [-math.inf] * 3
    for mesh in g.get("meshes", []):
        for primitive in mesh["primitives"]:
            accessor = g["accessors"][primitive["attributes"]["POSITION"]]
            lo = [min(a, b) for a, b in zip(lo, accessor["min"])]
            hi = [max(a, b) for a, b in zip(hi, accessor["max"])]
    return lo, hi


def euler_text(yaw, tilt):
    """A Transform's Rotation (degrees, as glm's quat(euler) reads them: Rz * Ry * Rx) turning a model by its tilt
    (pitch round its own z, roll round its own x) and then by its yaw round y"""
    pitch, roll = tilt
    if not pitch and not roll:
        return f"0, {yaw:g}, 0"

    def rx(a):
        c, s = math.cos(a), math.sin(a)
        return ((1, 0, 0), (0, c, -s), (0, s, c))

    def ry(a):
        c, s = math.cos(a), math.sin(a)
        return ((c, 0, s), (0, 1, 0), (-s, 0, c))

    def rz(a):
        c, s = math.cos(a), math.sin(a)
        return ((c, -s, 0), (s, c, 0), (0, 0, 1))

    def mul(a, b):
        return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))
    # (its right, +z, up: a turn round x by minus the roll)
    m = mul(ry(math.radians(yaw)), mul(rz(math.radians(pitch)), rx(math.radians(-roll))))
    b = -math.asin(max(-1.0, min(1.0, m[2][0])))
    a = math.atan2(m[2][1], m[2][2])
    c = math.atan2(m[1][0], m[0][0])
    return ", ".join(f"{round(math.degrees(v), 3) + 0.0:g}" for v in (a, b, c))


FACING_REACH = 0.5  # meters behind a piece of furniture a wall counts as its back's


def facing(lo, hi, yaw):
    """The rooms' furniture (the base's dressing): a model's front is its +z (yaw 0; yaw 90: +x), so of yaw and yaw + 180
    the one with its back to the nearest wall (a solid of the buildings, not of the cover: within FACING_REACH, at the
    heights of the piece, across its width); no wall behind either side: its +x end at the wall an end is at (a bunk's
    head), else yaw as given"""
    quarter = round(yaw / 90.0) % 2 == 1
    axis, across = (0, 2) if quarter else (2, 0)  # its depth along x when turned a quarter

    def gap(side, axis=axis, across=across):
        """The nearest wall's distance from the piece's face on `side` (-1: its low face, 1: its high) along `axis`"""
        face = lo[axis] if side < 0 else hi[axis]
        best = math.inf
        for slo, shi, material in SOLIDS:
            if material in COVER_KINDS or material == "BarrierOutside":
                continue
            if min(shi[1], hi[1]) - max(slo[1], lo[1]) <= 0.05:
                continue
            if min(shi[across], hi[across]) - max(slo[across], lo[across]) <= 0.1:
                continue
            d = slo[axis] - face if side > 0 else face - shi[axis]
            if -0.05 <= d < best:
                best = d
        return best
    behind_low, behind_high = gap(-1), gap(1)
    if min(behind_low, behind_high) > FACING_REACH:
        # No wall behind it: an end at a wall, its model's +x end there (a bunk's head; turned a quarter its +x is -z)
        end_low, end_high = gap(-1, across, axis), gap(1, across, axis)
        if min(end_low, end_high) > FACING_REACH:
            return yaw
        if quarter:
            return 90.0 if end_low <= end_high else 270.0
        return 0.0 if end_high <= end_low else 180.0
    # yaw 0 faces +z (its back the low face); yaw 90 faces +x (its back the low face too)
    base = 90.0 if quarter else 0.0
    return base if behind_low <= behind_high else (base + 180.0) % 360.0


def cover_model_entities(project_dir):
    """The base's dressing, props: the cover's boxes shown by a model (COVER_MODELS): the model standing on the box's
    bottom in its middle, turned by its yaw (0: its length along x; 90: along z), the box its Box collider (as the
    cover's mesh was: the navmesh's bake sees the same). A model must fit in its box (Tools/Models/make_yard_props.py
    makes them to the level's sizes). A Cover's "Tilt" [pitch, roll] (degrees: its front, its model's +x, up; its right,
    its +z, up) leans it as the ground under it (the escape truck on the road's slope, its wheels in the terrain: the
    user, 2026-12-09), its collider with it; its Bottom: the ground's height under its middle. A Cover's "Fit" (Shooter
    Phase 10.2, the west rocks' steps): the model scaled to fill its box (a model made 1 m on a side, its bottom at 0),
    so one model fills boxes of any size. A Cover's "Mesh" (2026-12-28, the rocks to climb over the walls: make_stones.py's
    RockPile): the model's own shape is its collider (TriangleMesh), and it may come up to MESH_OVER out of its box"""
    if COVER_MODEL_IDS + len(COVER_MODELS) > COVER_MODEL_IDS_END:
        raise SystemExit("build_level: too many cover models for the level's IDs")
    entities = []
    bounds = {}
    for i, (kind, model, lo, hi, yaw, number, tilt, fit, mesh) in enumerate(COVER_MODELS):
        if isinstance(yaw, tuple):
            yaw = facing(lo, hi, yaw[1])
        path = os.path.join(project_dir, model)
        if not os.path.exists(path):
            raise SystemExit(f"build_level: cover {number}: its model {model} doesn't exist (Tools/Models/make_yard_props.py)")
        if model not in bounds:
            bounds[model] = model_bounds(path)
        # The box in the model's own axes: turned a quarter, its x and z swap
        size = [hi[a] - lo[a] for a in range(3)]
        quarter = round(yaw / 90.0) % 2 == 1
        local = (size[2], size[1], size[0]) if quarter else tuple(size)
        mlo, mhi = bounds[model]
        scale = [1.0, 1.0, 1.0]
        if fit:
            # (the collider is the entity's: the engine scales it too, so its sizes below are divided by the scale)
            scale = [local[a] / max(mhi[a] - mlo[a], 1e-6) for a in range(3)]
            mlo = [mlo[a] * scale[a] for a in range(3)]
            mhi = [mhi[a] * scale[a] for a in range(3)]
        over = MESH_OVER if mesh else 0.02
        if any(mlo[a] < -local[a] / 2 - over or mhi[a] > local[a] / 2 + over for a in (0, 2)) or mlo[1] < -0.02 or mhi[1] > local[1] + 0.1 * over + 0.02:
            raise SystemExit(f"build_level: cover {number}: {model} ({mhi[0] - mlo[0]:.2f} x {mhi[1] - mlo[1]:.2f} x "
                             f"{mhi[2] - mlo[2]:.2f} m) doesn't fit its box ({local[0]:g} x {local[1]:g} x {local[2]:g} m, yaw {yaw:g})")
        name = os.path.splitext(os.path.basename(model))[0]
        shape = f"""      Shape: Box
      Offset: [0, {round(local[1] / 2 / scale[1], 5):g}, 0]
      HalfExtents: [{", ".join(f"{round(local[a] / 2 / scale[a], 5):g}" for a in range(3))}]
      Radius: 0.5
      HalfHeight: 0.5"""
        if mesh:
            shape = "      Shape: TriangleMesh"
        entities.append(f"""  - ID: {COVER_MODEL_IDS + i}
    Name: {name} {i + 1}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [{round((lo[0] + hi[0]) / 2, 4) + 0.0:g}, {round(lo[1], 4) + 0.0:g}, {round((lo[2] + hi[2]) / 2, 4) + 0.0:g}]
      Rotation: [{euler_text(yaw, tilt)}]
      Scale: [{", ".join(f"{round(v, 4) + 0.0:g}" for v in scale)}]
    Model:
      File: {model}
    Collider:
{shape}
      Friction: 0.6
      Restitution: 0
      IsTrigger: false
""")
    return entities


def update_scene(scene_path, project_dir, level, files, extra=()):
    """Replaces the level's entities in the scene (IDs LEVEL_IDS to LEVEL_IDS_END) by an entity Level_<Level> with a
    model per file, each with a TriangleMesh collider, and the extra entities (the doors); the scene's other entities
    stay as they are. The level's entities go where the old ones were; an old one that has every line the new one would
    (the editor's save adds some: a model's FileID, a collider's unused sizes) stays as it is, so a run that changes
    nothing changes nothing in the scene. The file keeps its line ends"""
    with open(scene_path, "rb") as f:
        raw = f.read().decode("utf-8")
    newline = "\r\n" if "\r\n" in raw else "\n"
    text = raw.replace("\r\n", "\n")
    head, sep, body = text.partition("Entities:\n")
    if not sep:
        raise SystemExit(f"build_level: {scene_path} has no Entities")
    blocks = re.split(r"(?m)^(?=  - ID: )", body)

    def is_level(b):
        return b.startswith("  - ID: ") and LEVEL_IDS <= int(b.split()[2]) <= LEVEL_IDS_END

    old = {int(b.split()[2]): b for b in blocks if is_level(b)}
    entities = [f"""  - ID: {LEVEL_IDS}
    Name: Level_{level}
    Parent: 0
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
"""]
    for i, path in enumerate(files):
        name = os.path.splitext(os.path.basename(path))[0]
        relative = os.path.relpath(path, project_dir).replace("\\", "/")
        entities.append(f"""  - ID: {LEVEL_IDS + 1 + i}
    Name: {name}
    Parent: {LEVEL_IDS}
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Model:
      File: {relative}
    Collider:
      Shape: TriangleMesh
      Friction: 0.6
      Restitution: 0
      IsTrigger: false
""")

    def keep_old(new):
        before = old.get(int(new.split()[2]))
        if before is None:
            return new
        lines = before.rstrip("\n").split("\n")
        return before if all(line in lines for line in new.rstrip("\n").split("\n")) else new

    # Each in the old one's place (a model's mesh parts, the editor's, follow it), the new ones after the last
    level = {int(e.split()[2]): keep_old(e) for e in entities + list(extra)}
    last = max((i for i, b in enumerate(blocks) if is_level(b)), default=len(blocks) - 1)
    out = []
    for i, b in enumerate(blocks):
        if is_level(b):
            out.append(level.pop(int(b.split()[2]), ""))
        elif b:
            out.append(b)
        if i == last:
            out.extend(level.pop(key) for key in sorted(level))
    out.extend(level[key] for key in sorted(level))
    text = head + sep + "".join(out)
    with open(scene_path, "wb") as f:
        f.write(text.replace("\n", newline).encode("utf-8"))


# ---------------------------------------------------------------------------------------------------------------------

def main():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if not args:
        raise SystemExit("build_level.py: give the level's data file after --")
    data_path = os.path.abspath(args[0])
    with open(data_path, encoding="utf-8") as f:
        data = json.load(f)
    level = data["Name"]
    data_dir = os.path.dirname(data_path)
    project_dir = os.path.normpath(os.path.join(data_dir, data.get("ProjectDirectory", "..")))
    models_root = os.path.normpath(os.path.join(data_dir, data.get("ModelsDirectory", "../Assets/Models/Levels")))
    models_dir = os.path.join(models_root, level)
    texture_dir = os.path.join(models_root, "Textures")
    os.makedirs(models_dir, exist_ok=True)
    os.makedirs(texture_dir, exist_ok=True)

    global DRESSED
    DRESSED = bool(data.get("Dressing"))
    if data.get("Scene"):
        SIGNS[:] = scene_signs(os.path.normpath(os.path.join(data_dir, data["Scene"])))
        print(f"build_level: {len(SIGNS)} signs in the scene (the lamps keep {SIGN_CLEAR} m from them)")
    models, leaves, doors, ladders, ladder_models, lifts, report = build_level(data)
    lamp_panel_models(ladder_models)
    # Shooter Phase 6.2: a level that asks for it (CheckGaps: the meters one walks through) fails on a gap narrower
    walkable = data.get("CheckGaps", 0.0)
    if walkable:
        gaps = narrow_gaps(walkable)
        for gap, lo1, hi1, m1, lo2, hi2, m2 in sorted(gaps)[:40]:
            print(f"build_level: a gap of {gap:.2f} m between {m1} ({lo1[0]:.2f}, {lo1[1]:.2f}, {lo1[2]:.2f})-({hi1[0]:.2f}, "
                  f"{hi1[1]:.2f}, {hi1[2]:.2f}) and {m2} ({lo2[0]:.2f}, {lo2[1]:.2f}, {lo2[2]:.2f})-({hi2[0]:.2f}, {hi2[1]:.2f}, {hi2[2]:.2f})")
        if gaps:
            raise SystemExit(f"build_level: {len(gaps)} gap(s) narrower than {walkable} m (CheckGaps): flush them or widen them")
        print(f"build_level: no gap narrower than {walkable} m between {len(SOLIDS)} solid boxes")
    # Shooter Phase 6.5 (the user): a stair's top step a landing (MinLanding meters at least), no furniture in front of a
    # window, no lift over a door or a window (CheckOpenings)
    landing = data.get("MinLanding", 0.0)
    if landing:
        short = [(n, flat) for n, flat in LANDINGS if flat < landing - 1e-6]
        for n, flat in short:
            print(f"build_level: the stairs {n} end in a landing of {flat:.2f} m")
        if short:
            raise SystemExit(f"build_level: {len(short)} landing(s) shorter than {landing} m (MinLanding): lengthen the catwalks")
        print(f"build_level: {len(LANDINGS)} stairs' landings {landing} m or more")
    if data.get("CheckOpenings"):
        # (the call panels are placed with the lifts' entities: placed once here for the check, nothing written)
        settings = dict(DEFAULTS)
        settings.update(data.get("Settings", {}))
        lift_entities(project_dir, lifts, {n: os.path.join(models_dir, f"{n}.gltf") for n in ladder_models}, settings)
        problems = blocked_windows(data) + lifts_over_openings(data) + panels_in_walls() + blocked_doors(data, doors)
        panels = len(CALL_PANELS)
        CALL_PANELS.clear()
        for p in problems:
            print(f"build_level: {p}")
        if problems:
            raise SystemExit(f"build_level: {len(problems)} window(s) or door(s) blocked, or call panel(s) in walls (CheckOpenings)")
        print(f"build_level: no window behind furniture, no lift over a door or a window, no call panel of {panels} in a wall, "
              f"{len(doors)} doors' swings clear")
    # Shooter Phase 7.2.3: a stairwell's headroom
    for p in HEADROOM_PROBLEMS:
        print(f"build_level: {p}")
    if HEADROOM_PROBLEMS:
        raise SystemExit(f"build_level: {len(HEADROOM_PROBLEMS)} stairwell step(s) or landing(s) under {HEADROOM} m of headroom")

    bpy.ops.wm.read_factory_settings(use_empty=True)
    class GreyboxMaterials(dict):
        """The greybox materials (and their grid textures), each made when a model first uses it"""
        def __missing__(self, name):
            self[name] = make_material(name, texture_dir)
            return self[name]
    materials = GreyboxMaterials()
    dressing = Dressing(data, data_dir) if data.get("Dressing") else None
    copies = set()

    def export_dressed(path, obj):
        export_model(path, obj, texture_dir)
        if dressing:
            copies.update(point_at_sources(path, dressing.sources(), texture_dir,
                                           {n: v["Metallic"] for n, v in dressing.sets.items() if "Metallic" in v}))

    # The files of an earlier run go first: a building or floor removed from the data leaves nothing behind
    for old in os.listdir(models_dir):
        if old.startswith(f"Level_{level}_") and old.endswith((".gltf", ".bin")):
            os.remove(os.path.join(models_dir, old))
    written = []
    for name, builder in sorted(models.items()):
        if builder.empty():
            continue
        obj = make_object(f"Level_{level}_{name}", builder, materials, dressing)
        path = os.path.join(models_dir, f"Level_{level}_{name}.gltf")
        export_dressed(path, obj)
        written.append(path)
        print(f"build_level: {os.path.basename(path)}: {builder.triangles()} triangles")
        bpy.data.objects.remove(obj)
    leaf_files = {}
    for name, builder in sorted(leaves.items()):
        obj = make_object(f"Level_{level}_{name}", builder, materials, dressing)
        path = os.path.join(models_dir, f"Level_{level}_{name}.gltf")
        export_dressed(path, obj)
        leaf_files[name] = path
        print(f"build_level: {os.path.basename(path)}: {builder.triangles()} triangles (a door's leaf)")
        bpy.data.objects.remove(obj)
    ladder_files = {}
    for name, builder in sorted(ladder_models.items()):
        obj = make_object(f"Level_{level}_{name}", builder, materials, dressing)
        path = os.path.join(models_dir, f"Level_{level}_{name}.gltf")
        export_dressed(path, obj)
        ladder_files[name] = path
        print(f"build_level: {os.path.basename(path)}: {builder.triangles()} triangles (a ladder's or a lift's)")
        bpy.data.objects.remove(obj)

    for copy in sorted(copies):  # the exporter's copies of the sets' files: the models point at the sets' own
        if os.path.exists(copy):
            os.remove(copy)
    if dressing:
        print(f"build_level: dressed with {len(dressing.materials)} of {len(dressing.sets)} sets ({dressing.folder})")
    for line in report:
        print(f"build_level: {line}")
    scene = data.get("Scene")
    if scene:
        scene_path = os.path.normpath(os.path.join(data_dir, scene))
        settings = dict(DEFAULTS)
        settings.update(data.get("Settings", {}))
        update_scene(scene_path, project_dir, level, written, door_entities(project_dir, doors, leaf_files, settings) +
                     ladder_entities(project_dir, ladders, ladder_files, settings) +
                     lift_entities(project_dir, lifts, ladder_files, settings) +
                     prop_entities(project_dir, data.get("Props", [])) + place_entities(data, settings) +
                     section_entities(data, settings) + lamp_entities(data) +
                     cover_model_entities(project_dir) + floodlight_entities(project_dir, ladder_files, settings) +
                     power_entities(project_dir, ladder_files))
        print(f"build_level: {len(written)} models, {len(doors)} doors, {len(ladders)} ladders, {len(lifts)} lifts, "
              f"{len(LAMPS)} lamps, {len(FLOODLIGHTS)} floodlights, {len(data.get('Props', []))} props and {len(COVER_MODELS)} cover models in {scene_path}")
        # Shooter Phase 10.1: the scenes made from this one (the base by night): written again from it (make_variant.py)
        if data.get("Variants"):
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import make_variant
            for variant in data["Variants"]:
                make_variant.make_variant(os.path.normpath(os.path.join(data_dir, variant)))


main()
