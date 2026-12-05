// main.c
// window, main loop, and the keepalive exports used by the verify scripts.
#include "game.h"

EMSCRIPTEN_KEEPALIVE int rl_frames(void) { return g.frames; }
EMSCRIPTEN_KEEPALIVE int rl_locked(void) { return EM_ASM_INT({ return (document.pointerLockElement === Module.canvas) ? 1 : 0; }); }
EMSCRIPTEN_KEEPALIVE float rl_pitch(void) { return g.player.pitch; }
EMSCRIPTEN_KEEPALIVE float rl_yaw(void) { return g.player.yaw; }
EMSCRIPTEN_KEEPALIVE float rl_x(void) { return g.player.feet.x; }
EMSCRIPTEN_KEEPALIVE float rl_y(void) { return g.player.feet.y + g.player.eye_h; }   // eye
EMSCRIPTEN_KEEPALIVE float rl_z(void) { return g.player.feet.z; }
EMSCRIPTEN_KEEPALIVE float rl_fovx(void) { return g.view.fov_h_deg; }
EMSCRIPTEN_KEEPALIVE float rl_fovy(void) { return g.view.fov_v_deg; }
EMSCRIPTEN_KEEPALIVE float rl_aspect(void) { return g.view.aspect; }
EMSCRIPTEN_KEEPALIVE float rl_feet_y(void) { return g.player.feet.y; }
EMSCRIPTEN_KEEPALIVE float rl_hspeed(void) { Vector3 v = g.player.vel; return sqrtf(v.x * v.x + v.z * v.z); }
EMSCRIPTEN_KEEPALIVE float rl_vy(void) { return g.player.vel.y; }
EMSCRIPTEN_KEEPALIVE float rl_stamina(void) { return g.move.stamina; }
// bit 0 grounded, 1 crouching, 2 sliding, 3 dashing, 4 ground dash; bits 8+ mode
EMSCRIPTEN_KEEPALIVE int rl_state(void) {
  const MoveState *m = &g.move;
  return m->grounded | (m->crouching << 1) | (m->sliding << 2) | (g.dash.active << 3) |
         (g.dash.ground << 4) | ((int)m->mode << 8);
}

static void frame(void) {
  Scene *s = &g;
  sample_input(s);
  update_fov(s);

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
  SetShaderValue(s->gpu.sh_ground, s->gpu.view_loc_ground, vp, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.sh_sky, s->gpu.view_loc_sky, vp, SHADER_UNIFORM_VEC3);

  BeginDrawing();
  ClearBackground((Color){ 214, 227, 235, 255 });
  BeginMode3D(cam);
    rlDisableDepthMask(); rlDisableBackfaceCulling();
    DrawModel(s->gpu.sky, cam.position, 1.0f, WHITE);
    rlEnableBackfaceCulling(); rlEnableDepthMask();
    DrawModel(s->gpu.ground, (Vector3){ cam.position.x, 0, cam.position.z }, 1.0f, WHITE);
    for (int i = 0; i < s->buildings.count; i++) draw_building(&s->buildings.items[i]);
    draw_pads(&s->pads);
  EndMode3D();
  draw_hud(s);
  EndDrawing();
  s->frames++;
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

  g.gpu.sky = LoadModelFromMesh(GenMeshCube(900, 900, 900));
  g.gpu.sky.materials[0].shader = g.gpu.sh_sky;
  g.gpu.ground = LoadModelFromMesh(GenMeshPlane(1400, 1400, 1, 1));
  g.gpu.ground.materials[0].shader = g.gpu.sh_ground;

  DisableCursor(); // deferred until the next user click (browser requirement)
  emscripten_set_main_loop(frame, 0, 1);
  return 0;
}
