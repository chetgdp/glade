# SOMA77 player body: working notes

Step 1: the SOMA xlo mesh bound to all 77 joints of Kimodo's SOMASkeleton77, skinned on the GPU,
drawn as the player's body in T-pose or playing one Kimodo clip. Visual only. Not committed.

## Files
- `bake_soma77.py` writes `src/soma77_data.h`. Run from `baseform/`:
  `uv run --no-project --python 3.12 --with numpy --with usd-core --with torch python bake_soma77.py [soma_dir] [kimodo_repo] [clip.npz]`
  Defaults: `~/sequences/soma`, `/tmp/km`, `~/sequences/soma/kimodo/dance1.npz`.
- `src/player_rig.c`: pose (FK over the 77 joints) and the draw call. `src/shaders/skin.vs`, `skin.fs`.
- `src/main.c`: the draw hook in `draw_scene`, keys, URL parameters, debug camera. `src/game.h`: two prototypes.
  `build.sh`: `src/player_rig.c` added to the emcc line. `sim_build.sh` is untouched (the sim does not link the rig).

## Controls
- `F` cycles the body: T-pose (default), clip, hidden. `?rig=1`, `?rig=2`, `?rig=0`.
- `E` cycles the debug camera: first person (default), 3.2 m behind the body, 3.2 m in front looking
  back. `?cam3=1`, `?cam3=2`. `?top=1` overrides it. Movement and aim are unchanged in every view.

## Joint list and binding
- Joint names, order and parents: `SOMASkeleton77.bone_order_names_with_parents` in
  `kimodo/skeleton/definitions.py`, read as text by the bake. The header's second line lists index:name.
- Mesh and weights: `c_skin_xlo` in `SOMA_template_rig.usda` (SOMA-X): 612 vertices, 690 polygons
  fan-triangulated to 1220 triangles, bind (A) pose, cm, converted to metres.
- The template rig has 110 joints = `Root` + the 77 + 32 twist joints. Mapping source -> 77:
  - 77 joints map by name, one to one. Every finger joint keeps its own index and weights; no finger is folded.
  - 32 twist joints (`{Left,Right}{Arm,ForeArm,Leg,Shin}Twist1-4`) fold into the limb joint they hang
    from (`LeftArmTwist2` -> `LeftArm`). Kimodo's own 77-joint skin has no twist joints either.
  - `Root` folds into `Hips`.
- Weights: up to 10 influences per vertex in the source; the top 4 are kept and renormalised. 66 of
  612 vertices had more than 4 after folding; the largest weight dropped is 4.6 %.
- Joints with no vertex weight in xlo: `HeadEnd`, `LeftEye`, `RightEye`, `LeftToeEnd`, `RightToeEnd`.
- Bind matrices: `bind_rig_transform` from Kimodo's `assets/skeletons/somaskel77/skin_standard.npz`.
  Kimodo rotations are relative to its standard T-pose (every joint frame equals the world frame
  there) and this matrix is each joint's A-pose bind transform in that convention, so
  `skin(j) = [G(j) | P(j)] * inverse(bind(j))`, as in `kimodo/viz/soma_skin.py`. Identity local
  rotations give the T-pose; no A-to-T conversion of the mesh is baked.
- Check in the bake: bind joint positions of the USD rig and Kimodo's differ by at most 4.4 mm
  (asserted under 5 mm). FK of the baked clip against Kimodo's `posed_joints`: 0.07 mm max
  (asserted under 2 mm).
- T-pose joint offsets: `somaskel77/joints.p`. T-pose result: 1.76 m tall, 1.83 m fingertip span,
  wrists at 1.43 m.

## Clip
- `dance1.npz` (Kimodo, 150 frames, 30 fps, 5 s): `local_rot_mats` and `root_positions`.
- 30 joints move; 47 never change (all finger joints except `ThumbEnd` and `MiddleEnd`, plus
  `HeadEnd` and the toe ends) and are stored once. The bake finds this by comparing frames, so a clip
  with finger motion would store those joints per frame without a format change.
- Rotations: quaternion x, y, z as int16 (w >= 0, rebuilt at run time). Root track: floats, with
  frame 0's x and z removed so the clip starts over the feet.
- Playback holds each 30 fps frame (no blending), timed by `GetTime()`.

## Bone limit
- The raylib at `~/TPP/raylib` reports itself as 6.5-dev (`RAYLIB_VERSION`), commit 985ac29.
- It has no `MAX_MESH_BONES`. Its limits: bone indices are `unsigned char` (256 bones), the CPU
  skinning path caps at 256, and the GPU path uploads `boneMatrices` as `mat4` with
  `rlSetUniformMatrices(loc, model.boneMatrices, boneCount)` from `DrawModelEx`. The array size is
  whatever the shader declares; raylib's example shader declares 64 (glsl100).
- The binding limit is WebGL2's `MAX_VERTEX_UNIFORM_VECTORS`: the spec guarantees 256. 77 `mat4`
  need 308, over the guarantee. Headless Chromium on this Mac (ANGLE Metal, Apple M5 Pro) reports
  1024, so `mat4[77]` would link here but is not guaranteed elsewhere (phones often report 256).
- Fix used: the shader takes each joint as three `vec4` rows of a 3x4 matrix, `uniform vec4 u_bone[231]`,
  set with one `SetShaderValueV`. With `mvp` the vertex shader uses 235 vectors, under 256. No raylib change. raylib's `Mesh.boneIndices` / `boneWeights` upload and `DrawMesh` are
  used as they are; `Model`, `boneMatrices` and raylib's animation code are not used.
- Room left: 21 vectors, 7 joints. More joints in one draw need a uniform block
  (`MAX_UNIFORM_BLOCK_SIZE` is at least 16384 bytes: 341 joints at 48 bytes each) or a float texture. The Sky block already uses raw GL uniform buffers in draw.c.

## Sizes
- `src/soma77_data.h`: 141,356 bytes of text (`celery_data.h`: 291,039).
- Data in the binary: 60,893 bytes. Mesh 26,904 (positions 7,344, joint indices 2,448, weights 9,792,
  triangle indices 7,320); skeleton 4,697 (parents, offsets, inverse binds); clip 29,292 (rotations
  27,000, root 1,800, static pose 462, joint list 30).
- `scene.wasm.js`: 513,104 -> 600,444 bytes (+87,340; the wasm is base64 inside it).
  `baseform.html`: 515,662 -> 603,002 bytes (+17 %). The clip is about half of the increase.

## Cost
- Per frame: 154 3x4 multiplies on the CPU, one 231-vec4 uniform upload, one draw call of 1220 triangles.
- Scene 5, headless Chromium on the Mac GPU, 960x540, uncapped (`?scene=5&novsync`), frames counted
  over 2.5 s windows, pages run one after another. Baseline before the change: 172-176.
  - Body hidden (`rig=0`): 174-177, 170-172, 174-176 fps (three runs).
  - T-pose (`rig=1`): 171-174, 172-175 fps. Clip (`rig=2`): 171-175 fps.
  - With `&spawn=1&hud=0`: hidden 144-151, T-pose 146-150, clip 145-149 fps.
  - The difference between hidden and drawn is inside the run-to-run spread (about 3 %).
- GPU timer average per frame, same runs: 2.1-2.3 ms hidden and drawn.

## Gaps
- Fingers are static. The T-pose shows them straight; the clip holds Kimodo's fixed relaxed-hand
  pose. Every finger joint is bound and posable, so hand-keyed finger rotations only need data.
- The clip is not a loop: it jumps when it wraps. It also travels (root track kept), so in first
  person the body leaves the camera while it plays.
- First person: the camera sits at `eye_h` 1.7 m on the body's axis, inside the head (the mesh's eye
  joints are at about 1.66 m). Back-face culling hides the head; looking down shows the torso and
  arms. Nothing ties the head or arms to the view pitch, crouch height or the knife.
- The body is drawn in the screen pass only. Shadow rays trace its triangles (see "Shadows"
  below); bounce and reflection rays (`closest_hit`) still see the capsule ("pill").
- Shading is a flat half-Lambert of the key light direction with a fixed colour, in display space.
  It ignores the key light's intensity and colour, the fog and the exposure, so the body does not
  darken at night.
- TAA has no motion vectors for the body (same as the enemy), so a fast clip can ghost under `X`.
- No textures or UVs: `cj_bake.npz` has a UV layout for this mesh (913 split vertices); unused here.
- The bake depends on `/tmp/km` (a Kimodo checkout in a temporary directory) and on torch to read
  `joints.p`. If `/tmp/km` is cleared, clone Kimodo again or pass its path as the second argument.
- License of Kimodo's `skin_standard.npz` (the bind matrices come from it) is not checked.
- No automated test in the repo for the rig. The bake asserts the two numeric checks above each run.

## Shadows (step 2)
The skinned mesh casts the shadow, for the sun, the moon and the lamps (every `occludedT` caller:
`lit.fs`, `ris_gen.fs`, `vgi_accum.fs`). Not committed.

### How
- CPU skinning per frame in `player_rig_pose` (612 vertices, the same joint matrices the vertex
  shader gets), written as 1220 triangles into rows that `bvh_upload` now reserves at the end of
  the world's node and triangle textures (`BODY_NODE_ROWS` 2, `BODY_TRI_ROWS` 1 in `scene.h`).
- A second tree over those triangles: built once at start over the bind pose with the existing
  `bvh_build`, boxes refitted each frame, topology kept. `trace.fs` walks it with the same loop as
  the world (`walkAny(entry, ...)`), after one box test against the whole body.
- No new uniforms. The first reserved node texel holds the body's box and its root entry;
  `trace.fs` finds it from `textureSize(u_nodes)`. Root entry 0 = no body: the capsule casts the
  shadow instead (body hidden with `F` / `?rig=0`, or `?bodytrace=0`, an A/B switch).
- A pose identical to the last uploaded one uploads nothing (standing still in T-pose). Otherwise
  two `texSubImage2D` calls per frame: 4096x1 and 4096x2 RGBA32F, 192 KB.
- `load_scene_preset` calls `player_rig_reset` after `bvh_upload`, since the new textures start empty.
- GPU skinning was not tried: the tree needs the skinned positions on the CPU for the refit anyway.

### Acne and self-shadowing
- The body is not shaded by traced light (flat half-Lambert in `skin.fs`), so no ray starts on it
  and it cannot self-shadow or show acne. Rays start on world surfaces, offset as before.
- Checked in crops of third-person frames at noon and at low sun: the ground shadow joins the
  feet, edges carry only the existing sun-disk dither, no speckle on the ground.

### Measured (headless Chromium, Mac GPU, ANGLE Metal, Apple M5 Pro, 960x540, `?scene=5&novsync`, 2.5 s windows)
- Before (4726542): 171-175 fps standing; 172-182 walking; `&spawn=1&hud=0` 146-148.
- After: 173-176 standing; 170-181 walking (pose uploads every frame); clip (`rig=2`) 171-174;
  body hidden 174-176; `&spawn=1&hud=0` 148-151.
- At noon with the shadow on screen, third person, interleaved before/after pages: standing
  172-174 before, 171-175 after; strafing 172-182 before, 171-182 after. No difference outside the spread.
- Time from navigation to the first frame: 0.34-0.37 s before, 0.36-0.38 s after (warm browser
  shader cache; a cold compile was not measured).
- `baseform.html`: 603,002 -> 608,707 bytes.

### Proof stills
- `recordings/soma77_shadow_on.png` / `soma77_shadow_off.png`: default scene, `?hud=0&cam3=2`,
  start hour 17.5 (low sun), same camera, same wait; off adds `&bodytrace=0` (capsule shadow).
- Pixels differing by more than 12/255 in any channel, ground region x 440-660, y 250-390
  (30,800 px): 3,594 on vs off. Controls: on vs a second on run 0, off vs off 2.
- Recordings: `soma77_shadow_sun.mp4` (default scene, low sun, idle then walking),
  `soma77_shadow_walk.mp4` (scene 5, scrubbed to about noon), `soma77_shadow_zombie.mp4` (`spawn=1`).

### Gaps
- The body receives no shadow: it stays lit inside a cliff's or a wall's shade (visible in
  `soma77_shadow_walk.mp4` near the cliff). That needs traced lighting in `skin.fs`, and then ray
  offsets against its own triangles.
- Bounce and reflection rays still hit the capsule, so a mirror shows a capsule that casts a
  person's shadow, and the soft bounce darkening at the feet is capsule shaped.
- Scene 5's spawn is in terrain shade at the start hour (17.5): the body's shadow only shows there
  after scrubbing the time (`,`).
- First person: the shadow is the full T-pose body, arms out.
- The tree's shape comes from the bind pose. The clip did not show a cost; a pose that folds the
  body far from it (a crouch ball) would loosen the boxes. Not measured.
- No automated test. Checked by screenshots: scene switch (5 -> 1), `F` through clip, hidden and
  back, and a night shadow in scene 3 after `L` (moon or lamp was not told apart).
- Recorded with scripts in `/tmp/s77` (key presses during recording); `record_gameplay.py` is unchanged.
