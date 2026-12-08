// main.c
// window and main loop.
#include "game.h"

extern void ensure_half_target(Scene *s);
extern void blur_half_target(Scene *s);

void load_scene_preset(Scene *s, int preset) {
  s->trace.preset = preset;
  s->spec = DEFAULT_SCENE_PRESETS[preset];
  generate_world(s);
  bvh_build(&s->bvh, s->world.tris, s->world.tri_count);
  bvh_upload(&s->bvh, s->world.tris, s->world.tri_count);
  init_world_meshes(s);
  Player *p = &s->player;
  p->feet = (Vector3){ 0, 0, 0 };
  p->vel = (Vector3){ 0, 0, 0 };
  p->yaw = 0.0f;
  p->pitch = 0.10f;
  p->prev_eye = eye_of(p);
  s->move.grounded = 1;
  s->move.mode = MODE_WALK;
  if (s->trace.mode == TRACE_BRUTE && s->world.tri_count > BRUTE_FORCE_MAX_TRIS) s->trace.mode = TRACE_BVH;
}

static void frame(void) {
  Scene *s = &g;
  sample_input(s);
  update_fov(s);
  perf_frame(&s->perf);

  for (int k = 0; k < SCENE_PRESETS; k++)
    if (IsKeyPressed(KEY_ONE + k) && k != s->trace.preset) load_scene_preset(s, k);
  if (IsKeyPressed(KEY_T)) {
    s->trace.mode = (s->trace.mode + 1) % 3;
    if (s->trace.mode == TRACE_BRUTE && s->world.tri_count > BRUTE_FORCE_MAX_TRIS) s->trace.mode = TRACE_OFF;
  }

  if (IsKeyPressed(KEY_B)) s->light.bounce = !s->light.bounce;
  if (IsKeyPressed(KEY_H)) s->light.bounce_div = s->light.bounce_div == 1 ? 2 : s->light.bounce_div == 2 ? 4 : 1;
  if (IsKeyPressed(KEY_N)) s->light.blur = !s->light.blur;
  if (IsKeyPressed(KEY_R)) s->light.ray_step = (s->light.ray_step + 1) % BOUNCE_RAY_STEPS;
  if (IsKeyPressed(KEY_K)) s->light.bounce_shadow_stride = s->light.bounce_shadow_stride >= 32 ? 1 : s->light.bounce_shadow_stride * 2;
  if (IsKeyPressed(KEY_G)) s->light.blue_noise = !s->light.blue_noise;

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

  // Fixed 64 Hz movement ticks. Key edges wait for the next tick, so none are lost
  // on frames that run zero ticks.
  float tick = s->params.tick_dt;
  s->move.accum += s->input.dt;
  int n = 0;
  while (s->move.accum >= tick && n < 8) {
    move_tick(s, s->input.keys, s->input.pressed);
    s->input.pressed = 0;
    s->input.released = 0;
    s->move.accum -= tick;
    n++;
  }
  if (n == 8) s->move.accum = 0.0f;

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
  SetShaderValue(s->gpu.sh_sky, s->gpu.view_loc_sky, vp, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_view_loc, vp, SHADER_UNIFORM_VEC3);
  bind_trace_data(s);
  int traced = s->light.bounce && s->trace.mode == TRACE_BVH;
  int half = traced && s->light.bounce_div > 1;

  perf_begin_gpu();
  if (half) {
    ensure_half_target(s);
    // Unbound while rendering into it: WebGL rejects a draw whose program samples its own target.
    rlActiveTextureSlot(HALF_UNIT); rlDisableTexture(); rlActiveTextureSlot(0);
    BeginTextureMode(s->gpu.half);
    ClearBackground((Color){ 0, 0, 0, 0 });   // a = 0 marks texels with no geometry
    // Blending off: alpha carries the view distance, not coverage.
    rlDisableColorBlend();
    BeginMode3D(cam);
      int m1 = 1;
      SetShaderValue(s->gpu.sh_lit, s->gpu.lit_mode_loc, &m1, SHADER_UNIFORM_INT);
      draw_world(s, cam);
    EndMode3D();
    EndTextureMode();
    if (s->light.blur) blur_half_target(s);
    rlEnableColorBlend();
    rlActiveTextureSlot(HALF_UNIT); rlEnableTexture(s->gpu.half.texture.id); rlActiveTextureSlot(0);
  }
  int main_mode = half ? 2 : 0;
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_mode_loc, &main_mode, SHADER_UNIFORM_INT);
  BeginDrawing();
  ClearBackground((Color){ 214, 227, 235, 255 });
  BeginMode3D(cam);
    rlDisableDepthMask(); rlDisableBackfaceCulling();
    DrawModel(s->gpu.sky, cam.position, 1.0f, WHITE);
    rlEnableBackfaceCulling(); rlEnableDepthMask();
    draw_world(s, cam);
  EndMode3D();
  draw_hud(s);
  EndDrawing();
  perf_end_gpu();
  // Without vsync nothing stops the CPU queuing frames ahead of the GPU; finishing here makes
  // frame time equal the frame's real cost instead of queue depth.
  if (s->perf.vsync_off) EM_ASM(GLctx.finish());
}

int main(void) {
  SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
  InitWindow(960, 540, "raytrace_ps2_test");
  rlSetClipPlanes(0.1, 1500.0);
  g.input.width = GetScreenWidth();
  g.input.height = GetScreenHeight();
  update_fov(&g);
  InitGame();

  init_shaders(&g);
  load_scene_preset(&g, g.trace.preset);
  perf_init(&g.perf);

  g.gpu.sky = LoadModelFromMesh(GenMeshCube(900, 900, 900));
  g.gpu.sky.materials[0].shader = g.gpu.sh_sky;

  DisableCursor(); // deferred until the next user click (browser requirement)
  // simulate_infinite_loop = 0 so main returns and the timing call below runs. g is global.
  emscripten_set_main_loop(frame, 0, 0);
  if (g.perf.vsync_off) emscripten_set_main_loop_timing(EM_TIMING_SETTIMEOUT, 0);
  return 0;
}
