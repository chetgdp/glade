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
