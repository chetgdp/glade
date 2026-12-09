// cave.c
// The cave as render triangles: the front wall the article lands on, the floor, the ceiling and
// the two side walls, each a grid displaced by one rock height function; the fire pit; the two
// prisoners' heads. Fills World.tris and World.face_refl for the BVH, the raster and the mirror.
//
// Form from the old cave's startup bake (rock_h.fs), moved from a texture into the geometry:
// limestone in bedding layers with rounded ledges, fractured faces from warped ridged noise, a few
// long thin fissures. The triangle budget sets the grid pitch, so the 1-4 keys change how much of
// that form the polygons carry; lit.fs adds the detail below the polygons.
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
  gen.cap = s->spec.triangle_budget < MAX_TRIANGLES ? s->spec.triangle_budget : MAX_TRIANGLES;
  gen.rng = 0x9e3779b9u;

  // Props first: their count is fixed, and the rock grids share whatever the budget leaves.
  fire_pit(s);
  heads(s);
  const Room *R = &s->room;
  int grid = gen.cap - gen.n;
  if (grid < 10) grid = 10;
  // Every surface reaches past its neighbours by the overlap, so the displaced seams never open.
  const float ov = 0.4f;
  float top = fmaxf(R->ceil_front, R->ceil_back) + ov;
  float W = R->x1 - R->x0, D = R->depth;
  Surface wall = { .O = { R->x0 - ov, R->wall_bottom, 0.0f }, .U = { 1, 0, 0 }, .V = { 0, 1, 0 }, .N = { 0, 0, 1 },
                   .w = W + 2.0f * ov, .hgt = R->ceil_front + ov - R->wall_bottom, .relief = R->rock_relief };
  Surface floor = { .O = { R->x0 - ov, 0.0f, -ov }, .U = { 0, 0, 1 }, .V = { 1, 0, 0 }, .N = { 0, 1, 0 },
                    .w = D + ov, .hgt = W + 2.0f * ov, .relief = R->floor_relief, .floor = 1 };
  Surface ceil = { .O = { R->x0 - ov, R->ceil_front, -ov }, .U = { 1, 0, 0 }, .V = { 0, 0, 1 }, .N = { 0, -1, 0 },
                   .w = W + 2.0f * ov, .hgt = D + ov, .relief = R->side_relief, .u0 = 31.0f, .v0 = 7.0f,
                   .slope = (R->ceil_back - R->ceil_front) / R->depth };
  Surface left = { .O = { R->x0, -ov, -ov }, .U = { 0, 1, 0 }, .V = { 0, 0, 1 }, .N = { 1, 0, 0 },
                   .w = top + ov, .hgt = D + ov, .relief = R->side_relief, .u0 = 57.0f, .v0 = 3.0f };
  Surface right = { .O = { R->x1, -ov, -ov }, .U = { 0, 0, 1 }, .V = { 0, 1, 0 }, .N = { -1, 0, 0 },
                    .w = D + ov, .hgt = top + ov, .relief = R->side_relief, .u0 = 91.0f, .v0 = 13.0f };
  // The left wall's U is up and V along z, so its bedding runs vertically; harmless off-screen.
  float side = 1.0f - R->wall_share - R->floor_share - R->ceil_share;
  surface(&wall, (int)((float)grid * R->wall_share));
  surface(&floor, (int)((float)grid * R->floor_share));
  surface(&ceil, (int)((float)grid * R->ceil_share));
  surface(&left, (int)((float)grid * 0.5f * side));
  surface(&right, (int)((float)grid * 0.5f * side));

  s->world.tri_count = gen.n;
  s->world.face_count = gen.n;
}
