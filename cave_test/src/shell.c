// shell.c
// The Grotte Chauvet from its plan: per-vertex floor and rock heights from the chamber table, the
// wall segments, and a grid that answers "which triangle is under this point". cave.c turns this
// into render triangles; collision.c walks the body against it. Pure C, no GPU: the native tests
// link it as it is.
#include "game.h"
#include <string.h>

static Vector2 map_to_world(Vector2 m) {
  static const float p0[2] = PLAN_P0, X[2] = PLAN_X, N[2] = PLAN_N;
  float dx = m.x - p0[0], dz = m.y - p0[1];
  return (Vector2){ dx * X[0] + dz * X[1], dx * N[0] + dz * N[1] + PLAN_SETBACK };
}

static float hash2(float x, float y) {
  float h = sinf(x * 127.1f + y * 311.7f) * 43758.5453f;
  return h - floorf(h);
}

static float seg_dist(Vector2 p, Vector2 a, Vector2 b) {
  float abx = b.x - a.x, aby = b.y - a.y;
  float t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / fmaxf(abx * abx + aby * aby, 1e-12f);
  t = Clamp(t, 0.0f, 1.0f);
  float dx = p.x - (a.x + abx * t), dy = p.y - (a.y + aby * t);
  return sqrtf(dx * dx + dy * dy);
}

static Vector2 V(int i) { return (Vector2){ plan_xz[i][0], plan_xz[i][1] }; }

// Inside the traced polygon (outer loop minus the pillars), by the even-odd rule over every loop.
int shell_inside(const Shell *sh, Vector2 p) {
  int in = 0;
  for (int k = 0; k < sh->seg_count; k++) {
    Vector2 a = V(sh->seg[k][0]), b = V(sh->seg[k][1]);
    if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y)) in = !in;
  }
  return in;
}

static int cell_of(const Shell *sh, float x, float z, int *cx, int *cz) {
  *cx = (int)floorf((x - sh->lo.x) / sh->cell);
  *cz = (int)floorf((z - sh->lo.y) / sh->cell);
  return *cx >= 0 && *cz >= 0 && *cx < sh->gw && *cz < sh->gh;
}

// Floor and rock heights under (x, z). Returns the triangle, or -1 outside the plan.
int shell_heights(const Shell *sh, float x, float z, float *floor_y, float *ceil_y) {
  int cx, cz;
  if (!cell_of(sh, x, z, &cx, &cz)) return -1;
  int c = cz * sh->gw + cx;
  for (int k = sh->tri_start[c]; k < sh->tri_start[c + 1]; k++) {
    int t = sh->tri_items[k];
    int i0 = plan_tri[t][0], i1 = plan_tri[t][1], i2 = plan_tri[t][2];
    Vector2 a = V(i0), b = V(i1), d = V(i2);
    float den = (b.y - d.y) * (a.x - d.x) + (d.x - b.x) * (a.y - d.y);
    if (fabsf(den) < 1e-12f) continue;
    float w0 = ((b.y - d.y) * (x - d.x) + (d.x - b.x) * (z - d.y)) / den;
    float w1 = ((d.y - a.y) * (x - d.x) + (a.x - d.x) * (z - d.y)) / den;
    float w2 = 1.0f - w0 - w1;
    if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;
    if (floor_y) *floor_y = w0 * sh->floor_y[i0] + w1 * sh->floor_y[i1] + w2 * sh->floor_y[i2];
    if (ceil_y) *ceil_y = w0 * sh->ceil_y[i0] + w1 * sh->ceil_y[i1] + w2 * sh->ceil_y[i2];
    return t;
  }
  return -1;
}

// Distance from (x, z) to the nearest wall within r; *n is the unit push direction (into the cave).
// Returns 1e9 if no wall is that close, and minus the distance if (x, z) is in the rock. The side
// comes from the inside test, not the nearest segment's normal: past a corner that juts into the
// cave the nearest point is the corner, and either segment's line can have him on its rock side.
float shell_wall(const Shell *sh, float x, float z, float r, Vector2 *n) {
  int x0, z0, x1, z1;
  cell_of(sh, x - r, z - r, &x0, &z0);
  cell_of(sh, x + r, z + r, &x1, &z1);
  x0 = x0 < 0 ? 0 : x0; z0 = z0 < 0 ? 0 : z0;
  x1 = x1 >= sh->gw ? sh->gw - 1 : x1; z1 = z1 >= sh->gh ? sh->gh - 1 : z1;
  float best = 1e9f;
  Vector2 p = { x, z }, q = p;
  int bs = -1;
  for (int cz = z0; cz <= z1; cz++)
    for (int cx = x0; cx <= x1; cx++) {
      int c = cz * sh->gw + cx;
      for (int k = sh->seg_start[c]; k < sh->seg_start[c + 1]; k++) {
        int s = sh->seg_items[k];
        Vector2 a = V(sh->seg[s][0]), b = V(sh->seg[s][1]);
        float abx = b.x - a.x, aby = b.y - a.y;
        float t = Clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / fmaxf(abx * abx + aby * aby, 1e-12f), 0.0f, 1.0f);
        Vector2 cp = { a.x + abx * t, a.y + aby * t };
        float d = Vector2Distance(p, cp);
        if (d < best) { best = d; q = cp; bs = s; }
      }
    }
  if (bs < 0 || best > r) return 1e9f;
  int in = shell_inside(sh, p);
  if (best < 1e-5f) { *n = sh->seg_n[bs]; return in ? best : -best; }
  Vector2 dv = { (p.x - q.x) / best, (p.y - q.y) / best };
  if (in) { *n = dv; return best; }
  *n = (Vector2){ -dv.x, -dv.y };
  return -best;
}

static void grid_build(Shell *sh) {
  sh->lo = (Vector2){ 1e9f, 1e9f };
  sh->hi = (Vector2){ -1e9f, -1e9f };
  for (int i = 0; i < PLAN_VERTS; i++) {
    sh->lo.x = fminf(sh->lo.x, plan_xz[i][0]); sh->lo.y = fminf(sh->lo.y, plan_xz[i][1]);
    sh->hi.x = fmaxf(sh->hi.x, plan_xz[i][0]); sh->hi.y = fmaxf(sh->hi.y, plan_xz[i][1]);
  }
  sh->lo.x -= 1.0f; sh->lo.y -= 1.0f; sh->hi.x += 1.0f; sh->hi.y += 1.0f;
  sh->cell = 4.0f;
  while (1) {
    sh->gw = (int)ceilf((sh->hi.x - sh->lo.x) / sh->cell);
    sh->gh = (int)ceilf((sh->hi.y - sh->lo.y) / sh->cell);
    if (sh->gw * sh->gh <= SHELL_GRID_MAX) break;
    sh->cell *= 1.25f;
  }
  int cells = sh->gw * sh->gh;
  // Two passes per list: count, then fill. Items go in by bounding box.
  for (int pass = 0; pass < 2; pass++) {
    static int fill_t[SHELL_GRID_MAX], fill_s[SHELL_GRID_MAX];
    if (pass == 0) { memset(sh->tri_start, 0, sizeof sh->tri_start); memset(sh->seg_start, 0, sizeof sh->seg_start); }
    else {
      int at = 0, as = 0;
      for (int c = 0; c < cells; c++) {
        int nt = sh->tri_start[c], ns = sh->seg_start[c];
        sh->tri_start[c] = at; sh->seg_start[c] = as; fill_t[c] = at; fill_s[c] = as;
        at += nt; as += ns;
      }
      sh->tri_start[cells] = at; sh->seg_start[cells] = as;
      sh->tri_items_n = at; sh->seg_items_n = as;
    }
    for (int t = 0; t < PLAN_TRIS + sh->seg_count; t++) {
      int is_seg = t >= PLAN_TRIS;
      float lx = 1e9f, lz = 1e9f, hx = -1e9f, hz = -1e9f;
      int nvx = is_seg ? 2 : 3;
      for (int k = 0; k < nvx; k++) {
        int i = is_seg ? sh->seg[t - PLAN_TRIS][k] : plan_tri[t][k];
        lx = fminf(lx, plan_xz[i][0]); hx = fmaxf(hx, plan_xz[i][0]);
        lz = fminf(lz, plan_xz[i][1]); hz = fmaxf(hz, plan_xz[i][1]);
      }
      int x0, z0, x1, z1;
      cell_of(sh, lx - 0.01f, lz - 0.01f, &x0, &z0);
      cell_of(sh, hx + 0.01f, hz + 0.01f, &x1, &z1);
      for (int cz = z0; cz <= z1; cz++)
        for (int cx = x0; cx <= x1; cx++) {
          if (cx < 0 || cz < 0 || cx >= sh->gw || cz >= sh->gh) continue;
          int c = cz * sh->gw + cx;
          if (pass == 0) { if (is_seg) sh->seg_start[c]++; else sh->tri_start[c]++; }
          else if (is_seg) { if (fill_s[c] < SHELL_ITEMS_MAX) sh->seg_items[fill_s[c]++] = (unsigned short)(t - PLAN_TRIS); }
          else { if (fill_t[c] < SHELL_ITEMS_MAX) sh->tri_items[fill_t[c]++] = (unsigned short)t; }
        }
    }
  }
}

void shell_build(Scene *s) {
  Shell *sh = &s->shell;
  const ShellSpec *P = &s->shell_spec;
  const Room *R = &s->room;
  // Wall segments, each turned so the cave is on its left: its inward normal is the left perpendicular.
  sh->seg_count = 0;
  for (int l = 0; l < PLAN_LOOPS; l++) {
    int a0 = plan_loop_start[l], n = plan_loop_start[l + 1] - a0;
    for (int k = 0; k < n; k++) {
      int a = plan_loop_idx[a0 + k], b = plan_loop_idx[a0 + (k + 1) % n];
      sh->seg[sh->seg_count][0] = (unsigned short)a;
      sh->seg[sh->seg_count][1] = (unsigned short)b;
      sh->seg_count++;
    }
  }
  for (int k = 0; k < sh->seg_count; k++) {
    Vector2 a = V(sh->seg[k][0]), b = V(sh->seg[k][1]);
    float ex = b.x - a.x, ez = b.y - a.y, len = sqrtf(ex * ex + ez * ez);
    Vector2 nl = { -ez / len, ex / len };
    Vector2 mid = { 0.5f * (a.x + b.x) + 0.05f * nl.x, 0.5f * (a.y + b.y) + 0.05f * nl.y };
    if (!shell_inside(sh, mid)) {
      unsigned short t = sh->seg[k][0]; sh->seg[k][0] = sh->seg[k][1]; sh->seg[k][1] = t;
      nl = (Vector2){ -nl.x, -nl.y };
    }
    sh->seg_n[k] = nl;
  }
  // Chamber anchors in world space.
  Vector2 cw[CHAMBERS];
  for (int c = 0; c < CHAMBERS; c++) cw[c] = map_to_world(DEFAULT_CHAMBERS[c].map);
  Vector2 col = map_to_world(P->collapse_map);
  int on_wall[PLAN_VERTS];
  memset(on_wall, 0, sizeof on_wall);
  for (int k = 0; k < sh->seg_count; k++) on_wall[sh->seg[k][0]] = on_wall[sh->seg[k][1]] = 1;
  for (int i = 0; i < PLAN_VERTS; i++) {
    Vector2 p = V(i);
    double w = 0, fl = 0, he = 0, hm = 0;
    int nearest = 0; float nd = 1e9f;
    for (int c = 0; c < CHAMBERS; c++) {
      const Chamber *C = &DEFAULT_CHAMBERS[c];
      float d = Vector2Distance(p, cw[c]);
      if (d < nd) { nd = d; nearest = c; }
      double wc = exp(-(double)(d / C->radius) * (double)(d / C->radius));
      w += wc; fl += wc * C->floor; he += wc * C->h_edge; hm += wc * C->h_mid;
    }
    if (w < 1e-30) { const Chamber *C = &DEFAULT_CHAMBERS[nearest]; w = 1; fl = C->floor; he = C->h_edge; hm = C->h_mid; }
    fl /= w; he /= w; hm /= w;
    float dw = 1e9f;
    if (!on_wall[i]) for (int k = 0; k < sh->seg_count; k++) dw = fminf(dw, seg_dist(p, V(sh->seg[k][0]), V(sh->seg[k][1])));
    else dw = 0.0f;
    sh->wall_d[i] = dw;
    float v = Clamp(dw / P->vault, 0.0f, 1.0f);
    v = v * v * (3.0f - 2.0f * v);
    float h = (float)he + ((float)hm - (float)he) * v;
    // The prisoners' floor: flat y = 0 across the letters wall's room, the cave's own floor returning outside it.
    float ox = fmaxf(fmaxf(R->x0 - 2.0f - p.x, p.x - (R->x1 + 2.0f)), 0.0f);
    float oz = fmaxf(fmaxf(PLAN_SETBACK - p.y, p.y - (R->depth + 1.0f)), 0.0f);
    float out = sqrtf(ox * ox + oz * oz);
    float k = Clamp(out / P->room_blend, 0.0f, 1.0f);
    k = k * k * (3.0f - 2.0f * k);
    float f = (float)fl * k + P->floor_jitter * k * (hash2(p.x, p.y) - 0.5f);
    float cj = P->ceil_jitter * (hash2(p.y + 17.0f, p.x - 5.0f) - 0.5f) * (on_wall[i] ? 0.5f : 1.0f);
    float ce = f + fmaxf(h + cj, P->min_headroom);
    // The Large Collapse: a bowl in the floor; the rock above stays where it was.
    float dc = Vector2Distance(p, col);
    if (dc < P->collapse_r) { float q = 1.0f - (dc / P->collapse_r) * (dc / P->collapse_r); f -= P->collapse_depth * q * q; }
    sh->floor_y[i] = f;
    sh->ceil_y[i] = ce;
  }
  // The shaft: its ring opens in the rock; the cap sits shaft_height above the Brunel floor under it.
  float top = -1e9f, base = 0.0f;
  for (int k = 0; k < PLAN_SHAFT_RING; k++) { int i = plan_shaft_ring[k]; top = fmaxf(top, sh->ceil_y[i]); base += sh->floor_y[i]; }
  base /= (float)PLAN_SHAFT_RING;
  sh->shaft_top = fmaxf(base + P->shaft_height, top + 1.0f);
  grid_build(sh);
}
