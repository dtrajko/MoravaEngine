# Level builder

Makes a level's greybox models from a data file, in Blender without its window (the shooter's plan:
`docs/games/Shooter_Plan.html`, Phase 0.3, version 1). The data file is the source: change it and run the script again.
A change made by hand in Blender, or to the level's entities in the scene, is lost the next run.

```powershell
# From the repository's root (Blender 4.2 or newer; 5.2 is what it was made with)
& "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" --background --factory-startup `
    --python Tools/LevelBuilder/build_level.py -- Projects/Outpost/Levels/Greybox.level.json
```

It writes, for a level named `<Level>`:

| File | What |
|---|---|
| `Assets/Models/Levels/<Level>/Level_<Level>_<Building>_F<n>.gltf` (and `.bin`) | a building's floor n (0 is the ground floor): its slab, its outer and inner walls, the stairs from it up |
| `Assets/Models/Levels/<Level>/Level_<Level>_<Building>_Roof.gltf` | the roof: a model of its own, to hide it and look inside |
| `Assets/Models/Levels/<Level>/Level_<Level>_Ground.gltf` | the ground around the buildings |
| `Assets/Models/Levels/<Level>/Level_<Level>_<Catwalk>.gltf` | a catwalk: its deck, its steps, its railings |
| `Assets/Models/Levels/<Level>/Level_<Level>_Yard_Cover.gltf` | the cover boxes: crates and low walls on the ground |
| `Assets/Models/Levels/<Level>/Level_<Level>_DoorLeaf_<w>x<h>.gltf` | a door's leaf, <w> by <h> cm, from its hinge (one model per size) |
| `Assets/Models/Levels/<Level>/Level_<Level>_Ladder_<h>.gltf` | a ladder <h> cm high, from its foot on the wall's face (one model per height) |
| `Assets/Models/Levels/Textures/Greybox_<Material>.png` | the greybox materials: a color with a line every meter, shared by all levels (the small parts' ones, the lifts' panels: the color alone; a material's options in `MATERIALS`: `Grid`, `Metallic`, `Emission`: the texture glows) |

The models are `.gltf` files with their `.bin` and the textures in a folder of their own (not `.glb`): the engine reads a
model's textures from files, not from inside a `.glb`. A run first deletes the level's models of the last run, so a
building or floor taken out of the data leaves nothing behind.

**The scene.** When the data names a `Scene`, the script puts the level in it: an entity `Level_<Level>` at the origin,
with one child entity per model, each with a `TriangleMesh` collider (the greybox's boxes are their own colliders; the
stairs' steps are 0.18 m at most, under a character's step height of 0.35 m). These entities have the IDs 60000 to 69999
and are replaced on each run; the scene's other entities (the camera, the sun, the environment, what was added by hand)
stay as they are. Each goes where the old one was in the file, and an old one that already has every line the new one
would (the editor's save adds a model's `FileID`, a collider's unused sizes, a tag) stays as it is: a run that changes
nothing in the data changes nothing in the scene. The file keeps its line ends.

**Doors** (Phase 4.1 of the shooter's plan): an outer wall's opening of Kind Door with a `Leaf` gets a door. Each leaf is
an entity from 60500 up, at its hinge (the leaf along its +X): its model, a Box collider, a Kinematic body (the navmesh's
bake leaves it out, it pushes what it swings into) and the `DoorScript` setting's script with its fields `Area`,
`Width`, `Partner` (a double door's other leaf) and `Locked`. After its leaves, the doorway's Nav Area (Type Door, open
unless the door is locked: a closed door is on the paths, whoever walks one opens it). Bake the navmesh again after
adding or moving doors.

**Ladders** (Phase 4.2 of the shooter's plan): a building's `Ladders` get a ladder on an outer wall's outside, from the
ground floor to the roof, and a gap of 1 m in the parapet over it (one of the roof's openings, added by itself). Each is
an entity from 60800 up at its foot on the wall's face (its +Z out from the wall): its model (two rails 0.75 m apart going
on 0.88 m over the roof, then bent over the wall and down onto the roof as a pool's ladder; a rung every 0.3 m between the
ground and the roof, brackets to the wall), a Box collider between the
wall and the rungs' front up to the roof (Not Walkable: the navmesh's bake makes nothing of its top) and the
`LadderScript` setting's script with its fields `Height` and `Link`; then its Nav Link (Ladder, both ways) from where a
climber stands at its foot to the roof past the wall. The climb's clips (`Tools/CharacterPoses/make_climb.py`) are made
for its numbers (`LADDER_*` at the script's top, the same in both): a building's height must be a whole number of 1.2 m
(four rungs: a hand's and a foot's move). Bake the navmesh again after adding or moving ladders.

The script prints each model's triangles and, per building, its size, floors and stairs (the steps, their height, the
stairs' length).

## The data file (`.level.json`)

Coordinates are the engine's: meters, Y up; North is -Z, East is +X. A building's own coordinates (`From`, `To`, `At`,
`Min` of a hole) count from its `Min` corner (its north-west corner).

```json
{
  "Name": "Greybox",
  "Scene": "../Scenes/Greybox.mscene",
  "Settings": { "StoryHeight": 3.5, "WallThickness": 0.2 },
  "Ground": { "Min": [-40, -40], "Size": [80, 80] },
  "Buildings": [
    {
      "Name": "Barracks",
      "Min": [-12, -14],
      "Size": [16, 10],
      "Floors": 2,
      "Openings": [
        { "Floor": 0, "Wall": "South", "Offset": 4, "Kind": "Door", "Width": 1.2 },
        { "Floor": 1, "Wall": "North", "Offset": 8, "Kind": "Window", "Width": 3 }
      ],
      "Walls": [
        { "Floor": 0, "From": [8, 0.2], "To": [8, 9.8], "Openings": [{ "Offset": 2.5, "Kind": "Door" }] }
      ],
      "Stairs": [{ "From": 0, "At": [2, 8.4], "Direction": "North" }],
      "Holes": [{ "Floor": 1, "Min": [12, 2], "Size": [2, 2] }]
    }
  ]
}
```

- **Buildings**: a box of `Size` [width along X, depth along Z] from `Min` [x, z], with `Floors` stories (each
  `StoryHeight` high) and a roof. Every floor has a slab (its top at the floor's height, `FloorThickness` down from
  there) and the four outer walls, in the footprint's edge (`WallThickness` thick). `Base`: the ground floor's height
  (0: the ground's top; below it, a basement: the base's office has `Base` -3.5, its floor 0 the basement, its floor 1
  at the ground). `Underground`: true for a building wholly under the ground (Shooter Phase 6.1: a tunnel): the ground
  isn't cut over it and it has no roof (the ground's underside is its ceiling, its walls' tops in the ground); its
  stairs up end at the ground's level, through a hole of the building above it (that building's `Holes`).
- **Openings** in the outer walls: `Wall` North, South, East or West, `Floor` (0 if left out), `Kind` Door or Window,
  `Offset` from the building's west edge (North and South walls) or north edge (East and West) to the opening's middle;
  optional `Width`, `Height`, and a window's `Sill` (its bottom above the floor). A door's `Leaf`: `Hinged` (one leaf,
  its hinge at the opening's west or north end) or `Double` (two, hinged at both ends; a wide doorway); none: an open
  doorway. `Locked`: true for a door locked at the start.
- **Walls**: the rooms' walls, straight along X or Z from `From` to `To` (their middle line), on a `Floor`, from the
  floor up to the slab above; optional `Thickness`. Their `Openings` have an `Offset` from the wall's west or north end.
  A door's `Leaf` (Hinged or Double, Shooter Phase 6.1) gives it leaves, a script and a Nav Area as an outer wall's door
  (`Door_<Building>_F<floor>_<n>`).
- **Stairs**: straight, from floor `From` to the one above (from the top floor: onto the roof, through a hole in it). `At` is the middle of the first step's front edge,
  `Direction` the way they climb (North, South, East, West), `Width` optional. The steps divide the story's height
  evenly, each at most `StairRiser` high, `StairTread` deep (a 3.5 m story: 20 steps of 17.5 cm, 5.6 m long). The floor
  above gets a hole over the whole stairs. Leave room to walk onto the first step (more than a character's width
  between it and a wall).
- **Stairwell** (a building's, Shooter Phase 7.2.3; the user's photo: a U-shaped stairwell): `{ "Min": [x, z],
  "Size": [x, z], "Up", "Landing", "Door", "Hut" }`, its inside in the building's coordinates, its far end against an
  outer wall. On every floor two half flights side by side (half a story each: 10 steps of 17.5 cm, 2.8 m) between a
  floor landing `Landing` meters deep (1.5) at the end its door is in and a half landing at the far end (what is left:
  1 m at least), the first flight climbing `Up` (North, South, East, West) on the right; each step a slab of its own,
  0.25 m under its riser, so a flight has headroom under the one above (the build fails on less than 2.1 m over any step
  or landing). Steel balusters (every 12 cm) and a handrail along the flights' middle line (`Railing`, out of the gaps'
  check). Its walls on every floor: the sides and the end wall with `Door` (an opening: `{ "Leaf": "Hinged" }`, its
  `Width`) in the middle; the floors over it get a hole over its flights and half landing. At the top a railing along the landing's edge over
  the first flight's half (no flight goes on up there). `Hut`: the meters of a hut on
  the roof over it (its walls, the far one over the parapet, the door, a roof slab; 0: none).
- **Holes**: more openings in a floor's slab, `Min` and `Size` in the building's coordinates (`Floor` the number of
  floors: the roof's, Shooter Phase 7.2: stairs down from the roof, a catwalk with steps under it).
- **Rooms** (a building's; Shooter Phase 7.2.1): `{ "Floor", "Min", "Size", "Title", "Line" }`, a rectangle in the
  building's coordinates on a floor: a place trigger as a Label's (a story high), the HUD naming the room on entering.
- **Lifts**: `{ "Wall", "Offset" }` on an outer wall (as Ladders; named `Lift_<Building>_<Wall>`, numbered only when two
  are on one wall): an open platform lift from the ground to the roof
  (`LiftScript`, `LiftCallScript`: Outpost.Lift and Outpost.LiftCall), its models `Level_<Level>_LiftFrame_<h>`,
  `LiftPlatform`, `LiftCallUp`, `LiftCallDown` and the lit arrows `LiftLitUp`, `LiftLitDown`, `LiftCallLitUp`,
  `LiftCallLitDown` (Shooter Phase 5.2: a steel plate, square dark buttons, an arrow each; the lit arrow over the pale
  one, shown by the scripts while the lift goes that way); entities from 60900, 13 a lift: the frame, the platform (a Box
  floor, a Kinematic body, the script with its `LitUp`/`LitDown`, its motor's AudioSource), four railings (its children:
  Box and Kinematic), the platform's two lit arrows (its children), a call panel at the foot (up) and on the parapet's
  inside at the top (down), each with its lit arrow (a child: `Lit`), a Ladder-type Nav Link both ways; a 1.6 m gap in
  the parapet. Bake the navmesh again.
  Shooter Phase 6.2: `"Stops"`, meters over the building's `Base` it stops at (each a floor's height or the roof's;
  without them the ground floor's and the roof's): a 1.6 m doorway (2.4 high) on each floor it stops at above its
  lowest, a call panel inside beside it (`LiftCallBoth`, both buttons), a Nav Link from each stop to the next, the
  script's `Stops` field (the travel to each). `"Inside": true` puts it on the wall's inner face, the platform into the
  building (no parapet's gap nor doorways: a catwalk's end); `"PanelSide": "Left"` its call panels on the frame's other
  side. Entities: 13 a lift as before, then 3 more for each stop between (its call panel, its lit arrow, a Nav Link).
  Shooter Phase 6.3: `"Calls": [{ "Stop", "Wall", "Offset" }]` puts a stop's call panel (`Stop`: its index, 0 the
  lowest) on another wall's inner face of the building, 1.2 m over that stop, where the rider waits (the warehouse's at
  the east catwalk's end). Or `{ "Stop", "At": [x, z], "Facing" }` (2026-12-06): on any wall's face, `At` the face's point
  in the building's space, `Facing` (North, South, East or West) the way the panel looks (the headquarters' middle stops:
  on the corridor's side wall, the doorway's sides too narrow for a panel).
- **Ladders**: `{ "Wall", "Offset" }` on an outer wall (North, South, East or West), `Offset` from the building's west
  edge (North and South walls) or north edge (East and West) to the ladder's middle. Leave the roof clear behind it (no
  stairwell's hole next to the parapet's gap: the navmesh needs the strip, and the climber steps onto it).
- **Parapet** (a setting, 0 by default): a low wall this high around the roof, in the outer walls' place. Its gaps are
  the roof's `Openings` (`Floor` = the number of floors, `Kind` Door): where a catwalk joins it.
- **Catwalks** (the level's, beside `Buildings`): `{ "Name", "From": [x, y, z], "To": [x, y, z], "Width" }`, along X or
  Z, `From` and `To` the deck's top at each end on its middle line. Ends at different heights: flat at the higher one
  and steps down at the lower end (each at most `StairRiser`). Railings along both sides (`RailingHeight`, 0: none).
  Leave the joins clear: a stairwell's hole next to a parapet's gap leaves too narrow a strip for the navmesh.
- **Lifts** (the level's own, beside `Buildings`; Shooter Phase 7.2: on the stacked containers): `{ "Name", "At": [x, z],
  "Wall", "Stops": [0, top] }`: a building's outer lift on the face of something that isn't a building (`At` the frame's
  middle on that face, `Wall` the side it faces), its top call panel on the frame's post (no parapet to put it on);
  entities after the buildings' lifts (`Lift_<Name>`).
- **Cover** (the level's, Shooter Phase 5.3): `{ "Kind", "At": [x, z], "Size": [w, d], "Height" }`, boxes standing on
  the ground for the guards (and the player) to take cover behind: `Crate` (wood) or `Barrier` (a low concrete wall);
  Shooter Phase 6.1: `Container` (a shipping container's rust, 2.6 m; two stacked with `Bottom`) and `Vehicle` (a truck
  as a box for now). Tall Barriers stand in for a fence (3 m), a cliff or the edge of the walkable ground. Shooter
  Phase 6.2, the rooms' furniture: `Furniture` (desks, tables, beds, lockers, racks) and `Fixture` (toilets, sinks,
  stalls' partitions), standing on a floor with `Bottom` (the floor's height) and `Height` (its top).
- **CheckGaps** (the level's, Shooter Phase 6.2: the user, "no spaces too narrow to walk through, like the space between
  the wall and the staircase"): meters; the build fails on any gap between two solid boxes (walls, cover, furniture,
  stairs whole, catwalks) wider than 2 cm and narrower than this, unless a third box fills it: flush them or widen them.
  Fixtures (a stall's small gaps) are left out.
  `"Bottom"` (Shooter Phase 7.1; 0 at first) lifts a box's underside off the ground: a gate's beam over its posts.
  All in one model, `Level_<Level>_Yard_Cover` (its name sorts after the others: their entities keep their IDs). About
  1.1 m high hides a crouched guard (its head 1.05 m) and lets a standing one shoot over it. Bake the navmesh again.
  A box with a `"Model"` (or, in a dressed level, of a Kind in the Dressing's `CoverModels`) is shown by that model
  instead (the base's dressing, props): an entity `<Model> <n>` (IDs from 62500) standing on the box's bottom in its
  middle, its length along the box's longer side (or `"Yaw"`), the box its Box collider (the navmesh's bake sees the
  same box). The build fails on a model that doesn't fit its box. In a dressed level a `Barrier` outside the `Ground` (out
  in the valley) is the surface `BarrierOutside` (lighter than the base's own, the user 2026-12-08). `"Tilt": [pitch,
  roll]` (degrees: its front up, its right up) leans the model and its collider as the ground under it, its `Bottom` the
  ground's height under its middle (the escape truck on the road's slope: its wheels were in the terrain, the user
  2026-12-09). `"Fit": true` (Shooter Phase 10.2) scales the model to fill its box instead, for a model made as a 1 m cube
  standing on 0: its collider is the box (written divided by the scale: the engine scales a collider by its entity's).
  `"Mesh": true` gives the model its own shape as the collider (TriangleMesh), for something climbed on that isn't a box; it
  may come up to 0.6 m out of its box. The base's rocks are made so: `RockPile_West` against the outside of the west wall
  (the night raid's way in), `RockPile_East` against the east wall at z 18 (Lights Out's way in, the gate shut at night),
  each one model of boulders pushed into each other (`Tools/Models/make_stones.py`). Their tops are steps about 0.65 m
  apart (a jump each), the highest 0.4 m under the wall's top, so a jump from it goes over the wall into the yard; nothing
  inside to climb back on. After a change to them, climb both: `RocksTest` in the test copy.
  A `Furniture` or `Fixture` box with a model is turned to face its room (the rooms' furniture): a model's front is its
  +z (yaw 0; yaw 90: +x), so of its yaw and the yaw half a turn on, the builder takes the one with its back to the
  nearest wall within 0.5 m (a building's solid, not another cover box). With no wall behind either long side but one at
  an end, its +x end goes there (a bunk's head). The rooms' furniture is `Tools/Models/make_furniture.py`'s: a box's
  `"Model": "Assets/Models/Furniture/<Type>_<length>x<depth>x<height>.glb"` names its type and size (its length along
  the model's x, as the box's longer side unless `"Yaw"` says otherwise: a toilet is 0.4 wide and 0.6 deep), and that
  script makes every one the level names. Run it before the builder when a box changes size or type. The yard's cover
  the same way: a `Barrier` box's `"Model": "Assets/Models/Cover/Cargo_5x5x4.glb"` (stacked supply crates) or
  `Sandbags_<length>x<depth>x<height>.glb` (a sandbag wall), made by the same script; not turned to a wall (a square
  box's `"Yaw"` turns it: the three cargo stacks in the north yard differ by a quarter turn each).
- **Ground**: a slab of `Size` from `Min`, its top at 0 and `GroundThickness` deep, around the buildings' footprints.
- **Props** (Shooter Phase 6.5): `{ "Prefab", "At": [x, z], "Y", "Yaw" }`: an instance of a one-entity prefab (its
  model and its collider as the prefab has them, and its link), entities from 61200 (the mess hall's tables and benches:
  `Assets/Prefabs/Canteen_Table.mprefab`, `Canteen_Bench.mprefab`, models from `Tools/Models/make_canteen.py`).
- **Label** (a building's, Shooter Phase 6.5): `{ "Title", "Line" }`: with `NoticeScript` (Outpost.AreaNotice), a trigger
  round the building (`PlaceMargin` meters out, 2 by default; entities from 61100): the HUD shows its name and the line as
  the player comes to it.
- **Sections** (the level's, Shooter Phase 7.2.2): `{ "Name", "Min": [x, z], "Size": [x, z] }`, a rectangle on the
  ground (all floors): with `SectionScript` (Outpost.GuardSection), an entity "Section <Name>" at its middle (HalfX,
  HalfZ; entities from 62000). The guards answer for their section and go half into a neighboring one (all of a neighbor
  under half its size); nothing outside the sections (outside the fence) is in their reach. The build fails on two
  sections that overlap.
- **Checks** (the level's, Shooter Phase 6.5): `"MinLanding"` (meters) fails the build on stairs whose top landing is
  shorter (catwalks with steps); `"CheckOpenings": true` on a Furniture or Fixture box within 1 m of a wall in front of a
  window, on a lift's platform or frame over a door or a window of its wall on a floor it passes, on a lift's call
  panel that sticks into a wall, and (Shooter Phase 7.2.3, the user: "I can't enter the commander room through the door
  on the west side") on a cover box at a door's heights in its leaf's swing or less than 0.85 m past its open leaf, on
  either side (a door opens away from whoever opens it).
- A catwalk's `"RailingStyle": "Open"` (Shooter Phase 6.5, flat catwalks): posts at the ends and the middle, a top and a
  mid rail, instead of the solid panels (the warehouse's bridges between its racks).
- **Settings** (the level's, and a building's own to override them): `StoryHeight` (3.5), `FloorThickness` (0.3),
  `WallThickness` (0.2), `DoorWidth` (1.0), `DoorHeight` (2.2), `WindowWidth` (1.6), `WindowSill` (1.0), `WindowHeight`
  (1.2), `StairWidth` (1.2), `StairRiser` (0.18), `StairTread` (0.28), `GroundThickness` (0.5), `Parapet` (0), `CatwalkWidth`
  (1.2), `CatwalkThickness` (0.15), `RailingHeight` (1.0), `RailingThickness` (0.05), `DoorLeafThickness` (0.05),
  `DoorScript` (the doors' script class, e.g. `Outpost.Door`; "" none: the leaves only collide), `LadderScript` (the
  ladders' script class, e.g. `Outpost.Ladder`; "" none: they only collide).

## The dressing: real materials (Shooter, the base's dressing)

A level with a `"Dressing"` is built in real materials instead of the greybox's grid colors (a level without one, the
Greybox, stays as it was):

```json
"Dressing": {
  "TextureDirectory": "../Assets/Textures/AmbientCG",
  "Sets": { "Concrete034": { "Tile": 3.0 }, "Tiles141": { "Tile": 2.0 } },
  "Surfaces": { "WallOutside": "Concrete034", "Wall": "PaintedPlaster017", "Floor": "Concrete047A", "Ceiling": "PaintedPlaster017" }
},
"Buildings": [ { "Name": "Office", "Surfaces": { "WallOutside": "Concrete044A", "Floor": "Tiles141" }, ... } ]
```

- **Sets**: texture sets in `TextureDirectory`, a folder each with `<Set>_Color.jpg`, `<Set>_NormalGL.jpg` and
  `<Set>_ORM.jpg` (occlusion, roughness, metalness in R, G, B), as `Tools/Textures/import_ambientcg.py` writes them;
  `Tile`: the meters one repeat of the texture covers (the faces' UVs are in meters).
- **Surfaces**: the greybox material names (`WallOutside`, `Wall`, `Floor`, `Roof`, `Stairs`, `Ground`, `Catwalk`,
  `Door`, `Crate`, `Barrier`, `Container`...) dressed in a set; a building's own `Surfaces` win for its floors and roof.
  A dressed level has two surfaces more: `SlabEdge`, a floor's or a roof's edges (the bands outside between the floors),
  and `Ceiling`, a slab's underside (the room under it sees the ceiling, not the floor above). A surface without a set
  keeps its greybox material (the lifts' panels, the railings, the furniture). A building's `WallInside`: its outer
  walls' inner faces (without it they are its `WallOutside` through; the warehouse: rusty orange outside, light inside).
- A set of the level's own: `{ "Source": "Metal009", "Tint": [1.15, 1.2, 0.55] }`, the source set's color times the
  tint (linear light), written by the builder as `<Set>/<Set>_Color.jpg`, with the source's normal and ORM maps (the
  doors' `DoorOlive`: painted light olive, the user 2026-12-08). `"Metallic"` (any set): its material's metalness, times
  its ORM map's; 0 paints a metal set's look on (a full metal shows only its reflections: the doors looked dark).
- **CoverModels**: a Kind's models (`"Container": [...]`: one after another, `"Vehicle": "..."`), see Cover; the base's
  from `Tools/Models/make_yard_props.py` (containers, the army truck, the warehouse's racks, each with its LODs).
- The models' glTFs name the sets' own files (no copies beside the greybox textures), the ORM map as the occlusion too.
  The builder checks that every set's files exist and that the names are surfaces and sets.

To add a set: `Tools/Textures/import_ambientcg.py` (Blender: downloads a set's 1K JPG zip from ambientCG, CC0, keeps
the color and the OpenGL normals, packs the ORM map, writes its License.txt), then name it in the data's `Sets`, and list
it in the project's `Licenses.md`.

### The lamps (the base's dressing, lights)

A level with `"Lamps"` gives its buildings' rooms ceiling lamps (a building's own `"Lamps"` changes its settings,
`false` leaves it dark):

```json
"Lamps": { "LampSpacing": 5, "LampIntensity": 8, "LampRange": 7 },
"Buildings": [ { "Name": "Warehouse", "Lamps": { "LampSpacing": 8 }, ... } ]
```

- **The rooms**: each floor's inside (within its outer walls) on a 10 cm raster, cut by the floor's `Walls` (their
  doors closed); a room under `LampMinArea` (2 m²) gets none.
- **A room's lamps**: one per `LampSpacing` meters each way, at the middles of its box's equal parts (moved onto the
  room when it isn't a rectangle, clear of its walls and of the holes in its ceiling over stairs). Each is a glowing
  `Lamp` panel (60 cm square; all the level's panels are one model, see the breaker below) and an entity `Lamp <Building> F<floor> <n>` with a point light 60 cm
  under it: `LampIntensity`, `LampRange`, `LampColor`, no shadows, and **Bounds**, the room's box, so its light stays in
  its room (not through the walls, the floor above, the windows). A tall room's are brighter (by its height squared, at
  most 3x) and reach its floor. A lamp nearer a wall than 1.2 m (`LAMP_CLEAR`: a stairwell's over its landing) is
  dimmed by the square of it, to 0.4 at the most: the sign over the stairwell's door was washed out (the user, 2026-12-08).
- **The signs**: the lamps keep 2 m (`SIGN_CLEAR`) from the scene's signs hanging in their room (its entities with a
  model from `Assets/Models/Signs/`, read from the scene before the build: placed by hand, kept across builds). A lamp
  0.35 m behind the tunnel's sign washed it out (the user, 2026-12-09). Where a room has no spot that far (a stairwell's
  landing) its lamp stays, dimmed as above.
- The entities have IDs from 62100 (`LAMP_IDS`) and are written again with the level's others.

### The floodlights and the searchlights (Shooter Phase 10.1, the night)

A level's `"Floodlights"`: its settings (any of `Intensity` 250, `Range` 45, `InnerAngle` 24, `OuterAngle` 38, `Color`,
`Enabled` true, `CastShadows` true, a pole's `Height` 9, a searchlight's `Sweep` 45 and `Period` 16), each light's own over
them, and its `Lights`:

```json
"Floodlights": {
  "Enabled": false,
  "Lights": [
    { "Name": "Yard", "At": [-6, -6], "Aim": [-15, 0] },
    { "Name": "Tower_NW", "Searchlight": true, "At": [-66.6, -51.6], "Base": 7.2, "Aim": [-42, -26], "Sweep": 50, "Period": 18 }
  ]
}
```

- **A floodlight**: a pole (`At`: its foot, [x, z]; `Height`: its head's middle) with an arm towards its `Aim` (a point on
  the ground, [x, z], or [x, y, z]), in the model `Level_<Level>_Yard_Floodlights` (a collider: bake the navmesh again).
  Its head is an entity `Floodlight <Name> Head` (the model `Level_<Level>_FloodlightHead`, turned to its aim: its beam
  along its -y) and its light `Floodlight <Name>`, a spot light, the head's child. It is inside the head,
  behind the lens, so its cone is as wide as the lens where it leaves it (seen in the air by night). The head would shade
  it: by night it casts no shadow (`Model.CastShadows`, set by the variant).
- **A searchlight** (`Searchlight`: true): a round one. On `Base` (a tower's roof) stand a post and the motor's box, in the
  model with the poles. A pivot entity `Searchlight <Name> Pivot` holds the yoke (`Level_<Level>_SearchlightYoke`: what turns
  but doesn't tilt) and the settings' `SearchlightScript` (`Sweep`, `Period`: it turns to and fro round its aim). Its
  children: the head (`Level_<Level>_SearchlightHead`, a drum with seven lamps, tilted down to the aim) and the light,
  inside the drum as a floodlight's in its head. The head is 2.4 m over the roof
  (`SEARCHLIGHT_HEIGHT`): from 2.25 m on, the whole cone of 38 degrees passes over a parapet of 1 m, all the way round its
  sweep.
- **Lights shot out** (Shooter Phase 11.1): with the settings' `BreakableLightScript`, each pole's head gets a box
  collider round its model, the tag `Metal` and that script with its `Light`, `Lit` (the head) and `Unlit` (the head's
  `<Head> Off`); a searchlight's box collider and `Metal` go on its pivot (a collider follows its own entity's moves, and
  the pivot is what turns), the same three fields in its `SearchlightScript`.
- A light with `Enabled` false has the head `Level_<Level>_FloodlightHeadOff` (a searchlight: `..._SearchlightHeadOff`): its
  lens gray glass, not glowing (the day's scene: the night's variant sets the lit head's file, see below).
- **Round parts** (`MeshBuilder.lathe`): a profile turned round an axis; a model with `smooth` set shades its gentle edges
  smooth and keeps the sharp ones.
- The entities have IDs from 62700 (`FLOOD_IDS`, 3 a light) and are written again with the level's others. Any number of
  lights may cast shadows: the engine gives the maps to the nearest (4, at Medium 2).

### The breaker's entities (Shooter Phase 10.2)

The game's breaker (Outpost's `Power`, cut by the generator's `Station` with Effect `PowerOff`) goes by the entities'
tags, which the builder writes:

- **Powered**: the lamps' and the floodlights' lights (they go off), the floodlights' heads and the model `Lamp Panels`
  (`Level_<Level>_LampPanels`: the rooms' lamp panels, lit) (they hide).
- **Unpowered**: the same unlit, hidden until the power is cut: `Lamp Panels Off` (`Level_<Level>_LampPanelsOff`, the
  panels in `LampOff`) and each head's child `<Head> Off` (`Level_<Level>_FloodlightHeadOff`, `Level_<Level>_SearchlightHeadOff`).
- **Emergency**: a dim red point light in each building's floor that has lamps, `Emergency <Building> F<floor>`, off: at
  its floor's first lamp, with its room box and range, 0.3 of its intensity (`EMERGENCY_COLOR`, `EMERGENCY_SHARE`).
- The entities have IDs from 62800 (`POWER_IDS`). The panels' models have no collider. Thrown back (a guard at the
  breaker), each is as it was at the start: a light off by day stays off.

## A scene made from another: variants (Shooter Phase 10.1)

`make_variant.py` (plain Python, no Blender) writes a scene from another: the base by night from the base by day, so the
two stay one level. A level's `"Variants"` (data files, from the level's folder) are written by the level builder after
its scene; or by hand:

```powershell
python Tools/LevelBuilder/make_variant.py Projects/Outpost/Levels/BaseNight.variant.json
```

```json
{
  "Base": "../Scenes/Base.mscene",
  "Scene": "../Scenes/BaseNight.mscene",
  "Own": [1002, 1003, [3000, 3099]],
  "OwnSections": ["EditorCamera", "RenderSettings"],
  "Remove": [1640, "Exit Road"],
  "Set": [
    { "Match": "Floodlight *", "Values": { "SpotLight.Enabled": true } },
    { "Match": "Floodlight * Head", "Values": { "Model.File": "Assets/Models/Levels/Base/Level_Base_FloodlightHead.gltf", "Model.CastShadows": false } },
    { "Match": "Mission", "Values": { "Script.ParSeconds": { "Float": 480 } } },
    { "Match": "Server Terminal", "Values": { "Script": null } }
  ]
}
```

- **Own**: the variant's own entities (IDs, or `[first, last]`), each with its children: kept from the variant's scene as
  edited in the editor; the first time taken from the base. An entity the base hasn't, made in the variant among its own
  IDs, is kept too (at the end). Here the environment (the night's sky) and the sun (the moon).
- **OwnSections**: the scene file's sections before its entities kept from the variant (the editor's camera).
- **Remove**: the base's entities (and their children) the variant leaves out: IDs, or names (`*` and `?` as in file
  names; Phase 10.2: `"Exit Road"`, an entity the builder makes, its ID not fixed).
- **Set**: fields set on the base's entities by name (`*` and `?` as in file names), `Component.Field` a line of its
  own; an entity of the name without the component is passed over. A model's `File` set drops its `FileID` (the engine
  finds the model by its file; the editor's save writes the new one's). Phase 10.2: `Script.Field` sets a script's
  field, its value as the scene writes it, `{ "String": "..." }`, `{ "Float": 480 }`, `{ "Bool": false }`,
  `{ "Entity": 1100 }`, `{ "Enum": "Hard" }`, a prefab's `{ "Prefab": "Assets/Prefabs/Flashlight.mprefab", "PrefabID": <its
  .meta's ID> }` (added if the entity's script hasn't it yet); a component set to `null`
  is taken off (`"Script": null`: the server room's terminal stays, but does nothing at night).

BaseNight ("Lights Out", Phase 10.2) owns 3000-3099, its mission's entities made in it: the objectives, the charges'
stations and the charges, two checkpoints, the getaway truck, the east gate shut; it removes the day's objectives,
the documents and the day's checkpoints, and sets the player's start (the east road; the `Camera` entity's too, facing west to the base: the player's first
look is the scene camera's, not the player's own rotation), the mission's briefing and
records' scene, the breaker's objective (required, first) and words.
- Everything else is the base's, as it is: **an edit in the variant to an entity that is the base's is lost** at the next
  run (the script lists the entities it changed). The variant's navmesh is the base's (`.mnav` copied), its `.meta` made
  once (a new asset ID) and the project's Build list given it, after its base.

## The valley round a level (Shooter Phase 6.3)

`build_valley.py` (plain Python with numpy, no Blender) makes the terrain round the level from the data file's `"Valley"`:

```powershell
python Tools/LevelBuilder/build_valley.py Projects/Outpost/Levels/Base.level.json [--preview valley.png]
```

- **The heights**: a `.r16` file (`HeightMap`, relative to the data file: square, 16-bit, `Side` values along an edge,
  over `Size` meters), the terrain's Height Map (the engine's `TerrainSettings::HeightMap`: its heights from the file
  instead of the noise). Just below the `Ground` slab (`Slab`: its rectangle) and well below the underground rooms
  (`Dips`: their footprints, `DipMargin` round them: steep pits, nothing walkable under the base); round it the walkable
  ground at 0: the `Band` (a polygon), the `Path` (a polyline, `Width`) to a `Clearing`, the `Road` (dipping into a cut:
  `Levels`, [meters along it, height]); each walkable as far as `WalkTo` meters, on for the eye beyond. Out of it a
  short steep bank (3.5 m) and then gentle rolling ground (under 20 degrees, the trees' Max Slope 25: none sunk in a
  slope) rising to hills about 25 m up, a low rim along the terrain's edges, and over the band's north edge a cliff
  (`Cliff`: `X` its extent, `Fade`, `Height`: its foot at the band's edge, three faces with two narrow ledges, the
  ground behind it higher than the hills; rock: the terrain's Rock Slope 55, its maps read triplanar). Shooter
  Phase 6.6: `Height` may be a range, [low, high], varying along the cliff (`HeightCell` meters), and `Ledge` [0, 3.5]
  the ledges' widths varying too (`LedgeCell`); far from a path or the road (40 m) their slopes don't cut the cliff.
  `South` (optional): the band's south edge (`X`, `Z`) with the hill's foot in bays behind it (`Bay` meters,
  `BayCell`: the terrain's flat ground only, the walkable ground and the walls stay) and `Cuts` ([x from, x to]) where
  the hill comes to the edge, cut off in a bank of `CutHeight` meters (about 65 degrees). `Hills`: single round hills
  (`At`, `Radius`, `Height`), none on the flat ground. A species' `MaxDistance`: only that close to a collider (the
  stones by the walls and fences).
- **Exits** may carry a script (Shooter Phase 7.2): `"Script": {"Class", "Fields": {name: {type: value}}}`, written on
  the trigger (the base's: the road's an Outpost.Objective, the truck's an Outpost.ObjectiveArea of it).
- **The scene's entities** 70000 to 71999 (the others stay; Shooter Phase 7.2.3: the long forest path's walls): `Valley` (the root), `Valley Terrain` (Terrain with the
  height map, at the lowest height; its `Layers`; Foliage: `Species`, each from `AboveGround` meters over the walkable
  ground: none on it), the `Exits`' triggers (Box, Is Trigger: the mission's objectives, Phase 7.2), and the invisible
  walls just outside the walkable ground's edge (Box colliders, Not Walkable, 7 m high, at most 10 m long: they follow
  the ground; none where two walkable parts meet). Shooter Phase 6.5: with the level's `NoticeScript`, a trigger inside
  each wall (from 71000; the walls from 70100, 900 at most): across the path past its walkable end or the road past
  its end "Out of the mission area" (AreaNotice Exit), along the forest after a second's push "The forest is too
  dense" (Edge); none at the base's own edge (the cliff's foot, the south fence).
- It prints the Nav Mesh's Limit to set (its Bake Settings: Limit Center and Size), so the bake covers the walkable
  ground and not the hills: the walls within 45 m of the band (the base and the clearing). Bake the navmesh again after
  a run. (Shooter Phase 7.2.3 made the forest path walkable for 2.1 km; 10.2 part 5 ended it again 35 m past the
  clearing, `WalkTo` 115: with an objective open the truck doesn't end the mission, and the path led on for kilometers.)

### The rock faces (2026-12-10)

The steep slopes round the base (the north cliff, its ends, the cut banks) are the terrain's own: its rock layer
(`Terrain_Cliff.mmat`, ambientCG's Rock026, gray stone with layered cracks, its color and normal maps turned upright by
`Tools/Textures/rotate_tileable.py`) shows wherever
the ground is steep. The low-poly stone columns once generated over them (`build_cliff_rocks.py`, 2026-12-09) are gone,
the user's choice: the terrain alone.

## The main menu's backdrop (Shooter Phase 7.2.3)

```powershell
python Tools/LevelBuilder/menu_backdrop.py Projects/Outpost/Scenes/Base.mscene Projects/Outpost/Scenes/MainMenu.mscene
```

Copies what is seen of the level into the menu's scene: the entities under `Level_Base`, `Valley Terrain` and `Valley`
(the cliff's rocks) with only their models, terrain, foliage and prefab links (no scripts, colliders, bodies, sounds,
Nav Areas or Links; an entity left with nothing seen and nothing seen under it stays out), and the level's Environment
and Sun in place of the menu's. The menu's old backdrop (its entities from 60000) goes; its camera and UI stay. Run it again after the level or
the valley changes.

## Not yet (Phase 6: the level builder in full)

Ramps, ladders inside or not to the roof, stairs with a landing or a turn outside a Stairwell, railings at holes (the
base's are Barrier boxes with a `Bottom`); catwalks that turn or slope
without steps; the rooms' furniture as models (the yard's props are done), lights outside the rooms (the yard's floodlights), probe volumes; the spots file
(spawns, patrol routes, cover, pickups, objectives); materials per room (a washroom's tiles: the dressing is per building); collider meshes simpler than the drawn
ones (the engine has no model that only collides yet).
