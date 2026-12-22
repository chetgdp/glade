## Walk
Ground movement clip for the SOMA77 player body, on top of the jump setup (ff5661b; see
`SOMA77_NOTES.md`, "Animation, phase 1: jump"). Not committed.

### What
- Clip `WALK` (21 frames, a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_WALK` and `SOMA77_WALK_STRIDE` (3.2445 m per cycle). Clips now: DANCE 150, STAND 1,
  JUMP 29, WALK 21 (201 frames).
- Source: Kimodo, `~/sequences/soma/kimodo/anim/raw/sprint_s2/sprint_s2_00.npz` ("A person sprints
  forward at full speed.", seed 2, sample 0, 4 s, no post-processing). Loop cut with
  `anim/clip_tool.py loop` (frames 84-104, 8-frame tail fade, turned onto +Z, travel removed from
  the root and stored as `stride`) into `anim/walk.npz`. The file from the killed run (sprint_s2_01)
  is kept at `/tmp/s77/walk_prev_sprint_s2_01.npz`.
- Picked out of the 8 walk/sprint takes by stance slide of the cut loop at constant speed (foot or
  toe joint within 3 cm of its lowest height): 5.3 cm (left) and 5.4 cm (right) per stance, at most
  2.5 cm per clip frame. The killed run's pick had 14.0 cm on the left foot.
- The game moves at 8.5 m/s (`move_speed` 6.7 + `sprint_speed` 1.8); Kimodo's fastest take runs
  4.6 m/s. A walking-pace clip would need about 6 cycles per second to hold the feet, so the clip
  is a run.
- State machine (`live_pose` in `player_rig.c`): new state walk between ground and air. Entered on
  the ground above 0.5 m/s, left under 0.3 m/s. The cycle's phase advances by ground distance /
  stride, so the feet follow the speed (acceleration and stops included). Same 0.1 s cross-fade
  as the other states.
- The body turns toward its motion (14 1/s), so strafing runs sideways with the feet along the
  travel. Moving backward the body keeps facing the view and the cycle runs in reverse. Standing
  turns back to the view; in the air the facing is held.
- A landing with ground speed goes to walk through the fade instead of the 0.4 s standing recovery
  (which would slide). A standing landing is unchanged.
- `RigMove` gains `vf`, `vr` (velocity along the view's yaw and to its right), filled in `main.c`.
- Debug camera: `?cam3=3` / fourth `E` step = from the body's right side.
- `record_gameplay.py [url] [out.mp4] [key script]`: optional third argument (`+k` down, `-k` up,
  `N` ms wait, `shot:PATH`); without it the behaviour is as before. Run with
  `uv run --no-project --with playwright python record_gameplay.py ...`.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, no new warnings. `baseform.html` 619,097 ->
  625,923 bytes (+1.1 %); `scene.wasm.js` 616,539 -> 623,365. New data: 21 frames * 192 bytes = 4,032.
- Per frame while walking: the same pose cost as a jump frame (one clip sample of 2 frames, 30 mixes).
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  2.5 s windows, four per page (baseline 170-181): standing 176-177; walking (W held) 173-177;
  walking with `cam3=3` 170-182; body hidden 173-175.
- Bake checks: FK against `posed_joints` 0.07 mm, as before.

### Proof
- `recordings/anim_walk.mp4` (default scene, `?hud=0&cam3=3`, 17 s): forward, stop, backward,
  strafe right, strafe left, then forward with two jumps. `recordings/anim_walk.png`: mid-stride.
  Script: `"600 +w 1400 shot:recordings/anim_walk.png 1400 -w 900 +s 1500 -s 900 +d 1500 -d 900 +a 1500 -a 900 +w 1000 +Space 80 -Space 1300 +Space 80 -Space 1200 -w 1200"`.

### Gaps
- Foot slide was measured on the clip (above), not in the game: the recording camera follows the
  body over a ground without texture, so frames were checked by eye only.
- Cadence at full speed is 2.6 cycles/s (5.2 steps/s), 1.8 times the take's own rate; a sprinter
  reaches about 4.5 steps/s. A longer stride needs a faster source take than Kimodo gave.
- One clip for every ground speed: crouch speed (4.8 m/s) plays the same run, slower.
- Backward is the forward cycle reversed, not a back-pedal clip.
- The phase uses horizontal speed: on a slope the feet cover more ground than the phase counts,
  and the feet are not fitted to the slope (they sink or float by the clip's flat ground).
- The speed comes from `player.vel`, read at the tick rate; pushing into a wall was not checked.
- Ground idle is still the single STAND frame; the walk fades into it over 0.1 s.
- Crouch, slide and dash show the walk or stand pose (those states are not read).
- First person: arms and knees of the run may enter the view. Not checked.
- No automated test: the rig links only into the web build.

## Uphill
Climb clip for steep uphill ground, where the game's slope slow-down acts (`update.c`: uphill
wish speed falls from 35 degrees to 0 at 45.6). On top of the walk setup (b5f80fa). Not committed.

### What
- Clip `UPHILL` (24 frames, a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_UPHILL` and `SOMA77_UPHILL_STRIDE` (0.71346 m of ground per cycle). Clips now:
  DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24 (225 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/uprun_s2/uprun_s2_00.npz`
  (seed 2, sample 0, 4 s). Nothing new was generated: box refused the ssh key from this session.
  The take climbs for real: 0.53 m up per 0.71 m forward, 36.4 degrees, 0.89 m/s, short stair-like steps.
- Cut: `anim/clip_tool.py loop --a 73 --b 97 --climb` (rise and travel taken out of the root; the
  feet keep the take's incline through the origin), then the frames rotated by 15 so that a phase
  shows the same foot ahead as in WALK (left minus right foot, first harmonic: -0.154 against
  -0.172 of a cycle). Written to `anim/uphill.npz`. The file a killed run had left there is kept at
  `/tmp/s77/uphill_prev_killed_run.npz`: it was cut from an `uphill_s*` take, and those four takes
  walk on flat ground with high steps (0.0 to 0.05 m rise per cycle).
- Picked from the 8 `uprun`/`upstairs` takes (the 4 `climb` takes step 0.4 m per cycle or slide
  18 cm): longest stride at an incline inside the slow-down band, and the smallest seam (4.2 cm
  step at the loop point, 13.8 cm the largest step inside). Stance slide at constant speed (joint
  within 3 cm of the incline): 5.3 cm left, 3.8 cm right, at most 2.4 cm per clip frame.
- State machine (`live_pose`): new state uphill beside walk. Entered while moving forward when the
  motion's rise over run is above 0.70 (35 degrees, where the slow-down starts) and the ground
  speed under 1.9 m/s; left under 0.58 (30 degrees) or over 2.3 m/s. Phase advances by ground
  distance / stride, as the walk does, and is shared with it; facing as in walk; 0.1 s cross-fade.
- The speed gate: the clip's stride is 0.71 m against the run's 3.24 m. 1.9 m/s is where the climb
  steps at the run's own top rate (2.6 cycles/s); faster climbs keep the run cycle.
- Rise over run is read from the feet's height and the ground speed, both smoothed at 10 1/s
  (the ratio holds from the first step out of a stand). `vel.y` and `grounded` could not be used:
  on a terrain climb the game leaves the ground about every other tick (`vel.y > 0.01` without a
  contact clears `grounded`) and zeroes `vel.y` on each return. Native run of `move_tick`, 'a' held
  from the scene 5 spawn: 8 to 11 grounded ticks of 16 on the climb.
- `RigMove`, `main.c`, `game.h`, `record_gameplay.py`: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0, no new warnings (the 6
  `FENV_ACCESS` ones in `coremath` are in the b5f80fa build too). `baseform.html` 625,923 ->
  632,564 bytes (+1.1 %); `scene.wasm.js` 623,365 -> 630,006. New data: 24 frames * 192 bytes = 4,608.
- Per frame: two more smoothed values and three compares; the pose cost is the walk's.
- Where the state applies in scene 5 (native `move_tick`, 808 two-leg key paths from the spawn,
  ticks moving forward and up): at rise over run 0.8-0.9 the mean speed is 1.8 m/s and 70 % of
  ticks are under 2.3 m/s; at 0.7-0.8 the mean is 4.7 m/s and 12 % are; below 0.7 under 8 %.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  b5f80fa build and this one served side by side, two rounds:
  standing (2.5 s windows) 172-175, before 172-175; W held 171-181, before 168-181; on the climb
  in the uphill state (0.5 s windows, 1.0 m/s at rise over run 0.80-0.85) 171-176, before 171-182.
  One build, earlier run: climb 174-182, with `cam3=3` 178-181, body hidden 174-182.
- S held from the spawn drops to 151 and 111 fps in the third and fourth window; the b5f80fa
  build gives 152 and 112 there, and 113 with the body hidden. Not from this change.
- Bake check: FK against `posed_joints` 0.07 mm, as before.

### Proof
- `recordings/anim_uphill.mp4` (`?scene=5&hud=0&cam3=3`, 18.4 s): run from the spawn to the hill
  at (-83, -115); climb in the uphill state from 7.8 s (1.0 m/s, rise over run 0.84); stop on
  the slope at 8.6 s; climb again from the stand at 9.4 s; from 10.4 s the slope eases to 0.66 and
  the speed is 2.7 m/s, so the run cycle takes over; back down with S; a second ascent on a line
  that is climbed at 5.4 m/s (rise over run 0.78), which stays the run cycle.
  `recordings/anim_uphill.png`: mid-step on the first climb.
  Script: `"+w +a 5000 -a 3300 shot:recordings/anim_uphill.png 300 -w 700 +w 2600 -w 500 +s 1500 -s 400 +w 2500 -w 600"`.
  Times and speeds are from a second run of the same keys with `?pos=1` logged every 100 ms.

### Gaps
- The clip shows only under 1.9 m/s (2.3 once in it). Steep ground climbed faster than that (most
  of 35-40 degrees) keeps the run cycle, with its flat-ground feet. A climb clip with a longer
  stride would need a faster take; none of the 12 on disk has one.
- The source take's prompt is not stored with the file and was not recovered.
- The feet are fitted to 36.4 degrees only. On the 40 degree slope of the recording the rear
  foot floats and the front foot sinks by a few cm; frames were checked by eye only.
- Foot slide was measured on the clip, not in the game.
- Backward or sideways-and-back up a slope keeps the reversed walk cycle.
- A traverse across a steep slope is slowed by the game as well, but its own rise is small, so
  it shows the walk cycle at low speed.
- Rise is the feet's height change: a step up or a mantle while under 1.9 m/s can show the climb
  cycle for the time of the smoothing (about 0.1 s). A respawn is bounded to 20 m/s of rise. Not checked.
- Only the terrain of scene 5 was run. The ramps of scene 2 (collision solids) were not.
- Crouch speed on a slope uses the same gate; not checked.
- The grounded flicker on climbs is the game's (movement, not the rig); left as it is.
- No automated test: the rig links only into the web build. The key-path search and the tick
  counts came from a throwaway native program in `/tmp/s77/up` (not in the repo).

## Crouch
Crouch idle and crouch move for the game's crouch state (`move.crouching` in `update.c`). On top
of the uphill setup (9c6fee5). Not committed.

### What
- Clips `CROUCH` (36 frames, a loop) and `CROUCH_IDLE` (1 frame) added to `CLIPS` in
  `bake_soma77.py`; header adds `SOMA77_CLIP_CROUCH`, `SOMA77_CLIP_CROUCH_IDLE` and
  `SOMA77_CROUCH_STRIDE` (1.3724 m per cycle). Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21,
  UPHILL 24, CROUCH 36, CROUCH_IDLE 1 (262 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/crouch_s2/crouch_s2_00.npz`
  (seed 2, sample 0, 5 s). Nothing new was generated and nothing was hand-keyed. The take is a deep
  crouched walk with the torso bent forward: hips 0.62-0.71 m, head joint 0.93-1.02 m (the game's
  crouch eye height is 1.1 m), 1.14 m/s.
- Loop: `anim/clip_tool.py loop --travel 0.5` (picked frames 65-101, 8-frame tail fade), then the
  frames rotated by -6 so that a phase shows the same foot ahead as in WALK (left minus right
  foot, first harmonic: -0.162 against -0.172 of a cycle). Written to `anim/crouch.npz`. A killed
  run had left the same cut there without the rotation; it is kept at
  `/tmp/s77/crouch_prev_killed_run.npz`.
- Idle: frame 43 of the same take (`clip_tool.py cut ... 43 43 --pin` -> `anim/crouch_idle.npz`),
  the frame with at least 5 of 6 foot contacts and the feet closest together (0.47 m apart front
  to back; the take never stands with the feet side by side).
- Picked from the 4 `crouch_s*` takes by stride: 1.37 m against 1.10, 1.10 and 1.29 (the 1.29 one
  has a 12.4 cm seam step). Seam step 4.4 cm, largest step inside 14.2 cm. Stance slide at the
  take's speed, per foot joint (frames where the joint is under 5 cm and moves under half the
  body's travel per frame): 7.1 to 10.7 cm per stance, at most 1.9 cm per clip frame. The walk
  note's measure (joint within 3 cm of its lowest height) does not apply: the swing foot of this
  take stays that low.
- State machine (`live_pose`): two new states. While the game crouches on the ground: crouch idle
  under the walk's speed thresholds (0.5 / 0.3 m/s), crouch move above. They take the place of
  ground, walk, uphill and the landing recovery. Phase advances by ground distance / stride and is
  shared with walk and uphill; facing and backward (reversed cycle) as in walk; 0.1 s cross-fade.
- `RigMove` gains `crouch` (`mode == MODE_WALK && move.crouching`), filled in `main.c`. The slide
  is not read (`sliding` clears `crouching` in the game).
- How the game reaches the state: Ctrl on the ground starts a slide, which has no friction and
  lasts while Ctrl is held; landing with Ctrl held starts one too. `crouching` is only set through
  crouch storage: Shift and Ctrl down in the same tick on the ground (ground dash, then crouched
  while Ctrl stays down), or a jump out of that crouch with Ctrl held. The recording uses Shift+Ctrl.
- `record_gameplay.py`, `game.h` API otherwise, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice. `baseform.html` 632,564 -> 643,223 bytes (+1.7 %);
  `scene.wasm.js` 630,006 -> 640,665.
- Per frame: one more compare on the ground; the pose cost is the walk's (idle: the stand's).
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  9c6fee5 build and this one served side by side, 2.5 s windows, three per page, two rounds
  (baseline 170-182): standing 173-175, before 172-174; Shift+Ctrl then still 172-174, before
  173-176; then W held 170-182, before 172-182; the same with `cam3=3` 172-181, before 168-179.
- Bake check: FK against `posed_joints` 0.08 mm.

### Proof
- `recordings/anim_crouch.mp4` (default scene, `?hud=0&cam3=3`, 17.6 s): Shift+Ctrl from the
  stand (dash, then crouch idle), crouch forward, idle, backward, idle, strafe right, strafe
  left, Ctrl released (stand), run backward, Shift+Ctrl into the crouch from the run, crouch
  backward, idle, stand. `recordings/anim_crouch.png`: mid-step, crouching forward.
  Script: `"600 +Shift +Control 80 -Shift 1500 +w 1000 shot:recordings/anim_crouch.png 600 -w 900 +s 1500 -s 800 +d 1200 -d 800 +a 1200 -a 800 -Control 900 +s 800 +Shift +Control 80 -Shift 1900 -s 900 -Control 1000"`.
  Checked on a contact sheet of the video at 2.5 frames per second and two single frames.

### Gaps
- Cadence: the game crouches at 4.8 m/s, the take walks 1.14 m/s. At full crouch speed the cycle
  runs 3.5 times per second (7 steps/s), 4.2 times the take's rate. No take on disk crouches faster.
- Shift+Ctrl in the recorder are two key events a few ms apart; when they fall into different
  ticks the game starts a dash slide instead. In one of three recordings the second entry ended
  upright against a wall; the cause was not looked into. The kept recording has both entries in
  the crouch. In the fps runs the crouch was not confirmed by
  a picture; the before build got the same keys.
- The slide (plain Ctrl) still shows the run cycle or the stand pose. Players will see that far
  more often than this state.
- Crouch idle is one frame, with one foot 0.47 m ahead of the other and a heading 5 degrees off
  the view. No breathing.
- The dash before the crouch shows the run cycle; the fade into the crouch starts when the game
  sets `crouching`, at the dash's end.
- Backward is the reversed cycle. Strafing turns the body into the motion, as the walk does.
- Slopes: the crouch replaces the uphill cycle and its feet are for flat ground. Not checked.
- Jump out of the crouch and the landing back into it (crouch storage) use the jump clip's
  flight frames and fade straight to the crouch; not recorded.
- The source take's prompt is not stored with the file.
- Foot slide was measured on the clip, not in the game. First person view not checked.
- No automated test: the rig links only into the web build.

## Slide
Pose for the game's ground slide (`move.sliding` in `update.c`: plain Ctrl on the ground, Ctrl
during a ground dash, a landing with Ctrl held). On top of the crouch setup (64469cf). Not committed.

### What
- Clip `SLIDE` (20 frames, a loop without travel) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_SLIDE`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20 (282 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/kneeslide_s1/kneeslide_s1_00.npz`
  (seed 1, sample 0, 4 s). Nothing new was generated. The take drops onto both knees and stays
  there, upright, in place. It is a knee slide: knees ahead, shins and feet behind on the ground.
- Cut: `anim/clip_tool.py loop --still --a 94 --b 114 --lean 18 --low 0.04` -> `anim/slide.npz`.
  Frames 94-114 are the search's pick for a hold of 20 to 45 frames (seam 1.9 cm before the fade,
  0.4 cm after; the joints move at most 2.4 cm over the loop: breathing and a little arm sway).
- Edited by hand, through two new options of `clip_tool.py`: `--lean 18` turns the hips' rotation
  back by 18 degrees and takes the same turn out of the two knee joints, so thighs, torso and
  head lean back and the shins stay on the ground (the take kneels with the thighs vertical, which
  reads as kneeling, not sliding). `--low 0.04` puts the loop's lowest joint, a knee, 4 cm over
  the ground (the take has it 2.4 cm under). Head joint at 1.09 m; the game's slide eye height is 1.1 m.
- The 12 takes named for this: the 4 `slide_s*` walk backward upright (1.0-1.5 m/s, hips 0.84 m
  and up), no slide in them. Of the 4 `kneeslide_s*`: `s1_01` sits on the heels with the knee
  joints 13 cm under the ground, `s2_01` kneels bent forward with a knee 10 cm under, `s2_00` is
  the same upright kneel as the pick with the knees 4.5 cm under. No take has a legs-first slide.
- The file a killed run had left at `anim/slide.npz` (50 frames of `kneeslide_s1_01`, the one with
  the knees under the ground) is kept at `/tmp/s77/slide_prev_killed_run.npz`.
- State machine (`live_pose`): new state slide, ahead of every other ground state, while the
  game's slide flag is set and for 0.04 s after it (5 ticks: a tick in the air clears the flag
  and the landing tick sets it again, as on the grounded flicker of slopes). The loop plays in
  time. The body faces the motion as in walk (sliding backward it keeps facing the view); with no
  speed (held against a wall) the facing stays. The walk's phase stands still. 0.1 s cross-fade
  in and out; leaving at speed goes to walk, otherwise to ground or crouch.
- `RigMove` gains `slide` (`mode == MODE_WALK && move.sliding`), filled in `main.c`.
- `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 643,223 -> 649,429 bytes
  (+1.0 %); `scene.wasm.js` 640,665 -> 646,871. New data: 20 frames * 192 bytes = 3,840.
- Per frame: one add and one compare more; the pose cost in the slide is the walk's.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  64469cf build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 171-174, before 172-174; Ctrl held from the stand, sliding
  across the terrain (1.5 s windows) 168-179, before 169-179; the same with `cam3=3` 167-178,
  before 169-179. The windows under 170 are the first ones of the slide in both builds.
- Bake check: FK against `posed_joints` 0.08 mm.

### Proof
- `recordings/anim_slide.mp4` (default scene, `?hud=0&cam3=3`, 14.1 s): run and slide forward,
  run on, run backward and slide backward, plain Ctrl from the stand, strafe right and slide
  (body toward the camera), then A + Shift and Ctrl 150 ms later (dash slide to the left).
  `recordings/anim_slide.png`: in the first slide.
  Script: `"600 +w 600 +Control 700 shot:recordings/anim_slide.png 500 -Control 500 -w 900 +s 500 +Control 800 -Control -s 900 +Control 1100 -Control 900 +d 500 +Control 900 -Control -d 900 +a 300 +Shift 150 +Control -Shift 900 -Control 400 -a 1000"`.
  Checked on a contact sheet of the video at 3 frames per second and the still. An earlier
  recording of this run slid up the ramp and stayed in the pose against a wall.
- The recordings of the same name from the killed run are replaced; copies in `/tmp/s77/sl/old/`.

### Gaps
- It is a knee slide, not the legs-first slide of a shooter; no take on disk has one, and none was
  hand-keyed from nothing. The lean is a hand edit of the take (above).
- No entry or exit motion: the 0.1 s fade drops the run onto the knees and stands it up again.
  The take's own drop to the knees (its first 40 frames) is not used.
- The arms hang at the sides; no hand reaches for the ground or for balance.
- Nearly a still: 2.4 cm of motion in the loop. Speed, steering (A/D bends the path) and the slide
  jump do not change the pose.
- Slopes: the shins lie flat for level ground; on a ramp the knees sink or the feet float. The
  first recording crossed a ramp; not measured.
- The 0.04 s hold after the flag was reasoned from the tick order, not provoked: no run showed
  the flicker with or without it. It delays the way out of the slide by that much.
- Sliding backward the body kneels facing the view and travels feet first.
- Slide jump (Space in the slide) goes to the jump clip's flight frames through the fade; a
  landing with Ctrl held shows the landing or walk pose for up to a frame before the slide. Not recorded.
- The dash before a dash slide still shows the run cycle.
- Ground contact was checked by eye on the still only. First person view not checked: the knees
  and thighs lie ahead of the eye and may enter the view.
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/sl/clip_tool.before.py`.
- No automated test: the rig links only into the web build.

## Ground dash
Pose for the game's ground dash (`dash.active && dash.ground` in `update.c`: Shift on the ground,
14.7 m/s along the dash direction for 0.68 s). On top of the slide setup (38ccd9e). Not committed.

### What
- Clip `GDASH` (21 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_GDASH`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21 (303 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/gdash_s1/gdash_s1_00.npz`
  (seed 1, sample 0, 3 s). Nothing new was generated and nothing was hand-keyed. The take stands,
  makes one long lunge step with the arms thrown wide, and stands again (1.1 m of travel in all).
- Cut: `anim/clip_tool.py cut ... 20 40 --face --pin` -> `anim/gdash.npz`: from the lifted left
  knee (20) through the widest point of the step (30) to the rear leg coming forward (40). The
  cut's travel (0.74 m, 3.7 degrees off +Z) is turned onto +Z and the root's x and z are zeroed.
  21 frames are 0.67 s at 30 fps, the dash's 0.68 s.
- Of the 4 `gdash_s*` takes: `s1_00` has the longest single step and the only one with a clear
  reach (0 of 6 foot contacts for 9 frames around its peak); `s1_01` ends in a deep squat that
  lasts past the dash; `s2_00` and `s2_01` are short steps (hips drop 0.07-0.09 m).
- The file a killed run had left at `anim/gdash.npz` (25 frames of the same take, cut two frames
  earlier and four later) is kept at `/tmp/s77/gd/gdash_prev_killed_run.npz`.
- State machine (`live_pose`): new state gdash, after the slide and before every other ground
  state, while the game's ground dash runs and the body is on the ground. The frame is picked by
  the dash's progress (`dash.t / ground_dash_time`), not by the time in the state, so the clip
  ends where the dash does and a return to the ground mid-dash continues at the right frame.
  Facing as in walk (toward the motion; dashing backward the body keeps facing the view). The
  walk's phase stands still. 0.1 s cross-fade in and out; the dash ends at run speed, so the way
  out is the walk state, or crouch with crouch storage.
- `RigMove` gains `dash` (0 = no ground dash, else progress up to 1), filled in `main.c`.
- `record_gameplay.py`, `clip_tool.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 649,429 -> 655,561 bytes
  (+0.9 %); `scene.wasm.js` 646,871 -> 653,003. New data: 21 frames * 192 bytes = 4,032.
- Per frame: one compare more on the ground; the pose cost in the dash is a jump frame's.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  38ccd9e build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 172-174, before 171-175; Shift from the stand, measured over
  the 0.6 s after the key (three dashes per page) 168-182, before 168-181; the same with `cam3=3`
  166-174, before 166-173. The windows under 170 are there in both builds.
- Bake check: FK against `posed_joints` 0.08 mm.

### Proof
- `recordings/anim_gdash.mp4` (default scene, `?hud=0&cam3=3`, 17.0 s): dash from the stand, run
  forward and dash, strafe right and dash, run backward and dash, run forward, dash and Space
  0.33 s later (dash jump). `recordings/anim_gdash.png`: in the first dash, at the long step.
  Script: `"600 +Shift 80 -Shift 260 shot:recordings/anim_gdash.png 1500 +w 500 +Shift 80 -Shift 1200 -w 1500 +d 500 +Shift 80 -Shift 1100 -d 1500 +s 500 +Shift 80 -Shift 1100 -s 1800 +w 500 +Shift 80 -Shift 330 +Space 80 -Space 1500 -w 1000"`.
  Checked on the still and on a contact sheet of the video at 6 frames per second, 240 px per
  frame: the lunge shows in the first three dashes; the backward dash and the dash jump are too
  small on the sheet to judge.
- The recordings of the same name from the killed run are replaced; copies in `/tmp/s77/gd/`.

### Gaps
- One step for 10 m: the take's step covers 0.74 m, the dash 10 m in the same time, so the feet
  slide over the ground for the whole dash. No take on disk moves faster than 1.9 m/s in a lunge.
- One clip for every direction. A sideways dash turns the body into the motion (14 1/s, most of
  the turn takes 0.15 s of the 0.68); a backward dash shows the forward lunge while the body
  travels backward facing the view.
- The clip always leads with the left leg, whatever foot the run cycle had ahead, and the walk's
  phase is not set to match the clip's last frame: both ends rely on the 0.1 s fade.
- The dash from a stand ends in the run cycle only while a move key is held; without one the
  game's friction stops the body and the fade goes to the stand pose from the clip's last frame
  (rear leg in the air).
- Dash jump: the flight pose fades in from whatever frame the lunge is at (0.30-0.55 s in). The
  air dash still shows the flight frames. Neither was looked at frame by frame.
- Crouch storage (Shift+Ctrl): the dash shows the lunge, then fades to the crouch. Dash slide:
  the slide state takes over at once. Not recorded here.
- A dash that leaves the ground (off a ledge) goes to the flight pose after the 0.08 s grace; on
  slopes the feet are for flat ground. Not checked.
- The hips' heading in the clip is 31 to 13 degrees off the travel (the take turns the body into
  the step); it was left as generated.
- The 0.6 s fps windows are short and noisy (166-182 in both builds).
- First person view not checked: the arms swing wide at shoulder height and may enter the view.
- The source take's prompt is not stored with the file.
- No automated test: the rig links only into the web build.

## Air dash
Pose for the game's air dash (`dash.active && !dash.ground` in `update.c`: Shift off the ground,
once per airtime, +17 m/s along the dash direction for 0.47 s, height held at the start). On top
of the ground dash setup (941dc34). Not committed.

### What
- Clip `ADASH` (15 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_ADASH`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15 (318 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/adash_s2/adash_s2_01.npz`
  (seed 2, sample 1, 3 s). Nothing new was generated. The take stands with both arms held out
  ahead at shoulder height and makes one long step (0.58 m of travel in the cut), on the ground.
- Cut: `anim/clip_tool.py cut ... 40 54 --face --pitch 25 --low 0 --pin` -> `anim/adash.npz`:
  from the lifted right knee (40) to the widest split of the legs (54). 15 frames are 0.47 s at
  30 fps, the air dash's time. The largest joint step between frames is 10.3 cm.
- Edited by hand, through two additions to `clip_tool.py cut`: `--pitch 25` tips the whole body
  forward by 25 degrees about the hips (the take is upright, which reads as a step, not a leap;
  tipped, the rear leg trails up behind and the arms reach ahead and down). `--low 0` (the loop's
  option, now for a cut as well) shifts the whole cut by one amount so that its lowest joint, the
  front foot in the last frames, is at the capsule's bottom; hips at 1.04-1.08 m, head joint at
  1.55-1.62 m. The body's parts keep the take's own motion.
- Of the 4 `adash_s*` takes: `s1_00` is a small step with the arms spread sideways; `s1_01` hops
  (7 frames off the ground) and then drops into a squat with the hips at 0.37 m; `s2_00` goes
  down onto the ground and lies there. `s2_01` is the only one with a reach along the travel.
- The file a killed run had left at `anim/adash.npz` (the same 15 frames of the same take, without
  the tilt, feet on the ground) is kept at `/tmp/s77/ad/adash_prev_killed_run.npz`.
- State machine (`live_pose` in `player_rig.c`): new state adash, off the ground while the game's
  air dash runs; it comes before the air state and needs no grace time. The frame is picked by
  the dash's progress (`dash.t / air_dash_time`), as in the ground dash. The body turns toward the
  motion (14 1/s) as in walk; dashing backward it keeps facing the view. The dash's end, or a jump
  that cuts it, goes to the air state (which holds that facing; the dash starts with `vel.y` 0, so
  the flight frame is near the apex); a landing goes to the landing or walk state as from air.
  0.1 s cross-fade in and out.
- `RigMove` gains `adash` (0 = no air dash, else progress up to 1), filled in `main.c`.
- `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 655,561 -> 660,024 bytes
  (+0.7 %); `scene.wasm.js` 653,003 -> 657,466. New data: 15 frames * 192 bytes = 2,880.
- Per frame: one compare more in the air; the pose cost in the dash is a jump frame's.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  941dc34 build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 170-174, before 172-174; Space, Shift 0.3 s later, measured
  over the 0.45 s after the key (three air dashes per page) 164-187, before 167-182; the same with
  `cam3=3` 168-172, before 166-177. Windows under 170 are there in both builds.
- Bake check: FK against `posed_joints` 0.09 mm.

### Proof
- `recordings/anim_adash.mp4` (default scene, `?hud=0&cam3=3`, 20.5 s): jump from the stand and
  air dash, then the same out of a run forward, backward, to the right and to the left, then run,
  jump, air dash and Space 0.2 s into it (the jump cuts the dash). `recordings/anim_adash.png`:
  in the first air dash, 0.25 s in.
  Script: `"600 +Space 80 -Space 300 +Shift 80 -Shift 170 shot:recordings/anim_adash.png 1800 +w 400 +Space 80 -Space 300 +Shift 80 -Shift 900 -w 1500 +s 400 +Space 80 -Space 300 +Shift 80 -Shift 900 -s 1500 +d 400 +Space 80 -Space 300 +Shift 80 -Shift 900 -d 1500 +a 400 +Space 80 -Space 300 +Shift 80 -Shift 900 -a 1500 +w 300 +Space 80 -Space 250 +Shift 80 -Shift 200 +Space 80 -Space 1300 -w 1000"`.
  Checked on the still and on a contact sheet of the video at 6 frames per second: the leap shows
  in the first two dashes. The later ones run toward the yellow walls of the scene and are too
  small or too close to a wall on the sheet to judge; whether each of them was an air dash was not
  confirmed.
- The recordings of the same name from the killed run are replaced; copies in `/tmp/s77/ad/old/`.

### Gaps
- The source is a step on the ground, tipped by hand. It is a leap with one foot under the body,
  not a dive: the front leg still reaches down as if to land. No take on disk has a flying pose.
- One clip for every direction. A sideways air dash turns the body into the motion (most of the
  turn takes 0.15 s of the 0.47); a backward one shows the forward leap while the body travels
  backward facing the view.
- The clip is not matched to the flight frame before or after it: both ends rely on the 0.1 s
  fade, so of the 0.47 s about 0.2 s are in a fade. After the dash the legs go from the wide
  split to the jump clip's apex frame.
- The facing reached in the dash stays for the rest of the airtime (the air state holds it), also
  when the view turns.
- An air dash that reaches the ground ends there (the game clears it); the way out is the walk
  or landing state from whatever frame the leap is at. Not recorded.
- Down dash (Ctrl twice in the air), air jump and wall jump still show the flight frames; the
  down dash cuts the air dash and fades to them.
- A dash into a wall keeps the pose for the dash's time with the arms inside the wall. Not checked.
- The arms reach ahead at head height for the whole dash. First person view not checked: they
  are likely to be in the view.
- The 0.45 s fps windows are short and noisy (164-187).
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/ad/clip_tool.before.py`.
- No automated test: the rig links only into the web build.

## Dash jump
Flight pose for the game's dash jump (`air.from_dash_jump` in `update.c`: Space 0.30-0.55 s into a
ground dash, 15.5 m/s along the dash direction and 8.1 m/s up, about 0.66 s of flight on level
ground). On top of the air dash setup (88b58d0). Not committed.

### What
- Clip `DJUMP` (11 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_DJUMP`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15, DJUMP 11 (329 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/dashjump_s1/dashjump_s1_01.npz`
  (seed 1, sample 1, 3 s). Nothing new was generated and nothing was hand-keyed. The take is a
  running long jump: a split take-off with both arms thrown up, the legs drawn forward in the
  air, a landing on both feet into a deep squat (2.1 m of travel in all).
- Cut: `anim/clip_tool.py cut ... 36 46 --face --flight --pin` -> `anim/dashjump.npz`: the frames
  with no foot contact, from the last of the push-off (36) to both feet reaching ahead just before
  touchdown (46). `--flight` takes a ballistic arc out of the hips (the game carries the body), so
  the lowest foot joint rides 1 to 14 cm over the capsule's bottom. The largest joint step between
  frames is 25 cm; the game shows the 11 frames over about 0.66 s, not 0.37 s.
- Of the 4 `dashjump_s*` takes: `s1_00` has 1 frame off the ground (a step); `s2_00` is a hop of
  6 frames with a small split; `s2_01` is a leap of 7 frames that lands on one leg, with a narrower
  split and the arms low. `s1_01` has the longest flight (8 frames by the `info` measure) and the
  only two-footed landing reach. The `bhop_s*` takes leave the ground for 0 to 4 frames; the
  `flip_s*` takes are somersaults.
- The file a killed run had left at `anim/dashjump.npz` is the same 11 frames of the same take
  with the heading 5 degrees different (joints up to 6.5 cm apart); kept at
  `/tmp/s77/dj/dashjump_prev_killed_run.npz`. No code of that run was in the tree.
- State machine (`live_pose` in `player_rig.c`): new state djump, off the ground for the airtime a
  dash jump started; no grace time. The frame is picked by vertical speed, as the air state does
  with the jump clip, with the dash jump's lift-off speed as the scale: frame 0 at +8.1 m/s, the
  middle frame at the apex, the last frame at -8.1 m/s and below. The body turns toward the motion
  (14 1/s) as in the air dash; backward it keeps facing the view. An air dash inside the airtime
  shows the air dash clip and then comes back to this state (the game keeps its flag); an upward
  kick (air jump) starts a new 0.1 s fade to the frame of the new speed. A landing leaves as from
  air: walk at speed, else the landing recovery. 0.1 s cross-fade in (from the lunge) and out.
- `RigMove` gains `djump` (0 = no dash jump, else `dash_jump_vspeed`), filled in `main.c` from
  `air.from_dash_jump`.
- `record_gameplay.py`, `clip_tool.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 660,024 -> 663,280 bytes
  (+0.5 %); `scene.wasm.js` 657,466 -> 660,722. New data: 11 frames * 192 bytes = 2,112.
- Per frame: one compare more in the air; the pose cost in the state is a jump frame's.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  88b58d0 build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 173-175, before 172-174; Shift, Space 0.36 s later, measured
  over the 0.6 s after the key (three per page) 169-176, before 166-178; the same with `cam3=3`
  173-181, before 172-178. Windows under 170 are there in both builds.
- Bake check: FK against `posed_joints` 0.09 mm.

### Proof
- `recordings/anim_dashjump.mp4` (default scene, `?hud=0&cam3=3`, 21.8 s): dash jump from the
  stand (it lands on the ramp), then out of a run backward, forward, to the right and to the left,
  then run, dash jump and Shift 0.25 s into the flight (air dash inside the dash jump).
  `recordings/anim_dashjump.png`: in the first dash jump, 0.3 s after Space, in the split.
  Script: `"600 +Shift 80 -Shift 300 +Space 80 -Space 230 shot:recordings/anim_dashjump.png 1700 +s 400 +Shift 80 -Shift 300 +Space 80 -Space 1200 -s 1500 +w 400 +Shift 80 -Shift 300 +Space 80 -Space 1300 -w 1500 +d 400 +Shift 80 -Shift 300 +Space 80 -Space 1200 -d 1500 +a 400 +Shift 80 -Shift 300 +Space 80 -Space 1200 -a 1500 +w 300 +Shift 80 -Shift 300 +Space 80 -Space 250 +Shift 80 -Shift 1200 -w 1000"`.
  Checked on the still, on a sheet of the first jump at 15 frames per second (lunge, split with the
  arms up, arms coming down, landing into the run) and on a contact sheet of the whole video at
  6 frames per second: the leap shows in the first, third and last jump; the others are too small
  on the sheet to judge, and whether each of them was a dash jump was not confirmed.
- The recordings of the same name from the killed run are replaced; copies in `/tmp/s77/dj/old/`.

### Gaps
- 11 frames for the whole flight, slowed to about 0.55 of the take's rate; no push-off and no
  landing motion. The take's own squat landing is not used: a landing at 15 m/s fades to the run
  cycle over 0.1 s from the feet-ahead frame.
- The clip is not matched to the lunge frame before it (0.30-0.55 s into the ground dash) or to
  the walk's phase after it; both ends rely on the 0.1 s fade.
- The frame follows vertical speed only. A longer fall (off a ledge, onto lower ground) holds the
  last frame, a half squat with both feet ahead. A down dash (Ctrl twice) jumps to that frame
  without a fade. Landing on higher ground (the ramp in the recording) cuts the clip early.
- One clip for every direction: a backward dash jump shows the forward leap while the body
  travels backward facing the view.
- The facing follows the motion for the whole airtime, also after the 0.25 s of extra air control.
- Air jump and wall jump inside the airtime stay in this clip (the game keeps its flag until the
  landing), at the frame of the new vertical speed. Not recorded.
- The air dash inside the dash jump was recorded once and not looked at frame by frame.
- The hips' heading in the clip is 14 to 19 degrees off the travel; left as generated.
- The arms go up over the head at take-off. First person view not checked.
- fps: three dash jumps per page cost 6 stamina bars; later ones on a page may have been plain
  dashes. Not confirmed by a picture; the before build got the same keys. The 0.6 s windows are noisy.
- The source take's prompt is not stored with the file.
- No automated test: the rig links only into the web build.

## Down dash
Pose for the game's down dash (`air.down_dashes` in `update.c`: Ctrl twice within 0.44 s off the
ground, once per airtime, velocity set to 17 m/s straight down). On top of the dash jump setup
(bbc53d7). Not committed.

### What
- Clip `DDASH` (7 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_DDASH`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15, DJUMP 11, DDASH 7 (336 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/downdash_s2/downdash_s2_01.npz`
  (seed 2, sample 1, 3 s). Nothing new was generated. The take hops with the right arm thrown up,
  swings the arm down ahead while it comes down, and ends kneeling on the ground.
- Cut: `anim/clip_tool.py cut ... 27 33 --yaw -33 --feet0 --pin` -> `anim/downdash.npz`: from the
  stretched body with the arm overhead (27, the top of the hop) to the arm at shoulder height
  ahead and the knees starting to bend (33). 7 frames are 0.23 s at 30 fps. The largest joint step
  between frames is 22 cm (the hand). Head joint 2.23 to 1.67 m with the arm, hips 1.12 to 1.00 m.
- Edited by hand: `--yaw -33`, a new option of `clip_tool.py cut`, turns the cut about +Y (the take
  turns 22 to 45 degrees off its start heading in these frames; after the turn -11 to +12).
  `--feet0` (already there) puts the lowest foot joint of every frame at the capsule's bottom.
- Of the 4 `downdash_s*` takes: `s1_00` stays on the ground (a wide side lunge into a squat);
  `s1_01` hops with one knee up, turns 170 degrees and ends lying on the ground; `s2_00` hops and
  folds into a hunched squat, the arms close to the body. `s2_01` is the only one with a strike
  downward on a body that is still stretched. The `landing_s*` takes float at 2.3 m and step down;
  the `fall_s*` takes fall over on the ground.
- The file a killed run had left at `anim/downdash.npz` (6 frames, a hunched pose with bent knees,
  hips 0.92-0.96 m) is kept at `/tmp/s77/dd/downdash_prev_killed_run.npz`. No code of that run was
  in the tree.
- State machine (`live_pose` in `player_rig.c`): new state ddash. Entered off the ground on the
  frame the game's down dash count turns on, and kept while the body falls faster than half the
  down dash's speed. It comes before adash and djump. The clip plays in time from its first frame
  and holds the last. The facing is held, as in air (the down dash zeroes the horizontal speed).
  It ends on an air dash (adash), an upward kick or a fall slower than 8.5 m/s, as in a wall hold
  (air, or djump in a dash jump's airtime), and does not come back in that airtime. A landing leaves
  it as air does: walk at speed, else the landing recovery. 0.1 s cross-fade in and out.
- `RigMove` gains `ddash` (0 = no down dash in this airtime or on the ground, else
  `down_dash_speed`), filled in `main.c` from `air.down_dashes`.
- `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 663,280 -> 665,643 bytes
  (+0.4 %); `scene.wasm.js` 660,722 -> 663,085. New data: 7 frames * 192 bytes = 1,344.
- Per frame: one compare and one store more; the pose cost in the state is a jump frame's.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  bbc53d7 build and this one served side by side, three windows per page (baseline 170-182):
  standing (2.5 s windows, two rounds) 173-175, before 172-174; Space, Space, Ctrl twice, measured
  over the 0.6 s after the keys (three per page, four rounds) 169-175, before 165-176; the same
  with `cam3=3` 164-173, before 167-175. Windows under 170 are there in both builds.
- How long the state shows: from the apex of a jump (1.5 m) 0.08 s, of a jump and an air jump
  (3.0 m) 0.15 s; 17 m/s at the start, gravity on top.
- Bake check: FK against `posed_joints` 0.09 mm.

### Proof
- `recordings/anim_downdash.mp4` (default scene, `?hud=0&cam3=3`, 22.1 s): jump, air jump and
  down dash from the stand; jump and down dash; the first again out of a run forward; run, jump,
  air dash and down dash 0.15 s into it (the down dash cuts the air dash); dash jump and down dash
  0.25 s into the flight; the first again out of a run backward.
  `recordings/anim_downdash.png`: in the first down dash, about 0.1 s in (frame at 1.76 s of the video;
  the recorder's own `shot:` came before the dash and was replaced).
  Script: `"600 +Space 80 -Space 330 +Space 80 -Space 380 +Control 40 -Control 50 +Control 30 -Control shot:recordings/anim_downdash.png 2000 +Space 80 -Space 380 +Control 40 -Control 50 +Control 40 -Control 2200 +w 400 +Space 80 -Space 330 +Space 80 -Space 380 +Control 40 -Control 50 +Control 40 -Control 800 -w 2200 +w 300 +Space 80 -Space 300 +Shift 80 -Shift 150 +Control 40 -Control 50 +Control 40 -Control 900 -w 2500 +Shift 80 -Shift 300 +Space 80 -Space 250 +Control 40 -Control 50 +Control 40 -Control 1500 +s 400 +Space 80 -Space 330 +Space 80 -Space 380 +Control 40 -Control 50 +Control 40 -Control 800 -s 1200"`.
- Checked on the still and on a sheet of the first down dash, every video frame (25 per second):
  the arm goes up and comes down over 4 frames, then the landing. A second run of the same keys
  with `?pos=1` logged per frame had six falls faster than 12 m/s, one per section (from 2.8, 1.3,
  2.8, 4.3, 2.7 and 2.6 m). The later five were not looked at frame by frame in the video.
- The recordings of the same name from the killed run are replaced; copies in `/tmp/s77/dd/old/`.

### Gaps
- The state shows for 0.08 to 0.15 s from jump heights, and 0.1 s of that is the fade in. What is
  seen is the arm going up and starting down; the clip's last frames show only on a longer drop
  (over 4 m; the last frame then holds until the landing). The one 4.3 m drop in the recording,
  out of the air dash, was not looked at frame by frame.
- No impact: the landing is the jump clip's 0.4 s recovery, or the run cycle at speed. The take's
  own crash onto the knees is not used, and a landing state of its own was not added.
- The source hops on the spot with the feet under the body. It is a strike with one arm, not a
  dive or a stomp; the legs hang nearly straight. No take on disk has a falling pose.
- The clip is not matched to the pose before it (flight frame, air dash leap, dash jump split):
  the 0.1 s fade covers it.
- One clip whatever the body did before: out of a run or an air dash the facing stays where it
  was and the body drops straight down in it.
- Ctrl held through the landing starts the game's slide: the plunge then fades to the knee slide.
  Not recorded.
- The exit on a slow fall (wall hold) and the rule that the state does not come back were
  reasoned from `update.c`, not provoked. An air jump after a down dash goes to the flight frames
  (the kick); not recorded.
- The right arm reaches over the head and comes down ahead of the face. First person view not checked.
- fps: whether each of the three down dashes per page happened was not confirmed by a picture
  (stamina: 1.5 per try); the before build got the same keys. In the first two rounds Ctrl stayed
  down through the landing (a slide in the window). The 0.6 s windows are noisy.
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/dd/clip_tool.before.py`.
- No automated test: the rig links only into the web build.

## Air jump
Pose for the game's air jump (`air.jumps` in `update.c`: Space off the ground with no wall to jump
from, once per airtime, 1 stamina, `vel.y` set to `jump_speed`, 5.6 m/s; 0.23 s up to the apex).
On top of the down dash setup (82ec698). Not committed.

### What
- Clip `AJUMP` (17 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_AJUMP`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15, DJUMP 11, DDASH 7, AJUMP 17 (353 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/airjump_s2/airjump_s2_00.npz`
  (seed 2, sample 0, 3 s). Nothing new was generated and nothing was hand-keyed. The take is a tuck
  jump on the spot: a squat, a stretched take-off with the arms going up and out, both knees drawn
  up to the chest and apart at the top, the legs let down again for the landing.
- Cut: `anim/clip_tool.py cut ... 25 41 --flight --pin` -> `anim/airjump.npz`: from the stretched
  body with the toes at the ground (25) through the tuck (32-34) to the legs nearly straight again
  (41). `--flight` takes a ballistic arc out of the hips, so they stay at 1.03-1.11 m and the feet
  come up under the body: the lowest joint rides up to 0.53 m over the capsule's bottom in the tuck
  (frame 8 of 0..16, the middle). The largest joint step between frames is 20 cm. The take's
  heading stays within 1 to 6 degrees; left as generated.
- Of the 4 `airjump_s*` takes, all tuck jumps on the spot: `s1_00` and `s2_01` have the shortest
  flights (13 frames by the `info` measure, feet up to 0.81 and 0.73 m); `s1_01` has the longest
  (17 frames, 0.93 m) but draws both knees to its left with the arms uneven; `s2_00` (14 frames,
  0.88 m) is the one with the same shape left and right. The `flip_s*` takes are somersaults.
- The file a killed run had left at `anim/airjump.npz` is the same take, frames 26-41 (one frame
  less at the start); kept at `/tmp/s77/aj/airjump_prev_killed_run.npz`. No code of that run was
  in the tree.
- State machine (`live_pose` in `player_rig.c`): new state ajump. Entered off the ground on the
  frame the game's air jump count goes up; it comes after ddash and adash and before djump (an air
  jump in a dash jump's airtime shows the tuck, not the long jump). The frame is picked by vertical
  speed, as the air state does with the jump clip: frame 0 at +jump_speed (the kick itself), the
  tuck at the apex, the last frame at -jump_speed and below. The facing is held, as in air. It ends
  on an air dash (adash), a down dash (ddash) or another upward kick (wall jump, pad: to air, or
  djump in a dash jump's airtime) and does not come back without a new air jump. A landing leaves
  it as air does: walk at speed, else the landing recovery. 0.1 s cross-fade in and out.
- `RigMove` gains `ajump` (the air jumps used in this airtime, 0 on the ground), filled in `main.c`
  from `air.jumps`.
- `record_gameplay.py`, `clip_tool.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 665,643 -> 670,617 bytes
  (+0.7 %); `scene.wasm.js` 663,085 -> 668,059. New data: 17 frames * 192 bytes = 3,264.
- Per frame: one compare and one store more in the air; the pose cost in the state is a jump frame's.
- How long the state shows: 0.46 s from the kick back down to the kick's height (the clip's 17
  frames are 0.57 s in the take), then the last frame until the landing.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  82ec698 build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 171-175, before 170-174; Space, Space 0.31 s later, measured
  over the 0.6 s after the keys (three per page) 168-175, before 166-170; the same with `cam3=3`
  169-173, before 165-173. Windows under 170 are there in both builds.
- Bake check: FK against `posed_joints` 0.09 mm.

### Proof
- `recordings/anim_airjump.mp4` (default scene, `?hud=0&cam3=3`, 25.9 s): jump and air jump from
  the stand, twice; the same out of a run forward, backward and to the right; run, jump, air jump
  and Shift 0.2 s into it (air dash out of the tuck); dash jump and air jump 0.25 s into the
  flight; jump, air jump and a down dash 0.3 s into it.
  `recordings/anim_airjump.png`: in the first air jump, in the tuck (frame at 1.40 s of the video;
  the recorder's own `shot:` came 0.1 s after the key, before the tuck, and was replaced).
  Script: `"600 +Space 80 -Space 250 +Space 80 -Space 120 shot:recordings/anim_airjump.png 2000 +Space 80 -Space 250 +Space 80 -Space 2000 +w 400 +Space 80 -Space 250 +Space 80 -Space 900 -w 1800 +s 400 +Space 80 -Space 250 +Space 80 -Space 900 -s 1800 +d 400 +Space 80 -Space 250 +Space 80 -Space 900 -d 1800 +w 300 +Space 80 -Space 250 +Space 80 -Space 200 +Shift 80 -Shift 900 -w 2200 +Shift 80 -Shift 300 +Space 80 -Space 250 +Space 80 -Space 1500 +Space 80 -Space 250 +Space 80 -Space 300 +Control 40 -Control 50 +Control 40 -Control 1500"`.
- Checked on the still, on a sheet of the first 2.4 s, every video frame (25 per second: stretch at
  the kick, knees up over 5 frames, legs down, landing recovery) and on a contact sheet of the
  whole video at 6 frames per second: the tuck shows in the first four air jumps. From the
  strafe on the body is small or at the yellow ramp on the sheet; whether the air dash, the dash
  jump and the down dash sections each happened as scripted was not confirmed.
- The recordings of the same name from the killed run are replaced; copies in `/tmp/s77/aj/old/`.

### Gaps
- The source is a tuck jump from the ground, on the spot. The kick frame is its take-off stretch:
  there is no push against anything and no arm swing made for a second jump. One clip whatever
  the body did before; the 0.1 s fade covers the change from the flight frame.
- The frame follows vertical speed only. A fall longer than the jump's own (off a ledge, onto
  lower ground) holds the last frame, legs nearly straight and the arms out to the sides, until
  the landing. A landing on higher ground cuts the clip in the tuck.
- No landing of its own: the jump clip's 0.4 s recovery, or the run cycle at speed, through the fade.
- The facing is held at what it was at the kick, also when the motion or the view turns.
- In the tuck the feet are up to 0.53 m over the capsule's bottom; the game's collision still
  uses the full capsule, so the body can stop on an edge that the feet seem to clear.
- After an air dash or a down dash that cuts the tuck, the rest of the airtime shows the flight
  frames (or the dash jump clip), not the tuck's way down. Neither was looked at frame by frame.
- An air jump in a dash jump's airtime replaces the long-jump clip until the landing. A wall jump
  after an air jump goes to the flight frames. An air jump after `refresh_air` (a second count
  going up in one airtime) was reasoned from the code, not provoked.
- Wall jump still shows the flight frames.
- Out of a run the tuck is the same clip; the legs stop cycling at the kick. Backward and sideways
  the body keeps the facing it had.
- The arms go out to the sides at shoulder height and the knees come up to the chest. First person
  view not checked: the knees are likely to be in the view at the apex.
- fps: whether each of the three air jumps per page happened was not confirmed by a picture
  (stamina: 1 per try); the before build got the same keys. The 0.6 s windows are noisy.
- The source take's prompt is not stored with the file.
- No automated test: the rig links only into the web build.

## Wall jump
Pose for the game's wall jump (`wall_jump` in `update.c`: Space off the ground within 0.3 m of a
wall, `vel.y` set to `wall_launch_speed`, 5.6 m/s, less up to 20 % by fatigue; the move keys add
5.6 m/s along the input with its into-wall part removed; free for the first one of an airtime,
0.5 stamina after). On top of the air jump setup (3d790d3). Not committed.

### What
- Clip `WJUMP` (15 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_WJUMP`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15, DJUMP 11, DDASH 7, AJUMP 17, WJUMP 15 (368 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/walljump_s1/walljump_s1_00.npz`
  (seed 1, sample 0, 3 s). Nothing new was generated. The take has no wall in it: it is a jump
  backward off the ground (1.2 m of travel toward -Z), both arms thrown up in a V at take-off,
  the body leaving with the feet trailing ahead of the hips, a half tuck at the top, a landing
  with the arms reaching forward.
- Cut: `anim/clip_tool.py cut ... 28 42 --kick 20 --flight --low 0 --pin --reach 0.5` ->
  `anim/walljump.npz`: from the first frame without a foot contact (28) through the tuck (35-37)
  to the legs nearly straight again (42). The take's landing frames (43-46) are left out: the
  hands reach 0.85 m ahead in them, into the wall. No `--face`: the body keeps facing +Z, where the
  wall is, and the take's travel is away from it. Largest joint step between frames 19.9 cm.
  Heading -12 to 0 degrees; left as generated.
- Edited by hand, through two new options of `clip_tool.py cut`: `--kick 20` tips the whole body
  back about the hips by 20 degrees in the first frame, easing to 0 at the middle frame, so the
  body leans away from the wall with the feet toward it (untipped it reads as a jump on the spot).
  `--reach 0.5` moves a frame back along Z where a foot joint is more than 0.5 m ahead of the
  capsule's axis (frames 0-4, by up to 0.27 m): the wall is 0.4 to 0.7 m from the axis (capsule
  radius 0.4, `wall_reach` 0.3), and without it the toes were 0.77 m ahead, inside the wall.
  `--flight` and `--low 0` as in the other air clips: hips at 0.85-1.10 m, the lowest joint up to
  0.20 m over the capsule's bottom in the tuck.
- Of the 4 `walljump_s*` takes, all jumps off the ground with a tuck: `s1_01` jumps on the spot
  (0.2 m of travel); `s2_00` and `s2_01` travel 1.0 m backward with the feet 0.13-0.20 m ahead of
  the hips at take-off, against 0.32 m in `s1_00`, and `s2_00` has the same high symmetric tuck as
  the air jump clip. `s1_00` has the longest lean away at take-off. The `wallhold_s*` takes hang
  or stand still.
- No file or code of an earlier run was in the tree for this clip.
- State machine (`live_pose` in `player_rig.c`): new state wjump. Entered off the ground on the
  frame the game's wall jump count goes up; it comes after ddash and before ajump, adash and djump
  (a wall jump in a dash jump's airtime or after an air jump shows the push-off). The frame is
  picked by vertical speed, as the air state does: frame 0 at +jump_speed (the kick), the half
  tuck at the apex, the last frame at -jump_speed and below. The body turns (14 1/s) to face the
  wall it jumped from and keeps facing it when the view turns. A second wall jump starts a new
  0.1 s fade to frame 0. It ends on an air dash (adash), a down dash (ddash), an air jump (ajump)
  or a pad's kick (air, or djump in a dash jump's airtime) and does not come back without a new
  wall jump. A landing leaves it as air does: walk at speed, else the landing recovery. 0.1 s
  cross-fade in and out.
- `RigMove` gains `wjump` (the wall jumps used in this airtime, 0 on the ground) and `wall` (rad
  from the view's yaw to that wall), filled in `main.c`. The game does not keep the wall's normal,
  so `main.c` calls the game's `wall_probe` once, on the frame the count goes up, with a reach of
  1.5 m (the body has moved for up to a frame since the jump); a miss faces the view.
- `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 670,617 -> 675,414 bytes
  (+0.7 %); `scene.wasm.js` 668,059 -> 672,856. New data: 15 frames * 192 bytes = 2,880.
- Per frame: one compare and one store more in the air, two compares in `main.c`; one `wall_probe`
  (the grid cells within 1.9 m) per wall jump. The pose cost in the state is a jump frame's.
- How long the state shows: 0.46 s from the kick back down to the kick's height, then the last
  frame until the landing.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  3d790d3 build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 170-173, before 170-172; Space, Space 0.31 s later (an air
  jump: no wall at the spawn), measured over the 0.6 s after the keys 168-173, before 169-174; the
  same with `cam3=3` 169-173, before 166-173. Windows under 170 are there in both builds.
- The wall jump itself, default scene (`?novsync&hud=0&cam3=2`, A held 3.3 s to the wall, then
  Space, Space 0.31 s later, 0.6 s windows, three per page, six rounds): 170-178, before 173-179.
  This is not the scene 5 baseline.
- Bake check: FK against `posed_joints` 0.10 mm.

### Proof
- `recordings/anim_walljump.mp4` (default scene, `?hud=0&cam3=2`, 20.3 s; the camera is in front
  of the body looking back, the wall at x = -21.6 is on the right of the picture): strafe left to
  the wall; jump and wall jump with no key (straight up); the same with D (away from the wall);
  back to the wall, jump and wall jump with W (along the wall); jump and two wall jumps; jump,
  wall jump with D and an air jump 0.35 s into it.
  `recordings/anim_walljump.png`: the first wall jump at the kick, body leaning away with the
  feet at the wall (frame at 4.88 s of the video; the recorder's own `shot:` came 0.12 s after the
  key, in the tuck above the wall's top, and was replaced).
  Script: `"400 +a 3300 -a 600 +Space 80 -Space 300 +Space 80 -Space 120 shot:recordings/anim_walljump.png 1700 +Space 80 -Space 300 +d +Space 80 -Space 700 -d 1300 +a 1500 -a 600 +Space 80 -Space 300 +w +Space 80 -Space 600 -w 1400 +Space 80 -Space 300 +Space 80 -Space 450 +Space 80 -Space 1800 +Space 80 -Space 300 +d +Space 80 -Space 350 +Space 80 -Space 700 -d 1200"`.
- Checked on the still, on a sheet of the first wall jump, every video frame (25 per second: the
  body turns to the wall, stretch with the arms up, half tuck, legs down, landing) and on a
  contact sheet of the whole video at 6 frames per second. A second run of the same keys with
  `?pos=1` logged per frame: five airtimes; the first, third, fourth and fifth reached at least
  2.4, 2.9, 3.9 and 4.4 m against 1.5 m for a jump alone; the second landed 8.4 m from the wall,
  the third 7.4 m along it. The wall jump count itself was not read out.
  Sections two to five were not looked at frame by frame.

### Gaps
- The source is a backward jump off the ground. There is no foot planted on a wall and no push
  with one leg: both feet point toward the wall in the first frames and leave together. The lean
  is put in by hand (a turn of the whole body about the hips), not generated.
- The body always turns to face the wall. Jumping along a wall (W held) it travels sideways; away
  from it, backward; a player who looks away from the wall sees the body turn round, up to 180
  degrees, most of it inside 0.15 s. No clip for a wall at the side or behind.
- The wall in the recording is 3.2 m high and the jump goes over its top, so from the tuck on the
  feet are above the edge, not at a wall face. A tall wall was not recorded.
- `--reach` holds the foot joints 0.5 m from the capsule's axis; pressed against the wall (0.4 m)
  the toes are up to 0.1 m plus the skin inside it for the first frames. The arms were not fitted.
- The first frames show the body up to 0.27 m off the capsule's axis, away from the wall; the
  0.1 s fade moves it there.
- The frame follows vertical speed only and uses `jump_speed` as the scale (`wall_launch_speed`
  has the same value; a fatigued wall jump starts up to 20 % in, at frame 1). A longer fall holds
  the last frame, legs nearly straight and the arms half up. A wall hold after the jump (falling
  while pushing into the wall: `vel.y` pinned to 0, then -2 m/s) holds the tuck or the frames just
  after it. Not recorded.
- The wall is found by a second probe a frame after the jump. A miss (not provoked) leaves the
  body facing the view. In a corner the nearest wall of that frame is used, which may not be the
  one the game jumped from.
- After the state the facing stays toward the wall for the rest of the airtime (the air state
  holds it), as seen from the view.
- No landing of its own: the jump clip's 0.4 s recovery, or the run cycle at speed, through the fade.
- Air dash, down dash, dash-jump airtime and pad kicks around a wall jump were reasoned from the
  code, not recorded. The air jump after a wall jump is in the recording's last section and was
  not looked at frame by frame.
- Wall hold and mantle have no pose of their own.
- The arms go up over the head at the kick. First person view not checked.
- fps: a wall jump could not be set up at the scene 5 spawn; the scene 5 windows run the new
  compare with an air jump, and the wall jump was timed in the default scene. The 0.6 s windows
  are noisy.
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/wj/clip_tool.before.py`.
- No automated test: the rig links only into the web build.

## Wall hold
Pose for the game's wall hold (`update.c`, air branch: off the ground, not air dashing, falling,
a move key pressed into a wall within `wall_reach`, 0.3 m: `vel.y` is pinned to 0 for
`wall_hold_beats` beats, 0.47 s, then capped at `wall_slip_speed`, 2 m/s down). On top of the
wall jump setup (8bf14cb). Not committed.

### What
- Clip `WHOLD` (23 frames, a loop without travel) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_WHOLD`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15, DJUMP 11, DDASH 7, AJUMP 17, WJUMP 15, WHOLD 23
  (391 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/wallhold_s1/wallhold_s1_00.npz`
  (seed 1, sample 0, 4 s). Nothing new was generated. The take hangs in the air (hips at 1.6 m,
  lowest foot joint at 1.2 m) and barely moves: knees drawn up and ahead of the hips, the left
  higher than the right, both hands in front of the face at head height, the torso leaning back
  by about 17 degrees. It has no wall: it reads as hanging on a rope with the feet up.
- Cut: `anim/clip_tool.py loop ... --still --a 22 --b 45 --pitch 20 --low 0.3 --reach 0.36` ->
  `anim/wallhold.npz`. Frames 22-45 are the search's pick for a hold of 20 to 45 frames (seam
  1.3 cm before the fade, 0.4 cm after; the joints move at most 3.2 cm over the loop).
- Edited by hand, through two options of `clip_tool.py loop --still` (`--pitch` existed for `cut`,
  `--reach` for `cut` in another form): `--pitch 20` tips the whole body toward the wall about the
  hips, so the torso is upright and knees, hands and the left toes come near one plane (z 0.35,
  0.22-0.26 and 0.34 m from the capsule's axis); untipped the hands were 0.5 m short of the
  toes. `--reach 0.36` moves the loop along Z so that its foremost joint, the left knee, is
  0.36 m ahead of the capsule's axis: in a hold the capsule is pressed on the wall, which is then
  0.4 m from the axis. `--low 0.3`: the lowest joint, the right toe, 0.3 m over the capsule's
  bottom; the head joint's end at 1.54 m.
- The other three takes: `s1_01` is a tighter ball with the hands lower and uneven (a 3.8 cm seam);
  `s2_00` and `s2_01` are handstands.
- `bake_soma77.py`, `load`: a file with a `stride` entry (a `clip_tool.py loop` output) keeps its
  root's x and z as they are; before, a still loop (stride 0) lost its first frame's x and z, which
  would have taken the `--reach` shift out again. The frames of the 14 earlier clips come out of
  the bake unchanged (the header's arrays compared, entry by entry).
- No file or code of an earlier run was in the tree for this clip.
- State machine (`live_pose` in `player_rig.c`): new state whold. The game keeps no flag for the
  hold, only `air.wall_hold_t`, which grows on each tick the hold acts. The state is on while that
  timer is above 0, has grown within the last 0.04 s, `vel.y` is not upward and no air dash runs.
  It comes after ddash and before wjump, ajump, adash and djump. The loop plays in time. The body
  turns (14 1/s) to face the wall, as in wjump. It ends on a wall jump (wjump: the game zeroes the
  timer), an air jump (ajump), an air dash, or when the keys let go of the wall (air, or djump in a
  dash jump's airtime); a landing leaves it as air does. 0.1 s cross-fade in and out.
- `RigMove` gains `whold` (the game's hold timer, 0 on the ground), filled in `main.c`. `main.c`
  calls the game's `wall_probe` (reach 1.5 m, as for the wall jump) on each frame the timer has
  grown, at most once per tick, so the facing follows a corner; a miss keeps the last wall.
- `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 675,414 -> 682,566 bytes
  (+1.1 %); `scene.wasm.js` 672,856 -> 680,008. New data: 23 frames * 192 bytes = 4,416.
- Per frame: one compare, one add and one store more; in a hold one `wall_probe` per tick (the
  game's own tick does one too) and the pose cost of the walk (one loop sample).
- How long the state shows: 0.47 s at a fixed height, then the slip at 2 m/s to the ground (0.76 s
  from a jump's apex, 1.5 m; 1.5 s from 3.05 m), as long as the key is held.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  8bf14cb build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 174-176, before 172-174; Space, measured over the 0.6 s from
  0.25 s after the key 169-174, before 167-172; the same with `cam3=3` 170-175, before 166-173.
  Windows under 170 are there in both builds.
- The hold itself, default scene (`?novsync&hud=0&cam3=2`, A held to the wall and kept down, Space,
  0.9 s windows from 0.25 s after the key, three per page, two rounds): 175-177, before 177-182.
  This is not the scene 5 baseline.
- Bake check: FK against `posed_joints` 0.10 mm.

### Proof
- `recordings/anim_wallhold.mp4` (default scene, `?hud=0&cam3=2`, 15.7 s; the camera is in front
  of the body looking back, the wall at x = -21.6 is on the right of the picture, 3.2 m high):
  strafe left to the wall with A kept down; jump, hold at 1.52 m, slip to the ground; jump, hold,
  A up, wall jump, A down, hold again at 3.05 m (at the wall's top edge), slip to the ground;
  jump, hold, A up 0.3 s into it (flight frames, landing); jump, hold, then D (away from the wall).
  `recordings/anim_wallhold.png`: the first hold, at the fixed height.
  Script: `"400 +a 3300 +Space 80 -Space 450 shot:recordings/anim_wallhold.png 1900 +Space 80 -Space 500 -a 60 +Space 80 -Space 100 +a 3200 +Space 80 -Space 550 -a 1300 +a 400 +Space 80 -Space 600 -a +d 500 -d 900"`.
- Checked on the still, on a sheet of the first hold at 12.5 frames per second (the body turns to
  the wall inside the jump's last frames, then the cling) and on a contact sheet of the whole video
  at 5 frames per second: the cling shows in all five holds. A second run of the same keys with
  `?pos=1`: heights 1.52 m (0.4 s) and 3.05 m (0.4 s), then 2 m/s down. Sections three and four
  were logged but not looked at frame by frame.

### Gaps
- The source has no wall and no contact: hands and feet are not fitted to the wall's face. The
  hands end 0.1 to 0.2 m short of the wall, the right leg hangs lower and 0.35 m short. The tip
  toward the wall is put in by hand (one turn of the whole body about the hips), not generated.
- One loop for the fixed-height phase and the slip. No hands dragging, no slide pose; the loop's
  motion is 3 cm of sway.
- The body always turns to face the wall. A player who backs or strafes into a wall sees the body
  turn round to it; no clip for a wall at the side or behind.
- The entry is the 0.1 s fade from whatever came before (flight frame, tuck, push-off). From a
  jump at the wall the body also turns up to 90 degrees while it fades.
- Space in a hold with the key still into the wall and a ledge within reach is the game's mantle,
  not a wall jump (first recording: the body went over the wall). The mantle has no pose of its
  own; the hold fades to the flight frames there. Not in the kept recording.
- On a wall lower than the body the hold still acts while the capsule is beside it: in the second
  section the body clings at the top edge with the hands over it.
- Found while baking, not changed: `load` in `bake_soma77.py` takes the first frame's root x and z
  out of every clip without a `stride` entry. For `walljump.npz` that is the `--reach` shift
  (frame 0 at z -0.27): in the header the wall jump's first frame sits on the capsule's axis and
  the frames from the sixth on are 0.27 m toward the wall, the reverse of what the wall jump note
  describes.
- The hold's detection is the timer growing, read once per frame with a 0.04 s grace: at the
  32 Hz tick setting a tick is 0.031 s, close to it. Only 128 Hz was run.
- A hold shorter than the fade (a brush along a wall with a key into it) starts the cling for
  0.04 s and fades back. Not provoked.
- A down dash onto a held wall, an air dash out of a hold and a hold in a dash jump's airtime
  were reasoned from the code, not recorded.
- The wall is the nearest steep face within 1.5 m at the frame; in a corner that may not be the
  one the keys push into. Only the one flat wall of the default scene was run; none in scene 5.
- No landing of its own: a slip to the ground ends in the jump clip's 0.4 s recovery.
- The hands are in front of the face at eye height, 0.2 m from the axis. First person view not checked.
- fps: whether each hold of the timed windows happened was not confirmed by a picture; the before
  build got the same keys. The hold was timed in the default scene, not scene 5.
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/wh/clip_tool.before.py`.
- No automated test: the rig links only into the web build.

## Mantle
Pose for the game's mantle (`mantle_try` / `mantle_tick` in `update.c`, `MODE_MANTLE`: Space and W
held with a ledge at most 4.06 m over the feet and within 0.6 m ahead; the feet go straight up
beside the wall for the first 70 % of the time, then over the edge; 0.2, 0.3, 0.4 or 0.5 s by the
ledge's height; Ctrl held at the end starts the mantle glide, which is the game's slide). On top
of the wall hold setup (83feb60). Not committed.

### What
- Clip `MANTLE` (43 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_MANTLE`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15, DJUMP 11, DDASH 7, AJUMP 17, WJUMP 15, WHOLD 23,
  MANTLE 43 (434 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/mantle_s1/mantle_s1_00.npz`
  (seed 1, sample 0, 3 s). Nothing new was generated and nothing was hand-keyed. The take is a
  climb onto a step about 0.7 m high: the right knee comes up and the foot is set on the step,
  both hands reach ahead to 1.3-1.5 m (the left ahead, the right out to the side), the body is
  pulled up over the right foot, the left leg follows, the body stands. Hips 1.0 -> 1.74 m,
  0.75 m of travel.
- Cut: `anim/clip_tool.py cut ... 16 58 --feet0 --pin --reach 0.36` -> `anim/mantle.npz`: from the
  knee on its way up (16) to standing on the step (58). `--feet0` puts the lowest foot joint of
  every frame at the capsule's bottom, which takes the take's own rise out (the game lifts the
  body): hips at 0.83-1.12 m over the capsule's bottom, the hands come down from 1.47 m to hip
  height as the body passes them. `--pin`: in place. `--reach 0.36`: a frame is moved back along
  Z where a foot joint is more than 0.36 m ahead of the capsule's axis (frames 6-30, by up to
  0.34 m): beside the wall the raised foot would be up to 0.7 m ahead, inside it. Frame 0 is
  not moved, so the bake's first-frame offset (see the wall hold gaps) takes nothing out here.
  Largest joint step between frames 14 cm. Heading -18 degrees in the first frame (the take turns
  its hips into the step), within 7 degrees from frame 9 on; left as generated.
- `clip_tool.py` is unchanged (its copy is at `/tmp/s77/mt/clip_tool.before.py`).
- Of the 4 `mantle_s*` takes, all the same step-up: `s1_01` and `s2_00` throw both arms out to the
  sides at shoulder height on the way up; `s2_01` keeps the arms low and does not reach. `s1_00`
  is the one whose hands go ahead to where a ledge would be. The `climb_s*` takes walk up stairs
  (hips to 3 m over 4 s).
- The baked frames of the 15 earlier clips are unchanged (the header's arrays compared entry by
  entry: equal, or equal up to the new clip's entries at the end).
- No file or code of an earlier run was in the tree for this clip.
- State machine (`live_pose` in `player_rig.c`): new state mantle, ahead of every other state, on
  the ground or off it, while the game is in `MODE_MANTLE`. The frame is picked by the mantle's
  progress, as the dashes do, so the clip ends, standing, where the mantle does: clip frame 29 of
  0..42, the trailing foot arriving, falls on the game's turn over the edge (70 %). The body
  turns (14 1/s) to face the ledge (the game's `mantle.dir`). The mantle ends on the ground: walk
  at speed, the slide on a mantle glide, else the standing frame, without the jump clip's landing
  recovery. 0.1 s cross-fade in and out.
- The smoothed rise that picks the uphill cycle is zeroed during a mantle (the uphill gap "a
  mantle while under 1.9 m/s can show the climb cycle").
- `RigMove` gains `mantle` (0, or how far through the mantle the game is, up to 1), filled in
  `main.c`; `wall` carries the ledge's direction during a mantle.
- `record_gameplay.py`, `clip_tool.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 682,566 -> 695,186 bytes
  (+1.8 %); `scene.wasm.js` 680,008 -> 692,628. New data: 43 frames * 192 bytes = 8,256.
- Per frame: two compares and one divide more; in a mantle one `atan2f` and the pose cost of a
  dash frame (one clip sample).
- How long the state shows: the mantle's 0.2 to 0.5 s. The clip's 43 frames are 1.43 s in the
  take, so it plays 2.9 to 7.2 times faster.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  83feb60 build and this one served side by side, 2.5 s windows, three per page, two rounds
  (baseline 170-182): standing 171-174, before 173-174; W held 172-183, before 169-182; W held
  with `cam3=3` 169-181, before 168-182. Windows under 170 are the first of a page in both builds.
- The mantle itself, default scene (`?novsync&hud=0&cam3=3`, the recording's keys; one window
  over each of the three mantles, 0.6 to 0.7 s from the Space key, two rounds): 174-177, before
  172-179. Feet at 3.2, 4.0 and 4.5 m after the three windows in all eight pages. This is not the
  scene 5 baseline.
- Bake check: FK against `posed_joints` 0.10 mm.

### Proof
- `recordings/anim_mantle.mp4` (default scene, `?hud=0&cam3=3`, 13.3 s; the camera is at the
  body's right, the ledge blocks at x -26..-22 are seen end on and the body climbs to the right
  of the picture): strafe left into the gap between the 2.4 m and the 3.2 m block; W and Space:
  mantle onto the 3.2 m block from the ground (0.4 s); W off its far edge into the face of the
  4 m block, a wall hold there with the feet at 2.14 m, Space: mantle of 1.86 m (0.3 s); Ctrl:
  slide off the far edge to the foot of the 4.5 m block; W and Space with Ctrl kept down: mantle
  from the ground (0.5 s), then the glide across the block's top in the slide pose, off its end
  and a slide on the ground.
  `recordings/anim_mantle.png`: the first mantle, the right knee up at the wall's face and the left
  hand at the ledge's edge (frame at 5.08 s of the video; the script has no `shot:`).
  Script: `"600 +s 60 -s 600 +a 2680 -a 800 +w 120 +Space 300 -Space -w 1300 +w 800 +Space 150 -Space -w 1300 +Control 900 +w +Space 100 -Space 1300 -Control -w 1200"`.
- Checked on the still, on a sheet of the first mantle, every video frame (25 per second: run
  cycle fading out, knee up, hand to the edge, body over it, standing) and on a contact sheet of
  the whole video at 5 frames per second. A run of the same keys with `?pos=1` logged every
  50 ms, before the recording: feet 0 -> 3.2 m, 2.14 -> 4.0 m, 0 -> 4.5 m, then 14 m/s along the
  block. The second and third mantle were seen on the 5 per second sheet only (one or two
  frames each).

### Gaps
- The source climbs a 0.7 m step. The clip is not fitted to the ledge: the hands are 1.2-1.5 m
  over the capsule's bottom while the game is 36 to 52 % through, and the ledge's top is there
  only for some heights (in the 3.2 m mantle of the still, yes). On a low ledge the hands reach
  into the air over it, on a 4 m one they are at the wall's face for longer. No hang from the
  edge, no pull with both arms.
- The raised foot is held 0.36 m ahead of the capsule's axis by moving the whole body back, up
  to 0.34 m; the 0.1 s fade and the last frames move it onto the axis again. Knees and hands are
  not held back: on a ledge higher than about 2 m the left hand (up to 0.5 m ahead) is inside
  the wall for the frames before the top comes level with it. A body that starts further from
  the wall (up to 1.0 m from the edge) has a gap to it instead.
- Speed: the clip plays 2.9 to 7.2 times the take's rate. On a 0.2 s mantle (ledges up to 1.63 m)
  half of the state is the fade in; that length was not recorded (no such ledge is reachable with
  the recorder's keys, which cannot turn the view).
- One clip for every height and for a start on the ground, in a fall or out of a wall hold. The
  right arm goes out to the side (0.65 m) while the left reaches ahead.
- The body turns to face the ledge. A mantle with the view up to 60 degrees off the ledge
  (the game allows it) turns the body by that much inside the mantle; not recorded.
- The mantle glide has no clip of its own: it is the game's slide and shows the knee slide loop,
  through the fade from the mantle's standing frame. Off the block's end, still gliding, the body
  shows the flight frames upright. Space held through the end of a mantle jumps at once (the
  game's bunny hop): the fade then goes from the standing frame to the flight frames.
- The uphill fix (rise zeroed in a mantle) was reasoned, not provoked: no recording walks
  slowly off a mantle.
- Seen while scripting, not looked into (movement, not the rig): the 4.5 m block, which the
  generator's comment calls out of reach from the floor, mantles from the floor.
- The first-frame heading of -18 degrees shows only inside the fade.
- The hands pass in front of the chest and face at 0.3-0.5 m. First person view not checked.
- fps: the mantle could not be set up at the scene 5 spawn (no ledge there); it was timed in the
  default scene. The windows of 0.6 to 0.7 s are noisy.
- The source take's prompt is not stored with the file.
- No automated test: the rig links only into the web build. The key script depends on timing
  (60 ms of S to reach the gap); three runs of it gave the same path.

## Fall
Pose for a fall: off the ground without a jump (walked, run or slid off a ledge), and the way
down of any jump once it is longer than the jump's own. The game has no state for it; it is read
from `grounded` and `vel.y`. On top of the mantle setup (6bd17b6). Not committed.

### What
- Clip `FALL` (27 frames, a loop without travel) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_FALL`. Clips now: DANCE 150, STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36,
  CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15, DJUMP 11, DDASH 7, AJUMP 17, WJUMP 15, WHOLD 23,
  MANTLE 43, FALL 27 (461 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/landing_s1/landing_s1_00.npz`
  (seed 1, sample 0, 3 s). Nothing new was generated. The take stands on something 1.3 m high,
  hops off, comes down and lands in a squat. Frames 30-44 are its way down, from the top of the
  hop to the last frame before a foot contact (hips 2.52 -> 1.56 m): at the top the arms are out
  to the sides at shoulder height, the back arched and the legs trailing behind; on the way down
  the elbows bend, the hands come in to chest height and the legs come under the body.
- Cut: `anim/clip_tool.py cut ... 30 44 --pin --level --swing 27` -> `anim/fall.npz`.
- Edited by hand, through two new options of `clip_tool.py cut`: `--level` puts the hips at one
  height for the whole cut (1.12 m; the take's own drop goes, the game moves the body), the one
  where the lowest foot joint of the cut is at the capsule's bottom; the lowest joint is 0 to
  0.08 m over it. `--swing 27` makes the loop: the 15 frames are played from the first to the last
  and back, eased with a cosine so the motion rests where it turns; 27 frames, 0.9 s per cycle.
  The second half of the loop is the take played backward. Largest joint step between loop frames
  18 cm, 2.1 cm at the seam. Heading 2 to 4 degrees; left as generated.
- The 4 `fall_s*` takes are no use here: all four are a collapse onto the ground from a stand
  (hips down to 0.02-0.22 m, lying still for the last 2 s). Of the 4 `landing_s*` takes, all the
  same hop off a height: `s1_00` has the longest way down (15 frames; 1.46 m foot height at the
  top) and the widest arms; `s1_01` and `s2_00` keep the hands at the chest, `s2_01` is close to
  `s1_00` with the arms lower.
- No file or code of an earlier run was in the tree for this clip.
- The baked frames of the 16 earlier clips are unchanged (the header's arrays compared entry by
  entry: equal, or equal up to the new clip's entries at the end).
- State machine (`live_pose` in `player_rig.c`): new state fall, between ddash and ajump in the
  state list (the facing is held, as in air). Entered off the ground, with no air dash running
  and no kick, wall jump or air jump on that frame, when either
  - the body left the ground from a ground state without a kick, has been off it for `AIR_GRACE`
    (0.08 s) and is not moving up (before: the jump clip's apex frame), or
  - it falls faster than `FALL_OVER` (1.25) times the lift-off speed of its airtime (`jump_speed`,
    5.62 m/s, or the dash jump's if that is larger): 7.0 m/s, reached 1.0 m under a jump's apex,
    0.86 m under the take-off height. From there the jump, air jump, wall jump and dash jump clips
    held their last frame.
  It stays until a landing, a wall hold, a wall jump, an air jump, an air dash, a down dash or a
  pad's kick; those go where they went before. The loop plays in time from its first frame.
  A landing leaves it as air does: walk at speed, else the jump clip's 0.4 s recovery. 0.1 s
  cross-fade in and out.
- `RigMove`, `main.c`, `game.h`, `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 695,186 -> 703,007 bytes
  (+1.1 %); `scene.wasm.js` 692,628 -> 700,449. New data: 27 frames * 192 bytes = 5,184.
- Per frame: up to five compares more in the air; the pose cost in the state is the walk's (one
  loop sample).
- How long the state shows: a walk off a 4 m ledge 0.49 s (0.57 s of fall less the 0.08 s), off
  3 m 0.41 s; after a jump with an air jump at its apex (3.04 m) the last 0.21 s.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  6bd17b6 build and this one served side by side, three windows per page, two rounds (baseline
  170-182): standing (2.5 s windows) 173-174, before 172-176; W held 171-183, before 168-181;
  W held with `cam3=3` 169-182, before 170-181; Space, Space 0.33 s later, measured over the
  0.6 s from 0.3 s after the second key (the way down) 168-176, before 168-175; the same with
  `cam3=3` 170-176, before 164-173. Windows under 170 are there in both builds.
- Bake check: FK against `posed_joints` 0.10 mm.

### Proof
- `recordings/anim_fall.mp4` (default scene, `?hud=0&cam3=3`, 21.0 s; the camera is at the body's
  right): the mantle recording's way up onto the 4 m block (two mantles); D: walk off the block's
  side toward the camera, a 4 m fall seen from the front (video 8.9-9.4 s); W: run up the
  10 degree ramp at x -14, across its platform and off the end, a 3 m fall seen from the side
  (15.2-15.7 s); W, jump, air jump 0.41 s later: the tuck, then the fall loop from 1 m under the
  apex to the ground (about 18.5 s).
  `recordings/anim_fall.png`: the first fall, 0.2 s in, arms out, beside the 4 m block (frame at
  9.06 s of the video; the recorder's own `shot:` came later in the fall, with the arms half
  drawn in, and was replaced).
  Script: `"600 +s 60 -s 600 +a 2680 -a 800 +w 120 +Space 300 -Space -w 1300 +w 800 +Space 150 -Space -w 1000 +d 640 shot:recordings/anim_fall.png 330 -d 1200 +w 5200 -w 800 +w 600 +Space 80 -Space 330 +Space 80 -Space 1200 -w 1000"`.
- Checked on the still, on three sheets of every video frame (25 per second) over the three
  falls and on a contact sheet of the whole video at 5 frames per second. A run of the same keys
  with `?pos=1` logged every 100 ms, before the recording and without the `shot:`: feet 4.0 -> 0 m
  at x -22 to -18, 3.0 -> 0 m at z -41 to -46, and a jump to 3.04 m.

### Gaps
- The source is a hop off a 1.3 m height. The loop is its 0.5 s way down and the same frames
  backward, eased by hand: the second half (arms going out again, legs going back) was never
  generated as such. It is not a flail: 0.9 s per cycle, one motion.
- The first frame has the arms straight out to the sides at shoulder height and the legs
  together; with the 0.1 s fade it can read as the T-pose for a few frames (the first fall of the
  recording, seen from the front).
- The loop is played in time, not by speed or height: a 3 to 4 m fall lands near the middle of
  the cycle, with the arms drawn in; a fall of 1 m lands inside the fade. Falls longer than 4 m
  (more than half a cycle) were not recorded: the mantle tower (16 m) cannot be reached with the
  recorder's keys, which do not turn the view.
- A step down of any height starts the state after 0.08 s off the ground: a 0.3 m curb (0.16 s in
  the air) shows 0.08 s of the fade toward the arms-out frame. Before, the same time went toward
  the jump clip's apex frame. Not recorded.
- Running downhill on terrain the game leaves the ground for single ticks (see Uphill); an
  airtime over 0.08 s there starts the fall, as it started the flight frames before. Scene 5's
  slopes were not run downhill with this build.
- A run off a ramp's upper end with upward speed and no jump shows the jump clip's flight frames
  first and the fall only past 7 m/s down. Not recorded (the ramp in the recording ends in a
  flat platform).
- The threshold for a jump's way down uses `jump_speed`; a fatigued wall jump (up to 20 % less)
  and a pad's launch use the same 7 m/s. A down dash keeps the plunge clip while it falls faster
  than half the down dash's speed, which under gravity is until the landing; the fall never
  follows it. After an air dash the flight frames (or the dash jump clip) show until 7 m/s.
- Wall hold after a fall, a fall after a wall hold (keys let go: flight frames, then the fall
  past 7 m/s), a wall jump, an air dash and a down dash out of a fall were reasoned from the
  code, not recorded. The air jump into the fall is in the recording.
- No landing of its own and nothing that scales with the height: the jump clip's 0.4 s recovery,
  or the run cycle at speed, through the fade. The take's own landing (a deep squat, frames
  45-60) is unused.
- The facing is held: walking off a ledge backward or sideways the body keeps the facing the
  walk gave it; the legs trail behind the body, whatever the direction of travel.
- The arms are out to 0.85 m at each side. Beside a wall they pass through it. First person view
  not checked.
- fps: whether the air jump of each timed window happened was not confirmed by a picture; the
  before build got the same keys. The 0.6 s windows are noisy.
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/fall/clip_tool.before.py`.
- No automated test: the rig links only into the web build. The key script depends on timing
  (the mantle route, and 1.1 s of D to stop in front of the ramp); the logged run and the
  recording gave the same path.

## Landing
Recovery after a touchdown without ground speed, scaled by the impact speed. It replaces the jump
clip's fixed 0.4 s recovery for every airtime (jump, air jump, wall jump, dash jump, down dash,
fall, wall hold slip). On top of the fall setup (c789a6b). Not committed.

### What
- Clip `LANDING` (28 frames, not a loop) added to `CLIPS` in `bake_soma77.py`; header adds
  `SOMA77_CLIP_LANDING` and `soma77_foot` (the 6 foot and toe joints). Clips now: DANCE 150,
  STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36, CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15,
  DJUMP 11, DDASH 7, AJUMP 17, WJUMP 15, WHOLD 23, MANTLE 43, FALL 27, LANDING 28 (489 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/landing_s2/landing_s2_00.npz`
  (seed 2, sample 0, 3 s). Nothing new was generated and nothing was hand-keyed. The take hops
  off a height of about 1 m and lands. Frames 45-72: touchdown on the toes with the legs straight
  (hips 1.02 m), a squat to hips at 0.43 m by frame 52 (0.23 s), hands in front of the face, then
  standing up, hips at 0.99 m from frame 70. Both feet stay where they land (the foot joints
  move 5 cm, the heels coming down in the first two frames); heading +1 to -3 degrees.
- Cut: `anim/clip_tool.py cut ... 45 72 --stand` -> `anim/landing.npz`. `--stand` is new in
  `clip_tool.py`: the root's x and z are measured from the last frame, so the clip ends over the
  capsule's axis and the feet are not moved (the hips sit 13 cm behind the axis in the squat and
  come forward over the feet, as in the take); the file gets a `stride` entry of 0 so that the
  bake keeps the root as it is (see the wall hold gaps on `load`).
- The other three `landing_s*` takes: `s1_00` (the fall clip's source) hops again on the way up
  (no foot contact in frames 66-72); `s1_01` squats deepest (hips 0.33 m) and steps with the left
  foot at the end; `s2_01` is close to the pick with a heading of 5 to 10 degrees and the feet
  off centre.
- The baked frames of the 17 earlier clips are unchanged (the header's arrays compared entry by
  entry: equal, or equal up to the new clip's entries at the end).
- No file or code of an earlier run was in the tree for this clip.
- State machine (`live_pose` in `player_rig.c`): the state land now plays this clip. It is
  entered as before (a touchdown out of any air state under the walk's speed threshold, not
  crouching, not sliding, not from a mantle) and left as before (walk at speed, crouch, slide,
  ground dash, a new jump; else ground when the clip ends). 0.1 s cross-fade in and out.
- Scaling: the impact speed is the downward speed of the last frame in the air. Its share of
  `LAND_FULL` (2.0) times `jump_speed`, 11.24 m/s, clamped to 0.15..1, is the share of the squat
  shown: every joint and the root are mixed from the clip's last frame (standing, same feet)
  toward the clip's frame by that share. The clip's time is scaled by the same share, not under
  `LAND_QUICK` (0.4). The share is linear in speed; the hips' drop comes out about linear in
  fall height:

  | airtime | impact m/s | share | hips drop m | time s |
  |---|---|---|---|---|
  | step down of up to 0.14 m (a wall hold's slip, 2 m/s, is 0.18) | under 1.7 | 0.15 | 0.03 | 0.36 |
  | jump onto level ground | 5.62 | 0.50 | 0.18 | 0.45 |
  | jump and air jump (3.04 m) | 8.0 | 0.71 | 0.36 | 0.64 |
  | 4 m fall | 9.2 | 0.82 | 0.44 | 0.74 |
  | 6 m fall and over, down dash (17 m/s) | 11.24 and over | 1.00 | 0.55 | 0.90 |

  (hips drop: the same mix done offline on the clip's rotation matrices; time: the clip's 27
  frame steps times the share.)
- Feet: scaled joint angles shorten the legs less than the scaled root comes down, so after the
  mix the root is moved up or down until the lowest foot joint is where the standing frame has
  it. That needs the joints' positions: `foot_low` runs the 77 joint transforms once per frame
  of a landing.
- The jump clip's frames after `SOMA77_JUMP_LAND` (12 frames) are no longer shown by the state
  machine. They are still in the header: the committed clip data is not changed.
- `RigMove`, `main.c`, `game.h`, `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 703,007 -> 711,716 bytes
  (+1.2 %); `scene.wasm.js` 700,449 -> 709,158. New data: 28 frames * 192 bytes = 5,376, and 6.
- Per frame: nothing outside a landing. In one: one clip sample, 77 quaternion mixes and one
  pass of 77 joint transforms more than the old recovery frame; once per landing one more
  sample and pass.
- The body's pose changes for up to 0.9 s after a touchdown (0.4 s before), so the traced copy
  of the body is rewritten on that many more frames.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  c789a6b build and this one served side by side, three windows per page, three rounds (baseline
  170-182): standing (2.5 s windows) 168-175, before 169-175; jump, air jump, down dash, measured
  over the 0.9 s from 0.15 s after the dash (the full landing; the feet were back on the ground
  at the window's start in every page) 167-173, before 169-175; the same over 0.4 s 167-179,
  before 165-173; the 0.9 s with `cam3=3` 168-175, before 170-175. Windows under 170 are there
  in both builds.
- Bake check: FK against `posed_joints` 0.10 mm.

### Proof
- `recordings/anim_landing.mp4` (default scene, `?hud=0&cam3=3`, 13.0 s; the camera is at the
  body's right): a jump from the stand (share 0.5, video 1.1-1.7 s); jump and air jump (0.71, the
  fall loop on the way down, landing at about 4.0 s); jump, air jump and down dash (full squat,
  6.6-7.6 s); then W and a jump out of the run, which lands in the run cycle without the clip.
  `recordings/anim_landing.png`: the third landing at the bottom of the squat (frame at 6.96 s of
  the video; the script has no `shot:`).
  Script: `"600 +Space 80 -Space 1900 +Space 80 -Space 330 +Space 80 -Space 2400 +Space 80 -Space 330 +Space 80 -Space 380 +Control 40 -Control 50 +Control 40 -Control 2600 +w 500 +Space 80 -Space 1300 -w 1000"`.
- Checked on the still, on sheets of every video frame (25 per second) over the first and the
  third landing, and on a contact sheet of the whole video at 12.5 frames per second: three
  depths, the feet on the ground in each, standing at the end. The second landing was seen on
  the 12.5 per second sheet only.

### Gaps
- A landing with ground speed (over 0.5 m/s) still goes straight to the run cycle through the
  fade, whatever the impact: the clip stands still and would slide. That is most landings in
  play. A landing that keeps its speed (a roll, a running recovery) needs another take; none of
  the 4 on disk moves.
- A landing with Ctrl held is the game's slide, a crouched one the crouch: no clip of this kind
  there. A mantle ends without it, as before.
- The impact shares were not measured in the game: the table's speeds are computed from the
  game's parameters, the depths offline. A fall from the 4 m block onto the spot (no ground
  speed) was not recorded; the recorder's keys cannot brake in the air.
- The smallest share (0.15) also plays after a 0.08 s airtime off a curb or a terrain seam, when
  standing: a 3 cm dip over 0.36 s. Not recorded.
- Only the feet's height is corrected after the mix, not their place on the ground: at shares
  between 0.15 and 0.5 the foot joints move up to 9 cm during the clip (5 cm at full depth, the
  take's own). On a slope the feet are those of flat ground.
- The time scaling plays the take up to 2.5 times its rate; the take's own impact phase (0.23 s
  to the bottom) becomes 0.09 s at the smallest share, inside the 0.1 s fade.
- Full depth comes at a 6 m fall. The game has no fall damage or landing lag to match: the body
  can walk off inside the squat (it fades to the run cycle), and a jump inside it starts from the
  squat through the fade.
- The down dash always lands at full depth (17 m/s), from any height.
- Hands come up in front of the face at the bottom (0.65 m over the ground at full depth). First
  person view not checked.
- The first frame of the clip has the arms forward at chest height; from the fall loop's
  arms-in half the fade is short, from its arms-out half the arms swing in over 0.1 s.
- fps: the 0.4 and 0.9 s windows are noisy; the new build is within the old one's spread.
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before
  this change is at `/tmp/s77/land/clip_tool.before.py`.
- No automated test: the rig links only into the web build. The offline depth figures came from
  a throwaway script (`/tmp/s77/land/depth.py`, not in the repo).

## Bunny hop
Pose for the hops of a bunny hop chain (`update.c`, "held Space re-jumps on landing": on the first
tick on the ground with Space down the game sets `vel.y` to `jump_speed`, applies no friction and
keeps the speed; no stamina). The game has no flag for it; it is read from `grounded`, `vel.y`
and the air jump and wall jump counts. On top of the landing setup (eb37313). Not committed.

### What
- Clip `BHOP` (24 frames: one leap of 12 frames, then the same leap mirrored left to right; not a
  loop) added to `CLIPS` in `bake_soma77.py`; header adds `SOMA77_CLIP_BHOP`. Clips now: DANCE 150,
  STAND 1, JUMP 29, WALK 21, UPHILL 24, CROUCH 36, CROUCH_IDLE 1, SLIDE 20, GDASH 21, ADASH 15,
  DJUMP 11, DDASH 7, AJUMP 17, WJUMP 15, WHOLD 23, MANTLE 43, FALL 27, LANDING 28, BHOP 24
  (513 frames).
- Source: an existing Kimodo take, `~/sequences/soma/kimodo/anim/raw/bhop_s2/bhop_s2_01.npz`
  (seed 2, sample 1, 4 s). Nothing new was generated. The take stands, makes one
  leap forward off the left foot onto the right (0.56 m, no foot contact in frames 24-33, feet up
  to 0.12 m) and stands again. It is one hop, not a chain.
- Cut: `anim/clip_tool.py cut ... 23 34 --face --yaw -10 --pitch 10 --flight --low 0 --pin --mirror`
  -> `anim/bhop.npz`: from the last frame with the left toe on the ground (23) to the first with
  the right foot down (34). `--flight` takes the leap's own rise out, `--pin` its travel: hips at
  0.92-1.00 m, the lowest joint 0 to 0.09 m over the capsule's bottom. Largest joint step between
  frames 11 cm.
- Edited by hand: `--yaw -10` (the take leaps with the hips turned 25 to 15 degrees off its
  travel and the shoulders about 15 to 2; after the turn the shoulders are square to within
  8 degrees and the hips go from 18 to 8), `--pitch 10` (the take is upright; the body is tipped 10 degrees forward about
  the hips), and `--mirror`, new in `clip_tool.py cut`: the cut is appended mirrored (the opposite
  side's joint rotation, reflected in x; the root's x negated), so the second half leaps off the
  right foot onto the left. Joints Kimodo never moves (fingers) keep their own values in the
  mirrored half, so the bake still stores them once (30 animated joints, as before). The
  skeleton is symmetric to 4 mm (eye joints); asserted under 1 cm.
- The 4 `bhop_s*` takes are all one short leap from a stand: `s1_00` and `s1_01` have 6 frames
  without contact and feet up to 0.02 and 0.06 m, `s2_00` 8 frames and 0.04 m; `s2_01` has the
  longest flight (10 frames) and the widest split (0.94 m between the foot joints).
- The baked frames of the 18 earlier clips are unchanged (the header's arrays compared entry by
  entry: equal, or equal up to the new clip's entries at the end).
- No file or code of an earlier run was in the tree for this clip.
- State machine (`live_pose` in `player_rig.c`): new state bhop, an air state. Entered on an
  upward kick to `jump_speed` (within a quarter of it) with no air jump, wall jump, dash jump or
  air dash behind it, at more than `BHOP_SPEED` (2 m/s) over the ground, when the kick follows a
  touchdown at once: either the frame before was in the air, falling, after more than `BHOP_AIR`
  (0.2 s) off the ground (the landing tick fell between two frames), or the body has been on the
  ground for less than `BHOP_GAP` (0.05 s) after an airtime of more than 0.2 s (a frame showed the
  landing tick). The first jump of a chain is not a hop and keeps the jump clip.
- In the state the frame is picked by vertical speed, as the air state does: push-off with the
  rear toe down at +jump_speed, the legs split at the apex, the front foot reaching down at
  -jump_speed and below. Every hop takes the other half of the clip, so the leading leg
  alternates. The body turns toward the motion (14 1/s) as in walk, so air strafing turns it;
  moving backward it keeps facing the view. Each hop starts through the 0.1 s cross-fade from the
  pose on screen. It ends on an air jump, a wall jump, an air dash, a down dash, a wall hold or a
  pad's kick (those go where they went before), in the fall past 1.25 times the lift-off speed,
  and on a landing as air does: walk at speed, else the landing clip.
- Under 2 m/s (Space held on the spot) the hops stay the jump clip.
- `RigMove`, `main.c`, `game.h`, `record_gameplay.py`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 711,716 -> 718,893 bytes
  (+1.0 %); `scene.wasm.js` 709,158 -> 716,335. New data: 24 frames * 192 bytes = 4,608.
- Per frame: one add on the ground, about eight compares on a kick frame in the air; the pose
  cost in the state is a jump frame's (one sample of 2 frames).
- How long the state shows: the whole hop, 0.81 s on level ground. The leap's 12 frames are
  0.37 s in the take, so it plays at 0.45 times its rate.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  eb37313 build and this one served side by side, 2.5 s windows, three per page, two rounds
  (baseline 170-182): standing 170-175, before 173-176; W held 170-181, before 169-178; W and
  Space held (the chain, pose changing every frame) 174-182, before 172-181; the same with
  `cam3=3` 170-181, before 169-182. Windows under 170 are the first of a page.
  The feet's height, read every 250 ms, moved 1.1 to 1.2 m inside every hop window in both builds
  (hops over the terrain, down to the lower ground in the second window).
- Bake check: FK against `posed_joints` 0.10 mm.

### Proof
- `recordings/anim_bhop.mp4` (default scene, `?hud=0&cam3=3`, 10.6 s; the camera is at the body's
  right): W, then Space held to the end. The first jump out of the run is the jump clip; from
  the second on the leap, three hops forward (the third and fourth onto the ramp at x -14); W
  released and A held: hops to the left, the body turned into the travel; then D: the travel
  reverses in the air over several hops (still the leap while over 2 m/s) and goes right; keys
  released, last landing into the stand.
  `recordings/anim_bhop.png`: the second jump of the chain (the first hop) near its apex, 1.2 s
  after Space, from the recorder's `shot:`.
  Script: `"600 +w 400 +Space 1200 shot:recordings/anim_bhop.png 1100 -w +a 2400 -a +d 2600 -d -Space 1200"`.
- Checked on the still, on a sheet of every video frame (25 per second) from 1.6 to 3.6 s (jump
  clip landing, then three leaps, the leading leg different in the second and the third) and on a
  contact sheet of the whole video at 8 frames per second.

### Gaps
- The source is one small leap from a stand (0.56 m, 0.33 s). It reads as a long floating stride
  with nearly straight legs and the arms low, not as a tucked hop: the knees are not drawn up and
  the arms do not pump. Nothing in the 4 takes does that. At 0.45 times the take's rate over a
  7 m hop the legs move slowly.
- The second half of the clip is the first mirrored by hand; it was never generated. The yaw and
  the forward tip are hand edits too.
- There is no ground contact between hops: the push-off frame is reached through the 0.1 s fade
  from the reach frame of the leg before, in the air's first tenth of a second. No squash.
- The first jump of a chain is the jump clip (both feet, tuck): the chain is only known at the
  second jump. Seen in the recording as a change of style after the first landing.
- Detection is by speeds seen once per frame. A pad that kicks a falling body to between 0.75
  and 1.25 times `jump_speed` would show the leap (no pad was run). A hop off a slide (the slide
  hop: Ctrl held, the game's `slide_chain`) is a hop here too and shows the leap between slide
  landings; not recorded. Space held through the end of a mantle jumps at once: that one keeps
  the jump clip (the airtime before it is not counted). At frame times over 0.05 s a landing
  tick seen on the ground would miss the gap; not provoked.
- Hops on a steep climb: an airtime under 0.2 s before the jump (the single ticks off the ground
  on terrain) gives the jump clip. The ramp of the recording and scene 5's terrain in the fps
  runs were hopped; which clip showed in scene 5 was not looked at.
- Moving backward the body faces the view and the leap is shown going backward (a forward leap
  played while travelling back). Sideways the body turns into the travel, as the walk does.
  Backward hops were not recorded.
- Speed gate at 2 m/s without a lower exit value: a chain that slows through 2 m/s changes to
  the jump clip at the next hop, not inside one. In the recording's reversal (A to D) one or two
  hops may be the jump clip; the sheet at 8 per second does not settle which.
- A fall takes over 0.86 m under the take-off height, as for any jump; a hop down a slope then
  shows the fall loop before the next hop.
- The feet reach 0.65 m ahead of and 0.68 m behind the capsule's axis: in front of a wall or
  with one behind they pass into it.
- The leading leg alternates by a counter; the counter is not tied to which foot the walk cycle
  had down before the chain.
- The arms swing in front of the chest. First person view not checked.
- The source take's prompt is not stored with the file.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/bh/clip_tool.before.py`.
- No automated test: the rig links only into the web build. The fps script is a throwaway
  (`/tmp/s77/bh/fps.py`, not in the repo).

## Knife
Right arm layer for the green knife (`knife_tick` in `update.c`: guard, right button aims, left
tap swipes, left hold stabs, left while aiming throws, the knife flies back). It runs over every
movement state; no movement state changes. On top of the bunny hop setup (25ea292). Not committed.

### What
- Clip `KNIFE` (27 frames, three parts, not a loop) added to `CLIPS` in `bake_soma77.py`; header
  adds `SOMA77_CLIP_KNIFE`, `SOMA77_KNIFE_SWIPE` (6), `SOMA77_KNIFE_THROW` (16) and
  `SOMA77_RIGHT_SHOULDER` (39). Clips now: the 19 before and KNIFE 27 (540 frames).
- Sources: three existing Kimodo takes, nothing new generated, nothing hand-keyed:
  `anim/raw/stab_s1/stab_s1_00.npz` frames 12-17 (a guard with the hand 0.32 m ahead of the right
  shoulder, into a straight thrust to 0.51 m), `anim/raw/swipe_s1/swipe_s1_00.npz` frames 30-39
  (the hand 0.47 m out to the right, then across the chest to 0.14 m left of the shoulder),
  `anim/raw/throw_s2/throw_s2_00.npz` frames 30-40 (the hand cocked 0.27 m over the shoulder, an
  overhand throw forward and down, the arm out). Joined with `anim/clip_tool.py join` (new: frames
  of several takes one after another, each in place, `stride` 0, `marks` = the first frame of each
  part) into `anim/knife.npz`.
- The 12 `stab_s*`, `swipe_s*`, `throw_s*` takes: all stand in a wide sideways stance and the
  prompt changed little (the three `s1_00` takes are nearly one motion). Picked by the right hand's
  path in the chest's frame. Only the right arm's four joints are read from the clip; the takes'
  stance, legs, spine and left arm are stored (the bake stores whole frames) and never shown.
- The baked frames of the 19 earlier clips are unchanged (the header's arrays compared entry by
  entry: equal, or equal up to the new clip's entries at the end).
- Layer (`knife_layer` in `player_rig.c`, RIG_LIVE only): after the state machine, on a copy of
  its pose (its cross-fades keep starting from its own pose). The right shoulder, upper arm,
  forearm and hand take the clip's rotations by the knife's mode: guard = frame 0; stab = frames
  0-5 by how far out the game's thrust is; swipe = the swipe part by the swipe's progress; aim and
  the catch of the return flight = the throw part's first frame; thrown = the throw part in time
  from the release (0.33 s), then the movement clip's own arm until the knife flies back.
- Then, in every mode with the knife in the hand, a two-bone IK turns the upper arm and the
  forearm so that the knife's base in the fist (8 cm past the wrist joint) is where the game has
  it this frame; the elbow keeps the side the clip's pose bends to. The arm stretches to 98 % of
  its length (0.63 m shoulder joint to fist) at most. So the hand follows the view's pitch, the
  stab's wind-up, the swipe's sweep and the body's turn away from the view while strafing.
- A change of mode cross-fades the four joints over 0.06 s from the arm shown.
- `RigMove` gains `knife` (mode), `knife_u`, `grip` (the knife's base, world), filled in `main.c`
  from `s->knife` and the aim button; `player_rig_grip` returns the fist's point of the last pose.
- `draw_knife` (`main.c`): first person is unchanged (the tip and direction code moved into
  `knife_held` / `view_point`, same values). With a debug camera (`cam3` 1-3) the held knife is
  drawn with its base in the body's fist instead of the game's view-space point, same direction.
  Where the fist reaches the game's point the two are the same place.
- `record_gameplay.py`: `MouseLeft` / `MouseRight` as keys (`+`, `-`, or a 30 ms press) and
  `look:DX,DY` (mouse counts added to `window.__lookX/Y`). Headless Chromium grants no pointer
  lock and the game reads the buttons only under it, so a script with these makes the page report
  the canvas as `document.pointerLockElement`. Scripts without them run as before.
- `update.c`, movement code: unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice, as before. `baseform.html` 718,893 -> 730,718 bytes (+1.6 %);
  `scene.wasm.js` 716,335 -> 728,160. New data: 27 frames * 192 bytes = 5,184.
- Per frame in live mode: a copy of the pose (1.2 KB), one clip sample, a chain of 7 quaternion
  products, about 10 more for the IK. The arm holds the guard from the first tick, so the layer
  runs on every frame.
- Standing still the pose stays bit-equal between frames (the traced body is not uploaded again);
  during a swipe, a stab, a throw or a turn of the view it changes every frame.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  25ea292 build and this one served side by side, 2.5 s windows, three per page, two rounds
  (baseline 170-182): standing 171-175, before 170-175; W held 168-180, before 170-182; standing,
  in each window three swipes, an aimed throw and the catch 168-172, before 168-173; the same with
  W held 168-180, before 171-180; the same standing with `cam3=3` 168-171, before 170-173.
  Windows under 170 are there in both builds.
- Bake check: FK against `posed_joints` 0.10 mm.
- Reach, from the game's constants and the skeleton (upper arm 0.287 m, forearm 0.271 m): the
  guard and the stab's wind-up are inside the arm's length; the aim point (0.52 m right, 0.40 m
  over the eye) is about 0.2 m beyond it, the left end of a swipe about 0.1 m, the stab's thrust
  (1.2 m forward) about 1 m.

### Proof
- `recordings/anim_knife.mp4` (default scene, `?hud=0&cam3=2`, 26.2 s). From the front: two
  swipes, a held stab, aim, throw, the arm down, the catch. `E` at 6.8 s, from the body's right:
  a swipe, a stab (wind-up 8.0 s, thrust 8.5 s), aim and throw (9.5-10.0 s), catch (11.5 s); the
  view pitched up with a swipe, then down with a swipe (900 mouse counts each way from level; the angle was not read); W with two swipes, a jump and a
  swipe in the air. `E` at 18.9 s, first person: a swipe, a stab (the knife leaves the fist at the
  thrust), aim and throw, the hand coming up for the catch.
  `recordings/anim_knife.png`: the stab's thrust from the side (frame at 8.52 s of the video; the
  script has no `shot:`, a screenshot takes longer than a swipe).
  Script: `"600 MouseLeft 500 MouseLeft 600 +MouseLeft 700 -MouseLeft 900 +MouseRight 600 MouseLeft 200 -MouseRight 2400 +e 80 -e 400 MouseLeft 500 +MouseLeft 700 -MouseLeft 900 +MouseRight 600 MouseLeft 200 -MouseRight 2400 look:0,-900 500 MouseLeft 500 look:0,1800 500 MouseLeft 500 look:0,-900 400 +w 700 MouseLeft 400 MouseLeft 400 +Space 80 -Space 400 MouseLeft 600 -w 600 +e 80 -e 400 MouseLeft 500 +MouseLeft 700 -MouseLeft 900 +MouseRight 600 MouseLeft 200 -MouseRight 2400 600"`.
- Checked on the still, on contact sheets of the video at 6.25 and 5 frames per second, on a
  sheet of every frame over the stab, and in test recordings from the side and the front on
  sheets of single frames over the throw, the catch, the swipe, strafing left and right and a
  jump.

### Gaps
- The game places the knife for the first-person picture, not for an arm. In first person the
  fist is short of the knife wherever the point is beyond the arm: by about 1 m at the stab's
  thrust (the knife visibly leaves the hand), 0.1 m at the left end of a swipe, 0.2 m at the aim
  point (there the arm is outside the picture). Seen from outside the knife stays in the fist
  instead, so the outside view does not show the game's 1.2 m thrust or the full sweep.
- The knife in the fist is a debug-camera drawing only (`cam3`); mirrors and bounce rays do not
  see the knife at all, and the body's shadow has the raised arm but no knife.
- Aim from outside: a straight arm up and to the right (the aim point is 0.4 m over the eye),
  which reads as a raised hand more than a cocked throw. The clip's cocked frame only sets the
  elbow's side. The throw itself is 0.33 s of the take, after a 0.06 s fade from that straight arm.
- Guard: the game's guard point is 0.35 m ahead of the eye and 0.14 m under it, so the fist is in
  front of the face in every movement state, running included. The right arm no longer swings
  with the run; the left arm does.
- Only the arm moves: no step, no turn or lean of the chest into a stab, a swipe or a throw, and
  the left arm does nothing for them. Strafing turns the body away from the view (the walk's
  facing) and the arm reaches across the chest or out to the side to keep the knife ahead of
  the view; strafing right the forearm passes close to the face. No joint limits in the IK: the
  elbow's side comes from the clip's frame projected onto the new direction. Looking straight
  up or down was not recorded (a moderate pitch each way was).
- The hand joint keeps the clip's rotation relative to the forearm; it is not turned to the
  knife's direction, and the fingers are the bake's fixed relaxed pose (no grip). The knife's
  direction (at the crosshair's hit point) is the game's.
- Swipe: 0.12 s in the game, half of it inside the 0.06 s fade. The clip part is 10 frames
  (0.33 s of the take) played 2.8 times its rate; it sets little beyond the elbow's side.
- After a stab the game keeps the knife in the hand through its cooldown (state AWAY): guard.
  After a throw the arm hangs with the movement clip until the return flight (the last beat
  before the catch), then goes up to the catch point through the fade. A crit's return starts at
  once and cuts the throw's follow-through. With an enemy (Q) nothing was recorded.
- Crouch, slide, wall hold, mantle, dashes: the layer runs there too (the eye is lower in a
  crouch and a slide, the arm follows it). Not recorded. In a mantle or a wall hold the right
  hand holds the knife instead of reaching for the wall.
- T-pose and test clip modes (`F`) have no layer; the knife is drawn at the game's point there.
- The mode is read once per frame from the tick's state; the knife's place is interpolated
  between ticks as the draw does, the clip frame (swipe and stab progress) is not.
- `main.c` repeats `knife_hand`'s view-space point (0.52, 0.40, 0.6) for the catch, since
  `update.c` keeps it static; a change there has to be made twice.
- The recorder's pointer-lock stand-in is not the browser's lock: a real click on the canvas and
  real mouse movement were not tested headless. Swipes in the fps runs were not confirmed by a
  picture; both builds got the same input and the old build has no arm to move.
- The source takes' prompts are not stored with the files.
- `clip_tool.py` is outside the repo (`~/sequences/soma/kimodo/anim/`); its copy from before this
  change is at `/tmp/s77/kn/clip_tool.before.py`.
- No automated test: the rig links only into the web build. The fps script is a throwaway
  (`/tmp/s77/kn/fps.py`, not in the repo).

## Wall jump: root shift fix
Fix to the wall jump clip of 8bf14cb. Not committed.

### What
- Defect: `clip_tool.py cut --reach 0.5` moves frames 0-4 of `anim/walljump.npz` back along Z
  (away from the wall) and leaves frames 5-14 on the capsule's axis. `load` in `bake_soma77.py`
  then subtracted the first frame's root x and z from every clip without a `stride` key, as it
  does for a raw take. That put frame 0 on the axis and frames 5-14 0.272 m ahead of it, toward
  the wall: the shift came out reversed.
- Fix, `bake_soma77.py` `load` only: the first frame's x and z are subtracted for a raw take
  (DANCE, STAND, JUMP), not for a file under `anim/`, which `clip_tool.py` has already put in
  place. `clip_tool.py`, `walljump.npz`, `player_rig.c`, movement code: unchanged.
- Rebaked header against the one before: only `soma77_anim_root` differs, only in frames 353-367
  (WJUMP), only in z. Every other `anim/` clip without `stride` has x = z = 0 in its first frame,
  so its bake is the same.

### Measured
- WJUMP root z per frame (m, + is toward the wall), from the header:
  before `0 0.007 0.049 0.112 0.206 0.272 ... 0.272` (frames 5-14 at 0.272);
  after `-0.272 -0.264 -0.223 -0.160 -0.066 0 ... 0` (frames 5-14 at 0), equal to the npz.
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; warnings are the 6 `FENV_ACCESS`
  ones and emcc's binaryen version notice. `baseform.html` 730,718 -> 730,714 bytes.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  the build before and this one side by side, three windows per page, two rounds: standing
  (2.5 s windows) 170-173, before 172-175; Space, Space 0.31 s later (0.6 s windows) 167-174,
  before 170-176. One 0.6 s window at 167; no run-time code changed.
- Bake check: FK against `posed_joints` 0.10 mm.

### Proof
- `recordings/anim_walljump.mp4` and `anim_walljump.png` recorded again with the script of the
  wall jump section (20.3 s; the still is the frame at 4.88 s of the video, as before). Checked on
  a sheet of the first wall jump, every video frame, next to the same sheet of the old video:
  from the tuck on the body is at the green marker of the capsule; in the old video it was to the
  right of it, toward the wall, and inside the wall on the way down.

### Gaps
- The offset in the game was read off the header and the sheets, not logged from the running rig.
- Sections two to five of the video were not looked at.
- In frames 0-4 the hips are now up to 0.27 m behind the capsule's axis, as `--reach` meant; with
  the 0.1 s cross-fade in, the body moves back and returns inside the first 5 frames. Whether
  that reads as a push or as a jolt at full speed was not judged beyond the sheet.
- No automated test: the bake and the rig have none; the fps script is a throwaway
  (`/tmp/wj_fps.py`).

## Knife: view split
The held knife is drawn two ways. First person: the view model, at the game's view-space point,
as before. Debug cameras (`cam3` 1-3, `E`) and the traced body: fixed to the right hand joint.
A thrown knife (flying, stuck, flying back) keeps its world place in every view.

### What
- `player_rig.c`: `knife_place` builds the knife's four corners from the right hand joint's world
  matrix of the frame's pose (`g[42]`, after the knife layer). Grip in the joint's axes (-x along
  the fingers, +z the thumb's side, -y the palm's): base at (-0.075, -0.025, 0) m, blade leaning
  70 degrees from the thumb's side toward the fingers, the base's first corner on the back of the
  hand. `player_rig_knife` returns the corners while `RigMove.knife_held` is set;
  `player_rig_hand` returns the joint. `player_rig_grip` and the fist point of the layer are gone.
- `draw_knife` (`main.c`): held and `cam3` set and the body shown: the four corners from the rig.
  Otherwise the code as before (held: the view model on the frame's eye; else the world place).
  One knife is drawn per view; the body's knife is not drawn in first person.
- Traced body: `RIG_NT` is the mesh's 1220 triangles plus the knife's 4, in the same tree (built
  with the knife at the bind pose's hand, refitted per frame). Out of the hand the four faces are
  points at the hand joint (the tracer's `det` test drops them). The upload also runs when the
  held state changes. The body's shadow has the hand's knife in first person too.
- `KNIFE_LEN` moved to `game.h`, with `KNIFE_W` (0.07 m, was a local in `draw_knife`).
- `?pos=1` also sets `window.__knife` = [hand-fixed base to hand joint, game's base to hand joint,
  knife mode], m, on frames with the knife held.
- The layer's IK still pulls the fist toward the game's point; `update.c` is unchanged.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; `baseform.html` 730,714 -> 731,881 bytes.
- Knife base to right hand joint, `?hud=0&pos=1&cam3=3`, read per frame from `window.__knife`
  (`/tmp/kv/measure.py`, throwaway): 0.0791 m on every frame (260 guard, 21 swipe, 28 stab), the
  grip offset's length; the fixed knife does not move in the hand. The game's point on the same
  frames is up to 1.07 m from the joint at the stab's thrust, 0.25 m in a swipe, 0.32 m in guard.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync`,
  the build before and this one side by side, 2.5 s windows, three per page, two rounds
  (baseline 168-183): standing 173-175, before 171-173; W held 171-181, before 168-180; standing
  with three swipes, an aimed throw and the catch 168-172, before 170-172; the same with W held
  168-180, before 168-179; the same standing with `cam3=3` 168-173, before 168-170.

### Proof
- `recordings/knife_third_person.mp4` (`?hud=0&cam3=2`, 12.9 s): from the front two swipes and a
  held stab; `E`, from the body's right two swipes, a stab (thrust 6.7 s), aim, throw, the catch,
  a swipe. `recordings/knife_third_person_stab.png`: the frame at 6.74 s, the thrust.
  Script: `"600 MouseLeft 500 MouseLeft 700 +MouseLeft 700 -MouseLeft 1300 +e 80 -e 600 MouseLeft 500 MouseLeft 700 +MouseLeft 700 -MouseLeft 1300 +MouseRight 600 MouseLeft 200 -MouseRight 2600 MouseLeft 600"`.
- `recordings/knife_first_person.mp4` (`?hud=0`, 12.2 s): two swipes, a stab, aim, throw, catch, a
  swipe, the view pitched 500 counts, a swipe, a stab.
  Script: `"600 MouseLeft 500 MouseLeft 700 +MouseLeft 700 -MouseLeft 1300 +MouseRight 600 MouseLeft 200 -MouseRight 2600 MouseLeft 500 look:0,500 600 MouseLeft 500 +MouseLeft 700 -MouseLeft 1300"`.
- Checked on contact sheets (6 and 5 frames per second) and on every frame over the side stab.

### Gaps
- First person still shows the body's arm short of the view model at the stab's thrust (about
  1 m) and at a swipe's left end: the view model stays at the game's point, the fist cannot.
- The knife in the body's shadow was not confirmed by a picture (the sun is low in the default
  scene, the shadow runs out of the frame). The body's shadow is there with the 4 added faces.
- In first person the shadow's knife is at the hand, the drawn one at the game's point.
- Mirrors and bounce rays: whether they see the traced knife was not looked at.
- The hand joint keeps the clip's rotation; the fingers stay open around the knife (no grip pose).
  Grip offset and lean were set by eye from the side and the front at 3.2 m.
- T-pose and test clip (`F`) with a debug camera: the knife is on the hand joint there too; not recorded.
- No automated test: the rig links only into the web build. `measure.py` and `fps.py` are in `/tmp/kv/`.

## Knife: first-person idle
In first person the knife at rest is held by two arms: the right hand low, the blade flat and pointing
left; the left wrist crossed over it, the back of the open hand to the eye. Reference: G34RFzc
41.45-43.42 s (`~/sequences/knife_refs/idle/NOTES.md`, with the measurement and the keying script).

### What
- `player_rig.c`: `player_rig_view` poses the same mesh a second time, fixed to the view (the T-pose's
  eye joints on the eye), from the hand-keyed table `view_q` (27 joints per arm, the fingers included);
  everything but the two arms shrinks to a point at the chest joint. `player_rig_view_draw` draws it.
- The knife is `knife_place` on that pose's right hand joint. `draw_knife` (`main.c`) moves the
  first-person knife from the game's view-space point into that hand by the share of the idle shown.
- Sway: side to side 1.44 Hz, up and down at twice that (a figure eight), 0.0159 m and 0.0108 m at full
  walking speed, 0.35 of it standing; breathing 0.25 Hz, 0.004 m.
- The idle shows while the knife is in the hand and ready, no swipe or stab runs, and neither attack
  nor aim is held. Else the arms sink out of view in 0.06 s and the knife is where the game has it,
  as before; they come back up in 0.2 s.

### Measured
- Reference (960x540, knife tip): x 1.44 Hz, 17.8 px; y 2.88 Hz, about 12 px. The player moves in the
  whole window; no standing idle is in it.
- This build, same measure, W held: x 1.45 Hz, 18.0 px; y 2.87 Hz, 12.3 px. Standing: 6.2 px and 4.4 px.
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0; `baseform.html` 742,269 -> 746,301 bytes.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal, Apple M5 Pro), 960x540, `?scene=5&novsync&pos=1`,
  the build before and this one side by side, 2.5 s windows, three per page, two rounds: standing
  (the idle arms shown) 170-174, before 171-175; W held 171-180, before 168-179.

### Proof
- `recordings/knife/idle_compare.mp4` (1920x540, 60 fps, 4 s): the reference window twice on the left;
  on the right this build standing, then with W held. `idle_compare.png`: its frame at 0.75 s.

### Gaps
- An attack, the aim and a throw show no arms: they sink, the knife jumps to the game's point.
- The traced shadow carries the body's guard arm, not the crossed idle.
- The knife is 0.25 m from grip to tip, the reference's about 1.8 times that on screen; the right fist
  shows left of the left hand, where the reference hides it; the fingers pass through the grip's wrap.
- The arms use the body's flat shader and take no shadow; like the knife they can pass into a wall.
- No automated test: the rig links only into the web build.

## Knife: first-person right arm IK

Superseded by "Knife: first-person clips": the modes, the squeeze of the game's knife points and the wrist limit below are gone.

### What
- The view arms no longer sink. The left arm and all fingers keep the idle; the right upper arm,
  forearm and hand are solved per frame (`view_arm_ik` in `src/player_rig.c`) whenever the knife
  leaves the idle.
- `player_rig_view` takes a mode: `RIG_VIEW_IDLE` (the keyed idle), `RIG_VIEW_HELD` (attack held,
  swipe, stab, aim: IK onto the game's held knife), `RIG_VIEW_THROWN` (from the aim point through
  the release in 0.15 s, back to the idle 0.4 s after it), `RIG_VIEW_CATCH` (up to the aim point
  while the knife flies back). A change of mode cross-fades the three rotations: 0.06 s into an
  attack or the aim, 0.2 s back to the idle and up to the catch.
- The game's knife points are squeezed into the arm's reach and the view: x times 0.6, y times 0.35
  less 0.10 m, depth past the 0.6 m plane times 0.25. The hand joint follows from the grip
  (`knife_place`), the elbow bends down, out and back, the reach stops at 0.98 of the straight arm.
- The eye's shoulder is 0.16 m right, 0.22 m below and 0.12 m behind the eye, so the forearm seldom
  runs along the game's knife direction: the wrist turns the hand toward it by 40 degrees at most.
- The held knife in first person is always the one in the view arms' right hand (`draw_knife`); a
  knife flying back ends its flight at that hand's knife tip, not at the game's point.
- After a stab and after a catch the knife's cooldown shows the idle.

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0.
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal), 960x540, `?scene=5&novsync&pos=1`, the build
  before and this one side by side, 2.5 s windows, three per page, two rounds: standing 171-175,
  before 172-177; W held 171-183, before 171-181.

### Proof
- `recordings/knife/right_arm_ik.mp4` (960x540, 60 fps, 9.6 s, `?hud=0`): idle, swipes at 1.5 s and
  2.3 s, attack held from 3.1 s and the stab at 4.0 s, aim from 5.2 s, throw at 6.2 s, the catch.
  `right_arm_ik.png`: frames at 0.8, 1.6, 4.12, 5.9, 6.3 and 7.9 s.

### Gaps
- The first-person knife is no longer at the game's point or along its direction: it does not point
  at the crosshair. The hits are the game's rays and are unchanged.
- The left hand stays up through every attack; a swipe passes behind it.
- A thrust is the arm going straight, 0.55 m; the game's is 1.2 m.
- The shoulder joint keeps the T-pose. No automated test: the rig links only into the web build.

## Knife: first-person clips

### What
- The view arms play keyed clips timed from the user's own recording (`~/sequences/knife_refs/own/rec.mp4`,
  60 fps): idle, draw, holster, swipe left to right, swipe right to left, swipe up, charge, stab with the
  twirl after it, aim, throw, aim cancel. A catch is the draw from the moment the hand is up.
- A key (`VKey` in `src/player_rig.c`) places the grip point in the palm on the screen (share of a 16:9
  frame, m ahead), the blade's direction, the back of the hand, the knife's angle in the palm, its spin and
  flip, how far out in the fingers it is held, the fingers' curl, and how far the shoulders lean or shift.
  The place runs on a Hermite curve through the keys; both arms follow by two-bone IK (the left one solved
  mirrored); the forearm takes 70 % of the hand's turn about its line; the fingers mix an open hand and a fist.
- The game's knife state starts the clips (`RIG_VIEW_*`, `src/main.c`): a swipe, a stab, a cancel and a draw
  play to their end unless another starts; a start cross-fades 0.02 to 0.08 s from the pose shown. A chain
  of swipes within 1.5 s goes left to right, then right to left and up in turn. The arms raise for the
  stab once the attack has been held 0.1 s. Key 0 holsters and draws (view only; an attack or the aim draws).
- The view model has its own field of view, 80 degrees wide at 16:9: the arm mesh and the knife are drawn
  widened about the view's axis by tan(camera) / 0.47. The first-person knife is the kunai's own size
  (`VIEW_KNIFE_SCALE` 1.0, 0.326 m; 1.4 until aim pass 6): its size on the screen comes from the hand's distance
  (idle: fist 0.40 m out, blade 287 px of 960 against the reference's 288).
- An arm between two keys that are out of the frame is not drawn, nor the knife in it.
- In first person the body that casts the traced shadow takes the view arms' rotations (one frame late).
- `skin.fs` lights the body and the arms with the world's key light and sky under its exposure; the arms
  draw skin coloured.
- `?pos=1` with `window.__vdbg = [clip, s]` holds a clip at a time (clip = place in the `VC_` list).

### Measured
- Build: `RAYLIB_SRC=$HOME/TPP/raylib/src ./build.sh`, exit 0, 6.6 s, `baseform.html` 769,158 bytes (749,211 before).
- Scene 5, headless Chromium, Mac GPU (ANGLE Metal), 960x540, `?scene=5&novsync&pos=1`, the build before
  and this one, 2.5 s windows, three per page, two rounds, fps:
  standing 170.2-174.8 (before 170.8-175.6); swipes every 0.3 s 164.8-166.1 (before 163.7-169.6);
  charge and stab 167.6-170.2 (before 165.9-173.3); aim and throw 167.3-171.8 (before 168.4-172.2).
- Clip times against the reference, read on 60 fps sheets: within one to two frames (the game starts a
  swipe on the release of the button, one tick after it).

### Proof
- `recordings/knife/polish/<move>.mp4` (1920x540, 60 fps): the reference left, this build right, in real
  time and then at a quarter speed. Moves: idle, draw, holster, swipe-L-R, swipe-R-L, swipe-up, charge,
  stab, twirl, aim, throw, aim-cancel, catch.
- Tools and notes: `~/sequences/knife_refs/polish/`, `~/sequences/knife_refs/KnifePolish.md`.

### Gaps
- The blade follows the reference, which points it at the crosshair in no move; the hits are the game's rays.
- The arm mesh is thinner and coarser than the reference's; the fingers have two shapes only (open, fist).
- The twirl and the aim's flip turn the knife in the palm's plane; the reference spins it on the index finger.
- The left fist of the charge and the pinch of the aim are approximate; so is the right forearm's line in the
  charge (the reference's comes from above).
- The catch shows the open hand about 0.15 s before the knife lands in it; the reference has no flying knife.
- The body's shadow takes the arms' rotations on a chest that does not pitch with the view.
- No automated test: the rig links only into the web build.

## Knife: first-person hand limits, palm grip, throw release

### What
- Joint ranges (`LIM_*` in `src/player_rig.c`): wrist flexion 70, extension 65, radial 20, ulnar 35; forearm turn
  90 each way; elbow 150; finger knuckle -20..90, middle joint -5..110, end joint -5..80; thumb base 75 below
  the palm's plane and 70 to the side, its joints 60 and 80. The wrist is clamped to them after the IK
  (`wrist_angles`); with the knife in the hand it also stops where the forearm meets the knife's ring.
- Keys carry an elbow swing (`swv`). `view_check keys emit` sets every key's back-of-hand direction and swing so
  that the clamp has nothing to do; `~/sequences/knife_refs/polish2/bake_keys.py` writes them into the tables.
- Fingers close joint by joint until a bone touches the knife, the palm or (thumb) a finger (`digit_close`).
  The thumb's base is turned so that it bends toward the grip in every pose (`thumb_cmc`).
- The knife sits in one of two grips: the middle of its wrap on the palm at (-0.066, -0.0372, 0.003) in the hand
  joint's axes, flat to the palm, 40 degrees from across the palm (`HAND_GRIP_FWD`) or 195 (`HAND_GRIP_REV`, the
  ice-pick grip of the charge, the stab and the backhand). A knife turning between the two rides under the open
  fingers, blade past the finger tips (`knife_seat`). The left arm moves out of the knife's way.
- Throw: the press starts the arm's wind-up; the knife stays in the hand for `KNIFE_RELEASE` (0.067 s), then
  flies (`Knife.throw_t`, `src/update.c`). In first person the flight starts as the knife in the hand on that
  frame and joins the game's line over 0.1 s (`player_rig_view_thrown`).
- `?pos=1` also publishes `window.__kview = [view mode, its clock, held]`.

### Measured
- `RAYLIB_SRC=$HOME/TPP/raylib/src ./view_check.sh` (native, 2 s): every frame of every clip at 1/240 s (1,469
  frames) and of the game played at 60 fps with scripted and random buttons (6,854 frames): 0 joints out of
  range, 0 frames with the knife (thinned 2.5 mm) crossing either arm's mesh, 0 frames with the held knife
  more than 4 mm from the hand, 22 of 22 throws released on the frame after 0.067 s with the projectile on the
  hand's knife.
- fps, same set-up as the section above: standing 171.6-174.3 (before 171.4-174.0); swipes 162.5-164.7 (before
  164.8-167.1); charge and stab 163.3-168.8 (before 165.2-167.6); aim and throw 165.6-169.3 (before 163.5-171.1).
- Build: exit 0, `baseform.html` 779,559 bytes (769,158 before).
- The movement sim's hash (`sim_bench --preset 2 --ticks 4000 --hash`) is the same with and without this change.

### Proof
- `recordings/knife/polish2/<move>.mp4` (1920x540, 60 fps): the reference left, this build right, real time then a
  quarter speed; one live take. Moves as in the section above.
- Notes, tools: `~/sequences/knife_refs/KnifePolish2.md`, `~/sequences/knife_refs/polish2/`.

### Gaps
- Draw and aim keep the knife in the grip where the reference flips it in the fingers; the twirl is a half turn
  under the open fingers, not a spin on the index finger through the ring.
- At the keys where the hand enters or leaves the frame in the swipes and the aim cancel the wrist's range turns
  the blade 10 to 60 degrees from the reference's line (`view_check keys` lists them).
- Cross-fades of 0.02 to 0.04 s between unlike poses turn the hand up to 175 degrees in one frame.
- The throw's ray starts 0.070 s after the press.
- No shoulder range; no test of hand against hand.

## Knife: idle pass 1
One move per pass from here on (`~/sequences/knife_refs/PROGRESS.md`). This pass: the idle, against own/rec.mp4
38.60-39.85 s (standing) and G34RFzc 41.45-43.42 s (running).

### What
- The knife is a dagger (`kunai.h`, `kunai.c`): pommel, octagonal grip, cross guard, double-edged diamond-section
  blade, 0.388 m at the view's scale (blade 0.246 m), sizes read from the reference. `knife.c` / `knife.fs`: bright
  steel blade with two rows of holes along each edge, dark grip. The same mesh is the thrown and the third-person
  knife. `knife_sdf` and `knife_seat` (`player_rig.c`) follow the new solid.
- Grip: the gripping hand's thumb starts beside the grip behind the guard (`thumb_beside`) and closes across the
  grip's far side onto the index and middle fingers (`thumb_wrap`). Where a knife turning in the hand is in that
  start's way (the twirl, a cross-fade between the two grips) the thumb stays out to the side as before.
- Keys have `spread` (degrees the fingers fan apart). The idle's pose is `VK_IDLE_R` / `VK_IDLE_L`; every clip
  that starts or ends in the idle uses the two macros.
- Sway: none standing still (was 0.35 of the walking sway). Up and down while moving 0.0050 m (was 0.0108).
  Breathing 0.5 Hz, 0.0048 m (was 0.25 Hz, 0.004 m).

### Measured (960x540, knife tip = leftmost 1 % of the knife's mask, `~/sequences/knife_refs/idle/pass1/meas.py`)
- Standing, per frame over the reference's 75 frames (`pass1/deltas_own.csv`), ours minus reference: tip x +1.3 px
  (-0.1..+2.4), tip y -5.0 (-10.4..-1.0), blade angle 0.0 degrees (-0.4..+0.3), visible knife length -2.3 px
  (-3.1..-0.8), top of the hands +1.3 px (-1.0..+4.0). Before: tip x +35.7, blade +1.0 degree, length -37.6, hands' top +14.8.
- Left hand's finger tips against the reference's nails (mesh dump at the 80 degree view field): index (+13, -11),
  middle (+22, -14), ring (+12, -29), pinky (+9, +3) px.
- Standing sway of the tip: side to side p2p 1.8 px (reference 1.7, before 9.0); up and down 3.9 px at 0.5 Hz,
  p2p 7.9 px, 95th percentile speed 18 px/s (reference 8.0 px at 0.6 Hz, p2p 15.0, 41 px/s; before p2p 10.5, 95 px/s).
- W held: up and down 4.1 px at 2.88 Hz (before 7.4; G34 running 6.5), p2p 17.4 px (before 19.2; G34 42.3).
- `view_check.sh`: PASS (0 joints out of range, 0 penetration, 0 detached frames, 22 of 22 releases).
- fps (`pass1/fps_idle.py`, scene 5, novsync, 960x540, 2.5 s x3, two rounds): standing 171.2-172.8 (before
  168.9-172.3); W held 165.2-179.6 (before 171.0-179.4). `baseform.html` 780,098 bytes (779,522 before).

### Proof
- `recordings/knife/idle/idle_pass1.mp4` (1920x540, 60 fps, 18.7 s): own reference against ours standing three
  times and at a quarter speed, then G34 against ours with W held.
- Notes, tools: `~/sequences/knife_refs/idle/NOTES.md`, `~/sequences/knife_refs/idle/pass1/`.

### Gaps
- The arms' mesh is the body's: about 20 triangles per finger, flat skin colour, no nails. The reference's fingers
  read thicker.
- The reference's knife has a mechanism on the blade's upper half and a shaped guard; ours is a plain dagger.
- Breathing is half the reference's amplitude (chosen: the user asked for less bounce). While running the
  reference also moves 9.9 px up and down at the side-to-side rate; ours does not.
- The other clips' first and last keys moved with the idle's pose; their middles are as they were.
- The thumb changes pose in one frame where a turning knife crosses its start (twirl, grip cross-fades).

## Knife: aim pass 1
Reference: own/rec.mp4 20.583-21.2 s (raise) and the hold to 22.08 s. Notes, tools, per-frame tables: `~/sequences/knife_refs/aim/NOTES.md`, `aim/pass1/`.

### What changed (`src/player_rig.c`, `src/view_check.c`)
- `VKey` / `VArm` scalars `side` (m the knife sits toward the thumb's side of the palm's middle) and `roll` (degrees about the knife's length; 90 = on edge, its flat under
  the thumb's pad). `knife_seat` takes both; beside the index finger the open thumb no longer pushes the knife away; on edge the ring's rim is tested against palm and forearm.
  At side 0 / roll 0 nothing changes (the idle's pose dump is byte-identical).
- `vk_aim_r`: 25 keys written by `aim/pass1/mk_keys.py` from the reference's frames (tip, tail, blade angle per frame in `aim/pass1/ref_manual.csv`); `vk_aim_l`: hold lowered, a dip at 0.30 s.
  The clip settles at 0.617 s (0.450 before), as the reference does.
- `VK_AIM_R`, `VK_AIM_GRIP`, `VK_AIM_L`: the hold, also the first key of the throw and of the cancel. The throw's keys to the release and the cancel's keys to 0.150 s keep the
  pinch (g, ax, side, roll; n and swv from `view_check keys emit`); their t, p, d, lunge, shift are as they were.
- Cross-fade between the pinch and the fist's grip: the fingers open 0.7 halfway (`VIEW_SEAT_OPEN`).
- `view_check track <clip> <end s>`: the knife and the wrists on a 960x540 screen per frame; `keys emit` prints the two new scalars.

### Measured
- Hold, ours - reference: tip (0, 0) px (before (-23, -12)), blade +0.2 degrees (before -8.2), blade's base (+1, +3) px (before (+64, +24)).
- Raise, 38 frames: tip error mean 51.3 px, max 413.3 (before 162.0 / 498.3); blade angle error mean 4.8 degrees, max 31.6 (before 38.3 / 179.2).
- Hands at the hold (skin masks): right hand's left edge +36 px, top -35 px, centroid (-5, -57) px; left hand's right edge -4 px, top +7 px (before -33, -44).
- `view_check.sh`: aim 0 joints out of range, 0 penetration, 0 detached; other clips' rows as before; fails on stab+twirl t=1.204 as it did before this pass (ring against the arm).
- fps (scene 5, novsync, 960x540): standing 188.6-195.2 (before 192.5-194.1), aim held 188.5-194.3 (before 186.4-192.3), aim loop 182.9-185.8 (before 181.9-184.8).
  `baseform.html` 783,647 bytes (780,551 before).

### Proof
- `recordings/knife/aim_pass1.mp4` (1920x540, 60 fps, 21 s): reference | ours three times and at a quarter speed, then reference | before.

### Gaps
- The right hand at the hold sits about 35 px (top) to 57 px (centroid) higher than the reference's: there the handle lies over the web of the thumb and the hand hangs below it.
- The kunai's blade is longer and 2.4x as wide as the reference's and its ring is the size of the fist; the hold is at 0.30 m instead of the reference's 0.22 m to keep it smaller.
- 0.317-0.350 s is an even blend (blade up to 32 degrees off); 0.383 and 0.400 s are not keyed.
- Throw and cancel start from the new hold with their old motion.

## Knife: aim loop (passes 2-5)
- Keys: `vk_aim_r` 38, `vk_aim_l` 39, one per reference frame (1/60 s), fitted to `~/sequences/knife_refs/aim_ref_marks.json` by `~/sequences/knife_refs/aimloop/r6/fit6.py`
  through `view_check probe` and written by `aimloop/apply_keys.py` (state: `aimloop/fit_state_r7.json`). `VK_AIM_R`, `VK_AIM_GRIP`, `VK_AIM_L` are the hold, the first key of the throw and of the cancel.
- Hold: knife's heel 0.54 m out, tip 17 degrees away, flat to the camera, tip up and left at 47 degrees; right hand behind and below, pinch at the finger tips (ax 1.35, side 0.036, roll 0, g 90 / 450),
  no lunge or shift; left hand open low at the left, back of the hand to the camera, z 0.44 m.
- The knife turns once in the fingers in frames 12-22 (g 687 -> 465, tip toward the camera in 12-14, away from 15); the idle's key carries spin 720. Frames 1-4: the idle's fist carried with the knife.
- Throw and aim-cancel keep the hold's pinch through their first keys (`aimloop/r6/throw_fit.py`): no change of depth or grip in one frame.
- `view_check probe` (stdin: keys in, one line of screen places / limits / pen / gap per frame out) and `VIEW_CLIP_QUAL` in `player_rig.c` (const in the game build) are the fitting tools.
- Verifier's verdict after pass 6: FAIL (22 of 90 frames by the second verifier, 29 by the first; the hold passes): `~/sequences/knife_refs/AimLoop.md` has the tables and the remaining defects.

## Knife: aim, right hand from the SOMA overlay (aim soma pass 1)
Replaces the right-hand keys described above; the left hand's keys, the idle, the knife and the view's field are unchanged. Reference: `recordings/knife/aim2_ref.mp4`, marks
`~/sequences/knife_refs/own/aim_marks3.json`. Notes and tools: `~/sequences/knife_refs/own/aim_soma/NOTES.md`.
- Clip time = (reference frame - 1) / 60 s; the hold is reached at 0.600 s.
- `VKey` has two more scalars. `pose`: row of `hand_pose` (five digits, four angles each) the right hand takes as it is; 0 = the fingers close by `curl` as in every other clip.
  `drop`: m the knife sits off the palm. With a pose the knife stays where the key has it (`knife_seat` does not move it).
- A cross-fade between a fist and a posed grip, or between two unlike posed grips, closes the digits on the knife instead of mixing angles; `roll` takes the short way round, as the knife's angle does.
- Hold: grip 0.39 m out, thumb along the handle's lower left edge, index over the upper right edge with its pad on the far face, ring in the hollow of the palm, other fingers loose behind.
- Throw (to 0.067 s) and aim-cancel (to 0.150 s) keep the hold's grip; only the arm moves.
- `view_check dump` prints the thumb's and the index finger's skin to knife distance and the hand as a `hand_pose` row; `probe` takes `P n a20` for a row.
- Measured, before -> after: hand's largest turn per frame 65 -> 19 degrees, knife's 98 -> 46; digit marks in the hold 130 -> 16 px (1920 wide), frames 8-14 305 -> 24, 16-28 209 -> 39;
  thumb and index skin 0.4 and 0.3 mm into the handle. `view_check.sh` PASS, random run 0 of 5384 frames (5 before).

### Aim soma pass 2
- Hold: the wrist 37 px lower on a 1080 px high screen, the hand turned about the grip, the knife where it was; the index finger lies against the handle (no window). Settle (frames 25-31) 26-57 px lower.
- Raise: the knife follows the tip and pommel of the footage; frames 13-16 it turns side-on in front of the opened hand. 41 keys: one per reference frame plus 13.5, 14.25, 14.5, 14.75.
  `view_mix` mixes the knife's `g`, `flip` and `roll` one by one, so near a flip of 70 degrees two keys a frame apart need keys between them.
- The wind-up and the cancel carry the knife as before with the new grip.
- Measured, pass 1 -> pass 2: knife tip error frames 8-14 150 -> 30 px, 14-16 401 -> 100, 16-28 195 -> 12; blade length on the screen at frame 15 51 -> 661 px; digit marks hold 16 -> 13 px,
  8-14 24 -> 37, 16-28 39 -> 36, 29-36 25 -> 32; largest turn per frame hand 18, knife 45 degrees. `view_check.sh` PASS, random run 0 of 5384.
- fps (scene 5, novsync, 960x540): standing 169.4-173.9 -> 170.5-174.4, aim held 169.0-172.1 -> 168.3-174.0.
- Gaps: at frame 15 the tip is 229 px past the reference's; the ring shows beside the hand in frames 24-30 (the reference knife has none); the wrist's height from frame 25 on is inferred, it is out of the reference's frame.
- Tools: `p2_raise.py`, `p2_dense.py`, `p2_emit.py` in `~/sequences/knife_refs/own/aim_soma`.

### Aim soma pass 3
- The hold's index finger: knuckle 30, middle 48, end 32 degrees (was 31, 74, 75), its pad against the upper right edge opposite the thumb. The hand turns 14.7 degrees about the knife; the knife's path and the wrist's height on the screen stay. The change fades in over frames 28 to 33 of the raise; the throw and the cancel start from the new hold.
- `view_check.sh` passes. Tools: `p3_mesh_final.py`, `p3_apply.py`, `p2_emit.py` in `~/sequences/knife_refs/own/aim_soma`.

### Aim soma pass 4
- The hold's index finger is almost straight: knuckle 45, middle 7, end 5 degrees (was 30, 48, 32). The hand goes over to the new hold in frames 24 to 33 of the raise and its grip on the knife is constant from frame 33; the knife's path stays. The throw and the cancel start from the new hold.
- `view_check.sh` passes. Tools: `p4_margin.py`, `p4_fade.py`, `p4_apply.py`, `p2_emit.py` in `~/sequences/knife_refs/own/aim_soma`.

### Aim soma pass 6
- Frames 23 to 26 of the raise have their own grip: thumb across the handle's near face, index along its upper edge, the other three behind it. The hand then closes on the hold's grip by frame 31. The knife's line follows the footage in frames 25 to 32. The hold is unchanged.
- The hand turns up to 27 degrees a frame while it closes. The ring shows below the hand until frame 29: it is wider than the handle of the reference knife.
- `view_check.sh` passes. Tools: `p5_wrap.py`, `p6_close.py`, `p6_apply.py`, `p2_emit.py` in `~/sequences/knife_refs/own/aim_soma`.

### Aim soma pass 7
- The elbow hangs lower in the hold (`swv` 23, was -22), so the hand continues the forearm: 6 degrees between them, 39 before. The hand, the digits and the knife are where they were. The elbow moves there over frames 27 to 32 of the raise.
- `view_check.sh` fails when the hold's hand is more than 15 degrees off the forearm (`BEND_TOL`).
- Tools: `p7_sweep.py`, `p7_apply.py`, `p2_emit.py` in `~/sequences/knife_refs/own/aim_soma`.

### Aim soma pass 8
- The knife sits 10 mm lower in the hold, along its own axis toward the ring. The hand and the digits are where they were. It slides there over frames 27 to 32 of the raise, and the throw and the cancel start from it.
- Tools: `p8_slide.py`, `p8_apply.py`, `p8_emit.py` in the same directory.

### Aim soma pass 10
- The knife is turned 45 degrees about its length in the hold, so its flat stands steeper to the ground. The hand and the arm are pass 8's in every frame; the thumb and the index are refitted. The knife is also tilted 2.3 degrees and shifted by less than 2 mm each way, because the ring's corner cut the palm.
- It turns over frames 27 to 32 of the raise, the digits move over 25 to 30. The throw and the cancel keep the hand's path.
- Tools: `p10_hold.py`, `p10_raise.py`, `p10_apply.py`, `p10_emit.py` in the same directory.

### Aim soma pass 11
- The knife is 10 mm further up its own length in the hold, which takes back the slide of pass 8. The angle, the hand and the digits are pass 10's.
- Tools: `p11_up.py`, `p11_emit.py` in the same directory.

### Aim soma pass 12: the knife 5 mm back down toward the ring
- User: "another half centimetre down", no validation asked. Half of pass 11's slide: p11_up.up(5) -> p12_final.pkl -> p11_emit.py. view_check.sh not run.

### Aim soma pass 13: the knife 10 mm further down toward the ring
- User: "another one cm", read as down like pass 12. 5 mm below pass 10: p11_up.up(-5) -> p13_final.pkl -> p11_emit.py. view_check.sh not run.

### Aim soma pass 14: the knife 16 mm up from pass 10
- User: "the finger is on the knifes edge". Pass 13 (5 mm below pass 10) put the blade through the index finger in every hold frame. From 16 mm up the index reading stops changing: the whole fingertip is past the heel, on the handle.
- p11_up.up(16) -> p14_final.pkl -> p11_emit.py. Passes 12 and 13 moved the wrong way.
