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
