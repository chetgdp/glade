// main.c
// window and main loop.
#include "game.h"

extern void ensure_half_target(Scene *s);
extern void ensure_half_face(Scene *s, int on);
extern void blur_half_target(Scene *s);
extern Texture2D denoise_half_target(Scene *s);

// Every program that includes trace.fs carries the player's capsule; the depth programs have no
// such uniform and SetShaderValue ignores their -1 location.
static void set_pill(struct Lit *l, const float a[4], const float b[4], const float c[3]) {
  SetShaderValue(l->sh, l->pill_a_loc, a, SHADER_UNIFORM_VEC4);
  SetShaderValue(l->sh, l->pill_b_loc, b, SHADER_UNIFORM_VEC4);
  SetShaderValue(l->sh, l->pill_col_loc, c, SHADER_UNIFORM_VEC3);
}

void load_scene_preset(Scene *s, int preset) {
  svgf_reset(s);
  taa_reset(s);
  ris_reset(s);
  s->trace.preset = preset;
  s->spec = DEFAULT_SCENE_PRESETS[preset];
  generate_world(s);
  collide_build(s);
  bvh_build(&s->bvh, s->world.tris, s->world.tri_count);
  bvh_upload(&s->bvh, s->world.tris, s->world.tri_count);
  init_world_meshes(s);
  cars_build(s);    // work list item 10: the object BVHs, packed textures and car meshes
  vgi_build(s);
  light_build(s);   // work list item 3: the lights the generator just recorded, laid out in cells
  Player *p = &s->player;
  p->feet = (Vector3){ 0, 0, 0 };
  p->vel = (Vector3){ 0, 0, 0 };
  p->yaw = 0.0f;
  p->pitch = 0.10f;
  p->prev_eye = eye_of(p);
  s->move.grounded = 1;
  s->knife = (Knife){ 0 };
  s->enemy = (Enemy){ .feet = { 0.0f, 0.0f, -12.0f }, .live = s->spec.layout == SCENE_MOVEMENT, .hp = ENEMY_HP };
  s->move.mode = MODE_WALK;
  if (s->trace.mode == TRACE_BRUTE && s->world.tri_count > BRUTE_FORCE_MAX_TRIS) s->trace.mode = TRACE_BVH;
}

// Unlit red target: box body, pyramid crit zone on top.
static void draw_enemy(const Scene *s) {
  const Enemy *e = &s->enemy;
  if (!e->live) return;
  float h = ENEMY_HALF, top = e->feet.y + ENEMY_BODY_H;
  int flash = e->hit_t > 0.0f;
  DrawCube((Vector3){ e->feet.x, e->feet.y + ENEMY_BODY_H * 0.5f, e->feet.z }, 2.0f * h, ENEMY_BODY_H, 2.0f * h, flash ? WHITE : (Color){ 200, 0, 0, 255 });
  Vector3 a = { e->feet.x, top + ENEMY_CRIT_H, e->feet.z };
  Vector3 c[4] = { { e->feet.x - h, top, e->feet.z - h }, { e->feet.x + h, top, e->feet.z - h },
                   { e->feet.x + h, top, e->feet.z + h }, { e->feet.x - h, top, e->feet.z + h } };
  Color pc = flash ? WHITE : (Color){ 255, 40, 40, 255 };
  for (int i = 0; i < 4; i++) DrawTriangle3D(a, c[(i + 1) & 3], c[i], pc);
}

// Unlit tetrahedron, tip at the knife position, base trailing along the throw direction.
static void draw_knife(const Scene *s) {
  const Knife *k = &s->knife;
  if (Vector3Length(k->dir) < 1e-5f) return;  // never thrown yet
  Vector3 tip = Vector3Lerp(k->prev_pos, k->pos, s->move.accum / s->params.tick_dt);
  Vector3 d = k->dir;
  Vector3 u = fabsf(d.y) < 0.9f ? (Vector3){ 0, 1, 0 } : (Vector3){ 1, 0, 0 };
  Vector3 r = Vector3Normalize(Vector3CrossProduct(d, u));
  u = Vector3CrossProduct(r, d);
  if (k->state == KNIFE_RETURNING) {
    // [chosen] two full rolls per beat while it flies back
    float a = (k->t - k->ret_t0) / s->params.beat * 4.0f * PI;
    Vector3 r2 = Vector3Add(Vector3Scale(r, cosf(a)), Vector3Scale(u, sinf(a)));
    u = Vector3CrossProduct(r2, d);
    r = r2;
  }
  Vector3 base = Vector3Subtract(tip, Vector3Scale(d, 0.25f));
  float w = 0.07f;
  Vector3 b0 = Vector3Add(base, Vector3Scale(u, w));
  Vector3 b1 = Vector3Add(base, Vector3Add(Vector3Scale(u, -0.5f * w), Vector3Scale(r, 0.866f * w)));
  Vector3 b2 = Vector3Add(base, Vector3Add(Vector3Scale(u, -0.5f * w), Vector3Scale(r, -0.866f * w)));
  Color c = { 0, 255, 0, 255 };
  rlDisableBackfaceCulling();
  DrawTriangle3D(tip, b0, b1, c);
  DrawTriangle3D(tip, b1, b2, c);
  DrawTriangle3D(tip, b2, b0, c);
  DrawTriangle3D(b0, b2, b1, c);
  rlDrawRenderBatchActive();
  rlEnableBackfaceCulling();
}

// Sky box then the world, into whichever target is bound. Both passes take the same jittered
// projection, so the composite samples the bounce target exactly where it was traced. Returns
// the frame's view-projection (jittered while TAA is on), which the resolve reprojects through.
static Matrix draw_scene(Scene *s, Camera3D cam, int half) {
  Matrix vp;
  BeginMode3D(cam);
    taa_jitter_projection(s);
    vp = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
    rlDisableDepthMask(); rlDisableBackfaceCulling();
    DrawModel(s->gpu.sky, cam.position, 1.0f, WHITE);
    rlEnableBackfaceCulling(); rlEnableDepthMask();
    // Work list item 8: the screen pass's vertex shader reads the per-corner reflection factor, and
    // the draw path's #defines reach only the fragment source, so the fetch runs in every world
    // program. The map is therefore bound every frame, not just while the toggle is on: a vertex
    // fetch from an unbound unit is undefined, and the map is a bind here, not a pass.
    rlActiveTextureSlot(REFL_MAP_UNIT);
    if (s->gpu.refl_map.id) rlEnableTexture(s->gpu.refl_map.id); else rlDisableTexture();
    rlActiveTextureSlot(0);
    draw_world(s, cam, half ? LIT_COMPOSITE : LIT_INLINE);
    draw_knife(s);
    draw_enemy(s);
  EndMode3D();
  return vp;
}

static void frame(void) {
  Scene *s = &g;
  sample_input(s);
  update_fov(s);
  perf_frame(&s->perf);

  for (int k = 0; k < SCENE_PRESETS; k++)
    if (IsKeyPressed(KEY_ONE + k) && k != s->trace.preset) load_scene_preset(s, k);
  int reset = 0;
  if (IsKeyPressed(KEY_T)) {
    s->trace.mode = (s->trace.mode + 1) % 3;
    if (s->trace.mode == TRACE_BRUTE && s->world.tri_count > BRUTE_FORCE_MAX_TRIS) s->trace.mode = TRACE_OFF;
    reset = 1;
  }

  if (IsKeyPressed(KEY_B)) { s->light.bounce = !s->light.bounce; reset = 1; }
  if (IsKeyPressed(KEY_H)) { s->light.bounce_div = s->light.bounce_div == 1 ? 2 : s->light.bounce_div == 2 ? 4 : 1; reset = 1; }
  if (IsKeyPressed(KEY_N)) { s->light.blur_mode = (s->light.blur_mode + 1) % 5; reset = 1; }
  if (IsKeyPressed(KEY_R)) { s->light.ray_step = (s->light.ray_step + 1) % BOUNCE_RAY_STEPS; reset = 1; }
  if (IsKeyPressed(KEY_K)) { s->light.bounce_shadow_stride = s->light.bounce_shadow_stride >= 32 ? 1 : s->light.bounce_shadow_stride * 2; reset = 1; }
  if (IsKeyPressed(KEY_U)) { s->params.tick_dt = s->params.tick_dt == 1.0f / 64.0f ? 1.0f / 128.0f : s->params.tick_dt == 1.0f / 128.0f ? 1.0f / 32.0f : 1.0f / 64.0f; s->move.accum = 0.0f; }
  if (IsKeyPressed(KEY_G)) { s->light.noise_mode = (s->light.noise_mode + 1) % 3; reset = 1; }
  if (IsKeyPressed(KEY_P)) { s->light.path_trace = !s->light.path_trace; reset = 1; }
  if (IsKeyPressed(KEY_V)) { s->light.vgi = !s->light.vgi; vgi_reset(s); reset = 1; }
  // Work list item 3: the light grid (lamps and windows). The sky and the key light belong to the
  // day-night cycle in both sets, and the lamps never reach the per-vertex sweep, so it keeps going.
  if (IsKeyPressed(KEY_L)) { s->light.lights = !s->light.lights; reset = 1; }
  // Day-night cycle: J pauses it, , and . scrub back and forward while held. A scrub moves the key
  // light faster than the temporal histories can follow, so they restart on every scrubbed frame;
  // the per-vertex sweep blends toward the new key on its own (vgi_frame).
  if (IsKeyPressed(KEY_J)) s->sky.paused = !s->sky.paused;
  // Sun brightness steps (DEFAULT_SUN_BRIGHT): a step changes the lit image at once, like a scrub,
  // so the temporal histories restart the same way.
  if (IsKeyPressed(KEY_I)) {
    s->sky.sun_step = (s->sky.sun_step + 1) % SUN_BRIGHT_STEPS;
    reset = 1;
  }
  int scrub = (IsKeyDown(KEY_PERIOD) ? 1 : 0) - (IsKeyDown(KEY_COMMA) ? 1 : 0);
  sky_frame(s, s->input.dt, scrub);
  if (s->sky.scrubbing) reset = 1;
  // Work list item 9: the many-light sampling mode. The programs compile on the first press that
  // leaves the grid, so a page that never samples keeps its exact startup. Any mode change drops
  // the temporal reservoir, which belongs to the mode that filled it.
  if (IsKeyPressed(KEY_Y)) {
    s->light.light_sampling = (s->light.light_sampling + 1) % 4;
    if (s->light.light_sampling > 0) init_ris_programs(s);
    reset = 1;
  }
  // Work list item 4: the sun disk. The half pass's bounce NEE traces the same disk, so the bounce
  // target changes and an SVGF history from the other setting is stale.
  if (IsKeyPressed(KEY_O)) { s->light.soft_sun = !s->light.soft_sun; reset = 1; }
  // Work list items 5 and 12: full-frame TAA. X cycles off, mode 1 (item 5), mode 2 (variance
  // clipping + Catmull-Rom) and mode 3 (MSAA frame + lighting-only accumulation). Every mode also
  // advances the noise seed, so the 1-sample soft shadow and the bounce grain average out instead
  // of freezing in place.
  if (IsKeyPressed(KEY_X)) {
    s->light.taa_mode = (s->light.taa_mode + 1) % 4;
    init_taa_mode_programs(s, s->light.taa_mode);
    reset = 1;
  }
  // Work list item 7: the bounce ray length cap changes the bounce target, so a history from the
  // other setting is stale.
  if (IsKeyPressed(KEY_C)) { s->light.ray_cap = !s->light.ray_cap; reset = 1; }
  // Work list item 8: reflections. The mirror programs are compiled on the first toggle, so a page
  // that never presses M keeps its exact startup and its exact cost. The mirror ray itself is
  // deterministic, but the image changes, so both temporal histories are dropped.
  if (IsKeyPressed(KEY_M)) {
    s->light.reflections = !s->light.reflections;
    if (s->light.reflections) init_reflect_programs(s);
    reset = 1;
  }
  // Work list item 10: moving cars. The object-aware world set and the motion-vector reprojection
  // programs compile on the first press, so a page that never presses Q keeps its exact startup.
  // The first frame after enabling takes the current transforms as the previous ones, so it has
  // no motion and no history jump.
  if (IsKeyPressed(KEY_Q)) {
    s->light.cars = !s->light.cars;
    if (s->light.cars) {
      init_object_programs(s);
      s->cars.prev_valid = 0;
    }
    reset = 1;
  }
  if (reset) { svgf_reset(s); taa_reset(s); ris_reset(s); }

  // Click captures the pointer (browsers require a gesture). After that, movement
  // alone looks around. Escape releases the lock. No button hold required.
  if (!s->input.pointer_locked) {
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) DisableCursor();
  } else {
    // Accumulate movementX/Y in JS: raylib's locked GetMouseDelta only keeps the
    // last mousemove of the frame, so it drops motion when several events arrive.
    float mouse_x, mouse_y;
    source_mouse_delta(&s->mouse, s->input.mouse_dx, s->input.mouse_dy, &mouse_x, &mouse_y);
    source_mouse_scale(&s->mouse, &mouse_x, &mouse_y);
    float yaw_deg = s->player.yaw * (180.0f / PI);
    float pitch_deg = s->player.pitch * (180.0f / PI);
    source_mouse_apply(&s->mouse, &yaw_deg, &pitch_deg, mouse_x, mouse_y);
    s->player.yaw = yaw_deg * (PI / 180.0f);
    s->player.pitch = pitch_deg * (PI / 180.0f);
  }

  // Fixed-rate movement ticks (32, 64 or 128 Hz; powers of 2 keep dt exact in binary).
  // Key edges wait for the next tick, so none are lost on frames that run zero ticks.
  // The catch-up cap is 0.125 s of sim time at any rate.
  float tick = s->params.tick_dt;
  int max_ticks = (int)(0.125f / tick);
  s->move.accum += s->input.dt;
  int n = 0;
  while (s->move.accum >= tick && n < max_ticks) {
    move_tick(s, s->input.keys, s->input.pressed);
    s->input.pressed = 0;
    s->input.released = 0;
    s->move.accum -= tick;
    n++;
  }
  if (n == max_ticks) s->move.accum = 0.0f;

  Vector3 eye = Vector3Lerp(s->player.prev_eye, eye_of(&s->player), s->move.accum / tick);
  Vector3 fwd = look_dir(s->player.yaw, s->player.pitch);
  Camera3D cam = {
    .position = eye,
    .target = { eye.x + fwd.x, eye.y + fwd.y, eye.z + fwd.z },
    .up = { 0, 1, 0 },
    .fovy = s->view.fov_v_deg,
    .projection = CAMERA_PERSPECTIVE
  };

  float vp[3] = { eye.x, eye.y, eye.z };
  // The pill follows the interpolated eye so it moves at frame rate like the camera; the sim
  // feet only advance at 64 Hz and made the shadow step on strafes. Render-only.
  Vector3 cur_eye = eye_of(&s->player);
  Vector3 feet = { s->player.feet.x + eye.x - cur_eye.x, s->player.feet.y + eye.y - cur_eye.y, s->player.feet.z + eye.z - cur_eye.z };
  float pill_r = s->buildings.player_radius;
  float pill_a[4] = { feet.x, feet.y + pill_r, feet.z, pill_r };
  float pill_b[4] = { feet.x, feet.y + s->player.eye_h, feet.z, 0.0f };
  float pill_col[3] = { 0.72f, 0.78f, 0.86f };
  SetShaderValue(s->gpu.sh_sky, s->gpu.view_loc_sky, vp, SHADER_UNIFORM_VEC3);
  for (int p = 0; p < 4; p++) {
    SetShaderValue(s->gpu.lit[p].sh, s->gpu.lit[p].view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_path[p].sh, s->gpu.lit_path[p].view_loc, vp, SHADER_UNIFORM_VEC3);
    set_pill(&s->gpu.lit[p], pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_path[p], pill_a, pill_b, pill_col);
  }
  SetShaderValue(s->gpu.lit_vgi.sh, s->gpu.lit_vgi.view_loc, vp, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.lit_face.sh, s->gpu.lit_face.view_loc, vp, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.lit_path_face.sh, s->gpu.lit_path_face.view_loc, vp, SHADER_UNIFORM_VEC3);
  set_pill(&s->gpu.lit_vgi, pill_a, pill_b, pill_col);
  set_pill(&s->gpu.lit_face, pill_a, pill_b, pill_col);
  set_pill(&s->gpu.lit_path_face, pill_a, pill_b, pill_col);
  if (s->light.lights) {
    for (int p = 0; p < 4; p++) {
      SetShaderValue(s->gpu.lit_night[p].sh, s->gpu.lit_night[p].view_loc, vp, SHADER_UNIFORM_VEC3);
      SetShaderValue(s->gpu.lit_path_night[p].sh, s->gpu.lit_path_night[p].view_loc, vp, SHADER_UNIFORM_VEC3);
      set_pill(&s->gpu.lit_night[p], pill_a, pill_b, pill_col);
      set_pill(&s->gpu.lit_path_night[p], pill_a, pill_b, pill_col);
    }
    SetShaderValue(s->gpu.lit_vgi_night.sh, s->gpu.lit_vgi_night.view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_face_night.sh, s->gpu.lit_face_night.view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_path_face_night.sh, s->gpu.lit_path_face_night.view_loc, vp, SHADER_UNIFORM_VEC3);
    set_pill(&s->gpu.lit_vgi_night, pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_face_night, pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_path_face_night, pill_a, pill_b, pill_col);
  }
  // Work list item 10: the object-aware set is a second compile of every world program, so it
  // needs the same per-frame camera the static set gets above; otherwise viewPos stays 0 and the
  // view distance, the face orientation and the reflection direction are all measured from the
  // world origin once the player walks away.
  if (s->gpu.obj_ready) {
    for (int p = 0; p < 4; p++) {
      SetShaderValue(s->gpu.lit_obj[p].sh, s->gpu.lit_obj[p].view_loc, vp, SHADER_UNIFORM_VEC3);
      SetShaderValue(s->gpu.lit_path_obj[p].sh, s->gpu.lit_path_obj[p].view_loc, vp, SHADER_UNIFORM_VEC3);
      SetShaderValue(s->gpu.lit_night_obj[p].sh, s->gpu.lit_night_obj[p].view_loc, vp, SHADER_UNIFORM_VEC3);
      SetShaderValue(s->gpu.lit_path_night_obj[p].sh, s->gpu.lit_path_night_obj[p].view_loc, vp, SHADER_UNIFORM_VEC3);
      set_pill(&s->gpu.lit_obj[p], pill_a, pill_b, pill_col);
      set_pill(&s->gpu.lit_path_obj[p], pill_a, pill_b, pill_col);
      set_pill(&s->gpu.lit_night_obj[p], pill_a, pill_b, pill_col);
      set_pill(&s->gpu.lit_path_night_obj[p], pill_a, pill_b, pill_col);
    }
    SetShaderValue(s->gpu.lit_face_obj.sh, s->gpu.lit_face_obj.view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_path_face_obj.sh, s->gpu.lit_path_face_obj.view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_face_night_obj.sh, s->gpu.lit_face_night_obj.view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_path_face_night_obj.sh, s->gpu.lit_path_face_night_obj.view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_vgi_obj.sh, s->gpu.lit_vgi_obj.view_loc, vp, SHADER_UNIFORM_VEC3);
    SetShaderValue(s->gpu.lit_vgi_night_obj.sh, s->gpu.lit_vgi_night_obj.view_loc, vp, SHADER_UNIFORM_VEC3);
    set_pill(&s->gpu.lit_face_obj, pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_path_face_obj, pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_face_night_obj, pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_path_face_night_obj, pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_vgi_obj, pill_a, pill_b, pill_col);
    set_pill(&s->gpu.lit_vgi_night_obj, pill_a, pill_b, pill_col);
  }
  // Work list item 8: the mirror programs exist only after the first M toggle.
  if (s->gpu.refl_ready) {
    struct Lit *rp[12] = { &s->gpu.lit_refl, &s->gpu.lit_inline_refl, &s->gpu.lit_vgi_refl,
                           &s->gpu.lit_refl_night, &s->gpu.lit_inline_refl_night,
                           &s->gpu.lit_vgi_refl_night };
    int n = 6;
    // Work list item 10's follow-up: the object-aware mirror programs need the same camera, or a
    // mirror ray away from the spawn is measured from the world origin (item 10's viewPos bug).
    if (s->gpu.refl_obj_ready) {
      rp[n++] = &s->gpu.lit_refl_obj;
      rp[n++] = &s->gpu.lit_inline_refl_obj;
      rp[n++] = &s->gpu.lit_vgi_refl_obj;
      rp[n++] = &s->gpu.lit_refl_night_obj;
      rp[n++] = &s->gpu.lit_inline_refl_night_obj;
      rp[n++] = &s->gpu.lit_vgi_refl_night_obj;
    }
    for (int i = 0; i < n; i++) {
      SetShaderValue(rp[i]->sh, rp[i]->view_loc, vp, SHADER_UNIFORM_VEC3);
      set_pill(rp[i], pill_a, pill_b, pill_col);
    }
  }
  // Work list item 9: the reservoir screen programs read the camera for the fog and the face
  // orientation, and the mirror variant for its reflection direction. They were missing from every
  // viewPos list, so both measured all of it from the world origin; fixed here, and the object
  // variants (work list item 10) are added beside them.
  if (s->gpu.ris.ready) {
    struct Lit *rp[4] = { &s->gpu.lit_ris, &s->gpu.lit_refl_ris, NULL, NULL };
    int n = 2;
    if (s->gpu.ris_obj_ready) {
      rp[2] = &s->gpu.lit_ris_obj;
      rp[3] = &s->gpu.lit_refl_ris_obj;
      n = 4;
    }
    for (int i = 0; i < n; i++) {
      SetShaderValue(rp[i]->sh, rp[i]->view_loc, vp, SHADER_UNIFORM_VEC3);
      set_pill(rp[i], pill_a, pill_b, pill_col);
    }
  }
  // Work list item 10: one frame of driving before anything is drawn; the top-level tree and the
  // instance records are rebuilt here. Off, this is a single branch.
  cars_update(s, s->input.dt);
  sky_upload(s);
  bind_trace_data(s);
  int traced = s->light.bounce && s->trace.mode == TRACE_BVH;
  // Work list item 9 needs the bounce target's normal + distance plane, so its modes run the half
  // pass even when the bounce itself has nothing to trace (bounce off, brute force). A per-vertex
  // sweep owns the screen and draws no aux plane, so the reservoir modes fall back to the grid
  // while V is on; the HUD's star marks that.
  int ris_want = s->light.lights && s->light.light_sampling > 0 && !s->light.vgi && s->gpu.ris.ready &&
                 s->trace.mode != TRACE_BRUTE;   // brute force has no room for one light, let alone 473
  s->gpu.ris.ran = 0;
  // Work list item 1 replaces the per-pixel bounce outright: no half target, no filter, one slice
  // of the vertex sweep and a vertex shader that reads the finished light.
  int per_vertex = traced && s->light.vgi;
  int half = (traced && !s->light.vgi) || ris_want;   // every bounce_div (full included) goes through the bounce target and its filters
  Matrix view_proj = { 0 };

  perf_begin_gpu();
  if (per_vertex) vgi_frame(s);
  // The world program samples the vertex light whenever the mode is selected, even while the
  // sweep is paused by brute force, so the bind is not tied to the sweep running.
  if (s->light.vgi) vgi_bind(s);
  if (half) {
    // The reservoir chain reconstructs world positions from the normal + distance plane, so it
    // needs that attachment whatever the filter mode. The filters themselves still follow N.
    int aux = s->light.blur_mode >= 2 || ris_want;
    int face = s->light.blur_mode == 4;      // the face-aware a-trous also needs the face id plane
    ensure_half_target(s);
    ensure_half_face(s, face);
    // Unbound while rendering into it: WebGL rejects a draw whose program samples its own target.
    rlActiveTextureSlot(HALF_UNIT); rlDisableTexture();
    rlActiveTextureSlot(AUX_UNIT); rlDisableTexture();
    rlActiveTextureSlot(FACE_UNIT); rlDisableTexture();
    rlActiveTextureSlot(0);
    BeginTextureMode(s->gpu.half);
    rlActiveDrawBuffers(face ? 3 : aux ? 2 : 1);   // attachment 1 normal plane, 2 face id plane
    ClearBackground((Color){ 0, 0, 0, 0 });   // a = 0 marks texels with no geometry
    // Blending off: alpha carries the view distance, not coverage.
    rlDisableColorBlend();
    BeginMode3D(cam);
      taa_jitter_projection(s);
      view_proj = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
      draw_world(s, cam, face ? LIT_HALF_AUX_FACE : aux ? LIT_HALF_AUX : LIT_HALF);
    EndMode3D();
    EndTextureMode();
    // The accumulator reads the finished half target and the normal plane, and writes its own
    // history, so it runs after the half FBO is released.
    if (s->light.blur_mode == 3) temporal_accumulate(s, view_proj, eye);
    Texture2D bounce = s->gpu.half.texture;
    if (s->light.blur_mode == 1) blur_half_target(s);
    else if (s->light.blur_mode >= 2) bounce = denoise_half_target(s);
    rlEnableColorBlend();
    rlActiveTextureSlot(HALF_UNIT); rlEnableTexture(bounce.id); rlActiveTextureSlot(0);
  }
  // Work list item 9: build this frame's reservoir from the geometry plane the half pass wrote.
  // It runs after the filters (they borrow the same units) and before light_bind, which hands the
  // light records back to the screen program.
  if (ris_want) ris_frame(s, view_proj, eye);
  // Work list item 3: only the pass that reaches the screen reads the light grid, and the bounce
  // filters borrow the same two texture units for their own planes, so it is bound here, after
  // them, and nowhere else.
  if (s->light.lights) light_bind(s);
  // Work list item 5: one jittered frame into its own target, resolved into the history; work list
  // item 12 adds mode 2 (same frame, better resolve) and mode 3 (a 4x MSAA frame, no jitter, only
  // the shading accumulated). A resolve that failed to compile falls back to mode 1 rather than
  // drawing with no shader. The HUD is drawn after the blit, on the screen, so it is never
  // jittered or accumulated.
  int taa = s->light.taa_mode;
  if (taa == 2 && !s->gpu.sh_taa2.id) taa = 1;
  if (taa == 3 && !s->gpu.sh_taa_msaa.id) taa = 1;
  if (taa != 0) {
    ensure_taa_targets(s);
    Matrix vp = { 0 };
    if (taa == 3) {
      // The geometry gets the 4x MSAA the window had before X. Colour and depth resolve into
      // taa_cur in one blit, so the temporal pass reads the same depth texture mode 1 uses.
      if (ensure_msaa_target(s)) {
        RenderTexture2D t = { 0 };
        t.id = s->gpu.msaa_fbo;
        t.texture.width = s->gpu.msaa_w;
        t.texture.height = s->gpu.msaa_h;
        BeginTextureMode(t);
        rlActiveDrawBuffers(1);
        ClearBackground((Color){ 214, 227, 235, 255 });
        vp = draw_scene(s, cam, half);
        EndTextureMode();
        taa_msaa_resolve(s);
      } else {
        BeginTextureMode(s->gpu.taa_cur);
        rlActiveDrawBuffers(1);
        ClearBackground((Color){ 214, 227, 235, 255 });
        vp = draw_scene(s, cam, half);
        EndTextureMode();
      }
      taa_resolve_msaa(s, vp, eye);
    } else {
      BeginTextureMode(s->gpu.taa_cur);
      rlActiveDrawBuffers(1);
      ClearBackground((Color){ 214, 227, 235, 255 });
      vp = draw_scene(s, cam, half);
      EndTextureMode();
      if (taa == 2) taa_resolve2(s, vp, eye);
      else taa_resolve(s, vp, eye);
    }
    BeginDrawing();
      ClearBackground(BLACK);
      taa_blit(s);
      draw_hud(s);
    EndDrawing();
  } else {
    BeginDrawing();
      ClearBackground((Color){ 214, 227, 235, 255 });
      draw_scene(s, cam, half);
      draw_hud(s);
    EndDrawing();
  }
  perf_end_gpu();
  // Without vsync nothing stops the CPU queuing frames ahead of the GPU; finishing here makes
  // frame time equal the frame's real cost instead of queue depth.
  if (s->perf.vsync_off) EM_ASM(GLctx.finish());
}

int main(void) {
  SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
  InitWindow(960, 540, "baseform");
  rlSetClipPlanes(0.1, 1500.0);
  g.input.width = GetScreenWidth();
  g.input.height = GetScreenHeight();
  update_fov(&g);
  InitGame();
  sky_frame(&g, 0.0f, 0);   // the Sky block holds the start hour before the first program links

  init_shaders(&g);
  load_scene_preset(&g, g.trace.preset);
  if (g.light.cars) { init_object_programs(&g); g.cars.prev_valid = 0; }   // MEASUREMENT ONLY
  perf_init(&g.perf);

  g.gpu.sky = LoadModelFromMesh(GenMeshCube(900, 900, 900));
  g.gpu.sky.materials[0].shader = g.gpu.sh_sky;

  DisableCursor(); // deferred until the next user click (browser requirement)
  // simulate_infinite_loop = 0 so main returns and the timing call below runs. g is global.
  emscripten_set_main_loop(frame, 0, 0);
  if (g.perf.vsync_off) emscripten_set_main_loop_timing(EM_TIMING_SETTIMEOUT, 0);
  return 0;
}
