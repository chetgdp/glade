// ladder.c
// The ladder up the entrance shaft, with Source's rules kept simple: in the volume in front of the
// rails and facing them, W goes up and S goes down at climb_speed, gravity is off, Space lets go.
// He leaves the ladder only where the rock is above his head (feet.y < Exit.head_clear) or at the
// floor; at the top, W takes him over the pit onto the passage floor (a lerp, as the mantle's), and
// from the passage W facing the pit mounts it again. Pure logic over the Scene: the native tests
// link it as it is.
#include "game.h"

static Vector2 look_xz(const Player *pl) { return (Vector2){ sinf(pl->yaw), -cosf(pl->yaw) }; }

// 1: in the cave, in the volume in front of the rails; 2: in the passage, at the pit's lip; 0: neither
static int volume_of(const Scene *s) {
  const Exit *X = &s->way;
  const LadderParams *P = &s->lad_p;
  const Player *pl = &s->player;
  Vector2 lk = look_xz(pl);
  if (lk.x < P->face_dot) return 0;                        // the rails are on the +x side
  if (!pl->upper) {
    float along = pl->feet.x - X->stand.x, side = pl->feet.z - X->stand.y;
    if (along < -P->reach || along > 0.3f || fabsf(side) > P->grab_width) return 0;
    if (pl->feet.y < X->y_floor - 0.3f || pl->feet.y > X->y_top - P->top_margin + 0.01f) return 0;
    return 1;
  }
  if (fabsf(pl->feet.y - X->y_top) > 0.3f || fabsf(pl->feet.z - X->c.y) > 0.6f) return 0;
  if (pl->feet.x < X->x_pit - 1.0f || pl->feet.x > X->x_pit - 0.3f) return 0;
  return 2;
}

int ladder_hint(const Scene *s) {
  const Ladder *L = &s->lad;
  if (L->mode == LAD_CLIMB) return s->player.feet.y >= s->way.y_top - s->lad_p.top_margin - 0.01f ? 4 : 1;
  if (L->mode != LAD_NONE) return 0;
  int v = volume_of(s);
  if (v == 1) return 1;
  if (v == 2) return 3;
  return 0;
}

static void let_go(Scene *s, Vector3 vel) {
  movement_reset(s);
  s->move.grounded = 0;
  s->player.vel = vel;
  s->lad.mode = LAD_NONE;
  int ground = 0;
  resolve_body(&s->player.feet, s->player.eye_h, s, &s->player.vel, &ground);   // the floor under where he let go
}

int ladder_tick(Scene *s, enum KEYBINDS keys, enum KEYBINDS pressed) {
  const LadderParams *P = &s->lad_p;
  const Exit *X = &s->way;
  Ladder *L = &s->lad;
  Player *pl = &s->player;
  float dt = s->params.tick_dt;
  float y_hi = X->y_top - P->top_margin;
  int up = (keys & BIND_FORWARD) != 0, down = (keys & BIND_BACK) != 0;

  if (L->mode == LAD_NONE) {
    if (!up && !down) { if (pl->upper) L->armed = 1; return 0; }
    int v = volume_of(s);
    if (v == 1) {
      if (down && !up && pl->feet.y < X->y_floor + 0.3f) return 0;        // at the floor, S walks back
      pl->prev_eye = eye_of(pl);
      movement_reset(s);
      pl->eye_h = s->params.stand_eye_h;
      pl->feet.y = fmaxf(pl->feet.y, X->y_floor);
      L->mode = LAD_CLIMB;
      L->armed = 1;
      return 1;
    }
    if (v == 2 && up && !down && L->armed) {
      pl->prev_eye = eye_of(pl);
      movement_reset(s);
      pl->eye_h = s->params.stand_eye_h;
      pl->upper = 0;
      L->mode = LAD_MOUNT;
      L->t = 0.0f;
      L->from = pl->feet;
      L->to = (Vector3){ X->stand.x, y_hi, X->stand.y };
      L->armed = 0;
      return 1;
    }
    return 0;
  }

  pl->prev_eye = eye_of(pl);

  if (L->mode == LAD_TOPOUT || L->mode == LAD_MOUNT) {
    float T = L->mode == LAD_TOPOUT ? P->topout_time : P->mount_time;
    L->t += dt;
    float u = Clamp(L->t / T, 0.0f, 1.0f);
    float e = u * u * (3.0f - 2.0f * u);
    pl->feet = Vector3Lerp(L->from, L->to, e);
    pl->feet.y += P->hop * sinf(PI * u);
    if (u >= 1.0f) {
      pl->feet = L->to;
      if (L->mode == LAD_TOPOUT) {
        movement_reset(s);
        pl->upper = 1;
        L->mode = LAD_NONE;
        L->armed = 0;                           // still holding W: it must not mount him again
      } else {
        L->mode = LAD_CLIMB;                    // holding W, he waits at the top until W is let go
      }
    }
    return 1;
  }

  // LAD_CLIMB
  Vector2 lk = look_xz(pl);
  float k = 1.0f - expf(-P->snap_rate * dt);
  pl->feet.x += (X->stand.x - pl->feet.x) * k;
  pl->feet.z += (X->stand.y - pl->feet.z) * k;
  int may_leave = pl->feet.y < X->head_clear;
  int leave = (pressed & BIND_JUMP) || (keys & (BIND_LEFT | BIND_RIGHT | BIND_CROUCH)) || (up && lk.x < -0.2f);
  if (leave && may_leave) {
    Vector3 away = { -P->off_speed, P->off_up, 0.0f };
    if (!(pressed & BIND_JUMP)) away = (Vector3){ -0.5f, 0.0f, 0.0f };
    let_go(s, away);
    return 0;
  }
  if (down && !up && pl->feet.y <= X->y_floor + 0.01f) {
    pl->feet.y = X->y_floor;
    let_go(s, (Vector3){ 0, 0, 0 });
    s->move.grounded = 1;
    s->player.vel = (Vector3){ 0, 0, 0 };
    return 1;
  }
  float v = (up ? 1.0f : 0.0f) - (down ? 1.0f : 0.0f);
  if (!up) L->armed = 1;
  pl->feet.y = Clamp(pl->feet.y + v * P->climb_speed * dt, X->y_floor, y_hi);
  if (up && !down && pl->feet.y >= y_hi && L->armed) {
    L->mode = LAD_TOPOUT;
    L->t = 0.0f;
    L->from = pl->feet;
    L->to = (Vector3){ X->x_pit - 0.55f, X->y_top, X->c.y };
  }
  return 1;
}
