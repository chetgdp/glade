// exit.c
// The way out of the Grotte Chauvet, as axis-aligned boxes over the plan's shaft hole: the square
// tube through Brunel's roof, the passage along -x, the plain of open air above the highest rock,
// the ladder, and the invisible walls that keep him on it. Pure C: the native tests link it as it is.
// Built once after shell_build (it reads the shell's heights).
#include "game.h"

static void add_box(Exit *X, Vector3 lo, Vector3 hi, int kind) {
  if (X->nbox >= EXIT_BOX_MAX) return;
  X->box[X->nbox++] = (ExitBox){ lo, hi, kind };
}

static void add_solid(Colliders *c, Vector3 lo, Vector3 hi) {
  if (c->count >= MAX_COLLIDERS) return;
  c->items[c->count++] = (Collider){ { 0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z) },
                                     { hi.x - lo.x, hi.y - lo.y, hi.z - lo.z } };
}

static Vector3 v3(float x, float y, float z) { return (Vector3){ x, y, z }; }

void exit_build(Scene *s) {
  const ExitSpec *E = &s->exit_spec;
  const DaySpec *D = &s->day_spec;
  const Shell *sh = &s->shell;
  Exit *X = &s->way;
  static const float sc[2] = PLAN_SHAFT_C;
  *X = (Exit){ 0 };
  float cx = sc[0], cz = sc[1];
  X->c = (Vector2){ cx, cz };

  float rock_max = -1e9f, ring_lo = 1e9f;
  for (int i = 0; i < PLAN_VERTS; i++) rock_max = fmaxf(rock_max, sh->ceil_y[i]);
  for (int k = 0; k < PLAN_SHAFT_RING; k++) ring_lo = fminf(ring_lo, sh->ceil_y[plan_shaft_ring[k]]);
  float fl = 0, ce = 0;
  X->stand = (Vector2){ cx + E->rail_x - 0.45f, cz };
  shell_heights(sh, X->stand.x, X->stand.y, &fl, &ce);
  X->y_floor = fl;
  X->y_top = fmaxf(rock_max + E->plateau_over, fl + s->shell_spec.shaft_height);
  X->y_collar = ring_lo - 0.3f;
  X->head_clear = ring_lo - 2.2f;                    // eye 1.7 + head sphere 0.4 + a hand
  float h = E->shaft_half, w = E->wall, P = E->plain;
  X->x_pit = cx - h;
  X->x_mouth = X->x_pit - E->passage_len;
  float yt = X->y_top, yp = yt - E->plateau_thick;
  float yh = yt + E->hut_h, yr = yh + E->roof;

  // What is drawn. The plain: four slabs around the pit's mouth, out to the horizon.
  add_box(X, v3(cx - P, yp, cz - P), v3(cx - h, yt, cz + P), 0);
  add_box(X, v3(cx + h, yp, cz - P), v3(cx + P, yt, cz + P), 0);
  add_box(X, v3(cx - h, yp, cz + h), v3(cx + h, yt, cz + P), 0);
  add_box(X, v3(cx - h, yp, cz - P), v3(cx + h, yt, cz - h), 0);
  // The tube under the plain, from just under Brunel's rock.
  add_box(X, v3(cx - h - w, X->y_collar, cz - h - w), v3(cx - h, yp, cz + h + w), 1);
  add_box(X, v3(cx + h, X->y_collar, cz - h - w), v3(cx + h + w, yp, cz + h + w), 1);
  add_box(X, v3(cx - h, X->y_collar, cz + h), v3(cx + h, yp, cz + h + w), 1);
  add_box(X, v3(cx - h, X->y_collar, cz - h - w), v3(cx + h, yp, cz - h), 1);
  // The hut over the pit and the passage: two side walls, the back, the roof.
  add_box(X, v3(X->x_mouth, yt, cz + h), v3(cx + h + w, yh, cz + h + w), 1);
  add_box(X, v3(X->x_mouth, yt, cz - h - w), v3(cx + h + w, yh, cz - h), 1);
  add_box(X, v3(cx + h, yt, cz - h), v3(cx + h + w, yh, cz + h), 1);
  add_box(X, v3(X->x_mouth, yh, cz - h - w), v3(cx + h + w, yr, cz + h + w), 1);
  // The ladder: two rails, a rung every rung_gap, up to a hand-hold above the top.
  float lx = cx + E->rail_x, rw = 0.5f * E->rail_w;
  for (int side = -1; side <= 1; side += 2)
    add_box(X, v3(lx - rw, X->y_floor, cz + side * E->rail_half - rw), v3(lx + rw, yt + 0.9f, cz + side * E->rail_half + rw), 2);
  for (float y = X->y_floor + 0.45f; y < yt - 0.1f; y += E->rung_gap)
    add_box(X, v3(lx - rw, y - rw, cz - E->rail_half), v3(lx + rw, y + rw, cz + E->rail_half), 2);

  // What stops him in the open (Player.upper): the plain's floor over the walkable rectangle, the
  // lid over the pit (he gets onto the ladder by the climbing rules, never by walking), the hut's
  // walls and roof, and four invisible walls tall enough that no jump clears them.
  Colliders *c = &X->solids;
  c->player_radius = s->solids.player_radius > 0.0f ? s->solids.player_radius : 0.4f;
  float xb0 = X->x_mouth - E->walk_out, xb1 = cx + h + w + E->walk_back;
  float zb0 = cz - E->walk_side, zb1 = cz + E->walk_side;
  add_solid(c, v3(xb0, yp, zb0), v3(cx - h, yt, zb1));
  add_solid(c, v3(cx + h, yp, zb0), v3(xb1, yt, zb1));
  add_solid(c, v3(cx - h, yp, cz + h), v3(cx + h, yt, zb1));
  add_solid(c, v3(cx - h, yp, zb0), v3(cx + h, yt, cz - h));
  add_solid(c, v3(cx - h, yp, cz - h), v3(cx + h, yh, cz + h));                   // the lid over the pit
  add_solid(c, v3(X->x_mouth, yt, cz + h), v3(cx + h + w, yh, cz + h + w));
  add_solid(c, v3(X->x_mouth, yt, cz - h - w), v3(cx + h + w, yh, cz - h));
  add_solid(c, v3(cx + h, yt, cz - h), v3(cx + h + w, yh, cz + h));
  add_solid(c, v3(X->x_mouth, yh, cz - h - w), v3(cx + h + w, yr, cz + h + w));
  float top = yt + E->wall_h;
  add_solid(c, v3(xb0 - 1.0f, yp - 2.0f, zb0 - 1.0f), v3(xb0, top, zb1 + 1.0f));
  add_solid(c, v3(xb1, yp - 2.0f, zb0 - 1.0f), v3(xb1 + 1.0f, top, zb1 + 1.0f));
  add_solid(c, v3(xb0, yp - 2.0f, zb1), v3(xb1, top, zb1 + 1.0f));
  add_solid(c, v3(xb0, yp - 2.0f, zb0 - 1.0f), v3(xb1, top, zb0));

  // The day's ramp box (lit.fs dayLight): the walls' inner faces are inside it, their outer faces out.
  X->hut_lo = v3(X->x_mouth - 0.05f, yt - 4.0f, cz - h - 0.5f * w);
  X->hut_hi = v3(cx + h + 0.5f * w, yh + 0.5f * E->roof, cz + h + 0.5f * w);
  // The sun is on the passage's open side (-x), turned az off its axis.
  float el = D->elevation * (PI / 180.0f), az = D->azimuth * (PI / 180.0f);
  X->sun_dir = v3(-cosf(az) * cosf(el), sinf(el), sinf(az) * cosf(el));
  sh = NULL;
}

// 0 in the cave, 1 over the plain; in the passage it rises from the pit (0) to the mouth (1).
float exit_day(const Scene *s, Vector3 p) {
  const Exit *X = &s->way;
  if (p.y < X->y_top - 1.0f) return 0.0f;
  if (p.x > X->hut_lo.x && p.x < X->hut_hi.x && p.z > X->hut_lo.z && p.z < X->hut_hi.z && p.y < X->hut_hi.y) {
    float t = Clamp((p.x - X->x_pit) / ((X->x_mouth + 1.0f) - X->x_pit), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
  }
  return 1.0f;
}
