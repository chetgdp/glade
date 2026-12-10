// cave.c
// The cave as render triangles: the Grotte Chauvet's shell from shell.c (the plan's triangles as
// floor and rock overhead, one vertical quad per wall segment, the modern shaft as a hexagonal
// tube), the letters wall as a grid displaced by one rock height function in front of it, the fire
// pit, the two prisoners' heads. Fills World.tris and World.face_refl for the BVH, the raster and
// the mirror.
//
// Form from the old cave's startup bake (rock_h.fs), moved from a texture into the geometry:
// limestone in bedding layers with rounded ledges, fractured faces from warped ridged noise, a few
// long thin fissures. The triangle budget sets the letters wall's grid pitch, so the 1-4 keys change
// how much of that form the polygons carry; lit.fs adds the detail below the polygons. The shell is
// extreme low poly at every preset: pure shape, about 2000 triangles for the whole cave.
#include "game.h"
#include <stdint.h>
#include <stdlib.h>

typedef struct Gen {
  Tri *tris;
  float *face_refl;
  int n, cap;
  uint32_t rng;
  const Room *room;
} Gen;

static Gen gen;

static uint32_t rnd(void) {
  gen.rng ^= gen.rng << 13;
  gen.rng ^= gen.rng >> 17;
  gen.rng ^= gen.rng << 5;
  return gen.rng;
}
static float rf(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
static float rr(float a, float b) { return a + (b - a) * rf(); }

// Linear rgb to the display-space bytes the vertex colour carries (lit.fs takes toLinear of it).
// a is 255 minus the shader's detail amount: 0 on rock, 255 on plain faces.
static Color col_of(Vector3 lin, float detail) {
  float c[3] = { lin.x, lin.y, lin.z };
  unsigned char b[3];
  for (int i = 0; i < 3; i++) {
    float v = powf(Clamp(c[i], 0.0f, 1.0f), 1.0f / 2.2f);
    b[i] = (unsigned char)lroundf(v * 255.0f);
  }
  return (Color){ b[0], b[1], b[2], (unsigned char)lroundf(255.0f * (1.0f - Clamp(detail, 0.0f, 1.0f))) };
}

// One triangle, its own flat face. Counter-clockwise seen from inside the cave (the raster culls
// back faces; the per-vertex tracer takes the winding normal as the hemisphere to trace).
static void tri(Vector3 a, Vector3 b, Vector3 c, Color col, float refl) {
  if (gen.n >= gen.cap) return;
  int f = gen.n;
  gen.tris[gen.n++] = (Tri){ a, b, c, col, f };
  gen.face_refl[f] = refl;
}

// --- rock height, ported from the old rock_h.fs -------------------------------------------------

static float hash12(float x, float y) {
  float qx = x * 0.1031f, qy = y * 0.1031f, qz = x * 0.1031f;
  qx -= floorf(qx); qy -= floorf(qy); qz -= floorf(qz);
  float d = qx * (qy + 33.33f) + qy * (qz + 33.33f) + qz * (qx + 33.33f);
  qx += d; qy += d; qz += d;
  float r = (qx + qy) * qz;
  return r - floorf(r);
}
static float vnoise(float x, float y) {
  float ix = floorf(x), iy = floorf(y), fx = x - ix, fy = y - iy;
  float ux = fx * fx * (3.0f - 2.0f * fx), uy = fy * fy * (3.0f - 2.0f * fy);
  float a = hash12(ix, iy), b = hash12(ix + 1, iy), c = hash12(ix, iy + 1), d = hash12(ix + 1, iy + 1);
  return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
}
static float fbm(float x, float y, int oct) {
  float s = 0, a = 0.5f, n = 0;
  for (int i = 0; i < oct; i++) {
    s += a * vnoise(x, y); n += a;
    float nx = 1.6f * x - 1.2f * y + 3.1f, ny = 1.2f * x + 1.6f * y + 7.7f;
    x = nx; y = ny; a *= 0.5f;
  }
  return s / n;
}
static float ridged(float x, float y) {
  float s = 0, a = 0.5f, n = 0;
  for (int i = 0; i < 4; i++) {
    float v = 1.0f - fabsf(2.0f * vnoise(x, y) - 1.0f);
    s += a * v * v; n += a;
    float nx = 1.6f * x - 1.2f * y + 5.3f, ny = 1.2f * x + 1.6f * y + 1.9f;
    x = nx; y = ny; a *= 0.5f;
  }
  return s / n;
}

// (u, v) in surface metres, v up the bedding. Height 0..1, tone 0..1, wet 0..1.
typedef struct RockSample { float h, tone, wet; } RockSample;
static RockSample rock(float u, float v) {
  const Room *R = gen.room;
  float px = u * R->rock_scale, py = v * R->rock_scale;
  float wx = fbm(px * 0.35f + 2.0f, py * 0.35f + 2.0f, 4) - 0.5f;
  float wy = fbm(px * 0.35f + 8.0f, py * 0.35f + 8.0f, 4) - 0.5f;
  float ly = v * 2.2f + wy * 1.6f + 0.25f * sinf(u * 0.7f);
  float layer = floorf(ly), lf = ly - layer;
  float ledge = (lf < 0.25f ? (lf / 0.25f) * (lf / 0.25f) * (3.0f - 2.0f * lf / 0.25f) : 1.0f) * (1.0f - 0.4f * lf);
  float facet = ridged(px * 0.7f + wx * 2.5f, py * 0.7f + wy * 2.5f);
  float rough = ridged(px * 2.6f + wx * 3.0f + 4.0f, py * 2.6f + wy * 3.0f + 4.0f);
  float swell = fbm(px * 0.25f + 13.0f, py * 0.25f + 13.0f, 3);
  float fl = fabsf(fbm(px * 0.22f + wx * 0.8f + 31.0f, py * 0.22f + wy * 0.8f + 31.0f, 4) - 0.5f);
  float open = Clamp((fbm(px * 0.5f + 21.0f, py * 0.5f + 21.0f, 3) - 0.55f) / 0.2f, 0.0f, 1.0f);
  float fissure = (fl < 0.006f ? 1.0f - fl / 0.006f : 0.0f) * open;
  float h = 0.22f * swell + 0.38f * facet + R->strata * 0.20f * ledge + 0.16f * rough;
  h -= 0.10f * fissure;
  h = Clamp(h * 0.95f + 0.05f, 0.0f, 1.0f);
  float stain = fbm(u * 5.0f + wx * 2.0f, v * 1.3f + wy * 2.0f, 4);
  float tone = 0.58f + 0.14f * (hash12(layer, 5.0f) - 0.5f) + 0.22f * (facet - 0.5f) + 0.15f * (rough - 0.5f) +
               0.12f * (fbm(px * 0.6f + 40.0f, py * 0.6f + 40.0f, 3) - 0.5f);
  float wet = Clamp((stain - 0.55f) / 0.25f, 0.0f, 1.0f);
  tone -= 0.08f * wet;
  tone *= 1.0f - 0.5f * R->cavity * fissure;
  tone *= 1.0f - R->cavity * 0.5f * (0.5f - h);
  return (RockSample){ h, Clamp(tone, 0.0f, 1.0f), wet };
}

// --- displaced grids ----------------------------------------------------------------------------

// A rock surface: origin O, unit axes U (along) and V (up the bedding), interior normal N = U x V.
// size w x hgt metres, cells from the budget. (u0, v0) offsets the noise so surfaces differ.
typedef struct Surface {
  Vector3 O, U, V, N;
  float w, hgt;
  float relief;
  float u0, v0;
  int floor;           // packed earth: flat albedo, the floor relief, the floor's mirror share
  float slope;         // ceiling: height gained per metre along V (the sloped roof)
} Surface;

#define GRID_MAX 400
static Vector3 grid_p[(GRID_MAX + 1) * (GRID_MAX + 1)];

static void surface(const Surface *S, int tris) {
  const Room *R = gen.room;
  int cells = tris / 2;
  if (cells < 1) return;
  float c = sqrtf(S->w * S->hgt / (float)cells);
  int nu = (int)ceilf(S->w / c), nv = (int)ceilf(S->hgt / c);
  while (nu * nv * 2 > tris && (nu > 1 || nv > 1)) { if (nu >= nv && nu > 1) nu--; else if (nv > 1) nv--; }
  if (nu < 1) nu = 1;
  if (nv < 1) nv = 1;
  if (nu > GRID_MAX) nu = GRID_MAX;
  if (nv > GRID_MAX) nv = GRID_MAX;
  for (int j = 0; j <= nv; j++)
    for (int i = 0; i <= nu; i++) {
      float u = S->w * (float)i / (float)nu, v = S->hgt * (float)j / (float)nv;
      float d;
      if (S->floor) d = S->relief * (fbm((u + S->u0) * 1.7f, (v + S->v0) * 1.7f, 4) - 0.5f);
      else d = S->relief * (rock(u + S->u0, v + S->v0).h - 0.5f);
      Vector3 p = Vector3Add(S->O, Vector3Add(Vector3Scale(S->U, u), Vector3Scale(S->V, v)));
      p.y += S->slope * v;
      grid_p[j * (nu + 1) + i] = Vector3Add(p, Vector3Scale(S->N, d));
    }
  for (int j = 0; j < nv; j++)
    for (int i = 0; i < nu; i++) {
      Vector3 p00 = grid_p[j * (nu + 1) + i], p10 = grid_p[j * (nu + 1) + i + 1];
      Vector3 p01 = grid_p[(j + 1) * (nu + 1) + i], p11 = grid_p[(j + 1) * (nu + 1) + i + 1];
      // Split along the shorter diagonal so a ridge stays a ridge.
      int alt = Vector3DistanceSqr(p00, p11) > Vector3DistanceSqr(p10, p01);
      Vector3 q[2][3] = { { p00, p10, p11 }, { p00, p11, p01 } };
      if (alt) {
        q[0][0] = p00; q[0][1] = p10; q[0][2] = p01;
        q[1][0] = p10; q[1][1] = p11; q[1][2] = p01;
      }
      for (int k = 0; k < 2; k++) {
        float cu = S->w * ((float)i + (k ? 0.33f : 0.67f)) / (float)nu;
        float cv = S->hgt * ((float)j + (k ? 0.67f : 0.33f)) / (float)nv;
        Color col;
        float refl;
        if (S->floor) {
          float t = 0.7f + 0.6f * fbm((cu + S->u0) * 0.9f + 11.0f, (cv + S->v0) * 0.9f + 11.0f, 3);
          col = col_of(Vector3Scale(R->floor_albedo, t), R->floor_detail);
          refl = R->floor_refl;
        } else {
          RockSample r = rock(cu + S->u0, cv + S->v0);
          float t = r.tone * r.tone * (3.0f - 2.0f * r.tone);
          Vector3 alb = Vector3Lerp(R->rock_lo, R->rock_hi, t);
          if (r.wet > 0.5f) alb = Vector3Scale(alb, 0.8f);
          col = col_of(alb, 1.0f);
          refl = r.wet > 0.5f ? R->wet_refl : 0.0f;
        }
        tri(q[k][0], q[k][1], q[k][2], col, refl);
      }
    }
}

// --- props --------------------------------------------------------------------------------------

// An ellipsoid of rings x segs quads, outward-facing (counter-clockwise from outside).
static void ellipsoid(Vector3 c, Vector3 r, int rings, int segs, Color col, float jitter) {
  for (int j = 0; j < rings; j++)
    for (int i = 0; i < segs; i++) {
      Vector3 p[4];
      for (int k = 0; k < 4; k++) {
        int jj = j + (k >= 2), ii = i + (k == 1 || k == 2);
        float th = PI * (float)jj / (float)rings, ph = 2.0f * PI * (float)ii / (float)segs;
        float jt = 1.0f;
        if (jitter > 0.0f && jj > 0 && jj < rings)
          jt += jitter * (hash12((float)(ii % segs) * 3.1f + c.x * 17.0f, (float)jj * 5.7f + c.z * 13.0f) - 0.5f);
        p[k] = (Vector3){ c.x + r.x * jt * sinf(th) * cosf(ph), c.y + r.y * jt * cosf(th), c.z + r.z * jt * sinf(th) * sinf(ph) };
      }
      // p0 (j, i), p1 (j, i+1), p2 (j+1, i+1), p3 (j+1, i): seen from outside, top to bottom.
      if (j > 0) tri(p[0], p[1], p[2], col, 0.0f);
      if (j < rings - 1) tri(p[0], p[2], p[3], col, 0.0f);
    }
}

// Axis box, outward faces, rotated by yaw about its centre.
static void box(Vector3 c, Vector3 h, float yaw, Color col) {
  float cs = cosf(yaw), sn = sinf(yaw);
  Vector3 v[8];
  for (int k = 0; k < 8; k++) {
    float x = (k & 1) ? h.x : -h.x, y = (k & 2) ? h.y : -h.y, z = (k & 4) ? h.z : -h.z;
    v[k] = (Vector3){ c.x + x * cs - z * sn, c.y + y, c.z + x * sn + z * cs };
  }
  static const int f[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
  for (int i = 0; i < 6; i++) {
    tri(v[f[i][0]], v[f[i][1]], v[f[i][2]], col, 0.0f);
    tri(v[f[i][0]], v[f[i][2]], v[f[i][3]], col, 0.0f);
  }
}

static void fire_pit(const Scene *s) {
  const Room *R = &s->room;
  Vector3 b = s->fire.base;
  for (int i = 0; i < R->stones; i++) {
    float a = 2.0f * PI * ((float)i + rr(-0.2f, 0.2f)) / (float)R->stones;
    float sz = rr(0.07f, 0.11f);
    Vector3 c = { b.x + R->stone_ring * cosf(a), b.y + 0.5f * sz, b.z + R->stone_ring * sinf(a) };
    ellipsoid(c, (Vector3){ sz * rr(1.0f, 1.4f), sz * 0.8f, sz * rr(0.9f, 1.2f) }, 3, 5, col_of(R->stone_albedo, 1.0f), 0.35f);
  }
  Color ash = col_of(R->ash_albedo, 0.0f);
  for (int i = 0; i < 3; i++) {   // three charred logs, crossed under the flame
    float yaw = (float)i * (PI / 3.0f) + 0.3f;
    box((Vector3){ b.x, b.y + 0.035f + 0.04f * (float)i, b.z }, (Vector3){ 0.24f, 0.035f, 0.035f }, yaw, ash);
  }
}

static void heads(const Scene *s) {
  const Room *R = &s->room;
  Color hair = col_of(R->head_albedo, 0.0f);
  for (int i = 0; i < R->heads && i < 2; i++) {
    Vector3 c = R->head_at[i], r = R->head_r[i];
    ellipsoid(c, r, 7, 10, hair, 0.0f);
    // Neck and shoulders: never in view, but their shadows are on the wall with the letters'.
    box((Vector3){ c.x, c.y - r.y - 0.06f, c.z + 0.01f }, (Vector3){ 0.05f, 0.07f, 0.05f }, 0.0f, hair);
    box((Vector3){ c.x, c.y - r.y - 0.20f, c.z + 0.03f }, (Vector3){ 0.21f, 0.08f, 0.11f }, 0.0f, hair);
  }
}

// --- the shell ---------------------------------------------------------------------------------

// A triangle turned so its winding normal points along want (the interior side).
static void tri_facing(Vector3 a, Vector3 b, Vector3 c, Vector3 want, Color col, float refl) {
  Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
  if (Vector3DotProduct(n, want) < 0.0f) tri(a, c, b, col, refl);
  else tri(a, b, c, col, refl);
}

static void rock_face(Vector3 a, Vector3 b, Vector3 c, float u, float v, Vector3 want, int floor) {
  const Room *R = gen.room;
  if (floor) {
    float t = 0.7f + 0.6f * fbm(u * 0.9f + 11.0f, v * 0.9f + 11.0f, 3);
    tri_facing(a, b, c, want, col_of(Vector3Scale(R->floor_albedo, t), R->floor_detail), R->floor_refl);
    return;
  }
  RockSample r = rock(u, v);
  float t = r.tone * r.tone * (3.0f - 2.0f * r.tone);
  Vector3 alb = Vector3Lerp(R->rock_lo, R->rock_hi, t);
  if (r.wet > 0.5f) alb = Vector3Scale(alb, 0.8f);
  tri_facing(a, b, c, want, col_of(alb, 1.0f), r.wet > 0.5f ? R->wet_refl : 0.0f);
}

static void shell_tris(const Scene *s) {
  const Shell *sh = &s->shell;
  for (int t = 0; t < PLAN_TRIS; t++) {
    Vector3 f[3], k[3];
    float cx = 0, cz = 0;
    for (int j = 0; j < 3; j++) {
      int i = plan_tri[t][j];
      f[j] = (Vector3){ plan_xz[i][0], sh->floor_y[i], plan_xz[i][1] };
      k[j] = (Vector3){ plan_xz[i][0], sh->ceil_y[i], plan_xz[i][1] };
      cx += plan_xz[i][0] / 3.0f; cz += plan_xz[i][1] / 3.0f;
    }
    rock_face(f[0], f[1], f[2], cx, cz, (Vector3){ 0, 1, 0 }, 1);
    if (!plan_tri_shaft[t]) rock_face(k[0], k[1], k[2], cx + 31.0f, cz + 7.0f, (Vector3){ 0, -1, 0 }, 0);
  }
  for (int e = 0; e < sh->seg_count; e++) {
    int a = sh->seg[e][0], b = sh->seg[e][1];
    Vector3 af = { plan_xz[a][0], sh->floor_y[a], plan_xz[a][1] }, bf = { plan_xz[b][0], sh->floor_y[b], plan_xz[b][1] };
    Vector3 ac = { af.x, sh->ceil_y[a], af.z }, bc = { bf.x, sh->ceil_y[b], bf.z };
    Vector3 in = { sh->seg_n[e].x, 0.0f, sh->seg_n[e].y };
    float u = 0.5f * (af.x + bf.x) * 0.7f + 0.5f * (af.z + bf.z) * 0.7f, v = 0.25f * (af.y + bf.y + ac.y + bc.y);
    rock_face(af, bf, bc, u + 57.0f, v, in, 0);
    rock_face(af, bc, ac, u + 57.3f, v + 0.5f, in, 0);
  }
  // The modern shaft: a hexagonal tube from the Brunel Chamber's rock up to its cap.
  static const float sc[2] = PLAN_SHAFT_C;
  Vector3 cap = { sc[0], sh->shaft_top, sc[1] };
  for (int k = 0; k < PLAN_SHAFT_RING; k++) {
    int a = plan_shaft_ring[k], b = plan_shaft_ring[(k + 1) % PLAN_SHAFT_RING];
    Vector3 al = { plan_xz[a][0], sh->ceil_y[a], plan_xz[a][1] }, bl = { plan_xz[b][0], sh->ceil_y[b], plan_xz[b][1] };
    Vector3 ah = { al.x, sh->shaft_top, al.z }, bh = { bl.x, sh->shaft_top, bl.z };
    Vector3 in = { sc[0] - 0.5f * (al.x + bl.x), 0.0f, sc[1] - 0.5f * (al.z + bl.z) };
    rock_face(al, bl, bh, (float)k * 1.3f + 91.0f, 0.5f * (al.y + ah.y), in, 0);
    rock_face(al, bh, ah, (float)k * 1.3f + 91.5f, 0.5f * (al.y + ah.y) + 0.5f, in, 0);
    rock_face(ah, bh, cap, (float)k + 120.0f, 3.0f, (Vector3){ 0, -1, 0 }, 0);
  }
}

// --- the cave ------------------------------------------------------------------------------------

void generate_world(Scene *s) {
  if (!s->world.tris) s->world.tris = malloc(sizeof(Tri) * MAX_TRIANGLES);
  if (!s->world.face_refl) s->world.face_refl = malloc(sizeof(float) * MAX_TRIANGLES);
  s->world.tri_count = 0;
  s->world.face_count = 0;
  if (!s->world.tris || !s->world.face_refl) return;
  gen.tris = s->world.tris;
  gen.face_refl = s->world.face_refl;
  gen.room = &s->room;
  gen.n = 0;
  gen.cap = MAX_TRIANGLES;
  gen.rng = 0x9e3779b9u;

  // Props and the shell first: their counts are fixed, and the letters wall's grid gets whatever
  // the budget leaves (at least SHELL_WALL_MIN, so preset 1 still has a wall to read).
  fire_pit(s);
  heads(s);
  shell_tris(s);
  s->world.shell_tris = gen.n;
  const Room *R = &s->room;
  int budget = s->spec.triangle_budget < MAX_TRIANGLES ? s->spec.triangle_budget : MAX_TRIANGLES;
  int grid = budget - gen.n;
  if (grid < SHELL_WALL_MIN) grid = SHELL_WALL_MIN;
  if (grid > MAX_TRIANGLES - gen.n) grid = MAX_TRIANGLES - gen.n;
  // The panel reaches past the room by the overlap at the sides and the top; the shell's own wall
  // stands 0.3 m behind it (PLAN_SETBACK).
  const float ov = 0.4f;
  Surface wall = { .O = { R->x0 - ov, R->wall_bottom, 0.0f }, .U = { 1, 0, 0 }, .V = { 0, 1, 0 }, .N = { 0, 0, 1 },
                   .w = R->x1 - R->x0 + 2.0f * ov, .hgt = R->ceil_front + ov - R->wall_bottom, .relief = R->rock_relief };
  surface(&wall, grid);

  s->world.tri_count = gen.n;
  s->world.face_count = gen.n;
}
