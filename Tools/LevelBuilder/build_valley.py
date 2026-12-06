"""The valley round a level (docs/games/Shooter_Plan.html, Phase 6.3; docs/games/Outpost_Base_Layout.html, "Edges of
the map"): from the level data file's "Valley", a terrain's heights (a .r16 file: Terrain's HeightMap) and the level's
valley entities in its scene: the terrain with its trees (Foliage), the invisible walls round the walkable ground, and the
exits' triggers.

The shape (meters, the level's space, y up, the base's ground at 0):
  - under the level builder's ground slab (Slab) the terrain stays just below it, and well below the underground rooms
    (Dips: their footprints, DipMargin round them): steep pits, no walkable floor under the base;
  - round it a walkable band at 0 (Band: a polygon), a forest path out of it to a clearing (Path, Clearing), a road out
    of the gate (Road: dipping into a cut, its Levels by the length along it): the walkable ground (each path only as far
    as WalkTo; beyond it the path goes on for the eye);
  - out of the walkable ground slopes too steep to climb (about 48 degrees) into forested hills, with hills beyond rising
    to a rim along the terrain's edges; over the north a cliff (Cliff: 18-34 m, rock, Phase 6.6: its height and ledges
    varied), the south hill's foot in bays and cut banks (South), single Hills;
  - invisible walls (Box colliders, Not Walkable) just outside the walkable ground's edge: where the player stops among
    the first trunks; the triggers of the exits (Exits: boxes, Is Trigger; the mission's objectives use them, Phase 7.2).

Plain Python with numpy (no Blender):

    python Tools/LevelBuilder/build_valley.py Projects/Outpost/Levels/Base.level.json [--preview file.png]

The scene's entities from VALLEY_IDS to VALLEY_IDS_END are replaced (the others stay); the editor's Bake makes the navmesh
again (the Nav Mesh's Limit keeps it to the walkable ground). A run that changes nothing changes nothing.
"""

import json
import math
import os
import re
import struct
import sys
import zlib

import numpy as np

VALLEY_IDS = 70000          # the valley's entities in the scene
VALLEY_IDS_END = 71999
WALL_IDS = VALLEY_IDS + 100  # the invisible walls
NOTICE_IDS = VALLEY_IDS + 1000  # their notices' triggers (Phase 6.5), one inside each wall (Phase 7.2.3: the long path's
# walls, 900 at most)
NAV_REACH = 45.0            # the navmesh's limit: the walls this near the band (the base, the clearing; not the path's
# far legs: nobody's way goes there)

# The slopes out of the walkable ground: steepest (a tangent: about 48 degrees) a few meters out, then gentler hills
# (Phase 6.4, the user: no trees sunk in steep sides, no too high hills: a short steep bank, then gentle rolling ground
# the forest stands on, the hills round the valley about 25 m up; only the cliff's side high)
SLOPE = 1.2                 # the bank's (about 50 degrees)
SLOPE_TOE = 0.8             # meters over which it steepens (no sharp crease at the walkable edge)
SLOPE_HIGH = 3.5            # meters up where the bank ends
HILLS_SLOPE = 0.3           # beyond it, at first (about 17 degrees: under the trees' 25)
HILLS_HIGH = 22.0           # meters the hills beyond rise at the most (over the bank)
CLIFF_FACES = ((2.6, 0.42), (2.6, 0.34), (2.4, 0.24))  # the cliff's three faces: run (meters out, at 26 m) and share
CLIFF_LEDGE = 1.4           # meters between the faces where the Cliff gives no Ledge
CUT_SLOPE = 2.1             # the south hill's cut banks (about 65 degrees: the terrain's rock shows)
PLATEAU_HIGH = 30.0         # meters the ground behind the cliff rises at the most (over its top)
UNDER_SLAB = -0.06          # the terrain under the level builder's ground (its top at 0)
TRACK_SINK = 0.45           # the paths' and the road's ground below the band's, out of it (a worn track)
WALL_OUT = 0.3              # the walls' middle out from the walkable edge
WALL_THICKNESS = 0.4
WALL_HEIGHT = 7.0


# ---------------------------------------------------------------------------------------------------------- noise

def value_noise(shape, xs, zs, cell, rng):
    """Smooth noise -1..1 on the grid (xs, zs: meters), a random value every `cell` meters, eased between"""
    x0, z0 = xs.min(), zs.min()
    nx = int((xs.max() - x0) / cell) + 3
    nz = int((zs.max() - z0) / cell) + 3
    lattice = rng.uniform(-1.0, 1.0, (nz, nx))
    fx = (xs - x0) / cell
    fz = (zs - z0) / cell
    ix = np.floor(fx).astype(int)
    iz = np.floor(fz).astype(int)
    tx = fx - ix
    tz = fz - iz
    tx = tx * tx * (3 - 2 * tx)
    tz = tz * tz * (3 - 2 * tz)
    X, Z = np.meshgrid(ix, iz)
    TX, TZ = np.meshgrid(tx, tz)
    a = lattice[Z, X]
    b = lattice[Z, X + 1]
    c = lattice[Z + 1, X]
    d = lattice[Z + 1, X + 1]
    return (a + (b - a) * TX) + ((c + (d - c) * TX) - (a + (b - a) * TX)) * TZ


def fbm(xs, zs, cell, octaves, rng):
    total = np.zeros((len(zs), len(xs)))
    amplitude, weight = 1.0, 0.0
    for _ in range(octaves):
        total += amplitude * value_noise(None, xs, zs, cell, rng)
        weight += amplitude
        amplitude *= 0.5
        cell *= 0.5
    return total / weight


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


# ---------------------------------------------------------------------------------------------------------- shapes

def segment_distance(PX, PZ, a, b):
    """Distance from the grid's points to the segment a-b, and the part of the way along it (0 to 1)"""
    ax, az = a
    dx, dz = b[0] - ax, b[1] - az
    length2 = max(dx * dx + dz * dz, 1e-12)
    t = np.clip(((PX - ax) * dx + (PZ - az) * dz) / length2, 0.0, 1.0)
    return np.hypot(PX - (ax + t * dx), PZ - (az + t * dz)), t


def polyline_distance(PX, PZ, points):
    """Distance to a polyline, and the length along it of the nearest point"""
    best = np.full(PX.shape, np.inf)
    along = np.zeros(PX.shape)
    start = 0.0
    for a, b in zip(points, points[1:]):
        d, t = segment_distance(PX, PZ, a, b)
        length = math.dist(a, b)
        closer = d < best
        best = np.where(closer, d, best)
        along = np.where(closer, start + t * length, along)
        start += length
    return best, along


def polygon_inside(PX, PZ, poly):
    inside = np.zeros(PX.shape, dtype=bool)
    n = len(poly)
    for i in range(n):
        (x1, z1), (x2, z2) = poly[i], poly[(i + 1) % n]
        crosses = (z1 > PZ) != (z2 > PZ)
        with np.errstate(divide="ignore", invalid="ignore"):
            x_at = x1 + (PZ - z1) * (x2 - x1) / (z2 - z1)
        inside ^= crosses & (PX < x_at)
    return inside


def polygon_signed(PX, PZ, poly):
    """Distance to a polygon's edge: negative inside"""
    closed = list(poly) + [poly[0]]
    d, _ = polyline_distance(PX, PZ, closed)
    return np.where(polygon_inside(PX, PZ, poly), -d, d)


def rect_signed(PX, PZ, lo, hi):
    """Distance to a rectangle: negative inside (its depth)"""
    cx, cz = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2
    hx, hz = (hi[0] - lo[0]) / 2, (hi[1] - lo[1]) / 2
    qx, qz = np.abs(PX - cx) - hx, np.abs(PZ - cz) - hz
    outside = np.hypot(np.maximum(qx, 0), np.maximum(qz, 0))
    return outside + np.minimum(np.maximum(qx, qz), 0.0)


def truncate(points, length):
    """A polyline's first `length` meters"""
    out = [points[0]]
    left = length
    for a, b in zip(points, points[1:]):
        step = math.dist(a, b)
        if step >= left:
            t = left / step
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
            return out
        out.append(b)
        left -= step
    return out


def polyline_length(points):
    return sum(math.dist(a, b) for a, b in zip(points, points[1:]))


# ---------------------------------------------------------------------------------------------------------- heights

def slope_rise(d):
    """Meters up at d meters out of the walkable ground: steepening over SLOPE_TOE, then SLOPE, then gentler"""
    d = np.maximum(d, 0.0)
    g = SLOPE * (d - SLOPE_TOE * (1.0 - np.exp(-d / SLOPE_TOE)))
    beyond = np.maximum(g - SLOPE_HIGH, 0.0) / SLOPE  # meters out past the steep part: hills leveling off HILLS_HIGH up
    return np.where(g < SLOPE_HIGH, g, SLOPE_HIGH + HILLS_HIGH * (1.0 - np.exp(-beyond * HILLS_SLOPE / HILLS_HIGH)))


def cliff_rise(d, height, top_noise, ledges):
    """A cliff (Phase 6.4: its foot at the walkable edge, a little uneven): `height` meters in three faces (CLIFF_FACES:
    their runs in proportion to the height, as steep wherever it is) with ledges between them (`ledges`: the two's widths,
    Phase 6.6: each varying along the cliff, 0 where the faces join), then the plateau rising gently behind it (its edge
    uneven), higher than the hills. `height` and `ledges` are arrays like d's or broadcast to them"""
    d = np.maximum(d - 0.9 * (top_noise + 1.0) * 0.5, 0.0)  # (the foot set back up to 0.9 m here and there)
    rise = 0.0
    start = 0.0
    for i, (run, share) in enumerate(CLIFF_FACES):
        run = run * height / 26.0
        rise = rise + height * share * (1.0 + 0.3 * top_noise * (i - 1)) * smoothstep(start, start + run, d)
        start = start + run + (ledges[i] if i < len(ledges) else 0.0)
    beyond = np.maximum(d - start, 0.0)
    return rise + PLATEAU_HIGH * (1.0 - np.exp(-beyond * 0.3 / PLATEAU_HIGH)) + 3.0 * top_noise * smoothstep(0.0, 6.0, beyond)


def cut_rise(d, height):
    """Phase 6.6: where the south hill comes to the fence, cut off: a bank of `height` meters (CUT_SLOPE), then the hill
    on to the slopes' height (as slope_rise's) gently"""
    d = np.maximum(d, 0.0)
    g = CUT_SLOPE * (d - 0.3 * (1.0 - np.exp(-d / 0.3)))
    beyond = np.maximum(g - height, 0.0) / CUT_SLOPE
    top = SLOPE_HIGH + HILLS_HIGH - height
    return np.where(g < height, g, height + top * (1.0 - np.exp(-beyond * HILLS_SLOPE * 1.5 / top)))


def noise_1d(xs, cell, rng):
    """Smooth noise -1..1 along x (a value every `cell` meters, eased between)"""
    return value_noise(None, xs, np.array([0.0, 1.0]), cell, rng)[0]


def south_edge(v, rng):
    """Phase 6.6 ("South"): the south hill's foot along the band's south edge: the bays (meters south of the edge, by x)
    and the cut stretches (0..1 by x, eased over 12 m), on a grid along x every meter"""
    s = v["South"]
    x0, x1 = s["X"]
    gx = np.arange(math.floor(min(x0, x1)) - 20.0, math.ceil(max(x0, x1)) + 21.0, 1.0)
    cut = np.zeros(gx.shape)
    for a, b in s.get("Cuts", []):
        cut = np.maximum(cut, smoothstep(a - 12.0, a, gx) * (1.0 - smoothstep(b, b + 12.0, gx)))
    lo, hi = s["Bay"]
    bay = (lo + (hi - lo) * (0.5 + 0.5 * noise_1d(gx, float(s.get("BayCell", 22)), rng))) * (1.0 - cut)
    # (none at the ends: the band's corners stay as they are)
    bay *= smoothstep(min(x0, x1), min(x0, x1) + 8.0, gx) * (1.0 - smoothstep(max(x0, x1) - 8.0, max(x0, x1), gx))
    lo, hi = s.get("CutHeight", (2.0, 4.0))
    cut_height = lo + (hi - lo) * (0.5 + 0.5 * noise_1d(gx, 12.0, rng))
    return gx, bay, cut, cut_height


def terrain_band(v, gx, bay):
    """The band's polygon with its south edge moved out by the bays (the terrain's flat ground; the walkable stays)"""
    s = v["South"]
    z = float(s["Z"])
    x0, x1 = s["X"]
    band = [tuple(p) for p in v["Band"]]
    n = len(band)
    for i in range(n):
        a, b = band[i], band[(i + 1) % n]
        if a[1] == z and b[1] == z and {a[0], b[0]} == {x0, x1}:
            step = 1 if b[0] > a[0] else -1
            xs = np.arange(a[0], b[0], step * 2.0)[1:]
            edge = [(float(x), z + float(np.interp(x, gx, bay))) for x in xs]
            return band[:i + 1] + edge + band[i + 1:]
    raise SystemExit(f"build_valley: South: no edge of the Band from x {x0} to {x1} at z {z}")


def build_heights(v):
    size = float(v["Size"])
    side = int(v["Side"])
    half = size / 2
    xs = np.linspace(-half, half, side)
    zs = np.linspace(-half, half, side)
    PX, PZ = np.meshgrid(xs, zs)  # a row per z, from -z: the .r16's order
    rng = np.random.default_rng(int(v.get("Seed", 1)))

    band = [tuple(p) for p in v["Band"]]
    path = v["Path"]
    road = v["Road"]
    clearing = v["Clearing"]
    path_points = [tuple(p) for p in path["Points"]]
    road_points = [tuple(p) for p in road["Points"]]

    d_band = polygon_signed(PX, PZ, band)
    # Phase 6.6: the new shapes' own random numbers (the hills' stay as they were)
    rng66 = np.random.default_rng(int(v.get("Seed", 1)) + 66)
    south = "South" in v
    if south:
        gx, bay, cut, cut_height = south_edge(v, rng66)
        d_ground = polygon_signed(PX, PZ, terrain_band(v, gx, bay))
    else:
        d_ground = d_band
    d_path, _ = polyline_distance(PX, PZ, path_points)
    d_path -= path["Width"] / 2
    d_clear = np.hypot(PX - clearing["At"][0], PZ - clearing["At"][1]) - clearing["Radius"]
    d_road, s_road = polyline_distance(PX, PZ, road_points)
    d_road -= road["Width"] / 2
    levels = np.array(road["Levels"], dtype=float)
    road_level = np.interp(s_road, levels[:, 0], levels[:, 1])

    # The cliff over the north: for the band's side north of its northern edge, between Cliff's X (fading out beyond)
    cliff = v["Cliff"]
    north = min(p[1] for p in band)
    cliffness = (1.0 - smoothstep(cliff["X"][1], cliff["X"][1] + cliff["Fade"], np.abs(PX))) * (1.0 - smoothstep(north - 2.0, north + 4.0, PZ))
    # (Phase 6.4: and into the hills further north: no straight edges where the plateau ends)
    cliffness *= 1.0 - smoothstep(60.0, 220.0, np.maximum(d_band, 0.0))
    top_noise = value_noise(None, xs, zs, 24.0, rng)
    # (Phase 6.6: its height varying along it, its two ledges' widths too, the lower the fewer: a list's range)
    height = cliff["Height"]
    if isinstance(height, list):
        height = (height[0] + (height[1] - height[0]) * (0.5 + 0.5 * noise_1d(xs, float(cliff.get("HeightCell", 45)), rng66)))[None, :]
    ledges = (CLIFF_LEDGE, CLIFF_LEDGE)
    if "Ledge" in cliff:
        lo, hi = cliff["Ledge"]
        cell = float(cliff.get("LedgeCell", 18))
        ledges = tuple(np.clip(lo - 1.0 + (hi - lo + 1.5) * (0.5 + 0.5 * noise_1d(xs, cell, rng66)), lo, hi)[None, :] *
                       smoothstep(start, start + 6.0, height) for start in (18.0, 24.0))
    rise = slope_rise(d_ground)
    if south:
        # (the cut stretches: by x, near the south edge)
        # (and only on the hill's first rise: further out the hills as anywhere)
        wc = np.interp(PX, gx, cut) * smoothstep(float(v["South"]["Z"]) - 8.0, float(v["South"]["Z"]) - 2.0, PZ)
        wc *= 1.0 - smoothstep(15.0, 45.0, d_ground)
        rise = rise * (1.0 - wc) + cut_rise(d_ground, np.interp(PX, gx, cut_height)) * wc
    band_rise = rise * (1.0 - cliffness) + cliff_rise(d_band, height, top_noise, ledges) * cliffness

    # The walkable ground at its level, the slopes rising out of each part (the lowest wins: their valleys join)
    track = TRACK_SINK * smoothstep(0.0, 6.0, d_band)
    # (Phase 6.6: the cliff's whole height: far from a path or the road their slopes don't cut it down to the hills')
    def under_cliff(rise, d):
        return rise + cliffness * np.maximum(band_rise - rise, 0.0) * smoothstep(15.0, 40.0, d)
    h = np.minimum.reduce([
        band_rise,
        under_cliff(-track + slope_rise(d_path), d_path),
        under_cliff(-track + slope_rise(d_clear), d_clear),
        under_cliff(road_level * (1.0 - smoothstep(15.0, 80.0, d_road)) - track + slope_rise(d_road), d_road),  # (its dip only near it)
    ])
    d_walk = np.minimum.reduce([d_band, d_path, d_clear, d_road])
    d_flat = np.minimum.reduce([d_ground, d_path, d_clear, d_road])  # (the flat ground's: the walkable and the bays)

    # Hills on the slopes and beyond (none near the walkable ground), the rim along the edges
    # (gentle: the trees stand on them; Phase 6.4: lower, the rim low, the haze hides the edge)
    slopes = smoothstep(6.0, 16.0, d_flat)
    h += 1.0 * value_noise(None, xs, zs, 20.0, rng) * slopes
    h += 7.0 * fbm(xs, zs, 160.0, 4, rng) * smoothstep(30.0, 140.0, d_flat) + 3.0 * smoothstep(30.0, 140.0, d_flat)
    # (Phase 6.6: single hills where the level wants one in view: round, none on the flat ground)
    for hill in v.get("Hills", []):
        r = np.hypot(PX - hill["At"][0], PZ - hill["At"][1]) / float(hill["Radius"])
        h += float(hill["Height"]) * np.exp(-2.5 * r * r) * smoothstep(6.0, 30.0, d_flat)
    edge = (np.abs(PX) ** 6 + np.abs(PZ) ** 6) ** (1.0 / 6.0)
    h += 22.0 * smoothstep(half - 190.0, half - 20.0, edge) * (0.7 + 0.3 * fbm(xs, zs, 90.0, 3, rng))

    # Under the slab: just below it; under the underground rooms, steep pits
    slab_lo, slab_hi = v["Slab"]
    under = rect_signed(PX, PZ, slab_lo, slab_hi) < -0.75
    h = np.where(under, UNDER_SLAB, h)
    margin = float(v.get("DipMargin", 4.0))
    for lo, hi in v.get("Dips", []):
        depth = -rect_signed(PX, PZ, (lo[0] - margin, lo[1] - margin), (hi[0] + margin, hi[1] + margin))
        h = np.where(depth > 0.0, np.minimum(h, UNDER_SLAB - 1.5 * depth), h)
    return xs, zs, h, d_walk


# ---------------------------------------------------------------------------------------------------------- the walls

def offset_polyline_segments(points, offset):
    """Each segment of a polyline moved `offset` meters to its left (negative: right), lengthened at both ends past the
    joints (so the outside of a bend has no gap)"""
    segments = []
    for a, b in zip(points, points[1:]):
        dx, dz = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dz)
        ux, uz = dx / length, dz / length
        nx, nz = -uz, ux
        extend = abs(offset) * 0.6 + 0.5
        segments.append(((a[0] + nx * offset - ux * extend, a[1] + nz * offset - uz * extend),
                         (b[0] + nx * offset + ux * extend, b[1] + nz * offset + uz * extend)))
    return segments


def walk_inside(points_x, points_z, v, walk):
    """Whether points are on the walkable ground (a small margin in)"""
    PX, PZ = np.asarray(points_x, dtype=float), np.asarray(points_z, dtype=float)
    band = [tuple(p) for p in v["Band"]]
    inside = polygon_inside(PX, PZ, band)
    for points, width in walk:
        # (a flat end: nothing past the last point, where the wall across it stands)
        d, _ = polyline_distance(PX, PZ, points)
        (ax, az), (bx, bz) = points[-2], points[-1]
        beyond = (PX - bx) * (bx - ax) + (PZ - bz) * (bz - az) > 0.0
        inside |= (d < width / 2) & ~beyond
    c = v["Clearing"]
    inside |= np.hypot(PX - c["At"][0], PZ - c["At"][1]) < c["Radius"]
    return inside


def wall_segments(v):
    """The walls along the walkable ground's edge: each piece's edge moved WALL_OUT out, without the parts inside another
    piece; as (a, b) segments"""
    path = v["Path"]
    road = v["Road"]
    path_walk = truncate([tuple(p) for p in path["Points"]], path["WalkTo"])
    road_walk = truncate([tuple(p) for p in road["Points"]], road["WalkTo"])
    walk = [(path_walk, path["Width"]), (road_walk, road["Width"])]

    candidates = []
    band = [tuple(p) for p in v["Band"]]
    # (the band's polygon: each edge moved out, the side a point beside its middle isn't in)
    for a, b in zip(band, band[1:] + band[:1]):
        dx, dz = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dz)
        mx, mz = (a[0] + b[0]) / 2 - dz / length * 0.5, (a[1] + b[1]) / 2 + dx / length * 0.5  # (its left: offset +)
        left_in = bool(polygon_inside(np.array([mx]), np.array([mz]), band)[0])
        candidates += offset_polyline_segments([a, b], -WALL_OUT if left_in else WALL_OUT)
    for points, width in walk:
        for side in (1.0, -1.0):
            candidates += offset_polyline_segments(points, side * (width / 2 + WALL_OUT))
        # the far end's cap, across
        a, b = points[-2], points[-1]
        dx, dz = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dz)
        ux, uz = dx / length, dz / length
        reach = width / 2 + WALL_OUT
        e = (b[0] + ux * WALL_OUT, b[1] + uz * WALL_OUT)
        candidates.append(((e[0] + uz * reach, e[1] - ux * reach), (e[0] - uz * reach, e[1] + ux * reach)))
    c = v["Clearing"]
    n = 40
    r = c["Radius"] + WALL_OUT
    ring = [(c["At"][0] + r * math.cos(2 * math.pi * i / n), c["At"][1] + r * math.sin(2 * math.pi * i / n)) for i in range(n)]
    for a, b in zip(ring, ring[1:] + ring[:1]):
        dx, dz = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dz)
        ux, uz = dx / length, dz / length
        candidates.append(((a[0] - ux * 0.3, a[1] - uz * 0.3), (b[0] + ux * 0.3, b[1] + uz * 0.3)))

    # Each candidate sampled every half meter: the runs of samples off the walkable ground (a little further out than
    # the wall, so a wall along one piece isn't dropped for touching another's edge)
    walls = []
    for a, b in candidates:
        length = math.dist(a, b)
        n = max(int(length / 0.5), 1)
        ts = np.linspace(0.0, 1.0, n + 1)
        xs = a[0] + (b[0] - a[0]) * ts
        zs = a[1] + (b[1] - a[1]) * ts
        keep = ~walk_inside(xs, zs, v, walk)
        i = 0
        while i <= n:
            if not keep[i]:
                i += 1
                continue
            j = i
            while j + 1 <= n and keep[j + 1]:
                j += 1
            if j > i:
                # (no longer than 10 m: each stands on the ground under it, along a road that dips too)
                pieces = max(1, math.ceil(math.dist((xs[i], zs[i]), (xs[j], zs[j])) / 10.0))
                for k in range(pieces):
                    t0, t1 = k / pieces, (k + 1) / pieces
                    walls.append(((xs[i] + (xs[j] - xs[i]) * t0, zs[i] + (zs[j] - zs[i]) * t0),
                                  (xs[i] + (xs[j] - xs[i]) * t1, zs[i] + (zs[j] - zs[i]) * t1)))
            i = j + 1
    return walls, walk


# ---------------------------------------------------------------------------------------------------------- files

def write_png_gray(path, image):
    """An 8-bit grey PNG (a preview of the heights)"""
    height, width = image.shape
    raw = b"".join(b"\x00" + image[row].astype(np.uint8).tobytes() for row in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def exit_script(e):
    """Shooter Phase 7.2: an exit's script from its data ("Script": {"Class", "Fields": {name: {type: value}}}): the
    mission's way out (an Objective, an ObjectiveArea), "" none"""
    script = e.get("Script")
    if not script:
        return ""
    lines = [f"    Script:\n      Class: {script['Class']}\n"]
    if script.get("Fields"):
        lines.append("      Fields:\n")
        for name, typed in script["Fields"].items():
            (kind, value), = typed.items()
            text = json.dumps(value) if kind == "String" else str(value).lower() if kind == "Bool" else str(value)
            lines.append(f"        {name}: {{{kind}: {text}}}\n")
    return "".join(lines)


def update_scene(scene_path, entities):
    """The scene's entities from VALLEY_IDS to VALLEY_IDS_END replaced by these (where the old ones were, new ones after
    the last; the others stay). The file keeps its line ends; unchanged entities stay as they are"""
    with open(scene_path, "rb") as f:
        raw = f.read().decode("utf-8")
    newline = "\r\n" if "\r\n" in raw else "\n"
    text = raw.replace("\r\n", "\n")
    head, sep, body = text.partition("Entities:\n")
    if not sep:
        raise SystemExit(f"build_valley: {scene_path} has no Entities")
    blocks = re.split(r"(?m)^(?=  - ID: )", body)

    def is_valley(b):
        return b.startswith("  - ID: ") and VALLEY_IDS <= int(b.split()[2]) <= VALLEY_IDS_END

    old = {int(b.split()[2]): b for b in blocks if is_valley(b)}

    def keep_old(new):
        before = old.get(int(new.split()[2]))
        if before is None:
            return new
        lines = before.rstrip("\n").split("\n")
        return before if all(line in lines for line in new.rstrip("\n").split("\n")) else new

    valley = {int(e.split()[2]): keep_old(e) for e in entities}
    last = max((i for i, b in enumerate(blocks) if is_valley(b)), default=len(blocks) - 1)
    out = []
    for i, b in enumerate(blocks):
        if is_valley(b):
            out.append(valley.pop(int(b.split()[2]), ""))
        elif b:
            out.append(b)
        if i == last:
            out.extend(valley.pop(key) for key in sorted(valley))
    out.extend(valley[key] for key in sorted(valley))
    text = head + sep + "".join(out)
    with open(scene_path, "wb") as f:
        f.write(text.replace("\n", newline).encode("utf-8"))


def num(value):
    return f"{round(float(value), 4) + 0.0:g}"


def valley_entities(v, project_dir, map_file, low, high, band_height, walls, terrain_heights, walk=(), notice_script=""):
    """The valley's entities: its root, the terrain (with its foliage), the exits' triggers, the walls"""
    xs, zs, h = terrain_heights
    relative = os.path.relpath(map_file, project_dir).replace(os.sep, "/")
    t = v.get("Terrain", {})
    f = v.get("Foliage", {})
    ground = band_height - low  # the walkable ground's height in the terrain's space (its lowest point 0)
    entities = [f"""  - ID: {VALLEY_IDS}
    Name: Valley
    Parent: 0
    Transform:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
"""]
    layers = t.get("Layers", {})
    layer_lines = "".join(f"        {name}: {{ID: {layer['ID']}, File: {layer['File']}}}\n" for name, layer in layers.items())
    species_lines = ""
    for s in f.get("Species", []):
        lo_height = ground + s.get("AboveGround", 1.2)
        species_lines += (f"        - Model: {s['Model']}\n          Density: {num(s['Density'])}\n"
                          f"          Scale: [{num(s['Scale'][0])}, {num(s['Scale'][1])}]\n          MaxSlope: {num(s['MaxSlope'])}\n"
                          f"          Height: [{num(lo_height)}, 100000]\n          KeepOut: {num(s['KeepOut'])}\n"
                          f"          MaxDistance: {num(s.get('MaxDistance', 0))}\n          AlignToSlope: {num(s.get('AlignToSlope', 0))}\n"
                          f"          Sink: {num(s.get('Sink', 0.5))}\n" +
                          (f"          Impostor: {s['Impostor']}\n" if s.get("Impostor") else "") +
                          f"          ImpostorDistance: {num(s.get('ImpostorDistance', 80))}\n")
    sand = ground - 3.5  # (the shader blends over about 2 m, jittered: the band and the paths grass; the road's cut sand)
    entities.append(f"""  - ID: {VALLEY_IDS + 1}
    Name: Valley Terrain
    Parent: 0
    Tags: [Terrain]
    Transform:
      Translation: [0, {num(low)}, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Terrain:
      Seed: 1
      Size: {num(v['Size'])}
      HeightMap: {relative}
      HeightMapHeight: {num(high - low)}
      Spacing: {num(t.get('Spacing', 2))}
      MaxVertices: {int(t.get('MaxVertices', 0))}
      SandHeight: {num(sand)}
      RockSlope: {num(t.get('RockSlope', 55))}
      RockHeight: {num(t.get('RockHeight', 1000))}
      Friction: 0.8
      LodTolerance: {num(t.get('LodTolerance', 1))}
      Layers:
{layer_lines}    Foliage:
      Enabled: true
      Seed: {int(f.get('Seed', 1))}
      CellSize: {num(f.get('CellSize', 64))}
      DrawDistance: {num(f.get('DrawDistance', 600))}
      ShadowDistance: {num(f.get('ShadowDistance', 150))}
      ClearHeight: {num(f.get('ClearHeight', 30))}
      ImpostorFade: {num(f.get('ImpostorFade', 15))}
      Species:
{species_lines}""")

    def ground_at(x, z):
        i = int(round((z - zs[0]) / (zs[1] - zs[0])))
        j = int(round((x - xs[0]) / (xs[1] - xs[0])))
        return float(h[min(max(i, 0), len(zs) - 1), min(max(j, 0), len(xs) - 1)])

    for k, e in enumerate(v.get("Exits", [])):
        x, z = e["At"]
        sx, sz = e["Size"]
        y = ground_at(x, z)
        entities.append(f"""  - ID: {VALLEY_IDS + 10 + k}
    Name: {e['Name']}
    Parent: {VALLEY_IDS}
    Transform:
      Translation: [{num(x)}, {num(y)}, {num(z)}]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    Collider:
      Shape: Box
      Offset: [0, 1.5, 0]
      HalfExtents: [{num(sx / 2)}, 1.5, {num(sz / 2)}]
      Radius: 0.5
      HalfHeight: 0.5
      Friction: 0.5
      Restitution: 0
      IsTrigger: true
""" + exit_script(e))
    if len(walls) > NOTICE_IDS - WALL_IDS:
        raise SystemExit(f"build_valley: {len(walls)} walls: more than the IDs left for them")
    for k, (a, b) in enumerate(walls):
        cx, cz = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
        length = math.dist(a, b)
        yaw = math.degrees(math.atan2(-(b[1] - a[1]), b[0] - a[0]))  # the box's x along the wall (y turns x towards -z)
        y = min(ground_at(a[0], a[1]), ground_at(b[0], b[1]), ground_at(cx, cz)) - 1.0
        entities.append(f"""  - ID: {WALL_IDS + k}
    Name: Valley Wall {k + 1}
    Parent: {VALLEY_IDS}
    Transform:
      Translation: [{num(cx)}, {num(y)}, {num(cz)}]
      Rotation: [0, {num(yaw)}, 0]
      Scale: [1, 1, 1]
    Collider:
      Shape: Box
      Offset: [0, {num(WALL_HEIGHT / 2)}, 0]
      HalfExtents: [{num(length / 2 + 0.2)}, {num(WALL_HEIGHT / 2)}, {num(WALL_THICKNESS / 2)}]
      Radius: 0.5
      HalfHeight: 0.5
      Friction: 0.5
      Restitution: 0
      IsTrigger: false
      NotWalkable: true
""")
    # Phase 6.5 (the user: the path through the wood should say it isn't open): a trigger inside each wall, on the
    # walkable side: across the path past the clearing or the road past its end, "out of the mission area" at once; along
    # the forest, after a second's push, that it's too dense (Outpost.AreaNotice)
    if notice_script:
        if len(walls) > VALLEY_IDS_END - NOTICE_IDS:
            raise SystemExit(f"build_valley: {len(walls)} walls: more than the IDs left for their notices")
        full = [([tuple(p) for p in v["Path"]["Points"]], v["Path"]["Width"]), ([tuple(p) for p in v["Road"]["Points"]], v["Road"]["Width"])]
        for k, (a, b) in enumerate(walls):
            cx, cz = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
            length = math.dist(a, b)
            ux, uz = (b[0] - a[0]) / length, (b[1] - a[1]) / length
            nx, nz = -uz, ux
            if not bool(walk_inside([cx + nx * 1.0], [cz + nz * 1.0], v, walk)[0]):
                nx, nz = -nx, -nz
            across = any(polyline_distance(np.array([cx]), np.array([cz]), points)[0][0] < width / 2 - 0.2 for points, width in full)
            # (none at the base's own edge: the cliff's foot behind it and the south fence aren't the forest)
            (sx0, sz0), (sx1, sz1) = v["Slab"]
            if not across and (sx0 - 1.5 <= cx <= sx1 + 1.5 and sz0 - 1.5 <= cz <= sz1 + 1.5 or
                               cz < min(p[1] for p in v["Band"]) + 1.0):
                continue
            depth = 2.5 if across else 1.2
            # (from just inside the wall's face, depth meters onto the walkable ground)
            tx, tz = cx + nx * (WALL_THICKNESS / 2 + depth / 2), cz + nz * (WALL_THICKNESS / 2 + depth / 2)
            yaw = math.degrees(math.atan2(-(b[1] - a[1]), b[0] - a[0]))
            y = ground_at(tx, tz) - 0.5
            if across:
                fields = ["Title: {String: \"Out of the mission area\"}", "Line: {String: \"Complete the mission first\"}",
                          "Kind: {Enum: Exit}"]
            else:
                fields = ["Title: {String: \"The forest is too dense\"}", "Line: {String: \"You can't get through here\"}",
                          "Kind: {Enum: Edge}", "Delay: {Float: 1}", "Again: {Float: 20}"]
            fields = "".join("        " + line + chr(10) for line in fields)
            entities.append(f"""  - ID: {NOTICE_IDS + k}
    Name: Valley {'Exit' if across else 'Edge'} Notice {k + 1}
    Parent: {VALLEY_IDS}
    Transform:
      Translation: [{num(tx)}, {num(y)}, {num(tz)}]
      Rotation: [0, {num(yaw)}, 0]
      Scale: [1, 1, 1]
    Collider:
      Shape: Box
      Offset: [0, 1.75, 0]
      HalfExtents: [{num(length / 2)}, 1.75, {num(depth / 2)}]
      Radius: 0.5
      HalfHeight: 0.5
      Friction: 0.5
      Restitution: 0
      IsTrigger: true
    Script:
      Class: {notice_script}
      Fields:
""" + fields)
    return entities


def main():
    args = sys.argv[1:]
    if not args:
        raise SystemExit("build_valley.py: give the level's data file")
    preview = None
    if "--preview" in args:
        preview = args[args.index("--preview") + 1]
    data_path = os.path.abspath(args[0])
    with open(data_path, encoding="utf-8") as f:
        data = json.load(f)
    v = data.get("Valley")
    if not v:
        raise SystemExit(f"build_valley: {data_path} has no Valley")
    data_dir = os.path.dirname(data_path)
    project_dir = os.path.normpath(os.path.join(data_dir, data.get("ProjectDirectory", "..")))
    map_file = os.path.normpath(os.path.join(data_dir, v["HeightMap"]))

    xs, zs, h, d_walk = build_heights(v)
    low, high = float(h.min()), float(h.max())
    values = np.round((h - low) / (high - low) * 65535.0).astype("<u2")
    os.makedirs(os.path.dirname(map_file), exist_ok=True)
    with open(map_file, "wb") as f:
        f.write(values.tobytes())
    walkable = d_walk <= 0.0
    print(f"build_valley: {os.path.basename(map_file)}: {len(xs)} x {len(zs)} heights, {low:.2f} to {high:.2f} m "
          f"(the walkable ground {walkable.sum() * (xs[1] - xs[0]) ** 2 / 10000:.1f} ha)")
    if preview:
        image = (h - low) / (high - low) * 255.0
        image = np.where(walkable, np.maximum(image, 40) * 0.5 + 60, image)
        write_png_gray(preview, np.clip(image, 0, 255))
        print(f"build_valley: preview {preview}")

    walls, walk = wall_segments(v)
    print(f"build_valley: {len(walls)} walls, {sum(math.dist(a, b) for a, b in walls):.0f} m")
    # The navmesh's limit: the box of the walls near the band (Phase 7.2.3: the forest path's far legs left out), a little
    # larger
    band = [tuple(p) for p in v["Band"]]
    near = [w for w in walls if polygon_signed(np.array([(w[0][0] + w[1][0]) / 2]), np.array([(w[0][1] + w[1][1]) / 2]), band)[0] < NAV_REACH]
    wx = np.ravel(np.array(near)[:, :, 0])
    wz = np.ravel(np.array(near)[:, :, 1])
    print(f"build_valley: the Nav Mesh's Limit: LimitCenter [{num((wx.min() + wx.max()) / 2)}, {num((wz.min() + wz.max()) / 2)}], "
          f"LimitSize [{num(wx.max() - wx.min() + 8)}, {num(wz.max() - wz.min() + 8)}]")
    scene = data.get("Scene")
    if scene:
        scene_path = os.path.normpath(os.path.join(data_dir, scene))
        update_scene(scene_path, valley_entities(v, project_dir, map_file, low, high, 0.0, walls, (xs, zs, h), walk,
                                                 data.get("Settings", {}).get("NoticeScript", "")))
        print(f"build_valley: the terrain, {len(v.get('Exits', []))} exits and {len(walls)} walls in {scene_path}")


if __name__ == "__main__":
    main()
