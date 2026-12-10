// main.c
// window and main loop: input, the 64 Hz ticks, then raytrace_ps2_test's render pipeline.
#include "game.h"

extern void ensure_half_target(Scene *s);
extern void ensure_half_face(Scene *s, int on);
extern void blur_half_target(Scene *s);
extern Texture2D denoise_half_target(Scene *s);

// Behind the rock only the passage's dark; what the clear shows is a pixel with no geometry.
#define CAVE_CLEAR ((Color){ 3, 2, 2, 255 })

void load_scene_preset(Scene *s, int preset) {
  svgf_reset(s);
  taa_reset(s);
  ris_reset(s);
  s->trace.preset = preset;
  s->spec = DEFAULT_SCENE_PRESETS[preset];
  generate_world(s);
  bvh_build(&s->bvh, s->world.tris, s->world.tri_count);
  bvh_upload(&s->bvh, s->world.tris, s->world.tri_count);
  init_world_meshes(s);
  vgi_build(s);
  light_build(s);
  if (s->trace.mode == TRACE_BRUTE && s->world.tri_count > BRUTE_FORCE_MAX_TRIS) s->trace.mode = TRACE_BVH;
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
    s->gpu.sky.materials[0].shader = s->light.lights ? s->gpu.sh_sky_night : s->gpu.sh_sky;
    DrawModel(s->gpu.sky, cam.position, 1.0f, WHITE);
    rlEnableBackfaceCulling(); rlEnableDepthMask();
    // The screen pass's vertex shader reads the per-corner reflection factor in every world
    // program, so the map is bound every frame: a vertex fetch from an unbound unit is undefined.
    rlActiveTextureSlot(REFL_MAP_UNIT);
    if (s->gpu.refl_map.id) rlEnableTexture(s->gpu.refl_map.id); else rlDisableTexture();
    rlActiveTextureSlot(0);
    draw_world(s, cam, half ? LIT_COMPOSITE : LIT_INLINE);
    // Free, the letters are drawn too: after the world, writing their own depth (draw.c).
    if (s->esc.free) draw_letters(s, vp);
  EndMode3D();
  return vp;
}

// The toggles, as in raytrace_ps2_test. Each one that changes the image drops every temporal
// history, which belongs to the setting that filled it.
static void toggles(Scene *s) {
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
  if (IsKeyPressed(KEY_G)) { s->light.noise_mode = (s->light.noise_mode + 1) % 3; reset = 1; }
  if (IsKeyPressed(KEY_P)) { s->light.path_trace = !s->light.path_trace; reset = 1; }
  if (IsKeyPressed(KEY_V)) { s->light.vgi = !s->light.vgi; vgi_reset(s); reset = 1; }
  // The fire cluster. A per-vertex sweep bakes the intensity it was traced against, so switching
  // has to restart it.
  if (IsKeyPressed(KEY_L)) { s->light.lights = !s->light.lights; if (s->light.vgi) vgi_reset(s); reset = 1; }
  if (IsKeyPressed(KEY_Y)) {
    s->light.light_sampling = (s->light.light_sampling + 1) % 4;
    if (s->light.light_sampling > 0) init_ris_programs(s);
    reset = 1;
  }
  if (IsKeyPressed(KEY_O)) { s->light.soft_fire = !s->light.soft_fire; reset = 1; }
  if (IsKeyPressed(KEY_X)) {
    s->light.taa_mode = (s->light.taa_mode + 1) % 4;
    init_taa_mode_programs(s, s->light.taa_mode);
    reset = 1;
  }
  if (IsKeyPressed(KEY_C)) { s->light.ray_cap = !s->light.ray_cap; reset = 1; }
  if (IsKeyPressed(KEY_M)) {
    s->light.reflections = !s->light.reflections;
    if (s->light.reflections) init_reflect_programs(s);
    reset = 1;
  }
  if (IsKeyPressed(KEY_U)) s->light.hud = !s->light.hud;
  if (reset) { svgf_reset(s); taa_reset(s); ris_reset(s); }
}

static void frame(void) {
  Scene *s = &g;
  sample_input(s);
  perf_frame(&s->perf);
  // A new screen size is a new layout: the column, the em and the glyph instances follow it.
  if (s->input.width != s->view.fit_w || s->input.height != s->view.fit_h) {
    fit_layout(s);
    svgf_reset(s); taa_reset(s); ris_reset(s);
  }
  toggles(s);
  update_fov(s);

  // Enter puts the chains back on (and gives the pointer back): the test loop for the escape.
  if (s->input.reshackle) {
    s->input.reshackle = 0;
    if (s->esc.free) { EnableCursor(); reshackle(s); svgf_reset(s); taa_reset(s); ris_reset(s); }
  }
  // The page asks for a pointer lock on click only while the body is free (app.js reads this).
  EM_ASM({ window["__wantLock"] = $0; }, s->esc.free);
  if (s->esc.free) {
    if (!s->input.pointer_locked) {
      if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) DisableCursor();
      s->input.mouse_dx = s->input.mouse_dy = 0.0f;
    } else {
      // Source's mouse pipeline: counts through the filter and the accel, then m_yaw * sensitivity.
      float mx, my;
      source_mouse_delta(&s->mouse, s->input.mouse_dx, s->input.mouse_dy, &mx, &my);
      source_mouse_scale(&s->mouse, &mx, &my);
      float yaw_deg = s->player.yaw * (180.0f / PI), pitch_deg = s->player.pitch * (180.0f / PI);
      source_mouse_apply(&s->mouse, &yaw_deg, &pitch_deg, mx, my);
      s->player.yaw = yaw_deg * (PI / 180.0f);
      s->player.pitch = pitch_deg * (PI / 180.0f);
    }
  } else {
    s->input.mouse_dx = s->input.mouse_dy = 0.0f;   // counts that arrive while chained are not saved up
  }
  // The history belongs to the view that filled it: the moment the chains break (and any change of
  // state) starts a new one.
  static int was_free = 0;
  if (s->esc.free != was_free) { was_free = s->esc.free; svgf_reset(s); taa_reset(s); ris_reset(s); }
  if (s->esc.free) ensure_letters(s);

  // Fixed 64 Hz ticks; the frame draws between the last two.
  float tick_dt = s->tick_dt;
  s->accum += s->input.dt;
  int n = 0;
  while (s->accum >= tick_dt && n < 8) { tick(s); s->accum -= tick_dt; n++; }
  if (n == 8) s->accum = 0.0f;
  float alpha = s->accum / tick_dt;

  const View *v = &s->view;
  const Fire *f = &s->fire;
  const Escape *E = &s->esc;
  const EscapeParams *EP = &s->esc_p;
  Camera3D cam = { .up = { 0, 1, 0 }, .projection = CAMERA_PERSPECTIVE };
  // Strain: the tremor grows with progress; a press jerks the head toward its side; the break
  // lurches and shakes for a moment. All offsets are in the camera's own plane (x right, y up).
  float t_now = E->t + alpha * tick_dt;
  float amp = 0.0f, roll = 0.0f;
  if (!E->free && E->progress > 0.0f) amp = Lerp(EP->shake_min, EP->shake_max, E->progress);
  if (E->free && E->shake_t > 0.0f) amp = EP->shake_max * (E->shake_t / EP->break_shake_time);
  float tt = E->free ? (E->free_t + alpha * tick_dt) : t_now;
  Vector2 shake = { amp * (2.0f * noise1(tt * EP->shake_hz) - 1.0f), amp * (2.0f * noise1(tt * EP->shake_hz + 53.0f) - 1.0f) };
  roll = (EP->roll_deg * (PI / 180.0f)) * (amp / EP->shake_max) * (2.0f * noise1(tt * EP->shake_hz + 97.0f) - 1.0f);
  cam.up = (Vector3){ sinf(roll), cosf(roll), 0.0f };
  Vector3 eye;
  if (!E->free) {
    Vector2 off = Vector2Lerp(v->off_prev, v->off, alpha);
    eye = (Vector3){ v->eye.x + off.x + E->kick + shake.x, v->eye.y + off.y + shake.y, v->eye.z };
    Vector3 tgt = v->target;
    tgt.x += tanf(E->yaw_kick * (PI / 180.0f)) * (v->eye.z - v->target.z);
    cam.target = tgt;
    cam.fovy = v->fovy;
  } else {
    eye = Vector3Lerp(s->player.prev_eye, eye_of(&s->player), alpha);
    Vector3 fwd = look_dir(s->player.yaw, s->player.pitch);
    Vector3 right = { cosf(s->player.yaw), 0.0f, sinf(s->player.yaw) };
    // The lurch of the break is a sideways jerk of the eye that springs back.
    eye = Vector3Add(eye, Vector3Add(Vector3Scale(right, E->kick), (Vector3){ 0.0f, shake.y, 0.0f }));
    eye = Vector3Add(eye, Vector3Scale(right, shake.x));
    cam.target = Vector3Add(eye, fwd);
    // The view opens from the seated 50 deg to the walking field of view as he stands.
    float k = Clamp(E->free_t / EP->fov_blend_time, 0.0f, 1.0f);
    k = k * k * (3.0f - 2.0f * k);
    cam.fovy = Lerp(v->fovy, v->fov_free, k);
  }
  cam.position = eye;
  s->frame.eye = eye;
  s->frame.fire = Vector3Lerp(f->prev.pos, f->now.pos, alpha);
  s->frame.flicker = Vector3Lerp(f->prev.flicker, f->now.flicker, alpha);
  s->frame.torch = Vector3Lerp(s->torch.prev_pos, s->torch.pos, alpha);
  s->frame.torch_rgb = Vector3Lerp(s->torch.prev_rgb, s->torch.rgb, alpha);
  text_frame(s, Lerp(s->scroll.prev, s->scroll.pos, alpha));

  // The eye's exposure follows the day (0 cave .. 1 open air): the ACES input scale eases between the
  // cave's and the day's. The sky box turns from the cave's passage to the day sky as he climbs the
  // last metres of the shaft (by height, so a gap in the rock never flashes blue).
  {
    const DaySpec *D = &s->day_spec;
    float d = s->esc.free ? s->day : 0.0f;
    s->frame.exposure = s->light.exposure * Lerp(1.0f, D->exposure_scale, d);
    float t = Clamp((eye.y - (s->way.y_top - D->sky_from)) / (D->sky_from - D->sky_to), 0.0f, 1.0f);
    s->frame.sky = s->esc.free ? t * t * (3.0f - 2.0f * t) : 0.0f;
    Shader sk[2] = { s->gpu.sh_sky, s->gpu.sh_sky_night };
    for (int i = 0; i < 2; i++) {
      SetShaderValue(sk[i], GetShaderLocation(sk[i], "u_day_dir"), &s->way.sun_dir, SHADER_UNIFORM_VEC3);
      SetShaderValue(sk[i], GetShaderLocation(sk[i], "u_day_amt"), &s->frame.sky, SHADER_UNIFORM_FLOAT);
      SetShaderValue(sk[i], GetShaderLocation(sk[i], "u_day_hor"), &D->horizon, SHADER_UNIFORM_VEC3);
      SetShaderValue(sk[i], GetShaderLocation(sk[i], "u_day_zen"), &D->zenith, SHADER_UNIFORM_VEC3);
    }
  }
  SetShaderValue(s->gpu.sh_sky, s->gpu.view_loc_sky, &eye, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.sh_sky_night, s->gpu.view_loc_sky_night, &eye, SHADER_UNIFORM_VEC3);
  bind_trace_data(s);
  int traced = s->light.bounce && s->trace.mode == TRACE_BVH;
  // Work list item 9 needs the bounce target's normal + distance plane, so its modes run the half
  // pass even when the bounce itself has nothing to trace (bounce off, brute force). A per-vertex
  // sweep owns the screen and draws no aux plane, so the reservoir modes fall back to the grid
  // while V is on; the HUD's star marks that.
  int ris_want = s->light.lights && s->light.light_sampling > 0 && !s->light.vgi && s->gpu.ris.ready &&
                 s->trace.mode != TRACE_BRUTE;   // brute force walks no lights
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
  if (s->light.lights) { light_update(s); light_bind(s); }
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
        ClearBackground(CAVE_CLEAR);
        vp = draw_scene(s, cam, half);
        EndTextureMode();
        taa_msaa_resolve(s);
      } else {
        BeginTextureMode(s->gpu.taa_cur);
        rlActiveDrawBuffers(1);
        ClearBackground(CAVE_CLEAR);
        vp = draw_scene(s, cam, half);
        EndTextureMode();
      }
      taa_resolve_msaa(s, vp, eye);
    } else {
      BeginTextureMode(s->gpu.taa_cur);
      rlActiveDrawBuffers(1);
      ClearBackground(CAVE_CLEAR);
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
      ClearBackground(CAVE_CLEAR);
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
  InitWindow(960, 540, "cave_test");
  rlSetClipPlanes(0.05, 1500.0);
  g.input.width = GetScreenWidth();
  g.input.height = GetScreenHeight();
  InitGame();
  // simulate_infinite_loop = 0 so main returns and the timing call below runs. g is global.
  emscripten_set_main_loop(frame, 0, 0);
  if (g.perf.vsync_off) emscripten_set_main_loop_timing(EM_TIMING_SETTIMEOUT, 0);
  return 0;
}
