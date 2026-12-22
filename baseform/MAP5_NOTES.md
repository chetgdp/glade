# Scene 5, the island map: working notes

Step 1: heightfield terrain over 512 x 512 m with player collision, the coast, the river and the sea.
Step 2 (last section, "Biomes"): region mask, all 13 biomes, trees, minimap by region. Step 2 replaces
the step 1 layout, spawn and "Known gaps" entries about missing trees, mesas, waterfall and volcano.

## Layout (step 1; superseded by "Biomes" below)
- Preset 5 (`DEFAULT_SCENE_PRESETS[4]`, `SCENE_MAP`), selected with the `5` key or `?scene=5`.
- 512 x 512 m, 4 m facets: 128 x 128 cells, two triangles each, plus one water quad. 32770 triangles.
  `DEFAULT_MAP` holds the numbers; `map_height()` in generate.c is the whole surface.
- Plan axes are the other scenes': +x east, -z north, sea level y = 0.
  - West: low rolling hills, 7-22 m, from value-noise fbm.
  - East: desert plateau, 26 m at x = 90 rising to 35 m near the coast.
  - River between them at x = 64, meandering +-21 m with z: a 20 m channel at -1.5 m, a 24 m west
    bank up to the meadow and a 44 m east bank up to the plateau (the desert's canyon wall). It heads
    at the foot of the massif (z about -110) and runs to a mouth on the south coast.
  - Lake in the western hills at (-138, 34), radius ~48 m, bed -3 m.
  - North massif: a ridge at z = -178 +- 20 m, up to 133 m; snow line 78 m.
  - South ridge: 58 m nominal, opened around the river's line. Most of it lies past the coast, so it
    only lifts the southern shore a little.
  - Coast: an ellipse at 0.78 of the half-extent with noise on its edge. Land eases down to a 1 m
    beach over the last 26 m, then falls to a -9 m bed over 36 m. The massif and the desert's east
    edge still meet the beach as cliffs. Four small islands in the open sea.
  - Meadow: flat at 7 m within 24 m of the origin, blended into the hills out to 80 m.
- Water: the sea, the river and the lake are one 2048 m quad at y = -0.02 (`MAT_WATER`), so every
  shoreline is a contour of the same height function.
- Per-facet materials through the existing per-face system (`material_faces`): `MAT_GRASS` (green
  west, darker in the low south-west), `MAT_SAND` (below 1.6 m, and the desert east of the river),
  `MAT_ROCK` (facet normal y below 0.80, about 37 degrees), `MAT_SNOW` (above 78 m). Each facet's
  colour is jittered +-9 a channel from a hash of its cell.
- Spawn (`DEFAULT_MAP.spawn_*`): (40, -10) on the lip of the river's west bank, yaw 0.75 (north-east),
  pitch 0. The first frame holds the green bank, the river, the canyon wall, the desert rim and the
  massif.

## Collision
The heightfield is the collision floor, sampled from the same triangles that are drawn:
- generate.c writes the corner heights into `World.terrain` and draws each cell as (a, c, b) over
  u + v <= 1 and (d, b, c) over the rest. collision.c `terrain_sample()` evaluates those two planes.
- `resolve_body()` -> `terrain_resolve()`: a walkable facet (n.y > `COLL_GROUND`, 0.7) carries the
  body up and clips its velocity; a steeper facet pushes it downhill in the plan only, so a held
  forward key cannot climb a cliff. A body still under the surface after two such pushes (a notch
  between steep facets) is lifted onto the surface and grounded.
- `ground_probe()` reports the facet's normal (uphill speed loss, slide gravity). The y = 0 floor
  is ground only where the terrain is not above it.
- `body_free()` rejects a target that is inside the ground.
- The test is one point (the feet) against the surface, not the capsule. It cannot tunnel, because
  anything below the surface is inside.
- No movement constant or rule was changed. The y = 0 floor clamp is kept, so the body stands on
  the water plane where the ground is below sea level.
- URL flags in main.c: `?scene=N` picks the preset at startup; `?pos=1` publishes the feet to
  `window.__pos` for headless checks.

## Review of the previous patch (/tmp/map5_step1_deepseek.patch)
The tree held a complete, built step 1, not a half-wired one. Kept unchanged: the `Terrain` struct
and its lifetime in `generate_world`, `terrain_sample`, `terrain_height`, `body_free`, `MapSpec` /
`DEFAULT_MAP`, the noise and height function structure, the four materials, the facet colouring,
`map_ground`, preset 5, `?scene=N`, the HUD text.

Changed:
- `terrain_resolve` pushed the body the wrong way on steep facets (`-=` the normal: uphill, deeper
  into the slope). Now pushes downhill, uses the unit plan normal for the velocity clip, and has
  the notch fallback described above.
- `ground_probe` snapped the feet to y = 0 under a steep shore whose surface is above 0. Measured
  before the fix: body up to 0.20 m under the terrain. Fixed by the buried-floor rule above.
- The river was carved before the ridges were added, so it was buried at both ends and never reached
  the sea. Now carved after them, with a head at the massif and a gap in the south ridge.
- The coast was a single 36 m fall from land height to the bed: almost all cliff, no beach. Added
  the beach step.
- Facet colour jitter used `& 19u` (eight values in two clumps) where `% 19u` was meant.
- `?pos=1` made four `EM_ASM` calls and one array a frame; now one call.
- Spawn moved from the meadow centre (river and coast out of frame) to the river bank; spawn
  position and yaw moved into `DEFAULT_MAP`.

## Measured (2026-12-19)
- Build: `nix develop ..#baseform -c ./build.sh` (from baseform/) passes. baseform.html 492162 bytes.
- Headless Chromium, renderer "ANGLE (Apple, ANGLE Metal Renderer: Apple M5 Pro)", 960x540, scene 5
  at the spawn, default settings (BVH shadows, bounce on, vgi off, path off):
  - vsync: 60.0 fps, avg 16.66 ms, 1% low 51 fps, GPU 6.9 ms.
  - `?novsync=1`: 182 fps, avg 5.50 ms, 1% low 139 fps, GPU 3.8 ms.
  - 32770 tris, 32769 faces, BVH 33365 nodes, depth 18, BVH build 43 ms at load, 3 draws.
- Scenes 1-4 load in the same browser with no page or console errors.
- Scenes 1-4 simulation unchanged: `sim_bench --preset N --ticks 2000 --hash` output for N = 1..4 is
  byte-identical between this tree and d9bb15d (native, variant B).
- `sim_bench --preset 5`: median 0.055 us_per_tick as printed, against 1.08 on preset 2 (no convex
  solids here, one heightfield sample per body test).
- Terrain collision test (throwaway, /tmp/map5_terrain_test.c, native): 400 bodies started at random
  points over the map (48 on steep facets, a third dropped from 30 m), 1500 ticks each of forward
  with jump, crouch-slide or strafe. Worst depth under the heightfield 0.0000 m, no body under y = 0,
  no NaN. Scenes 1-4 report no terrain.
- In the page (`?pos=1`), W held from the spawn for 10 s: feet 9.73 m at the spawn, down the bank
  to 0 across the river (x 63-69), then 2-6.7 m on the east bank where the canyon wall stops it at
  x about 75.

## Recording
- `uv run --with playwright python record_gameplay.py "http://127.0.0.1:8095/baseform.html?scene=5&hud=0" recordings/map5.mp4`
  (record_gameplay.py itself is unchanged; it aborts on a software renderer). 14 s, 960x540, 25 fps,
  Metal renderer. Static view from the spawn.
- `recordings/map5_walk.mp4`: the same page with the HUD on, W held and a Ctrl slide: down the bank,
  across the river, up to the canyon wall.

## Known gaps (step 1)
- No trees, mesa detail, waterfall or volcano: later steps.
- The water is one opaque plane at y = 0: no swimming, waves or foam; the body walks on it. Lake
  and river surfaces are at sea level, so the lake is a sea-level basin, not a raised one.
- Past the map's edge (|x| or |z| > 256) there is no heightfield; the body walks on the water plane.
- Collision is feet-point only: the capsule's side and the camera can come within a body radius of
  a cliff face and clip it visually.
- `wall_probe()` and `segment_hit()` ignore the heightfield: no wall jumps on cliffs, and the thrown
  knife passes through the ground. Mantling only finds box ledges.
- Enemies (Q) settle with their own rule and were not checked on terrain.
- The massif below the snow line is nearly all `MAT_ROCK`, and the hazy evening light flattens it.
  No per-biome blending between facets; colour changes at facet edges.
- The south ridge is mostly offshore and adds little; the snow on the massif is height only.
- All 32770 triangles go into one BVH and three draws with no LOD or culling; the 43 ms BVH build
  runs on every switch to scene 5.
- The collision test is a /tmp throwaway, not part of the repository's test set.
- The held-knife placeholder (the green tetrahedron) is pre-existing.

## Minimap (2026-12-19)
- `build_minimap()` in draw.c, called from `init_world_meshes()` on every scene load: a 256 x 256 RGBA8
  texture (`Gpu.minimap`) of the heightfield from above, north up, one texel per 2 m. Scenes 1-4 have
  no heightfield, so the texture is unloaded and nothing is drawn there.
  - Land: the colour of the facet under the texel (`world.tris[...].col`: grass, sand/desert, rock,
    snow), with a north-west hillshade from the facet's slope.
  - Below sea level: water, light where shallow and dark where deep, so the river (-1.5 m) and the
    lake (-3 m) read apart from the sea (-9 m bed).
- `draw_minimap()`, first thing in `draw_hud()`: bottom-right corner, a third of the window height
  (180 px at 540), one textured quad. The frame and the red player arrow (position from the feet,
  tip along the yaw, clamped to the map's edge) are untextured shapes drawn straight after it. It
  follows the HUD: hidden by Z and by `?hud=0`.
- Nothing is rebuilt per frame. The texture is 256 KB of GPU memory; the build is 65536 texels of
  arithmetic at load and a temporary 256 KB heap block.
- Measured, headless Chromium, ANGLE Metal on the M5 Pro, 960x540, `?scene=5&novsync=1` at the spawn:
  173 and 177 fps in two runs with the HUD on (avg 5.77 / 5.65 ms, GPU 3.82 / 3.84 ms); 178 fps with
  `?hud=0` (5.60 ms, GPU 3.81 ms). Step 1 measured 182 fps, GPU 3.8 ms. The HUD-off run draws no
  minimap and is also under 182, so run-to-run spread is at least 4 fps; the minimap's cost is not
  separable from it in these runs.
- Build: `nix develop ..#baseform -c ./build.sh` passes. baseform.html 495425 bytes (was 492162).
- Not checked: no recording or frame was reviewed (skipped on request), so placement, the arrow's
  winding and the colours are unverified on screen. No page errors on load.

## Biomes (step 2, 2026-12-19)
Files: src/generate.c (map_site, map_facet_color, map_water, map_tree, map_trees, map_ground),
src/scene.h (MapSpec, enum Biome, Terrain.biome), src/default.h (DEFAULT_MAP, preset 5 budget,
six materials), src/draw.c (build_minimap), src/main.c (`?top=1`), src/shaders/lit.fs (`u_fog_off`).

### Region mask
- `Terrain.biome`: 512 x 512 bytes, one texel per metre, north row first, values `enum Biome`
  (the 13 biomes plus desert floor, beach, lava). Built in `map_ground()` by `map_site()`, the one
  function that returns both the height and the owning biome, so mask and relief cannot disagree.
  Freed with the heights on every scene load. No image file.
- Used by: facet colour/material (mask under each facet's centroid), tree placement, minimap.

### Where each biome is (+x east, -z north; pixel = position in recordings/map5_top.png, 960x540)
| biome | world x, z | in the top view |
|---|---|---|
| snow mountains | crest z -138 +-12, x -110..50, to 117 m, snow above 66 m | white/grey slab, top centre-left (300-520, 45-170) |
| volcano | (92, -100), r 66, rim ~52 m over the desert, crater + 2 lava flows | dark cone with orange lava, (510-650, 110-230) |
| forest | west, north of z -30, mostly on the 30 m shelf north of z -52 | dark conifers, (280-460, 150-240) |
| waterfall | stream x -120, z -112..-52; 30 m sheet at the cliff z -52 into the lake | blue strip and pale sheet, (345, 150-220) |
| lake | (-120, -6), water radius ~36 m | blue disc, (355, 265) |
| hills | west, z -30..62, 6-26 m, spawn meadow at (-30, 10) | light green, (280-470, 230-330) |
| jungle | west, south of z 62 | bright broadleaf canopy, (280-490, 330-470) |
| river | x 16 +-21, from the massif foot (z -128) to the south coast | dark blue line down the centre, (470-520, 180-480) |
| mesas | 5, between (82, 6) and (168, -46), tops 40-58 m | orange flat tops, (560-690, 200-290) |
| canyon | z 56 +-20, from the river east to the coast, floor 2.5 m, 16 m wide | banded cut running east, (540-660, 300-360) |
| dunes | east, south of z 105, crests 22 m apart, 6.5 m high | pale striped sand, (530-650, 370-470) |
| sea | everything past the coast ellipse (0.80 of the half extent) | surrounding blue |
| islands | 4, in the map's corners, with trees | (255, 110), (680, 55), (700, 425), (275, 480) |

### Relief
- Forest shelf at 30 m; its south cliff is exactly one 4 m cell deep in plan (z -52..-48).
- Stream channel 1.5 m under the shelf; plunge pool joined to the lake's north shore.
- Mesas: fixed top heights, walls 0.22 of the radius wide. Canyon and mesa walls show strata
  (two sandstone tones alternating every 3.5 m of height).
- Volcano: concave cone (t^1.5), crater 12 m deep. Lava facets use MAT_LAVA (emit 1.0); they add no
  lights to the light grid.
- Water: sea, river, lake are still the one plane at y = -0.02. Added quads: stream surface at
  29.3 m, fall sheet (MAT_FOAM) from the lip to 5 m out, foam patch at y = 0.25.
- Materials added: MAT_JUNGLE, MAT_PINE, MAT_SANDSTONE, MAT_ASH, MAT_LAVA, MAT_FOAM. No textures.

### Trees
- 1123 trees, 11 triangles each (3-sided trunk spike + 8 canopy triangles), emitted through the
  existing `tri()` path into the world mesh and the BVH: no new draw call, shader or instancing
  path, and they cast traced shadows. Conifers in the forest, broadleaf in the jungle and on the
  islands, 3 % scatter in the hills. Jittered 4.5 m grid, positions from a hash (same every load).
- No collision: the body and the camera pass through trunks and canopies.

### Minimap
- Land: facet colour (set from the mask) with hillshade; forest x0.72 and jungle x0.80 for canopy.
  Water from the mask: river, lake and waterfall each a fixed colour, sea by depth.
- recordings/map5_minimap.png: spawn view, HUD on, minimap bottom right.

### `?top=1`
- Debug view: camera straight above the map centre, north up, fog off (`u_fog_off` = 1 on the lit
  programs; unset it is 0 and the fog expression is unchanged). Used for recordings/map5_top.png:
  `uv run --with playwright python /tmp/m5shot.py "scene=5&hud=0&top=1|recordings/map5_top.png|6000"`
  (/tmp/m5shot.py is a throwaway: goto, wait, page.screenshot).

### Measured
- Build passes: `nix develop ..#baseform -c ./build.sh`. baseform.html 503663 bytes (was 495425).
- 45129 triangles, 45125 faces (was 32770): 32768 terrain, 8 water, 12353 trees. Budget
  52000, MAX_TRIANGLES 60000. BVH 49149 nodes, depth 20, build 65 ms at load (was 43 ms).
- Uncapped fps, headless Chromium, ANGLE Metal, 960x540, `?scene=5&novsync=1`, HUD and minimap on,
  at the new spawn: 175.6 and 171.7 fps (avg 5.69 / 5.83 ms, GPU 3.33 / 3.37 ms, 1 % low 147).
  Baseline 173-177. The spawn view differs from the baseline's (new spawn), so the comparison is
  between two different frames.
- Generation (native -O2, M5 Pro): 46 ms for scene 5, most of it the 262144 mask texels. Not
  measured in wasm. It runs only on a switch to scene 5; the default scene is unaffected.
- Scenes 1-4: `sim_bench --preset N --ticks 2000 --hash` byte-identical to 30ceff1 for N = 1..4.
  Screenshots of scenes 1-4 before/after: mean absolute difference <= 0.02 of 255 per channel.
  No page or console errors on scenes 1-5.
- Walk test (throwaway /tmp/map5_test.c, native): 600 bodies (8 coast-to-coast crossings of 6000
  ticks, 592 random starts of 1500 ticks with jumps, slides, strafes, a third dropped from 30 m).
  Worst depth under the heightfield 0.0000 m, none under y = 0, no NaN.

### Cliffs and clipping
- Unwalkable share (n.y < 0.7) per biome: snow 89 %, volcano 54 %, lava 66 %, mesa 49 %, canyon
  37 %, desert 27 % (river bank, mesa feet, canyon rim), waterfall 18 %, forest 17 % (the cliff),
  island 15 %, others under 6 %. Whole map 14 %.
- The massif cannot be crossed on foot; the mesa tops and the crater cannot be reached. The forest
  shelf is reached by its east ramp (x -92..-52).
- Collision is still one point at the feet. Body and camera clip the wall within a body radius at:
  the forest cliff (z -52..-48, 30 m, near vertical), mesa walls, canyon walls, the massif's faces,
  the volcano's upper cone. A body pressed straight into a canyon bend creeps along it (0.1 m/s)
  until the wall turns.
- The fall sheet, stream, foam and trees have no collision; under the stream surface the camera
  is above water (bed 28.5 m, surface 29.3 m, eye 1.7 m).

### Risks / not done
- Distance fog (0.82 at range, e-fold 118 m) is unchanged, so from the ground a biome more than
  ~200 m away is mostly horizon colour. Changing it is a shader change that touches scenes 1-4.
- Waterfall, canyon, dunes and mesas were checked in the top view and the mask only, not from the
  ground. There is no teleport flag.
- The massif is one ridge; from above it reads as a slab rather than separate peaks.
- Water is one opaque plane: the lake is at sea level and the waterfall's pool is part of it.
- The 4 m grid limits features: the canyon floor is 4 cells, the stream 2, lava flows 2.
- Trees raise the BVH by 12 k triangles; fps at the spawn is within the baseline range, but a view
  across the jungle or forest was not measured.
- `u_fog_off` adds one uniform and one multiply to lit.fs for every scene.
- recordings/map5.mp4 and map5_walk.mp4 show the step 1 map.
