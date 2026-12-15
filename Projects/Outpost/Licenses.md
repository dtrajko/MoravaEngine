# Outpost: outside assets and their licenses

The shooter uses CC0 assets only, or our own (docs/games/Shooter_Plan.html, the decisions), with two exceptions: the
HUD's font (SIL OFL), the doors' open and close sounds and the guards' rifle shot (Pixabay), below. Every outside pack is listed here before it is used: where it came from, its license, and
what of it the game uses. Each pack's own license file is kept beside its files in `Assets/`.

| Pack | Author, source | License | Used for | Folder |
|---|---|---|---|---|
| Universal Base Characters (Standard, free) | Quaternius, https://quaternius.itch.io/universal-base-characters | CC0 1.0 | The soldiers' body (`Superhero_Male_FullBody`, its textures: the light skin, `T_Superhero_Male_Ligh.png` in the pack, as `T_Superhero_Male_Light.png`); the gltf's two normal map names fixed to the files the pack has, and its hair material named our dark brown copy of the hair texture (`T_Hair_1_DarkBrown.png`, made by `Tools/CharacterPoses/tint_hair.py`) | `Assets/Models/QuaterniusCharacters` |
| Universal Animation Library (Standard, free; the itch.io version, new bone names) | Quaternius, https://quaternius.itch.io/universal-animation-library | CC0 1.0 | The characters' clips (`UAL1_Standard.glb`: locomotion, crouch, jump, hits, death, pistol) | `Assets/Models/QuaterniusAnimations` |
| Ultimate Gun Pack (July 2019) | Quaternius, https://quaternius.com/packs/ultimategun.html, https://opengameart.org/content/low-poly-guns-pack | CC0 1.0 (the pages; no license file in the download) | The rifle (`AssaultRifle_2`), the sniper rifle (`SniperRifle_3`), the pistol (`Pistol_1`); scale 0.0017 in a scene (the files are in centimeters, about 6 times too large) | `Assets/Models/QuaterniusGuns` |
| ambientCG materials: Asphalt031, Concrete034, Concrete042A, Concrete044A, Concrete045, Concrete046, Concrete047A (the warehouse's floor, WarehouseFloor: its color tinted blue-gray by the level builder), CorrugatedSteel002, CorrugatedSteel005 (the warehouse's walls, inside and out, WarehouseWall, and its ceiling, WarehouseCeiling: its color tinted lighter), CorrugatedSteel006A, DiamondPlate009, Gravel022, Metal009 (the doors: DoorOlive, its color tinted light olive by the level builder), PaintedPlaster017, Planks037A, Tiles074, Tiles141, WoodFloor041, Rock026 | ambientCG (Lennart Demes), https://ambientcg.com (each set's page: https://ambientcg.com/view?id=<set>) | CC0 1.0 | The base's surfaces (the base's dressing, 2026-12-08): walls, floors, ceilings, roofs, stairs, the yard, the catwalks, the doors, the cover; the 1K JPG sets imported by `Tools/Textures/import_ambientcg.py` (the color and the OpenGL normals re-encoded, the occlusion, roughness and metalness packed into one ORM map, the rest of each zip not kept). Rock026: the cliffs' rock (2026-12-10, `Terrain_Cliff.mmat`: the terrain's steep ground in gray stone, its color and normal maps turned 45 degrees by `Tools/Textures/rotate_tileable.py` (Rock026_Upright_*: the cracks upright); Rock061 and the sandstone columns before it removed) | `Assets/Textures/AmbientCG/<set>` |
| Kloppenheim 02 (Pure Sky), `kloppenheim_02_puresky_2k.hdr` | Greg Zaal and Jarod Guest, Poly Haven, https://polyhaven.com/a/kloppenheim_02_puresky | CC0 1.0 | The base by night's sky (Phase 10.1, `Scenes/BaseNight.mscene`): a clear starry sky without ground, its low moon the night's direct light (the engine's Extract Sun); the 2K HDR as downloaded. In the engine's shared `Textures/HDR` (as the day's `rocky_ridge_puresky_2k.hdr`, Poly Haven, CC0) | `Textures/HDR` (the repository's) |
| Barlow Condensed (SemiBold, Medium) | The Barlow Project Authors (Jeremy Tribby), https://github.com/jpt/barlow, from https://github.com/google/fonts/tree/main/ofl/barlowcondensed | SIL Open Font License 1.1 (`OFL.txt` beside the fonts) | The HUD's font (Phase 3.2). **The first exception to CC0** (the user, 2026-11-24): good condensed fonts are seldom CC0; the OFL lets a game ship the font with it, its files kept as they are (not sold alone, its name not used for a changed version) | `Assets/Fonts` |
| Opening door, Door slam (`dragon-studio-opening-door-450444.mp3`, `dragon-studio-door-slam-478362.mp3`) | Dragon Studio, Pixabay (https://pixabay.com/sound-effects/, by the files' names) | Pixabay Content License (free in a game, no credit needed; not to be sold or shared as sound files alone) | The doors' open and close (`Door_Open.wav`, `Door_Close.wav`): converted to mono 44.1 kHz WAV, the silence before the sound cut, the tail shortened and faded, the level lowered (2026-12-07). **The second exception to CC0** (the user chose them, 2026-12-07) | `Assets/Audio` |
| Submachine gun (`freesound_community-submachine-gun-79846.mp3`) | freesound_community, Pixabay (https://pixabay.com/sound-effects/, by the file's name) | Pixabay Content License (as the doors') | The guards' rifle shot (`Guard_Shot_1.wav` .. `_3.wav`; the player's gun keeps its synthesized shot): decoded to mono 44.1 kHz WAV, the silence before the shot cut, 1.4 s long with a 0.6 s fade, the level lowered (about -9 dB) so its first 150 ms are as loud as the rifle shots' mean, no louder (the user, 2026-12-07); the three variants pitched 1.0, 0.97, 1.03 | `Assets/Audio` |

Checked and kept outside the repository for later (the content check, Phase 0.2; downloads in the ignored
`Library/ContentCheck`): Quaternius's Toon Shooter Game Kit (props for Phase 6, the health kit for Phase 3), Universal
Animation Library 2, Low Poly Animated Guns; Kenney's Blaster Kit (not used: toy sci-fi blasters).

Our own: the scripts' textures and sounds, the level builder's models (`Tools/LevelBuilder`), the greybox materials, the
rifle clips (`Assets/Models/SoldierAnimations/Soldier_Rifles.glb`, made by `Tools/CharacterPoses/make_rifle_poses.py`)
and the player's fast walks forward, back and to the sides (`Assets/Models/SoldierAnimations/Soldier_Locomotion.glb`, made by
`Tools/CharacterPoses/make_fast_walk.py`), both on the animation library's rig; the files carry the library's
mannequin, CC0. The soldier's uniform (`Soldier_Player.gltf`, `Soldier_Player_Arms.gltf` with their `.bin` files and the
`T_Soldier_Player_*` maps in `Assets/Models/QuaterniusCharacters`, made by `Tools/CharacterPoses/make_uniform.py`) is
shaped from the base character's mesh and painted over its maps, CC0. The training dummies' uniform (`Soldier_Training.gltf` and `T_Soldier_Training_Color.png`, the same script's Training
colors) shares the player's mesh and its normal and roughness maps. The weapon sounds (`Assets/Audio/Rifle_*.wav`), the
bullets' hits (`Impact_*.wav`) and the hit marker's tick (`HitMarker.wav`) are synthesized by
`Tools/Audio/GenerateWeaponSounds.py`, no recordings. The weapon effects' textures (`Assets/Textures/Effects`: the muzzle
flash, the bullet holes) are made by `Tools/Textures/GenerateWeaponEffectTextures.py`, no images.

Phase 2.4: the knife (`Assets/Models/OutpostWeapons/Knife.glb`) is our own, made by `Tools/Models/make_knife.py`, CC0.
The pistol and knife clips (`Soldier_Sidearms.glb`, `Tools/CharacterPoses/make_rifle_poses.py --set sidearms`), the get-up
(`Soldier_GetUp.glb`, `Tools/CharacterPoses/make_get_up.py`), the hit reactions (`Soldier_Hits.glb`,
`Tools/CharacterPoses/make_hit_reactions.py`)
are our own on the animation library's rig, carrying its mannequin, CC0. The pistol's sounds (`Pistol_*.wav`), the knife's
(`Knife_*.wav`) and taking the weapons out (`Draw_*.wav`) are synthesized by `Tools/Audio/GenerateWeaponSounds.py`.

Phase 3.1: the pickups (the health packs, the vest, the ammo box) and the electric floor (`Assets/Models/OutpostPickups`)
are our own, made by `Tools/Models/make_pickups.py`, CC0. Their sounds, the sparks' and the hum (`Pickup_*.wav`,
`Electric_*.wav`) and the player's hurt and death (`Player_*.wav`) are synthesized by `Tools/Audio/GenerateGameSounds.py`;
the HUD's hit vignette (`Assets/Textures/UI/DamageVignette.png`) is made by `Tools/Textures/GenerateHudTextures.py`.

Phase 3.2: the weapons' silhouettes on the HUD's slots (`Assets/Textures/UI/Weapon_*.png`) are rendered from the
weapons' models above by `Tools/Textures/RenderWeaponIcons.py`; the arc toward a hit (`DamageArc.png`) is made by
`Tools/Textures/GenerateHudTextures.py`, and the objective's tones (`Objective_Complete.wav`) are synthesized by
`Tools/Audio/GenerateGameSounds.py`.

Phase 4.2: the ladder's climb (`Soldier_Climb.glb`: `Climb_Loop` and `Climb_Top`) is our own on the animation library's
rig, carrying its mannequin, made by `Tools/CharacterPoses/make_climb.py`, CC0; the ladder's model is the level builder's
(`Tools/LevelBuilder/build_level.py`). The lift's motor and brake (`Lift_Motor.wav`, `Lift_Start.wav`, `Lift_Stop.wav`) and the climb's swoosh (`Ladder_Step_*.wav`) are synthesized by
`Tools/Audio/GenerateGameSounds.py`.
