// main.c
// window and main loop.
#include "game.h"

static void frame(void) {
  Scene *s = &g;
  if (IsKeyPressed(KEY_B)) s->light.bounce = !s->light.bounce;
  if (IsKeyPressed(KEY_H)) s->light.half_res = !s->light.half_res;
  if (IsKeyPressed(KEY_N)) s->light.blur = !s->light.blur;
  sample_input(s);
  update_fov(s);
  perf_frame(&s->perf);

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
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_bounce_loc, &s->light.bounce, SHADER_UNIFORM_INT);
  float full[2] = { (float)GetRenderWidth(), (float)GetRenderHeight() };
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_full_loc, full, SHADER_UNIFORM_VEC2);
  int half = s->light.bounce && s->light.half_res;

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
      draw_world(s, cam, 1);
    EndMode3D();
    EndTextureMode();
    if (s->light.blur) blur_half_target(s);
    rlEnableColorBlend();
    rlActiveTextureSlot(HALF_UNIT); rlEnableTexture(s->gpu.half.texture.id); rlActiveTextureSlot(0);
  }
  BeginDrawing();
  ClearBackground((Color){ 214, 227, 235, 255 });
  BeginMode3D(cam);
    rlDisableDepthMask(); rlDisableBackfaceCulling();
    DrawModel(s->gpu.sky, cam.position, 1.0f, WHITE);
    rlEnableBackfaceCulling(); rlEnableDepthMask();
    draw_world(s, cam, half ? 2 : 0);
  EndMode3D();
  draw_hud(s);
  EndDrawing();
  perf_end_gpu();
}

int main(void) {
  SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
  InitWindow(960, 540, "raylib_3D_test");
  rlSetClipPlanes(0.1, 1500.0);
  g.input.width = GetScreenWidth();
  g.input.height = GetScreenHeight();
  update_fov(&g);
  InitGame();

  init_shaders(&g);
  perf_init(&g.perf);

  g.gpu.sky = LoadModelFromMesh(GenMeshCube(900, 900, 900));
  g.gpu.sky.materials[0].shader = g.gpu.sh_sky;
  g.gpu.ground = LoadModelFromMesh(GenMeshPlane(1400, 1400, 1, 1));
  g.gpu.ground.materials[0].shader = g.gpu.sh_lit;

  DisableCursor(); // deferred until the next user click (browser requirement)
  emscripten_set_main_loop(frame, 0, 1);
  return 0;
}
