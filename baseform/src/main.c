// main.c
// window and main loop.
#include "game.h"
#include "rlgl.h"

extern void ensure_half_target(Scene *s);
extern void ensure_half_face(Scene *s, int on);
extern void blur_half_target(Scene *s);
extern Texture2D denoise_half_target(Scene *s);

// The enemy skeleton as traced capsules, posed once per frame and shared by the trace uniforms and
// the raster draw so both see the same bones. Joint 0 is the ground root; the 0-1 bone would be a
// stick from the hips to the floor, so bones start at joint 2.
#define BONE_FIRST 2
#define BONE_COUNT (30 - BONE_FIRST)
#define BONE_R 0.03f
#define GHOSTS 3
static struct {
  float a[BONE_COUNT][4], b[BONE_COUNT][4], bound[4], col[3];
  // Raster only: earlier held poses, faded, as motion blur for the 24 fps animation.
  Vector3 ga[GHOSTS][BONE_COUNT], gb[GHOSTS][BONE_COUNT];
  int n;
} g_bones;
static int g_hud = 1;
// The player's body (player_rig.c). F cycles the pose, E the debug camera; ?rig=N and ?cam3=N set
// them for an unattended recorder.
static int g_rig = RIG_LIVE; // F cycles RIG_LIVE, RIG_CLIP, RIG_TPOSE, RIG_HIDDEN
static int g_cam3;           // 0 first person, 1 behind the body, 2 in front of it looking back, 3 from its right side
static int g_view_on;        // first person: the view arms were posed this frame, and the knife in their right hand
static Vector3 g_view_knife[4]; // its tip, then the columns d, r, u (the view model's size and field of view)
static int g_holster;          // first person: the knife is put away (0 toggles; an attack or the aim takes it out)
static int g_rig_trace = 1;  // ?bodytrace=0: shadow rays see the capsule, not the body's triangles (an A/B switch)
static Vector3 g_rig_feet;   // the body's feet this frame, interpolated like the camera

// Every program that includes trace.fs carries the player's capsule and the enemy bones; the depth
// programs have no such uniforms and SetShaderValue ignores their -1 location.
static void set_pill(struct Lit *l, const float a[4], const float b[4], const float c[3]) {
  SetShaderValue(l->sh, l->pill_a_loc, a, SHADER_UNIFORM_VEC4);
  SetShaderValue(l->sh, l->pill_b_loc, b, SHADER_UNIFORM_VEC4);
  SetShaderValue(l->sh, l->pill_col_loc, c, SHADER_UNIFORM_VEC3);
  SetShaderValue(l->sh, l->bone_n_loc, &g_bones.n, SHADER_UNIFORM_INT);
  if (!g_bones.n) return;
  SetShaderValueV(l->sh, l->bone_a_loc, g_bones.a, SHADER_UNIFORM_VEC4, BONE_COUNT);
  SetShaderValueV(l->sh, l->bone_b_loc, g_bones.b, SHADER_UNIFORM_VEC4, BONE_COUNT);
  SetShaderValue(l->sh, l->bone_bound_loc, g_bones.bound, SHADER_UNIFORM_VEC4);
  SetShaderValue(l->sh, l->bone_col_loc, g_bones.col, SHADER_UNIFORM_VEC3);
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
  player_rig_reset();
  init_world_meshes(s);
  vgi_build(s);
  light_build(s);   // work list item 3: the lights the generator just recorded, laid out in cells
  Player *p = &s->player;
  p->feet = (Vector3){ 0, 0, 0 };
  p->vel = (Vector3){ 0, 0, 0 };
  p->yaw = 0.0f;
  p->pitch = 0.10f;
  // The map's spawn stands on a flat meadow in the hills west of the river, looking north-east:
  // the river, the mesas across it, the volcano and the east end of the massif.
  if (s->spec.layout == SCENE_MAP) {
    float th;
    Vector3 tn;
    p->feet.x = DEFAULT_MAP.spawn_x;
    p->feet.z = DEFAULT_MAP.spawn_z;
    if (terrain_height(s, p->feet.x, p->feet.z, &th, &tn)) p->feet.y = th;
    p->yaw = DEFAULT_MAP.spawn_yaw;
    p->pitch = 0.0f;
  }
  p->prev_eye = eye_of(p);
  s->move.grounded = 1;
  s->knife = (Knife){ 0 };
  s->enemies = (Enemies){ 0 };   // off until Q
  s->move.mode = MODE_WALK;
  if (s->trace.mode == TRACE_BRUTE && s->world.tri_count > BRUTE_FORCE_MAX_TRIS) s->trace.mode = TRACE_BVH;
}

// Health is the colour: the body fades from full green toward grey as hp drops, by the fraction
// (1 - hp / ENEMY_HP) * grey_at_zero. Grey is the colour's own luminance.
static Vector3 enemy_health_col(Vector3 full, int hp) {
  float t = 1.0f - (float)hp / (float)ENEMY_HP;
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  t *= DEFAULT_ENEMIES.grey_at_zero;
  float lum = 0.299f * full.x + 0.587f * full.y + 0.114f * full.z;
  return Vector3Lerp(full, (Vector3){ lum, lum, lum }, t);
}

static void bones_update(Scene *s) {
  g_bones.n = 0;
  for (int i = 0; i < MAX_ENEMIES; i++) {
    const Enemy *e = &s->enemies.items[i];
    if (!e->live) continue;
    CeleryPose p;
    celery_pose(e->anim_t + s->move.accum, e->feet, e->face, &p);
    // The body material's albedo in display space, faded toward grey with health.
    const Vector3 a = DEFAULT_ENEMIES.body.albedo;
    Vector3 full = { powf(a.x, 1.0f / 2.2f), powf(a.y, 1.0f / 2.2f), powf(a.z, 1.0f / 2.2f) };
    Vector3 c = e->hit_t > 0.0f ? (Vector3){ 1, 1, 1 } : enemy_health_col(full, e->hp);
    g_bones.col[0] = c.x; g_bones.col[1] = c.y; g_bones.col[2] = c.z;
    Vector3 lo = p.joint[BONE_FIRST], hi = lo;
    for (int j = BONE_FIRST; j < 30; j++) {
      Vector3 u = p.joint[celery_bone_parent(j)], v = p.joint[j];
      float *a = g_bones.a[j - BONE_FIRST], *b = g_bones.b[j - BONE_FIRST];
      a[0] = u.x; a[1] = u.y; a[2] = u.z; a[3] = BONE_R;
      b[0] = v.x; b[1] = v.y; b[2] = v.z; b[3] = 0.0f;
      lo = Vector3Min(lo, Vector3Min(u, v)); hi = Vector3Max(hi, Vector3Max(u, v));
    }
    Vector3 m = Vector3Scale(Vector3Add(lo, hi), 0.5f);
    g_bones.bound[0] = m.x; g_bones.bound[1] = m.y; g_bones.bound[2] = m.z;
    g_bones.bound[3] = 0.5f * Vector3Distance(lo, hi) + BONE_R;
    g_bones.n = BONE_COUNT;
    for (int g = 0; g < GHOSTS; g++) {
      CeleryPose q;
      celery_pose(e->anim_t + s->move.accum - (float)(g + 1) / 24.0f, e->feet, e->face, &q);
      for (int j = BONE_FIRST; j < 30; j++) {
        g_bones.ga[g][j - BONE_FIRST] = q.joint[celery_bone_parent(j)];
        g_bones.gb[g][j - BONE_FIRST] = q.joint[j];
      }
    }
    break; // the shader holds one skeleton; MAX_ENEMIES is 1
  }
}

// The primary view draws the same bone capsules the tracer uses: a red body with dark outlines.
static void draw_enemies(void) {
  Color body = ColorFromNormalized((Vector4){ g_bones.col[0], g_bones.col[1], g_bones.col[2], 1.0f });
  Color line = (Color){ 18, 10, 10, 255 };
  for (int k = 0; k < g_bones.n; k++) {
    Vector3 u = { g_bones.a[k][0], g_bones.a[k][1], g_bones.a[k][2] };
    Vector3 v = { g_bones.b[k][0], g_bones.b[k][1], g_bones.b[k][2] };
    DrawCapsule(u, v, BONE_R, 8, 4, body);
    DrawCapsuleWires(u, v, BONE_R * 1.02f, 8, 4, line);   // [chosen] slightly larger so the body does not hide the lines
  }
  // Oldest ghost first and faintest, so newer copies blend over it.
  for (int g = GHOSTS - 1; g >= 0; g--) {
    Color c = body; c.a = (unsigned char)(110 / (g + 2));
    for (int k = 0; k < g_bones.n; k++) DrawCapsule(g_bones.ga[g][k], g_bones.gb[g][k], BONE_R, 6, 3, c);
  }
}

// KNIFE_LEN and KNIFE_W (game.h) size the knife: both views and the traced copy draw the same shape.
// A point given in view space (right, up, forward from the eye) on this frame's first-person camera.
static Vector3 view_point(const Scene *s, Vector3 v) {
  const Player *pl = &s->player;
  float cp = cosf(pl->pitch), sp = sinf(pl->pitch), sy = sinf(pl->yaw), cy = cosf(pl->yaw);
  Vector3 fwd = { sy * cp, sp, -cy * cp }, right = { cy, 0.0f, sy }, up = { -sy * sp, cp, cy * sp };
  Vector3 eye = Vector3Lerp(pl->prev_eye, eye_of(pl), s->move.accum / s->params.tick_dt);
  return Vector3Add(eye, Vector3Add(Vector3Scale(right, v.x), Vector3Add(Vector3Scale(up, v.y), Vector3Scale(fwd, v.z))));
}

// The held knife's tip and direction this frame.
static void knife_held(const Scene *s, Vector3 *tip, Vector3 *d) {
  const Knife *k = &s->knife;
  *tip = view_point(s, Vector3Lerp(k->prev_view, k->view, s->move.accum / s->params.tick_dt));
  *d = Vector3Subtract(view_point(s, k->view_dir), view_point(s, (Vector3){ 0, 0, 0 }));
}

// The kunai (knife.c) is placed by its tip, its direction d, and the two axes across it: r along
// the blade's width, u along its thickness. A thrown knife keeps its world place in every view.
// A held one is drawn in first person as the view model, in the right hand of the view arms
// (player_rig_view); one flying back ends its flight there.
// From outside (the debug cameras) the game's point is in part beyond the arm's
// reach, so there the held knife is the one fixed to the body's right hand joint (player_rig_knife),
// which the shadow rays trace in every view.
static void draw_knife(const Scene *s, Vector3 eye) {
  const Knife *k = &s->knife;
  // The view arms hold the knife: as large as the view model, in its field of view.
  if (k->held && g_view_on) {
    if (Vector3LengthSqr(g_view_knife[1]) > 0.0f) knife_draw(s, eye, g_view_knife[0], g_view_knife[1], g_view_knife[2], g_view_knife[3]);   // not while the hand is out of the frame
    return;
  }
  if (Vector3Length(k->dir) < 1e-5f) return;  // never thrown yet
  Vector3 v[4];   // tip, then the base's three corners
  Vector3 tip, d, r, u;
  float size = 1.0f;
  if (k->held && g_cam3 && g_rig && player_rig_knife(v)) {
    tip = v[0];
    Vector3 base = Vector3Scale(Vector3Add(v[1], Vector3Add(v[2], v[3])), 1.0f / 3.0f);
    d = Vector3Normalize(Vector3Subtract(tip, base));
    u = Vector3Normalize(Vector3Subtract(v[1], base));   // the base's first corner is on the back of the hand
  } else {
    float a = s->move.accum / s->params.tick_dt;
    tip = Vector3Lerp(k->prev_pos, k->pos, a);
    d = k->dir;
    if (k->held) knife_held(s, &tip, &d);
    u = fabsf(d.y) < 0.9f ? (Vector3){ 0, 1, 0 } : (Vector3){ 1, 0, 0 };
    r = Vector3Normalize(Vector3CrossProduct(d, u));
    u = Vector3CrossProduct(d, r);
    if (k->state == KNIFE_RETURNING || k->state == KNIFE_AWAY) {   // AWAY and not held: the tick it landed on
      // [chosen] two full rolls per beat while it flies back
      float roll = (k->t - k->ret_t0) / s->params.beat * 4.0f * PI;
      u = Vector3Add(Vector3Scale(u, cosf(roll)), Vector3Scale(r, sinf(roll)));
      if (g_view_on) {
        // The game's flight ends at its own point; the view's ends in the hand that is up to catch it,
        // turning and growing into the knife that hand will hold over the last of the way.
        float ru = fminf(fmaxf((k->t - s->params.tick_dt + s->move.accum - k->ret_t0) / (k->back - k->ret_t0), 0.0f), 1.0f);
        float in = ru * ru * ru * ru, len = Vector3Length(g_view_knife[1]);
        Vector3 way = Vector3Subtract(g_view_knife[0], k->from);
        tip = Vector3Add(k->from, Vector3Scale(way, ru * ru));
        if (Vector3Length(way) > 1e-5f) d = Vector3Normalize(way);
        if (len > 1e-5f) {
          d = Vector3Normalize(Vector3Lerp(d, Vector3Scale(g_view_knife[1], 1.0f / len), in));
          u = Vector3Lerp(u, Vector3Normalize(g_view_knife[3]), in);
          size = 1.0f + (len - 1.0f) * in;
        }
      }
    } else if (g_view_on && !k->held) {
      // First person: the flight starts from the knife in the view model's hand on the frame of the release.
      Vector3 tv[4] = { tip, d, Vector3CrossProduct(u, d), u };
      if (player_rig_view_thrown(tv)) {
        tip = tv[0];
        size = Vector3Length(tv[1]);
        d = Vector3Scale(tv[1], 1.0f / size);
        u = Vector3Normalize(tv[3]);
      }
    }
  }
  r = Vector3Normalize(Vector3CrossProduct(u, d));
  u = Vector3CrossProduct(d, r);
  knife_draw(s, eye, tip, Vector3Scale(d, size), Vector3Scale(r, size), Vector3Scale(u, size));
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
    // The screen pass's vertex shader reads the per-corner material in every screen program, so
    // the map is bound every frame: a vertex fetch from an unbound unit is undefined.
    rlActiveTextureSlot(MAT_MAP_UNIT);
    if (s->gpu.mat_map.id) rlEnableTexture(s->gpu.mat_map.id); else rlDisableTexture();
    rlActiveTextureSlot(0);
    draw_world(s, cam, half ? LIT_COMPOSITE : LIT_INLINE);
    draw_knife(s, cam.position);
    draw_enemies();
    // First person draws only the view model, the knife and the idle arms; the traced shadow still carries the body.
    if (g_rig && g_cam3) player_rig_draw(s);
    if (!g_cam3) player_rig_view_draw(s);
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
  if (IsKeyPressed(KEY_Z)) g_hud = !g_hud;
  // Work list item 3: the light grid (lamps and windows). The sky and the key light belong to the
  // day-night cycle in both sets, and the lamps never reach the per-vertex sweep, so it keeps going.
  if (IsKeyPressed(KEY_L)) {
    // The arena: cycle auto (the day-night fade), forced on, forced off.
    if (s->spec.layout == SCENE_VERTICAL) s->light.lamp_override = (s->light.lamp_override + 1) % 3;
    else s->light.lights = !s->light.lights;
    reset = 1;
  }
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
  // ?spawn=1 and ?hud=0 let an unattended recorder set up the scene without key presses.
  static int url_checked;
  if (!url_checked) {
    url_checked = 1;
    if (EM_ASM_INT(return /[?&]spawn=1/.test(location.search) ? 1 : 0;)) enemies_spawn(s);
    if (EM_ASM_INT(return /[?&]hud=0/.test(location.search) ? 1 : 0;)) g_hud = 0;
    int rig = EM_ASM_INT({ var m = /[?&]rig=([0-3])/.exec(location.search); return m ? parseInt(m[1]) : -1; });
    if (rig >= 0) g_rig = rig;
    if (EM_ASM_INT(return /[?&]bodytrace=0/.test(location.search) ? 1 : 0;)) g_rig_trace = 0;
    g_cam3 = EM_ASM_INT({ var m = /[?&]cam3=([123])/.exec(location.search); return m ? parseInt(m[1]) : 0; });
  }
  if (IsKeyPressed(KEY_Q)) enemies_spawn(s);
  if (IsKeyPressed(KEY_F)) g_rig = (g_rig + 1) % 4;
  if (IsKeyPressed(KEY_E)) { g_cam3 = (g_cam3 + 1) % 4; reset = 1; }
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

  // ?pos=1 publishes the feet to the page, so a headless recorder can check where the body is
  // on the terrain without a window.
  static int pos_hook;
  if (pos_hook == 0) pos_hook = EM_ASM_INT(return /[?&]pos=1/.test(location.search) ? 1 : -1;);
  // The parentheses keep the array's commas inside EM_ASM's one code argument.
  if (pos_hook > 0) EM_ASM((window["__pos"] = [$0, $1, $2]), s->player.feet.x, s->player.feet.y, s->player.feet.z);

  Vector3 eye = Vector3Lerp(s->player.prev_eye, eye_of(&s->player), s->move.accum / tick);
  Vector3 fwd = look_dir(s->player.yaw, s->player.pitch);
  Camera3D cam = {
    .position = eye,
    .target = { eye.x + fwd.x, eye.y + fwd.y, eye.z + fwd.z },
    .up = { 0, 1, 0 },
    .fovy = s->view.fov_v_deg,
    .projection = CAMERA_PERSPECTIVE
  };
  // ?top=1 replaces the view with one from straight above the map's centre, north up, high enough
  // to hold all of scene 5, and switches the distance fog off: a plan of the map for a screenshot.
  static int top_view;
  if (top_view == 0) top_view = EM_ASM_INT(return /[?&]top=1/.test(location.search) ? 1 : -1;);
  if (top_view > 0) {
    eye = (Vector3){ 0.0f, 1.04f * DEFAULT_MAP.half / tanf(0.5f * s->view.fov_v_deg * (PI / 180.0f)), 0.0f };
    fwd = (Vector3){ 0.0f, -1.0f, 0.0f };
    cam.position = eye;
    cam.target = (Vector3){ 0.0f, 0.0f, 0.0f };
    cam.up = (Vector3){ 0.0f, 0.0f, -1.0f };
    float off = 1.0f;
    Shader sh[11];
    for (int p = 0; p < 4; p++) { sh[p] = s->gpu.lit[p].sh; sh[4 + p] = s->gpu.lit_path[p].sh; }
    sh[8] = s->gpu.lit_vgi.sh; sh[9] = s->gpu.lit_face.sh; sh[10] = s->gpu.lit_path_face.sh;
    for (int i = 0; i < 11; i++) SetShaderValue(sh[i], GetShaderLocation(sh[i], "u_fog_off"), &off, SHADER_UNIFORM_FLOAT);
  }
  // The body stands under the first-person eye whichever view is drawn (as the capsule does).
  Vector3 fp_eye = eye;
  g_rig_feet = Vector3Add(s->player.feet, Vector3Subtract(fp_eye, eye_of(&s->player)));
  // Debug view of the body from 3.2 m, level with its chest. [chosen]
  if (g_cam3 && top_view <= 0) {
    float sy = sinf(s->player.yaw), cy = cosf(s->player.yaw);
    float along = g_cam3 == 1 ? -3.2f : g_cam3 == 2 ? 3.2f : 0.0f, across = g_cam3 == 3 ? 3.2f : 0.0f;
    cam.target = (Vector3){ g_rig_feet.x, g_rig_feet.y + 1.0f, g_rig_feet.z };
    eye = (Vector3){ cam.target.x + along * sy + across * cy, cam.target.y + 0.3f, cam.target.z - along * cy + across * sy };
    cam.position = eye;
  }

  float vp[3] = { eye.x, eye.y, eye.z };
  // The pill follows the interpolated eye so it moves at frame rate like the camera; the sim
  // feet only advance at the tick rate and made the shadow step on strafes. Render-only.
  Vector3 cur_eye = eye_of(&s->player);
  Vector3 feet = { s->player.feet.x + fp_eye.x - cur_eye.x, s->player.feet.y + fp_eye.y - cur_eye.y, s->player.feet.z + fp_eye.z - cur_eye.z };
  float pill_r = s->buildings.player_radius;
  float pill_a[4] = { feet.x, feet.y + pill_r, feet.z, pill_r };
  float pill_b[4] = { feet.x, feet.y + s->player.eye_h, feet.z, 0.0f };
  float pill_col[3] = { 0.72f, 0.78f, 0.86f };
  bones_update(s);
  if (g_rig) {
    float sy = sinf(s->player.yaw), cy = cosf(s->player.yaw);
    RigMove mv = { s->move.grounded, s->player.vel.y, s->params.jump_speed,
                   s->player.vel.x * sy - s->player.vel.z * cy, s->player.vel.x * cy + s->player.vel.z * sy,
                   s->move.mode == MODE_WALK && s->move.crouching, s->move.mode == MODE_WALK && s->move.sliding,
                   s->dash.active && s->dash.ground ? fminf(fmaxf(s->dash.t / s->params.ground_dash_time, 1e-6f), 1.0f) : 0.0f,
                   s->dash.active && !s->dash.ground ? fminf(fmaxf(s->dash.t / s->params.air_dash_time, 1e-6f), 1.0f) : 0.0f,
                   s->move.mode == MODE_WALK && s->air.from_dash_jump ? s->params.dash_jump_vspeed : 0.0f,
                   s->move.mode == MODE_WALK && !s->move.grounded && s->air.down_dashes > 0 ? s->params.down_dash_speed : 0.0f,
                   s->move.mode == MODE_WALK && !s->move.grounded ? s->air.jumps : 0,
                   s->move.mode == MODE_WALK && !s->move.grounded ? s->air.wall_jumps : 0, 0.0f,
                   s->move.mode == MODE_WALK && !s->move.grounded ? s->air.wall_hold_t : 0.0f,
                   s->move.mode == MODE_MANTLE ? fminf(fmaxf(s->mantle.t / s->mantle.duration, 1e-6f), 1.0f) : 0.0f };
    // The wall of a wall jump is looked up on the frame the count goes up, the wall of a wall hold
    // on every frame the hold's timer has grown (once per tick). The body has left it by up to a
    // frame's travel, so the reach is wider than the game's own; a miss leaves a wall jump facing
    // the view and a hold facing the wall it had. A mantle faces the ledge the game climbs.
    static int wall_n;
    static float wall_yaw, hold_t;
    if (mv.wjump > wall_n || mv.whold > hold_t) {
      Vector3 n = { 0, 0, 0 };
      if (wall_probe(s, 1.5f, &n) <= 1.5f) wall_yaw = atan2f(-n.x, n.z);
      else if (mv.wjump > wall_n) wall_yaw = s->player.yaw;
    }
    if (mv.mantle > 0.0f) wall_yaw = atan2f(s->mantle.dir.x, -s->mantle.dir.z);
    wall_n = mv.wjump;
    hold_t = mv.whold;
    mv.wall = wall_yaw - s->player.yaw;
    // The knife arm. The mode follows knife_tick: a swipe or a thrust while its clock runs, the
    // aim point with the aim button down, else the guard; out of the hand the throw, then the catch.
    // knife_held says whether the hand has the knife: the rig fixes it to the hand joint then.
    const Knife *k = &s->knife;
    if (k->held) {
      Vector3 tip, d;
      knife_held(s, &tip, &d);
      mv.grip = Vector3Subtract(tip, Vector3Scale(d, KNIFE_LEN));
      float u = k->melee ? k->t / ((k->melee == 1 ? 0.25f : 0.5f) * s->params.beat) : 1.0f;
      mv.knife = k->throw_t > 0.0f ? RIG_KNIFE_THROWN : u < 1.0f ? (k->melee == 1 ? RIG_KNIFE_SWIPE : RIG_KNIFE_STAB) :
                 k->state == KNIFE_READY && (s->input.keys & BIND_AIM) ? RIG_KNIFE_AIM : RIG_KNIFE_GUARD;
      mv.knife_u = k->throw_t > 0.0f ? k->throw_t + s->move.accum : k->melee == 1 ? u : sinf(u * PI);
    } else if (k->state == KNIFE_RETURNING) {
      mv.knife = RIG_KNIFE_CATCH;
      mv.grip = view_point(s, (Vector3){ 0.52f, 0.40f, 0.6f });   // [from update.c] knife_hand, where the return flight ends
    } else if (k->state == KNIFE_FLYING || k->state == KNIFE_STUCK) {
      mv.knife = RIG_KNIFE_THROWN;
      mv.knife_u = KNIFE_RELEASE + k->t + s->move.accum;
    }
    mv.knife_held = k->held;
    mv.view = !g_cam3;
    player_rig_pose(&s->bvh, g_rig_trace, g_rig_feet, s->player.yaw, g_rig, (float)GetTime(), &mv);
    // ?pos=1 also publishes, in m: the hand-fixed knife's base to the right hand joint, and the
    // game's view-space base (the first-person view model's) to that joint.
    Vector3 kv[4], hand;
    if (pos_hook > 0 && k->held && player_rig_knife(kv) && player_rig_hand(&hand)) {
      Vector3 base = Vector3Scale(Vector3Add(kv[1], Vector3Add(kv[2], kv[3])), 1.0f / 3.0f);
      EM_ASM((window["__knife"] = [$0, $1, $2]), Vector3Distance(base, hand), Vector3Distance(mv.grip, hand), mv.knife);
    }
  }
  else player_rig_untrace(&s->bvh);
  // First person: the view arms and the knife in them. The game's knife state picks the clip (player_rig_view).
  g_view_on = !g_cam3;
  if (g_view_on) {
    const Knife *k = &s->knife;
    Vector3 o = view_point(s, (Vector3){ 0, 0, 0 });
    // 0 puts the knife away and takes it out again; an attack or the aim takes it out too.
    if (IsKeyPressed(KEY_ZERO)) g_holster = !g_holster;
    if (s->input.keys & (BIND_ATTACK | BIND_AIM)) g_holster = 0;
    float vu;
    int vm = player_rig_view_mode(k, s->params.beat, s->params.tick_dt, s->move.accum, (s->input.keys & BIND_AIM) != 0, g_holster, &vu);
    if (pos_hook > 0) {
      // ?pos=1: window.__vdbg = [clip, s] holds a clip of the view arms at a time; window.__kview = [the view's mode, its clock, the hand has the knife].
      EM_ASM((window["__kview"] = [$0, $1, $2]), vm, vu, k->held);
      int dc = EM_ASM_INT({ var d = window["__vdbg"]; return d ? d[0] : -1; });
      player_rig_view_debug(dc, dc >= 0 ? (float)EM_ASM_DOUBLE({ return window["__vdbg"][1]; }) : 0.0f);
    }
    player_rig_view(o, Vector3Subtract(view_point(s, (Vector3){ 1, 0, 0 }), o), Vector3Subtract(view_point(s, (Vector3){ 0, 1, 0 }), o),
                    Vector3Subtract(view_point(s, (Vector3){ 0, 0, 1 }), o), (float)GetTime(),
                    fminf(hypotf(s->player.vel.x, s->player.vel.z) / s->params.move_speed, 1.0f),
                    tanf(0.5f * s->view.fov_v_deg * (PI / 180.0f)), vm, vu, k->held, g_view_knife);
  }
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
  if (lights_on(s)) {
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
  // Work list item 8: the mirror programs exist only after the first M toggle.
  if (s->gpu.refl_ready) {
    struct Lit *rp[6] = { &s->gpu.lit_refl, &s->gpu.lit_inline_refl, &s->gpu.lit_vgi_refl,
                          &s->gpu.lit_refl_night, &s->gpu.lit_inline_refl_night,
                          &s->gpu.lit_vgi_refl_night };
    int n = 6;
    for (int i = 0; i < n; i++) {
      SetShaderValue(rp[i]->sh, rp[i]->view_loc, vp, SHADER_UNIFORM_VEC3);
      set_pill(rp[i], pill_a, pill_b, pill_col);
    }
  }
  // Work list item 9: the reservoir screen programs read the camera for the fog and the face
  // orientation, and the mirror variant for its reflection direction. They were missing from every
  // viewPos list, so both measured all of it from the world origin; fixed here.
  if (s->gpu.ris.ready) {
    struct Lit *rp[2] = { &s->gpu.lit_ris, &s->gpu.lit_refl_ris };
    int n = 2;
    for (int i = 0; i < n; i++) {
      SetShaderValue(rp[i]->sh, rp[i]->view_loc, vp, SHADER_UNIFORM_VEC3);
      set_pill(rp[i], pill_a, pill_b, pill_col);
    }
  }
  sky_upload(s);
  bind_trace_data(s);
  int traced = s->light.bounce && s->trace.mode == TRACE_BVH;
  // Work list item 9 needs the bounce target's normal + distance plane, so its modes run the half
  // pass even when the bounce itself has nothing to trace (bounce off, brute force). A per-vertex
  // sweep owns the screen and draws no aux plane, so the reservoir modes fall back to the grid
  // while V is on; the HUD's star marks that.
  int ris_want = lights_on(s) && s->light.light_sampling > 0 && !s->light.vgi && s->gpu.ris.ready &&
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
  if (lights_on(s)) light_bind(s);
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
      if (g_hud) draw_hud(s);
    EndDrawing();
  } else {
    BeginDrawing();
      ClearBackground((Color){ 214, 227, 235, 255 });
      draw_scene(s, cam, half);
      if (g_hud) draw_hud(s);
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
  // ?scene=N opens a preset straight away, so an unattended recorder needs no key presses.
  int url_scene = EM_ASM_INT({ var m = /[?&]scene=([1-9])/.exec(location.search); return m ? parseInt(m[1]) : 0; });
  if (url_scene >= 1 && url_scene <= SCENE_PRESETS) g.trace.preset = url_scene - 1;
  load_scene_preset(&g, g.trace.preset);
  perf_init(&g.perf);
  player_rig_init();
  knife_init();

  g.gpu.sky = LoadModelFromMesh(GenMeshCube(900, 900, 900));
  g.gpu.sky.materials[0].shader = g.gpu.sh_sky;

  DisableCursor(); // deferred until the next user click (browser requirement)
  // simulate_infinite_loop = 0 so main returns and the timing call below runs. g is global.
  emscripten_set_main_loop(frame, 0, 0);
  if (g.perf.vsync_off) emscripten_set_main_loop_timing(EM_TIMING_SETTIMEOUT, 0);
  return 0;
}
