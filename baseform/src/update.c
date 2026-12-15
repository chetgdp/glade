// update.c
// frame input sampling, Source mouse mapping, and the 64 Hz movement simulation.
#include "game.h"
#include "coremath/cm_math.h"
#include <stddef.h>

static int ptr_locked(void) {
  return EM_ASM_INT({ return (document.pointerLockElement === Module.canvas) ? 1 : 0; });
}

Vector3 eye_of(const Player *p) { return (Vector3){ p->feet.x, p->feet.y + p->eye_h, p->feet.z }; }

Vector3 look_dir(float yaw, float pitch) {
  float cp = cr_cosf(pitch);
  return (Vector3){ cp * cr_sinf(yaw), cr_sinf(pitch), -cp * cr_cosf(yaw) };
}

// CInput::GetMouseDelta — src/game/client/in_mouse.cpp
void source_mouse_delta(SourceMouse *m, float inmousex, float inmousey, float *pOutMouseX, float *pOutMouseY) {
  if (m->m_filter) {
    *pOutMouseX = (inmousex + m->prev_x) * 0.5f;
    *pOutMouseY = (inmousey + m->prev_y) * 0.5f;
  } else {
    *pOutMouseX = inmousex;
    *pOutMouseY = inmousey;
  }
  m->prev_x = inmousex;
  m->prev_y = inmousey;
}

// CInput::ScaleMouse — src/game/client/in_mouse.cpp (m_customaccel 0 path)
void source_mouse_scale(SourceMouse *m, float *x, float *y) {
  float mouse_sensitivity = m->sensitivity;
  if (m->customaccel == 1 || m->customaccel == 2) {
    float mx = *x, my = *y;
    float raw_mouse_movement_distance = sqrtf(mx * mx + my * my);
    float accelerated_sensitivity = (float)pow(raw_mouse_movement_distance, 1.0f) * 0.04f + mouse_sensitivity;
    *x *= accelerated_sensitivity;
    *y *= accelerated_sensitivity;
    if (m->customaccel == 2) {
      *x *= m->m_yaw;
      *y *= m->m_pitch;
    }
  } else if (m->customaccel == 3) {
    float mx = *x, my = *y;
    float raw_mouse_movement_distance_squared = mx * mx + my * my;
    float fExp = 0.0f;
    float accelerated_sensitivity = cr_powf(raw_mouse_movement_distance_squared, fExp) * mouse_sensitivity;
    *x *= accelerated_sensitivity;
    *y *= accelerated_sensitivity;
  } else {
    *x *= mouse_sensitivity;
    *y *= mouse_sensitivity;
  }
}

// CInput::ApplyMouse first-person path — src/game/client/in_mouse.cpp
// Source stores +yaw as left and +pitch as down. Our camera stores +yaw as right
// and +pitch as up, so the on-screen direction stays mouse-right = look right,
// mouse-up = look up. Magnitude is copied; stored-angle signs are mapped.
void source_mouse_apply(SourceMouse *m, float *yaw_deg, float *pitch_deg, float mouse_x, float mouse_y) {
  *yaw_deg   += m->m_yaw   * mouse_x;  // Source: viewangles[YAW]   -= m_yaw   * mouse_x
  *pitch_deg -= m->m_pitch * mouse_y;  // Source: viewangles[PITCH] += m_pitch * mouse_y
  if (*pitch_deg >  m->cl_pitchdown) *pitch_deg =  m->cl_pitchdown;
  if (*pitch_deg < -m->cl_pitchup)   *pitch_deg = -m->cl_pitchup;
}

// ScaleFOVByWidthRatio — src/game/client/view.cpp
float scale_fov_by_width_ratio(float fovDegrees, float ratio) {
  float halfAngleRadians = fovDegrees * (0.5f * PI / 180.0f);
  float t = cr_tanf(halfAngleRadians);
  t *= ratio;
  float retDegrees = (180.0f / PI) * cr_atanf(t);
  return retDegrees * 2.0f;
}

void update_fov(Scene *s) {
  int w = s->input.width, h = s->input.height;
  if (h < 1) h = 1;
  s->view.aspect = (float)w / (float)h;
  // view.cpp: viewSetup.fov = ScaleFOVByWidthRatio(fov, (width/height) / (4/3))
  s->view.fov_h_deg = scale_fov_by_width_ratio(s->view.default_fov, s->view.aspect / (4.0f / 3.0f));
  float hfov_rad = s->view.fov_h_deg * (PI / 180.0f);
  float vfov_rad = 2.0f * cr_atanf(cr_tanf(hfov_rad * 0.5f) / s->view.aspect);
  s->view.fov_v_deg = vfov_rad * (180.0f / PI);
}

void sample_input(Scene *s) {
  float dt = GetFrameTime();
  if (dt > 0.1f) dt = 0.1f;
  s->input.dt = dt;
  s->input.width = GetScreenWidth();
  s->input.height = GetScreenHeight();
  s->input.pointer_locked = ptr_locked();
  s->input.mouse_dx = (float)EM_ASM_DOUBLE({ var x = window["__lookX"]||0; window["__lookX"]=0; return x; });
  s->input.mouse_dy = (float)EM_ASM_DOUBLE({ var y = window["__lookY"]||0; window["__lookY"]=0; return y; });
  static const struct { int key; enum KEYBINDS bind; } map[] = {
    { KEY_W, BIND_FORWARD }, { KEY_S, BIND_BACK }, { KEY_A, BIND_LEFT }, { KEY_D, BIND_RIGHT },
    { KEY_SPACE, BIND_JUMP }, { KEY_LEFT_SHIFT, BIND_DASH }, { KEY_LEFT_CONTROL, BIND_CROUCH },
  };
  enum KEYBINDS keys = 0;
  for (int i = 0; i < (int)(sizeof map / sizeof map[0]); i++) {
    if (IsKeyDown(map[i].key)) keys |= map[i].bind;
    if (IsKeyPressed(map[i].key)) s->input.pressed |= map[i].bind;    // cleared by the first movement tick
    if (IsKeyReleased(map[i].key)) s->input.released |= map[i].bind;
  }
  if (s->input.pointer_locked) {
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) keys |= BIND_ATTACK;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) s->input.pressed |= BIND_ATTACK;
    if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) keys |= BIND_AIM;
  }
  s->input.keys = keys;
}

static float hspeed(Vector3 v) { return sqrtf(v.x * v.x + v.z * v.z); }

static void clamp_hspeed(Vector3 *v, float max) {
  float sp = hspeed(*v);
  if (sp > max && sp > 0.0f) { v->x *= max / sp; v->z *= max / sp; }
}

// ---- Source 1 ground/air acceleration (gamemovement.cpp), horizontal only ----
static void source_friction(Vector3 *v, float friction, float stopspeed, float dt) {
  float speed = sqrtf(v->x * v->x + v->z * v->z);
  if (speed < 0.1f * HU) { v->x = v->z = 0.0f; return; }
  float control = speed < stopspeed ? stopspeed : speed;
  float newspeed = speed - control * friction * dt;
  if (newspeed < 0.0f) newspeed = 0.0f;
  newspeed /= speed;
  v->x *= newspeed; v->z *= newspeed;
}

static void source_accelerate(Vector3 *v, Vector3 wishdir, float wishspeed, float accel, float dt) {
  float add = wishspeed - (v->x * wishdir.x + v->z * wishdir.z);
  if (add <= 0.0f) return;
  float a = accel * dt * wishspeed;
  if (a > add) a = add;
  v->x += a * wishdir.x; v->z += a * wishdir.z;
}

static void source_air_accelerate(Vector3 *v, Vector3 wishdir, float wishspeed, float accel, float cap, float dt) {
  float wishspd = wishspeed > cap ? cap : wishspeed;
  float add = wishspd - (v->x * wishdir.x + v->z * wishdir.z);
  if (add <= 0.0f) return;
  float a = accel * wishspeed * dt;
  if (a > add) a = add;
  v->x += a * wishdir.x; v->z += a * wishdir.z;
}

// ---- Movement ----
static void refresh_air(Scene *s) {
  s->air.jumps = s->air.dashes = s->air.down_dashes = s->air.wall_jumps = 0;
}

static void on_land(Scene *s) {
  refresh_air(s);
  s->air.wall_fatigue = 0.0f;               // doc: fatigue resets on landing
  s->air.last_crouch_tick = -100000;
  s->air.air_control_t = 0.0f;
  s->air.wall_hold_t = 0.0f;
}

// Raises horizontal speed to slide_speed along the current motion, or along dir from a standstill.
static void start_slide(Scene *s, Vector3 dir) {
  Player *pl = &s->player;
  float h = hspeed(pl->vel);
  float v = s->params.slide_speed;
  if (h > 1e-3f) {
    if (h < v) { pl->vel.x *= v / h; pl->vel.z *= v / h; }
  } else {
    pl->vel.x = dir.x * v;
    pl->vel.z = dir.z * v;
  }
  s->slide.t = 0.0f;
  s->move.sliding = 1;
  s->move.crouching = 0;
}

// Hold forward + Space near a ledge (wiki Mantling). Ledge must be at most 160 u above the feet.
static int mantle_try(Scene *s, Vector3 fwd) {
  const MoveParams *p = &s->params;
  Player *pl = &s->player;
  float r = s->buildings.player_radius;
  for (int i = 0; i < s->buildings.count; i++) {
    const Building *b = &s->buildings.items[i];
    Vector3 lo = { b->center.x - b->size.x * 0.5f, 0, b->center.z - b->size.z * 0.5f };
    Vector3 hi = { b->center.x + b->size.x * 0.5f, b->center.y + b->size.y * 0.5f, b->center.z + b->size.z * 0.5f };
    float h = hi.y - pl->feet.y;
    if (h <= 0.05f || h > p->mantle_max_h) continue;
    float cx = Clamp(pl->feet.x, lo.x, hi.x), cz = Clamp(pl->feet.z, lo.z, hi.z);
    float dx = cx - pl->feet.x, dz = cz - pl->feet.z, d = sqrtf(dx * dx + dz * dz);
    if (d < 1e-4f || d > r + p->mantle_reach) continue;
    if ((dx * fwd.x + dz * fwd.z) / d < 0.5f) continue;          // ledge must be in front
    Vector3 t = { cx + dx / d * (r + 0.1f), hi.y, cz + dz / d * (r + 0.1f) };
    t.x = Clamp(t.x, lo.x, hi.x); t.z = Clamp(t.z, lo.z, hi.z);
    if (!body_free(s, t, p->stand_eye_h)) continue;
    float hu = h / HU;   // wiki Mantling: climb time by ledge height bucket
    s->mantle.duration = hu <= 64.0f ? 0.2f : hu <= 96.0f ? 0.3f : hu <= 128.0f ? 0.4f : 0.5f;
    s->mantle.start = pl->feet;
    s->mantle.target = t;
    s->mantle.dir = (Vector3){ dx / d, 0.0f, dz / d };
    s->mantle.t = 0.0f;
    s->move.mode = MODE_MANTLE;
    s->move.sliding = s->move.crouching = 0;
    s->dash.active = 0;
    pl->vel = (Vector3){ 0, 0, 0 };
    return 1;
  }
  return 0;
}

// [doc] Air Space next to a wall always wall-jumps, whatever keys are held.
// [chosen] Movement input only adds horizontal direction: its into-wall component is
// removed, so away = away+up 45 deg, along = forward/back+up, into wall or none = straight up.
// Does not use the air jump, so wall jump -> air jump -> mantle still works.
static int wall_jump(Scene *s, Vector3 wish) {
  const MoveParams *p = &s->params;
  Player *pl = &s->player;
  Vector3 n = { 0, 0, 0 };
  float best = wall_probe(s, p->wall_reach, &n);
  if (best > p->wall_reach) return 0;
  float nl = sqrtf(n.x * n.x + n.z * n.z);
  if (nl < 1e-4f) return 0;
  Vector3 nh = { n.x / nl, 0.0f, n.z / nl };
  float into = wish.x * nh.x + wish.z * nh.z;
  Vector3 h = wish;
  if (into < 0.0f) { h.x -= into * nh.x; h.z -= into * nh.z; }
  if (s->air.wall_jumps >= 1) {
    if (s->move.stamina < p->wall_jump_cost) return 0;
    s->move.stamina -= p->wall_jump_cost;
  }
  float speed = p->wall_launch_speed;
  float up = speed;
  if (s->air.wall_fatigue > 0.0f)
    up *= 1.0f - (1.0f - p->wall_fatigue_min) * (s->air.wall_fatigue / p->wall_fatigue_time);
  pl->vel = (Vector3){ pl->vel.x + h.x * speed, up, pl->vel.z + h.z * speed };
  s->air.wall_jumps++;
  s->air.wall_fatigue = p->wall_fatigue_time;
  s->air.wall_hold_t = 0.0f;
  s->dash.active = 0;
  return 1;
}

// Mantling keeps its own tick.
static void mantle_tick(Scene *s, enum KEYBINDS down) {
  const MoveParams *p = &s->params;
  Player *pl = &s->player;
  Mantle *mt = &s->mantle;
  mt->t += p->tick_dt;
  float f = mt->t / mt->duration;
  if (f > 1.0f) f = 1.0f;
  const float rise = 0.7f;   // [chosen] path: straight up beside the wall, then over the edge
  if (f < rise) {
    pl->feet = (Vector3){ mt->start.x, mt->start.y + (mt->target.y - mt->start.y) * (f / rise), mt->start.z };
  } else {
    float g = (f - rise) / (1.0f - rise);
    pl->feet = (Vector3){ mt->start.x + (mt->target.x - mt->start.x) * g, mt->target.y,
                          mt->start.z + (mt->target.z - mt->start.z) * g };
  }
  if (f < 1.0f) return;
  pl->vel.y = 0.0f;                                        // horizontal speed carries through the mantle
  s->move.mode = MODE_WALK;
  s->move.grounded = 1;
  on_land(s);
  s->air.from_dash_jump = 0;
  if (down & BIND_CROUCH) {                                // Mantle Glide
    pl->vel = Vector3Scale(mt->dir, fmaxf(p->mantle_glide_speed, hspeed(pl->vel)));
    start_slide(s, mt->dir);
  }
}

static int pad_under(const Scene *s) {
  const Player *pl = &s->player;
  if (pl->feet.y > 0.1f) return -1;
  for (int i = 0; i < s->pads.count; i++) {
    const JumpPad *jp = &s->pads.items[i];
    float dx = pl->feet.x - jp->center.x, dz = pl->feet.z - jp->center.z;
    if (dx * dx + dz * dz <= jp->radius * jp->radius) return i;
  }
  return -1;
}

static void walk_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed, Vector3 wish, int has_wish, Vector3 fwd) {
  const MoveParams *p = &s->params;
  MoveState *m = &s->move;
  Player *pl = &s->player;
  float dt = p->tick_dt;
  int jump_press = (pressed & BIND_JUMP) != 0;
  int crouch_down = (down & BIND_CROUCH) != 0;
  int jumped = 0;

  // Hold forward + Space at a ledge: mantle. Holding Space buffers it (wiki Mantling, Fast Climb).
  if ((down & BIND_JUMP) && (down & BIND_FORWARD) && !(s->dash.active && s->dash.ground) && mantle_try(s, fwd)) return;

  // Dash: 1 stamina. Ground dash sets velocity; air dash is an impulse, once per airtime.
  if ((pressed & BIND_DASH) && !s->dash.active && m->stamina >= 1.0f) {
    Vector3 dir = has_wish ? wish : fwd;
    if (m->grounded) {
      if (crouch_down && !m->sliding) m->crouch_stored = 1;     // crouch storage: no dash slide
      s->dash = (Dash){ .active = 1, .ground = 1, .dir = dir };
      m->stamina -= 1.0f;
      m->sliding = m->crouching = 0;
    } else if (s->air.dashes < 1) {
      float along = pl->vel.x * dir.x + pl->vel.z * dir.z;
      float target = fminf(fmaxf(along, 0.0f) + p->air_dash_speed, p->air_dash_cap);
      if (target > along) { pl->vel.x += dir.x * (target - along); pl->vel.z += dir.z * (target - along); }
      pl->vel.y = 0.0f;                                         // [chosen] air dash holds height
      s->dash = (Dash){ .active = 1, .ground = 0, .dir = dir, .along_before = along };
      s->air.dashes++;
      m->stamina -= 1.0f;
    }
  }

  if (s->dash.active && s->dash.ground) {
    s->dash.t += dt;
    if (jump_press) {
      jump_press = 0;                                           // Space during a ground dash is only a dash-jump attempt
      if (!s->dash.jump_locked && s->dash.t >= p->dash_jump_open && s->dash.t <= p->dash_jump_close && m->stamina >= 1.0f) {
        m->stamina -= 1.0f;                                     // 2 bars total with the dash
        pl->vel = (Vector3){ s->dash.dir.x * p->dash_jump_hspeed, p->dash_jump_vspeed, s->dash.dir.z * p->dash_jump_hspeed };
        s->dash.active = 0;
        m->grounded = 0;
        m->sliding = 0;
        s->air.from_dash_jump = 1;                              // coyote dash jump also uses no air action
        s->air.air_control_t = p->dash_jump_air_control_time;
        jumped = 1;
      } else {
        s->dash.jump_locked = 1;
        s->dash.miss_feedback_t = 0.75f;                        // bars show the miss, including a late press near the end of the dash
      }
    }
    // Ctrl during a ground dash: dash slide; a short tap is a short dash crouch cancel.
    if (s->dash.active && m->grounded && !m->crouch_stored && (crouch_down || (pressed & BIND_CROUCH))) {
      s->dash.active = 0;
      pl->vel.x = s->dash.dir.x * p->ground_dash_speed;
      pl->vel.z = s->dash.dir.z * p->ground_dash_speed;
      start_slide(s, s->dash.dir);
    }
    if (s->dash.active) {
      pl->vel.x = s->dash.dir.x * p->ground_dash_speed;
      pl->vel.z = s->dash.dir.z * p->ground_dash_speed;
      if (s->dash.t >= p->ground_dash_time) {
        s->dash.active = 0;
        clamp_hspeed(&pl->vel, p->move_speed + p->sprint_speed);  // wiki: a regular dash ends at walking speed
      }
    }
  } else if (s->dash.active) {
    s->dash.t += dt;
    if (jump_press) {
      s->dash.active = 0;                                       // jump ends the air dash
    } else if (s->dash.t >= p->air_dash_time) {
      s->dash.active = 0;
      float along = pl->vel.x * s->dash.dir.x + pl->vel.z * s->dash.dir.z;
      float keep = fmaxf(s->dash.along_before, p->move_speed + p->sprint_speed);
      if (along > keep) { pl->vel.x -= s->dash.dir.x * (along - keep); pl->vel.z -= s->dash.dir.z * (along - keep); }
    }
  }

  if (m->grounded && !jumped) {
    if ((down & BIND_JUMP) && !(s->dash.active && s->dash.ground)) {   // held Space re-jumps on landing; no friction this tick (bunny hop)
      pl->vel.y = p->jump_speed;                                // no stamina; keeps slide speed (Valve 03-06-2026)
      m->grounded = 0;
      jumped = 1;
      jump_press = 0;
      s->air.from_dash_jump = 0;
      if (m->sliding) {
        float h = sqrtf(pl->vel.x * pl->vel.x + pl->vel.z * pl->vel.z);
        float t = fmaxf(p->slide_jump_hspeed, m->slide_chain ? h + p->slide_chain_gain : h);
        if (h > 0.0f && t > h) { float k = t / h; pl->vel.x *= k; pl->vel.z *= k; }
        m->slide_chain = 1; m->slide_chain_t = 0.0f;
      }
      if (crouch_down && m->crouching) m->crouch_stored = 1;
      m->sliding = 0;
    } else {
      Vector3 gn = { 0.0f, 1.0f, 0.0f };
      int on_slope = ground_probe(s, &gn) && gn.y < 0.999f;
      if (crouch_down) {
        if (!m->sliding && !m->crouch_stored && !s->dash.active) start_slide(s, has_wish ? wish : fwd);
        if (!m->sliding) m->crouching = 1;
      } else {
        m->sliding = m->crouching = m->crouch_stored = 0;
      }
      if (!m->sliding && m->slide_chain && (m->slide_chain_t += dt) > p->slide_chain_window) m->slide_chain = 0;
      if (!s->dash.active) {
        if (m->sliding) {
          s->slide.t += dt;
          // Gravity along the slope: its horizontal part is g * n.y * n_h, pointing downhill.
          if (on_slope) {
            float k = p->gravity * gn.y * dt;
            pl->vel.x += gn.x * k;
            pl->vel.z += gn.z * k;
          }
          // A/D bends the slide path; the slide itself never gains speed (user rule: gain only in the air).
          if (has_wish) {
            float h0 = sqrtf(pl->vel.x * pl->vel.x + pl->vel.z * pl->vel.z);
            source_air_accelerate(&pl->vel, wish, p->move_speed + p->sprint_speed, p->sv_airaccelerate, p->air_speed_cap, dt);
            float h1 = sqrtf(pl->vel.x * pl->vel.x + pl->vel.z * pl->vel.z);
            if (h1 > 0.0f) { pl->vel.x *= h0 / h1; pl->vel.z *= h0 / h1; }
          }
        } else {
          float wishspeed = has_wish ? (m->crouching ? p->crouch_speed : p->move_speed + p->sprint_speed) : 0.0f;
          // Uphill walk keeps full speed up to 35 deg, then falls linearly to 0 at the 45.6 deg walkable limit (n.y 0.7).
          if (on_slope && wish.x * gn.x + wish.z * gn.z < 0.0f)
            wishspeed *= fminf(fmaxf((gn.y - 0.7f) / (0.81915f - 0.7f), 0.0f), 1.0f);
          source_friction(&pl->vel, p->sv_friction, p->sv_stopspeed, dt);
          source_accelerate(&pl->vel, wish, wishspeed, p->sv_accelerate, dt);
        }
      }
      // Follow the ramp so the collision clip does not eat horizontal speed on slopes.
      pl->vel.y = on_slope ? -(gn.x * pl->vel.x + gn.z * pl->vel.z) / gn.y : 0.0f;
    }
  }

  float vy_avg = pl->vel.y;
  if (!m->grounded) {
    if (jump_press && !jumped) {
      if (wall_jump(s, wish)) {
        jumped = 1;
      } else if (s->air.jumps < 1 && m->stamina >= 1.0f) {
        pl->vel.y = p->jump_speed;                              // air jump: 1 stamina, once per airtime
        s->air.jumps++;
        m->stamina -= 1.0f;
        s->dash.active = 0;
        s->air.wall_fatigue = 0.0f;                             // air jump between wall jumps restores full wall-jump height (Deadlock behaviour per user)
        jumped = 1;
      }
    }
    if (pressed & BIND_CROUCH) {
      if ((float)(m->tick - s->air.last_crouch_tick) * p->tick_dt <= p->down_dash_window && s->air.down_dashes < 1 &&
          m->stamina >= p->down_dash_cost) {
        pl->vel = (Vector3){ 0.0f, -p->down_dash_speed, 0.0f };
        s->air.down_dashes++;
        m->stamina -= p->down_dash_cost;
        s->dash.active = 0;
        s->air.last_crouch_tick = -100000;
      } else {
        s->air.last_crouch_tick = m->tick;
      }
    }
    m->sliding = 0;
    m->crouching = crouch_down;
    int air_dashing = s->dash.active && !s->dash.ground;
    if (!air_dashing) {
      float vy0 = pl->vel.y;
      pl->vel.y -= p->gravity * dt;
      vy_avg = 0.5f * (vy0 + pl->vel.y);                        // exact for constant gravity: apex = v^2 / 2g
    } else {
      vy_avg = pl->vel.y;
    }
    // Wall hold: falling while pushing into a wall pins the height for wall_hold_beats, then caps the fall speed.
    if (!air_dashing && has_wish && pl->vel.y <= 0.0f) {
      Vector3 n = { 0, 0, 0 };
      float nl = 0.0f;
      if (wall_probe(s, p->wall_reach, &n) <= p->wall_reach) nl = sqrtf(n.x * n.x + n.z * n.z);
      if (nl > 1e-4f && wish.x * n.x + wish.z * n.z < 0.0f) {
        s->air.wall_hold_t += dt;
        pl->vel.y = s->air.wall_hold_t <= p->wall_hold_beats * p->beat ? 0.0f : fmaxf(pl->vel.y, -p->wall_slip_speed);
        vy_avg = pl->vel.y;
      }
    }
    if (!s->dash.active) {
      float accel = p->sv_airaccelerate * (s->air.air_control_t > 0.0f ? p->dash_jump_air_control : 1.0f);
      source_air_accelerate(&pl->vel, wish, has_wish ? p->move_speed + p->sprint_speed : 0.0f, accel, p->air_speed_cap, dt);
      if (p->air_drag > 0.0f) { float keep = 1.0f - p->air_drag * dt; pl->vel.x *= keep; pl->vel.z *= keep; }
    }
  }

  int was = m->grounded;
  int hit_ground = move_body(s, (Vector3){ pl->vel.x * dt, vy_avg * dt, pl->vel.z * dt });
  // A ground contact wins over the upward tangent velocity of a ramp: the clip leaves the
  // component along a slope, and a walkable slope still counts as standing on it.
  if (jumped) m->grounded = 0;
  else if (hit_ground) m->grounded = 1;
  else if (pl->vel.y > 0.01f) m->grounded = 0;
  else if (was) m->grounded = ground_probe(s, NULL);
  else m->grounded = 0;

  if (!was && m->grounded) {
    pl->vel.y = 0.0f;
    on_land(s);
    if (s->dash.active && !s->dash.ground) s->dash.active = 0;
    if (crouch_down && !m->crouch_stored) start_slide(s, has_wish ? wish : fwd);
    s->air.from_dash_jump = 0;
  }

  // Jump pad: standing on it launches along the pad's arrow.
  int pad = pad_under(s);
  if (pad < 0) s->pads.lock = 0;
  else if (m->grounded && !s->pads.lock) {
    pl->vel = s->pads.items[pad].launch;
    m->grounded = m->sliding = 0;
    s->dash.active = 0;
    s->air.from_dash_jump = 0;
    s->pads.lock = 1;
  }
}

// The knife keeps the 128 bpm beat: thrown on beat 1, it comes back on beat 5 after a wall or a
// miss, on beat 3 after a body hit, and on the next beat after a crit, which also skips the
// cooldown (Cyberpunk's Juggler).

// Fraction along a->a+d where the segment first enters the convex volume bounded by the
// planes dot(n, x) <= d; above 1 for none.
static float seg_planes(Vector3 a, Vector3 dv, const Vector3 *n, const float *d, int nf) {
  float t0 = 0.0f, t1 = 1.0f;
  for (int i = 0; i < nf; i++) {
    float dist = Vector3DotProduct(n[i], a) - d[i];
    float den = Vector3DotProduct(n[i], dv);
    if (den == 0.0f) { if (dist > 0.0f) return 2.0f; continue; }
    float t = -dist / den;
    if (den < 0.0f) { if (t > t0) t0 = t; } else if (t < t1) t1 = t;
    if (t0 > t1) return 2.0f;
  }
  return t0;
}

// Body and crit pyramid of the enemy along a->b; *crit says which part was entered first.
static float enemy_hit(const Enemy *e, Vector3 a, Vector3 b, int *crit) {
  *crit = 0;
  if (!e->live) return 2.0f;
  Vector3 dv = Vector3Subtract(b, a);
  float h = ENEMY_HALF, x = e->feet.x, y = e->feet.y, z = e->feet.z;
  float top = y + ENEMY_BODY_H, apex = top + ENEMY_CRIT_H;
  const Vector3 bn[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
  const float bd[6] = { x + h, -(x - h), top, -y, z + h, -(z - h) };
  float fb = seg_planes(a, dv, bn, bd, 6);
  // Side planes pass through the apex; normal (H, h, 0) for the +x side, and so on.
  float H = ENEMY_CRIT_H;
  const Vector3 pn[5] = { { H, h, 0 }, { -H, h, 0 }, { 0, h, H }, { 0, h, -H }, { 0, -1, 0 } };
  float pd[5];
  for (int i = 0; i < 4; i++) pd[i] = pn[i].x * x + pn[i].y * apex + pn[i].z * z;
  pd[4] = -top;
  float fp = seg_planes(a, dv, pn, pd, 5);
  if (fp < fb) { *crit = fp <= 1.0f; return fp; }
  return fb;
}

// [chosen] user-placed point at NDC (0.65, 0.89) on 16:9, 90h-at-4:3 fov:
// right = 0.65*0.6*1.333, up = 0.89*0.6*0.75
static Vector3 knife_at(const Player *pl, float r, float u) {
  float cp = cr_cosf(pl->pitch), sp = cr_sinf(pl->pitch);
  float sy = cr_sinf(pl->yaw), cy = cr_cosf(pl->yaw);
  Vector3 fwd = { sy * cp, sp, -cy * cp };
  Vector3 right = { cy, 0.0f, sy };
  Vector3 up = { -sy * sp, cp, cy * sp };
  return Vector3Add(eye_of(pl), Vector3Add(Vector3Scale(fwd, 0.6f),
         Vector3Add(Vector3Scale(right, r), Vector3Scale(up, u))));
}

static Vector3 knife_hand(const Player *pl) { return knife_at(pl, 0.52f, 0.40f); }

// [chosen] melee guard: low centre of view; the stab wind-up sits between guard and the aim point.
#define KNIFE_GUARD_R 0.08f
#define KNIFE_GUARD_U -0.14f
#define KNIFE_WINDUP_R 0.32f
#define KNIFE_WINDUP_U 0.20f

static void enemy_damage(Enemy *e, int base, int crit) {
  e->hp -= crit ? 2 * base : base;
  if (e->hp <= 0) e->live = 0;   // killed: it disappears
  e->hit_t = 0.125f;  // [chosen] s of white flash
}

// The nearest live enemy a segment enters, or NULL. *f is the entry fraction, *crit which part.
static Enemy *enemies_hit(Scene *s, Vector3 a, Vector3 b, float *f, int *crit) {
  Enemy *best = NULL;
  *f = 2.0f;
  *crit = 0;
  for (int i = 0; i < MAX_ENEMIES; i++) {
    Enemy *e = &s->enemies.items[i];
    int c;
    float fe = enemy_hit(e, a, b, &c);
    if (fe < *f) { *f = fe; *crit = c; best = e; }
  }
  return best;
}

// Q: on spawns the full set on a ring around the player, off clears it.
void enemies_toggle(Scene *s) {
  Enemies *es = &s->enemies;
  es->on = !es->on;
  int n = DEFAULT_ENEMIES.count < MAX_ENEMIES ? DEFAULT_ENEMIES.count : MAX_ENEMIES;
  for (int i = 0; i < MAX_ENEMIES; i++) {
    Enemy *e = &es->items[i];
    *e = (Enemy){ 0 };
    if (!es->on || i >= n) continue;
    float t = 2.0f * PI * (float)i / (float)n;
    e->feet = (Vector3){ s->player.feet.x + DEFAULT_ENEMIES.spawn_radius * cr_cosf(t), s->player.feet.y,
                         s->player.feet.z + DEFAULT_ENEMIES.spawn_radius * cr_sinf(t) };
    e->live = 1;
    e->hp = ENEMY_HP;
  }
}

// Each live enemy walks toward the player's feet along the ground and stops at stop_dist. It is a
// capsule like the player's, pushed out of the solids, so it slides along walls and rests on floors.
static void enemies_tick(Scene *s) {
  const EnemySpec *k = &DEFAULT_ENEMIES;
  float dt = s->params.tick_dt;
  Vector3 pf = s->player.feet;
  for (int i = 0; i < MAX_ENEMIES; i++) {
    Enemy *e = &s->enemies.items[i];
    if (e->hit_t > 0.0f) e->hit_t -= dt;
    if (!e->live) continue;
    float dx = pf.x - e->feet.x, dz = pf.z - e->feet.z;
    float d = sqrtf(dx * dx + dz * dz);
    Vector3 vel = { 0, 0, 0 };
    if (d > k->stop_dist && d > 1e-4f) {
      float step = fminf(k->speed * dt, d - k->stop_dist);
      vel.x = dx / d * step / dt;
      vel.z = dz / d * step / dt;
      e->feet.x += vel.x * dt;
      e->feet.z += vel.z * dt;
    }
    e->feet.y -= 0.1f;   // [chosen] m per tick: settle onto whatever is under it
    int ground = 0;
    resolve_body(s, &e->feet, ENEMY_BODY_H, &vel, &ground);
  }
}

// A melee hit lands on the press-release tick: swipe fans five rays across 90 degrees, stab casts one.
static void knife_melee(Scene *s, Vector3 eye, int stab) {
  const Player *pl = &s->player;
  float cp = cr_cosf(pl->pitch), sp = cr_sinf(pl->pitch);
  int n = stab ? 1 : 5;
  for (int i = 0; i < n; i++) {
    float yaw = pl->yaw + (stab ? 0.0f : (float)(i - 2) * (PI / 8.0f));
    Vector3 fwd = { cr_sinf(yaw) * cp, sp, -cr_cosf(yaw) * cp };
    Vector3 to = Vector3Add(eye, Vector3Scale(fwd, stab ? KNIFE_STAB_REACH : KNIFE_SWIPE_REACH));
    int crit;
    float fe;
    Enemy *e = enemies_hit(s, eye, to, &fe, &crit);
    if (e && fe <= 1.0f && fe < segment_hit(s, eye, to)) {
      enemy_damage(e, stab ? KNIFE_DMG_STAB : KNIFE_DMG_SWIPE, crit);
      return;
    }
  }
}

static void knife_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed) {
  const MoveParams *p = &s->params;
  Knife *k = &s->knife;
  float dt = p->tick_dt;
  k->prev_pos = k->pos;
  if (k->state == KNIFE_AWAY || k->state == KNIFE_READY) {
    // The held knife points at whatever the crosshair is on, so the aim point comes from a ray.
    Player *pl = &s->player;
    float cp = cr_cosf(pl->pitch);
    Vector3 fwd = { cr_sinf(pl->yaw) * cp, cr_sinf(pl->pitch), -cr_cosf(pl->yaw) * cp };
    Vector3 eye = eye_of(pl);
    Vector3 far = Vector3Add(eye, Vector3Scale(fwd, 100.0f));  // [chosen] aim ray length, m
    int crit;
    float fe;
    enemies_hit(s, eye, far, &fe, &crit);
    float f = fminf(segment_hit(s, eye, far), fe);
    Vector3 aim = Vector3Lerp(eye, far, f <= 1.0f ? f : 1.0f);
    float w = k->state == KNIFE_READY ? fminf(k->hold_t / p->beat, 1.0f) : 0.0f;
    w = w * w * (3.0f - 2.0f * w);
    if (k->state == KNIFE_READY && (down & BIND_AIM)) k->pos = knife_hand(pl);
    else k->pos = knife_at(pl, KNIFE_GUARD_R + (KNIFE_WINDUP_R - KNIFE_GUARD_R) * w,
                           KNIFE_GUARD_U + (KNIFE_WINDUP_U - KNIFE_GUARD_U) * w);
    if (k->melee) {
      // Swipe: a quarter beat cutting right to left across the guard. Stab: half a beat thrusting from the wind-up.
      // A swipe leaves the knife READY so it can be spammed; its motion clock runs here.
      if (k->state == KNIFE_READY) k->t += dt;
      float u = k->t / ((k->melee == 1 ? 0.25f : 0.5f) * p->beat);
      if (u >= 1.0f && k->state == KNIFE_READY) k->melee = 0;
      if (u < 1.0f) {
        float out = cr_sinf(u * PI);
        if (k->melee == 1) {
          k->pos = knife_at(pl, 0.45f - 0.9f * u, KNIFE_GUARD_U + 0.06f * out);  // [chosen] sweep width
          k->pos = Vector3Add(k->pos, Vector3Scale(fwd, 0.3f * out));
        } else {
          k->pos = Vector3Add(knife_at(pl, KNIFE_WINDUP_R, KNIFE_WINDUP_U), Vector3Scale(fwd, 1.2f * out));
        }
      }
    }
    int busy = k->state == KNIFE_READY && k->melee;  // a swipe must finish before the next input counts
    Vector3 d = Vector3Subtract(aim, k->pos);
    float len = Vector3Length(d);
    if (len > 1e-5f) k->dir = Vector3Scale(d, 1.0f / len);
    if (k->state == KNIFE_READY && (down & BIND_AIM)) {
      k->hold_t = 0.0f;
    } else if (k->state == KNIFE_READY && !busy && (down & BIND_ATTACK)) {
      if (pressed & BIND_ATTACK) k->hold_t = 0.0f;
      k->hold_t += dt;
    } else if (k->state == KNIFE_READY && k->hold_t > 0.0f) {
      int stab = k->hold_t >= p->beat;
      k->hold_t = 0.0f;
      knife_melee(s, eye, stab);
      k->melee = (unsigned char)(1 + stab);
      k->t = 0.0f;
      if (!stab) return;
      k->back = 0.5f * p->beat;
      k->crit = 0;
      k->state = KNIFE_AWAY;
      return;
    }
  }
  if (k->state == KNIFE_READY) {
    if (k->melee || !((down & BIND_AIM) && (pressed & BIND_ATTACK))) return;
    k->melee = 0;
    k->prev_pos = k->pos;
    k->t = 0.0f;
    k->back = 4.0f * p->beat;
    k->crit = 0;
    k->state = KNIFE_FLYING;
    return;
  }
  k->t += dt;
  if (k->state == KNIFE_FLYING) {
    float step = p->knife_speed * dt;
    Vector3 to = { k->pos.x + k->dir.x * step, k->pos.y + k->dir.y * step, k->pos.z + k->dir.z * step };
    int crit;
    float fe;
    Enemy *e = enemies_hit(s, k->pos, to, &fe, &crit);
    float fw = segment_hit(s, k->pos, to);
    float f = fminf(fw, fe);
    if (f <= 1.0f) {
      k->pos = (Vector3){ k->pos.x + k->dir.x * step * f, k->pos.y + k->dir.y * step * f, k->pos.z + k->dir.z * step * f };
      k->state = KNIFE_STUCK;
      // Counted from the hit, which is beat 1: wall back on 4, body on 3, crit on 2.
      k->crit = (unsigned char)(fe < fw && crit);
      if (e && fe < fw) enemy_damage(e, crit ? KNIFE_DMG_THROW_CRIT : KNIFE_DMG_THROW, 0);   // a throw crit is a flat 100
      k->back = k->t + (fe < fw ? (crit ? 1.0f : 2.0f) : 3.0f) * p->beat;
    } else {
      k->pos = to;
    }
  }
  // The return flight lands on the beat, so it leaves one beat earlier, or at once if the knife
  // stuck later than that.
  if ((k->state == KNIFE_FLYING || k->state == KNIFE_STUCK) && k->t >= k->back - p->beat) {
    k->state = KNIFE_RETURNING;
    k->from = k->pos;
    k->ret_t0 = k->t - dt;
  }
  if (k->state == KNIFE_RETURNING) {
    float u = (k->t - k->ret_t0) / (k->back - k->ret_t0);
    if (u > 1.0f) u = 1.0f;
    float e = u * u;  // [chosen] eases out of the wall, then snaps into the hand
    Vector3 np = Vector3Lerp(k->from, knife_hand(&s->player), e);
    Vector3 d = Vector3Subtract(np, k->pos);
    float len = Vector3Length(d);
    if (len > 1e-5f) k->dir = Vector3Scale(d, 1.0f / len);
    k->pos = np;
    if (u >= 1.0f) k->state = KNIFE_AWAY;
  }
  if (k->state == KNIFE_AWAY && (k->crit || k->t >= k->back + p->knife_cooldown_beats * p->beat)) k->state = KNIFE_READY;
}

void move_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed) {
  const MoveParams *p = &s->params;
  MoveState *m = &s->move;
  Player *pl = &s->player;
  float dt = p->tick_dt;
  m->tick++;
  pl->prev_eye = eye_of(pl);

  m->stamina = p->stamina_max;                                 // infinite stamina for this test scene
  if (s->dash.miss_feedback_t > 0.0f) s->dash.miss_feedback_t -= dt;
  if (s->air.wall_fatigue > 0.0f) s->air.wall_fatigue -= dt;
  if (s->air.air_control_t > 0.0f) s->air.air_control_t -= dt;

  // Eye height: crouch and slide lower the eye; the capsule shrinks from the top.
  float target = (m->mode == MODE_WALK && (m->crouching || m->sliding)) ? p->crouch_eye_h : p->stand_eye_h;
  float step = p->eye_h_rate * dt;
  if (pl->eye_h < target) pl->eye_h = fminf(pl->eye_h + step, target);
  else pl->eye_h = fmaxf(pl->eye_h - step, target);

  Vector3 fwd = { cr_sinf(pl->yaw), 0.0f, -cr_cosf(pl->yaw) };      // ground-relative to yaw, not pitch
  Vector3 right = { cr_cosf(pl->yaw), 0.0f, cr_sinf(pl->yaw) };
  Vector3 wish = { 0, 0, 0 };
  if (down & BIND_FORWARD) { wish.x += fwd.x; wish.z += fwd.z; }
  if (down & BIND_BACK)    { wish.x -= fwd.x; wish.z -= fwd.z; }
  if (down & BIND_RIGHT)   { wish.x += right.x; wish.z += right.z; }
  if (down & BIND_LEFT)    { wish.x -= right.x; wish.z -= right.z; }
  float wl = sqrtf(wish.x * wish.x + wish.z * wish.z);
  int has_wish = wl > 1e-4f;
  if (has_wish) { wish.x /= wl; wish.z /= wl; }

  switch (m->mode) {
    case MODE_MANTLE: mantle_tick(s, down); break;
    default:          walk_tick(s, down, pressed, wish, has_wish, fwd); break;
  }
  m->stamina = p->stamina_max;
  knife_tick(s, down, pressed);
  enemies_tick(s);
}
