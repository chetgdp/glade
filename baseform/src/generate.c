// generate.c
// Procedural low-poly town, the movement course and the jade agora: render triangles, one convex
// solid per shape, and AABB ledges for the mantle.
#include "game.h"
#include "coremath/cm_math.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TAU 6.28318530718f

typedef struct Gen {
  Tri *tris;
  int n, cap;
  Buildings *bs;
  uint32_t rng;
  int full;
  int faces;              // flat polygons emitted; both triangles of a quad share one id
  LightGrid *lg;          // lights recorded from the emissive faces (work list item 3)
  Lighting *light;        // live tunables: the light intensities
  unsigned char emit;     // emissive strength stamped into the next faces' vertex alpha
  float *face_refl;       // one reflection factor per flat face (work list item 8)
  float refl;             // factor stamped into the next faces
  Convex *solids;         // the scene's convex collision solids, grown as shapes are emitted
  int nsolids, cap_solids;
  int collide;            // 0 while an object-space mesh (a moving car) must not be a world solid
} Gen;

static Gen gen;

static uint32_t rnd(void) {
  gen.rng ^= gen.rng << 13;
  gen.rng ^= gen.rng >> 17;
  gen.rng ^= gen.rng << 5;
  return gen.rng;
}

static float rf(void) { return (rnd() >> 8) * (1.0f / 16777216.0f); }
static float rr(float a, float b) { return a + (b - a) * rf(); }
static int ri(int a, int b) { return a + (int)(rnd() % (uint32_t)(b - a + 1)); }

// Keep the spawn disc clear: a box whose nearest point is closer than 10 m gets no collider.
static int clear_of_spawn(float x, float z, float sx, float sz) {
  float dx = fmaxf(fabsf(x) - sx * 0.5f, 0.0f);
  float dz = fmaxf(fabsf(z) - sz * 0.5f, 0.0f);
  return dx * dx + dz * dz >= 100.0f;
}

static void add_collider(float x, float y, float z, float sx, float sy, float sz, Color c) {
  if (gen.bs->count >= MAX_COLLIDERS || !clear_of_spawn(x, z, sx, sz)) return;
  Building *b = &gen.bs->items[gen.bs->count++];
  b->center = (Vector3){ x, y, z };
  b->size = (Vector3){ sx, sy, sz };
  b->color = c;
}

// ---- convex collision solids ----
// A shape is emitted twice: its render triangles and one convex hull built from the same face loops.
// The capsule test reads the hull, so a face split into triangles is still one plane and no diagonal
// can catch the body. Face corners arrive in the render quad's a, b, c, d order; the polygon loop is
// a, b, d, c, which is the order that makes every quad's normal point outward.
typedef struct Hull {
  Vector3 v[CONV_MAX_VERTS];
  int nv;
  unsigned char idx[CONV_MAX_FACES * CONV_MAX_FACE_VERTS];
  int first[CONV_MAX_FACES];
  int count[CONV_MAX_FACES];
  int nf;
  int full;
} Hull;

static void hull_reset(Hull *h) {
  h->nv = 0;
  h->nf = 0;
  h->full = 0;
}

static int hull_vert(Hull *h, Vector3 p) {
  for (int i = 0; i < h->nv; i++)
    if (h->v[i].x == p.x && h->v[i].y == p.y && h->v[i].z == p.z) return i;
  if (h->nv >= CONV_MAX_VERTS) { h->full = 1; return 0; }
  h->v[h->nv] = p;
  return h->nv++;
}

static void hull_loop(Hull *h, const Vector3 *v, int n) {
  if (h->full) return;
  if (h->nf >= CONV_MAX_FACES || n > CONV_MAX_FACE_VERTS) { h->full = 1; return; }
  int first = h->nf * CONV_MAX_FACE_VERTS;
  for (int i = 0; i < n; i++) {
    int k = hull_vert(h, v[i]);
    if (h->full) return;
    h->idx[first + i] = (unsigned char)k;
  }
  h->first[h->nf] = first;
  h->count[h->nf] = n;
  h->nf++;
}

// The render quad's a, b, c, d corners as one outward polygon loop.
static void hull_quad(Hull *h, Vector3 a, Vector3 b, Vector3 c, Vector3 d) {
  Vector3 v[4] = { a, b, d, c };
  hull_loop(h, v, 4);
}

static void hull_tri(Hull *h, Vector3 a, Vector3 b, Vector3 c) {
  Vector3 v[3] = { a, b, c };
  hull_loop(h, v, 3);
}

// Axis-aligned box: the same six outward faces the box builder emits.
static void hull_box(Hull *h, Vector3 c, Vector3 s) {
  float x0 = c.x - s.x * 0.5f, x1 = c.x + s.x * 0.5f;
  float y0 = c.y - s.y * 0.5f, y1 = c.y + s.y * 0.5f;
  float z0 = c.z - s.z * 0.5f, z1 = c.z + s.z * 0.5f;
  hull_quad(h, (Vector3){ x0, y0, z1 }, (Vector3){ x1, y0, z1 }, (Vector3){ x0, y1, z1 }, (Vector3){ x1, y1, z1 });
  hull_quad(h, (Vector3){ x0, y0, z0 }, (Vector3){ x0, y1, z0 }, (Vector3){ x1, y0, z0 }, (Vector3){ x1, y1, z0 });
  hull_quad(h, (Vector3){ x0, y1, z0 }, (Vector3){ x0, y1, z1 }, (Vector3){ x1, y1, z0 }, (Vector3){ x1, y1, z1 });
  hull_quad(h, (Vector3){ x1, y0, z0 }, (Vector3){ x1, y1, z0 }, (Vector3){ x1, y0, z1 }, (Vector3){ x1, y1, z1 });
  hull_quad(h, (Vector3){ x0, y0, z0 }, (Vector3){ x0, y0, z1 }, (Vector3){ x0, y1, z0 }, (Vector3){ x0, y1, z1 });
  hull_quad(h, (Vector3){ x0, y0, z0 }, (Vector3){ x1, y0, z0 }, (Vector3){ x0, y0, z1 }, (Vector3){ x1, y0, z1 });
}

// Turn the hull into one Convex. The render budget bounds it too, so a shape the budget dropped
// never becomes an invisible collider.
static void hull_emit(Hull *h) {
  if (!gen.collide || gen.full || gen.n >= gen.cap || h->full || h->nf < 4 || h->nv < 4) return;
  if (gen.nsolids == gen.cap_solids) {
    int cap = gen.cap_solids ? gen.cap_solids * 2 : 512;
    Convex *grown = realloc(gen.solids, sizeof(Convex) * (size_t)cap);
    if (!grown) return;
    gen.solids = grown;
    gen.cap_solids = cap;
  }
  Convex *c = &gen.solids[gen.nsolids];
  memset(c, 0, sizeof *c);
  Vector3 lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
  for (int i = 0; i < h->nv; i++) {
    c->v[i] = h->v[i];
    lo.x = fminf(lo.x, h->v[i].x);
    lo.y = fminf(lo.y, h->v[i].y);
    lo.z = fminf(lo.z, h->v[i].z);
    hi.x = fmaxf(hi.x, h->v[i].x);
    hi.y = fmaxf(hi.y, h->v[i].y);
    hi.z = fmaxf(hi.z, h->v[i].z);
  }
  for (int f = 0; f < h->nf; f++) {
    c->face[f].first = (unsigned char)h->first[f];
    c->face[f].count = (unsigned char)h->count[f];
    for (int i = 0; i < h->count[f]; i++) c->idx[h->first[f] + i] = h->idx[h->first[f] + i];
    Vector3 a = c->v[c->idx[h->first[f]]];
    Vector3 b = c->v[c->idx[h->first[f] + 1]];
    Vector3 d = c->v[c->idx[h->first[f] + 2]];
    Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(d, a));
    float len = Vector3Length(n);
    n = len > 1e-9f ? Vector3Scale(n, 1.0f / len) : (Vector3){ 0.0f, 1.0f, 0.0f };
    c->n[f] = n;
    c->d[f] = Vector3DotProduct(n, a);
  }
  c->nv = (unsigned char)h->nv;
  c->nf = (unsigned char)h->nf;
  c->lo = lo;
  c->hi = hi;
  gen.nsolids++;
}

static int fits(int n) {
  if (gen.n + n > gen.cap) { gen.full = 1; return 0; }
  return 1;
}

static Color jit(Color c, int amt) {
  int r = c.r + ri(-amt, amt), g = c.g + ri(-amt, amt), b = c.b + ri(-amt, amt);
  return (Color){ (unsigned char)(r < 0 ? 0 : r > 255 ? 255 : r),
                  (unsigned char)(g < 0 ? 0 : g > 255 ? 255 : g),
                  (unsigned char)(b < 0 ? 0 : b > 255 ? 255 : b), 255 };
}

static Color pal(void) {
  return DEFAULT_PALETTE[rnd() % (sizeof(DEFAULT_PALETTE) / sizeof(DEFAULT_PALETTE[0]))];
}

static Color pal_other(Color a) {
  for (;;) {
    Color c = pal();
    if (c.r != a.r || c.g != a.g || c.b != a.b) return c;
  }
}

static const Color STONE = { 206, 198, 176, 255 };
static const Color DARK = { 58, 60, 72, 255 };
static const Color WOOD = { 112, 78, 48, 255 };
static const Color LEAF = { 96, 140, 72, 255 };
static const Color WARM = { 248, 230, 150, 255 };
static const Color PAPER = { 240, 236, 220, 255 };

static void tri_face(Vector3 a, Vector3 b, Vector3 c, Color col, int face) {
  if (gen.n >= gen.cap) return;
  // The vertex alpha carries the flat emissive strength; every other program reads only .rgb, so
  // the marker is free, and it survives the multiplication by the albedo in the lighting pass.
  gen.tris[gen.n++] = (Tri){ a, b, c, (Color){ col.r, col.g, col.b, gen.emit }, face };
  // Work list item 8: the mirror strength is per flat face. Alpha is already the emitter's, so the
  // factor travels in its own array and its own corner map instead of a second vertex channel.
  if (face >= 0 && face < MAX_TRIANGLES) gen.face_refl[face] = gen.refl;
}

// How much of the next faces' shading is the mirror ray. 0 for everything structural, so only the
// authored materials trace anything.
static void refl_faces(float factor) { gen.refl = factor; }

// Work list item 3: every emissive face also becomes one light of the grid, so the glowing panes
// and the lights that light the street can never disagree.
static void light_add(Vector3 pos, Vector3 rgb) {
  LightGrid *lg = gen.lg;
  if (lg->count == lg->cap) {
    int cap = lg->cap ? lg->cap * 2 : 256;
    Light *grown = realloc(lg->items, sizeof(Light) * (size_t)cap);
    if (!grown) return;
    lg->items = grown;
    lg->cap = cap;
  }
  lg->items[lg->count++] = (Light){ pos, rgb };
}

// The emitter's tint in linear light: its display-space albedo ^2.2. The intensity already carries
// the wattage, so only the hue has to move from the flat colour to the light.
static Vector3 light_tint(Color c) {
  return (Vector3){ cr_powf((float)c.r / 255.0f, 2.2f), cr_powf((float)c.g / 255.0f, 2.2f),
                    cr_powf((float)c.b / 255.0f, 2.2f) };
}

// A fraction of the face albedo; 255 saturates to white through ACES.
static void emit_faces(int strength) { gen.emit = (unsigned char)strength; }

// A pane is a light on the outside of its wall: sampled at the pane's centre, pushed 0.12 m clear
// of the quad so its own shadow ray leaves through the street and not through the wall behind it.
static void window_light(Vector3 c, Vector3 n, float area, Color tint) {
  Vector3 rgb = light_tint(tint), k = { area * gen.light->window_radiance, 0.0f, 0.0f };
  light_add((Vector3){ c.x + n.x * 0.12f, c.y + n.y * 0.12f, c.z + n.z * 0.12f },
            (Vector3){ rgb.x * k.x, rgb.y * k.x, rgb.z * k.x });
  gen.lg->windows++;
}

// A lone triangle is one flat face.
static void tri(Vector3 a, Vector3 b, Vector3 c, Color col) {
  tri_face(a, b, c, col, gen.faces++);
}

// quad(a,b,c,d) emits (a,b,c) and (d,c,b); callers pass the CCW order seen from outside.
// Both triangles carry one face id, so a filter can treat the diagonal as interior.
static void quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color col) {
  int face = gen.faces++;
  tri_face(a, b, c, col, face);
  tri_face(d, c, b, col, face);
}

static void box(Vector3 c, Vector3 s, Color col) {
  float x0 = c.x - s.x * 0.5f, x1 = c.x + s.x * 0.5f;
  float y0 = c.y - s.y * 0.5f, y1 = c.y + s.y * 0.5f;
  float z0 = c.z - s.z * 0.5f, z1 = c.z + s.z * 0.5f;
  quad((Vector3){ x0, y0, z1 }, (Vector3){ x1, y0, z1 }, (Vector3){ x0, y1, z1 }, (Vector3){ x1, y1, z1 }, col);
  quad((Vector3){ x0, y0, z0 }, (Vector3){ x0, y1, z0 }, (Vector3){ x1, y0, z0 }, (Vector3){ x1, y1, z0 }, col);
  quad((Vector3){ x0, y1, z0 }, (Vector3){ x0, y1, z1 }, (Vector3){ x1, y1, z0 }, (Vector3){ x1, y1, z1 }, col);
  quad((Vector3){ x1, y0, z0 }, (Vector3){ x1, y1, z0 }, (Vector3){ x1, y0, z1 }, (Vector3){ x1, y1, z1 }, col);
  quad((Vector3){ x0, y0, z0 }, (Vector3){ x0, y0, z1 }, (Vector3){ x0, y1, z0 }, (Vector3){ x0, y1, z1 }, col);
  quad((Vector3){ x0, y0, z0 }, (Vector3){ x1, y0, z0 }, (Vector3){ x0, y0, z1 }, (Vector3){ x1, y0, z1 }, col);
  Hull h;
  hull_reset(&h);
  hull_box(&h, c, s);
  hull_emit(&h);
}

static void gable(Vector3 c, float w, float d, float h, Color col) {
  float x0 = c.x - w * 0.5f, x1 = c.x + w * 0.5f;
  float z0 = c.z - d * 0.5f, z1 = c.z + d * 0.5f;
  float y = c.y, yr = c.y + h, zc = c.z;
  quad((Vector3){ x0, y, z1 }, (Vector3){ x1, y, z1 }, (Vector3){ x1, yr, zc }, (Vector3){ x0, yr, zc }, col);
  quad((Vector3){ x0, y, z0 }, (Vector3){ x0, yr, zc }, (Vector3){ x1, y, z0 }, (Vector3){ x1, yr, zc }, col);
  tri((Vector3){ x0, y, z0 }, (Vector3){ x0, y, z1 }, (Vector3){ x0, yr, zc }, col);
  tri((Vector3){ x1, y, z0 }, (Vector3){ x1, yr, zc }, (Vector3){ x1, y, z1 }, col);
  // The roof is a closed tent: the same slopes and ends plus the floor over the wall below.
  Hull hv;
  hull_reset(&hv);
  hull_quad(&hv, (Vector3){ x0, y, z1 }, (Vector3){ x1, y, z1 }, (Vector3){ x1, yr, zc }, (Vector3){ x0, yr, zc });
  hull_quad(&hv, (Vector3){ x0, y, z0 }, (Vector3){ x0, yr, zc }, (Vector3){ x1, y, z0 }, (Vector3){ x1, yr, zc });
  hull_tri(&hv, (Vector3){ x0, y, z0 }, (Vector3){ x0, y, z1 }, (Vector3){ x0, yr, zc });
  hull_tri(&hv, (Vector3){ x1, y, z0 }, (Vector3){ x1, yr, zc }, (Vector3){ x1, y, z1 });
  hull_quad(&hv, (Vector3){ x0, y, z0 }, (Vector3){ x1, y, z0 }, (Vector3){ x0, y, z1 }, (Vector3){ x1, y, z1 });
  hull_emit(&hv);
}

// Vertical n-sided prism, caps included.
static void cylinder(int n, Vector3 base, float r, float h, Color col) {
  if (n < 3 || !fits(4 * n)) return;
  Vector3 top = { base.x, base.y + h, base.z };
  Hull hv;
  hull_reset(&hv);
  Vector3 cap_top[CONV_MAX_FACE_VERTS], cap_bot[CONV_MAX_FACE_VERTS];
  int solid = gen.n < gen.cap && n <= CONV_MAX_FACE_VERTS;
  for (int i = 0; i < n; i++) {
    float a0 = TAU * (float)i / (float)n, a1 = TAU * (float)(i + 1) / (float)n;
    Vector3 b0 = { base.x + r * cr_cosf(a0), base.y, base.z + r * cr_sinf(a0) };
    Vector3 b1 = { base.x + r * cr_cosf(a1), base.y, base.z + r * cr_sinf(a1) };
    Vector3 t0 = { b0.x, top.y, b0.z }, t1 = { b1.x, top.y, b1.z };
    quad(b0, t0, b1, t1, col);
    tri(top, t1, t0, col);
    tri(base, b0, b1, col);
    if (solid) { hull_quad(&hv, b0, t0, b1, t1); cap_top[i] = t0; cap_bot[i] = b0; }
  }
  if (solid) {
    Vector3 rev[CONV_MAX_FACE_VERTS];
    for (int i = 0; i < n; i++) rev[i] = cap_top[n - 1 - i];
    hull_loop(&hv, rev, n);
    hull_loop(&hv, cap_bot, n);
    hull_emit(&hv);
  }
}

// n-sided cone standing on its base, bottom cap included.
static void cone(int n, Vector3 base, float r, float h, Color col) {
  if (n < 3 || !fits(2 * n)) return;
  Vector3 apex = { base.x, base.y + h, base.z };
  Hull hv;
  hull_reset(&hv);
  Vector3 cap[CONV_MAX_FACE_VERTS];
  int solid = gen.n < gen.cap && n <= CONV_MAX_FACE_VERTS;
  for (int i = 0; i < n; i++) {
    float a0 = TAU * (float)i / (float)n, a1 = TAU * (float)(i + 1) / (float)n;
    Vector3 p0 = { base.x + r * cr_cosf(a0), base.y, base.z + r * cr_sinf(a0) };
    Vector3 p1 = { base.x + r * cr_cosf(a1), base.y, base.z + r * cr_sinf(a1) };
    tri(p0, apex, p1, col);
    tri(base, p0, p1, col);
    if (solid) { hull_tri(&hv, p0, apex, p1); cap[i] = p0; }
  }
  if (solid) { hull_loop(&hv, cap, n); hull_emit(&hv); }
}

// Scene 6's ground reads its plan: paved streets, a gravel court, rammed earth everywhere else
// (the field included), darker outside the rampart. Cell centres decide; the cells are 16 m.
// The cong court's centre x: east of the stem, past the stoa and an 8 m lane. Its z is fixed.
#define AGORA_COURT_Z (-48.0f)
static float agora_court_x(void) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  return 0.5f * a->street_w + 4.0f + a->stoa_w + 8.0f + a->court_half + a->wall_t;
}

static float gnoise(float x, float z, float scale);
static Color scale_col(Color c, float f);
static void agora_ground_plan(void);

static Color agora_ground(float x, float z, int odd) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float sw = 0.5f * a->street_w, cz = a->stem_n - sw;
  int stem = fabsf(x) < sw && z > a->stem_n && z < a->stem_s + 8.0f;
  int cross = fabsf(z - cz) < sw && fabsf(x) < a->cross_half;
  int court = fabsf(x - agora_court_x()) < a->court_half && fabsf(z - AGORA_COURT_Z) < a->court_half;
  int outside = fabsf(x) > a->rampart_x || z > a->rampart_s || z < a->rampart_n;
  if (stem || cross) return odd ? (Color){ 214, 208, 188, 255 } : (Color){ 190, 184, 166, 255 };
  if (court) return odd ? (Color){ 176, 180, 164, 255 } : (Color){ 164, 170, 154, 255 };
  if (outside) return odd ? (Color){ 140, 124, 96, 255 } : (Color){ 132, 118, 92, 255 };
  return odd ? (Color){ 184, 164, 126, 255 } : (Color){ 174, 156, 120, 255 };
}

// One agora ground cell. The paved and court cells are single flat colours under their decals; the
// earth is value noise at three scales, so the open field reads as packed ground with slow large
// patches, never as a grid: its cells are split to field_cell and each takes the noise at its centre
// (a tone step between neighbours of ~1%, below what the eye reads at speed). The cell still takes
// exactly one jit() from the generator's stream, so no piece after it changes colour.
static void agora_ground_cell(float x0, float x1, float z0, float z1, int odd) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float sw = 0.5f * a->street_w, cz = a->stem_n - sw, mx = 0.5f * (x0 + x1), mz = 0.5f * (z0 + z1);
  Color base = agora_ground(mx, mz, odd);
  int paved = (fabsf(mx) < sw && mz > a->stem_n && mz < a->stem_s + 8.0f) || (fabsf(mz - cz) < sw && fabsf(mx) < a->cross_half);
  int court = fabsf(mx - agora_court_x()) < a->court_half && fabsf(mz - AGORA_COURT_Z) < a->court_half;
  (void)jit(base, 10);
  if (paved || court) {
    // [chosen] one pale stone base under all the paving, and a gravel court a hair brighter than the old pair's mean.
    Color c = paved ? (Color){ 198, 192, 172, 255 } : (Color){ 170, 169, 158, 255 };
    quad((Vector3){ x0, 0, z0 }, (Vector3){ x0, 0, z1 }, (Vector3){ x1, 0, z0 }, (Vector3){ x1, 0, z1 }, c);
    return;
  }
  int outside = fabsf(mx) > a->rampart_x || mz > a->rampart_s || mz < a->rampart_n;
  int n = (!outside && a->field_cell > 0.0f) ? (int)((x1 - x0) / a->field_cell + 0.5f) : 1;
  if (n < 1) n = 1;
  float sx = (x1 - x0) / (float)n, sz = (z1 - z0) / (float)n;
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < n; j++) {
      float xa = x0 + sx * (float)i, za = z0 + sz * (float)j, xc = xa + 0.5f * sx, zc = za + 0.5f * sz;
      float v = 0.60f * gnoise(xc, zc, 96.0f) + 0.28f * gnoise(xc + 41.0f, zc - 17.0f, 40.0f) + 0.12f * gnoise(xc - 7.0f, zc + 29.0f, 16.0f);
      float t = 1.0f + a->field_var * v;
      Color e = outside ? (Color){ 136, 121, 94, 255 } : (Color){ 179, 160, 123, 255 };   // the old pair's means
      e = scale_col(e, t);
      quad((Vector3){ xa, 0, za }, (Vector3){ xa, 0, za + sz }, (Vector3){ xa + sx, 0, za }, (Vector3){ xa + sx, 0, za + sz }, e);
    }
  }
}

// Ground grid: the only ground, emitted before every other face.
static void ground(const SceneSpec *sp) {
  float pitch = sp->block_size + sp->street_width;
  float ex = 0.5f * (float)sp->blocks_x * pitch + 40.0f;
  float ez = 0.5f * (float)sp->blocks_z * pitch + 40.0f;
  float cell = sp->ground_cell;
  // The agora's stem street is centred on x = 0, so its cells shift half a cell in x to put the
  // street's kerbs on cell edges; its cross street already sits on z cell edges.
  float ox = sp->layout == SCENE_AGORA ? 0.5f * cell : 0.0f;
  int i0 = (int)floorf((-ex - ox) / cell), i1 = (int)ceilf((ex - ox) / cell);
  int k0 = (int)floorf(-ez / cell), k1 = (int)ceilf(ez / cell);
  // Work list item 8: the street is wet, so every ground cell is a weak mirror. It is the largest
  // reflective surface in frame, which is what makes the toggle read at the spawn view.
  refl_faces(gen.light->refl_ground);
  for (int i = i0; i < i1; i++) {
    for (int k = k0; k < k1; k++) {
      float x0 = (float)i * cell + ox, x1 = x0 + cell;
      float z0 = (float)k * cell, z1 = z0 + cell;
      Color base = ((i + k) & 1) ? STONE : (Color){ 182, 176, 160, 255 };
      if (sp->layout == SCENE_AGORA) {
        agora_ground_cell(x0, x1, z0, z1, (i + k) & 1);
        continue;
      }
      quad((Vector3){ x0, 0, z0 }, (Vector3){ x0, 0, z1 }, (Vector3){ x1, 0, z0 }, (Vector3){ x1, 0, z1 }, jit(base, 10));
    }
  }
  refl_faces(0.0f);
  // The floor is one convex slab under the whole grid, so every cell's capsule meets the same floor
  // plane the render cells draw without carrying a solid per cell.
  Hull h;
  hull_reset(&h);
  hull_box(&h, (Vector3){ (float)(i0 + i1) * 0.5f * cell + ox, -0.5f, (float)(k0 + k1) * 0.5f * cell },
           (Vector3){ (float)(i1 - i0) * cell, 1.0f, (float)(k1 - k0) * cell });
  hull_emit(&h);
}

static void building(float x, float z, float w, float d) {
  if (!fits(40)) return;
  float h = rr(5.0f, 20.0f);
  float h1 = h * rr(0.45f, 0.68f);
  Color c1 = pal(), c2 = pal_other(c1);
  box((Vector3){ x, h1 * 0.5f, z }, (Vector3){ w, h1, d }, c1);
  box((Vector3){ x, h1 + (h - h1) * 0.5f, z }, (Vector3){ w * 0.94f, h - h1, d * 0.94f }, c2);
  int roof = ri(0, 3);
  Color rc = jit(DARK, 10);
  if (roof == 0) {
    box((Vector3){ x, h + 0.12f, z }, (Vector3){ w + 0.5f, 0.24f, d + 0.5f }, rc);
  } else if (roof == 1) {
    float sh = rr(1.0f, 2.4f), sw = w * rr(0.45f, 0.65f), sd = d * rr(0.45f, 0.65f);
    box((Vector3){ x, h + sh * 0.5f, z }, (Vector3){ sw, sh, sd }, c2);
  } else if (roof == 2) {
    gable((Vector3){ x, h, z }, w * 0.98f, d * 0.98f, rr(1.4f, 2.8f), c1);
  }
  if (rf() < 0.55f) {
    float wy = h1 * rr(0.15f, 0.70f), ww = w * rr(0.35f, 0.65f), wh = rr(0.30f, 0.55f);
    int paper = rf() < 0.5f;
    Color wc = paper ? PAPER : WARM;
    int face = ri(0, 3);
    float x0 = x - ww * 0.5f, x1 = x + ww * 0.5f;
    float z0 = z - ww * 0.5f, z1 = z + ww * 0.5f;
    float uw = w * 0.5f + 0.03f, ud = d * 0.5f + 0.03f;
    float wyc = wy + wh * 0.5f, area = ww * wh;
    emit_faces(200);
    refl_faces(gen.light->refl_window);   // work list item 8: a pane is glass, so it mirrors the street
    if (face == 0) { float zz = z + ud; quad((Vector3){ x0, wy, zz }, (Vector3){ x1, wy, zz }, (Vector3){ x0, wy + wh, zz }, (Vector3){ x1, wy + wh, zz }, wc);
      window_light((Vector3){ x, wyc, zz }, (Vector3){ 0.0f, 0.0f, 1.0f }, area, wc); }
    if (face == 1) { float zz = z - ud; quad((Vector3){ x0, wy, zz }, (Vector3){ x0, wy + wh, zz }, (Vector3){ x1, wy, zz }, (Vector3){ x1, wy + wh, zz }, wc);
      window_light((Vector3){ x, wyc, zz }, (Vector3){ 0.0f, 0.0f, -1.0f }, area, wc); }
    if (face == 2) { float xx = x + uw; quad((Vector3){ xx, wy, z0 }, (Vector3){ xx, wy + wh, z0 }, (Vector3){ xx, wy, z1 }, (Vector3){ xx, wy + wh, z1 }, wc);
      window_light((Vector3){ xx, wyc, z }, (Vector3){ 1.0f, 0.0f, 0.0f }, area, wc); }
    if (face == 3) { float xx = x - uw; quad((Vector3){ xx, wy, z0 }, (Vector3){ xx, wy, z1 }, (Vector3){ xx, wy + wh, z0 }, (Vector3){ xx, wy + wh, z1 }, wc);
      window_light((Vector3){ xx, wyc, z }, (Vector3){ -1.0f, 0.0f, 0.0f }, area, wc); }
    emit_faces(0);
    refl_faces(0.0f);
  }
  add_collider(x, h * 0.5f, z, w, h, d, c1);
}

static void bldg(float x0, float x1, float z0, float z1) {
  float w = (x1 - x0) - 1.2f, d = (z1 - z0) - 1.2f;
  if (w < 2.0f || d < 2.0f) return;
  float x = 0.5f * (x0 + x1) + rr(-0.25f, 0.25f);
  float z = 0.5f * (z0 + z1) + rr(-0.25f, 0.25f);
  // Draw in separate statements: call arguments have unspecified evaluation order, and gcc and
  // clang pick opposite ends, which would swap the two jitters and shift the town's buildings.
  float wm = w * rr(0.86f, 1.0f);
  float dm = d * rr(0.86f, 1.0f);
  building(x, z, wm, dm);
}

// Fixed block walk. The four blocks touching the spawn are built in their outer half so
// the plaza reaches the 10 m spawn disc.
static void building_block(int i, int j, const SceneSpec *sp) {
  float pitch = sp->block_size + sp->street_width;
  float cx = ((float)i + 0.5f - 0.5f * (float)sp->blocks_x) * pitch;
  float cz = ((float)j + 0.5f - 0.5f * (float)sp->blocks_z) * pitch;
  float h = 0.5f * sp->block_size;
  // Odd block counts put a block on the spawn; it stays open as part of the plaza.
  if (fabsf(cx) < h && fabsf(cz) < h) return;
  float u0 = -h, u1 = h, v0 = -h, v1 = h;
  // Restrict the half faces toward the spawn so the 10 m disc stays clear. Restricting z
  // first keeps the block's full width as a street frontage within 20 m of the spawn.
  float dx = fmaxf(fabsf(cx) - h, 0.0f), dz = fmaxf(fabsf(cz) - h, 0.0f);
  if (dx * dx + dz * dz < 121.0f) {
    if (fabsf(cz) >= 11.0f) {
      if (cz > 0.0f) v0 = 0.0f; else v1 = 0.0f;
    } else if (fabsf(cx) >= 11.0f) {
      if (cx > 0.0f) u0 = 0.0f; else u1 = 0.0f;
    } else {
      if (cx > 0.0f) u0 = 0.0f; else u1 = 0.0f;
      if (cz > 0.0f) v0 = 0.0f; else v1 = 0.0f;
    }
  }
  int n = ri(1, 3);
  if (n == 1) {
    bldg(cx + u0, cx + u1, cz + v0, cz + v1);
  } else if (n == 2) {
    if (u1 - u0 >= v1 - v0) {
      float mid = u0 + (u1 - u0) * rr(0.42f, 0.58f);
      bldg(cx + u0, cx + mid - 0.5f, cz + v0, cz + v1);
      bldg(cx + mid + 0.5f, cx + u1, cz + v0, cz + v1);
    } else {
      float mid = v0 + (v1 - v0) * rr(0.42f, 0.58f);
      bldg(cx + u0, cx + u1, cz + v0, cz + mid - 0.5f);
      bldg(cx + u0, cx + u1, cz + mid + 0.5f, cz + v1);
    }
  } else {
    float mid = u0 + (u1 - u0) * rr(0.42f, 0.58f);
    bldg(cx + u0, cx + mid - 0.4f, cz + v0, cz + v1);
    float mz = v0 + (v1 - v0) * rr(0.42f, 0.58f);
    bldg(cx + mid + 0.4f, cx + u1, cz + v0, cz + mz - 0.4f);
    bldg(cx + mid + 0.4f, cx + u1, cz + mz + 0.4f, cz + v1);
  }
}

static void bench(float x, float z, int along_x, int face) {
  if (!fits(48)) return;
  Color c = jit(WOOD, 14);
  float lx = along_x ? 1.8f : 0.5f, lz = along_x ? 0.5f : 1.8f;
  box((Vector3){ x, 0.45f, z }, (Vector3){ lx, 0.12f, lz }, c);
  box((Vector3){ x + (along_x ? 0.0f : -0.24f * (float)face), 0.78f, z + (along_x ? -0.24f * (float)face : 0.0f) },
      (Vector3){ along_x ? 1.8f : 0.10f, 0.55f, along_x ? 0.10f : 1.8f }, c);
  float ax = along_x ? 0.72f : 0.0f, az = along_x ? 0.0f : 0.72f;
  box((Vector3){ x - ax, 0.20f, z - az }, (Vector3){ along_x ? 0.12f : 0.45f, 0.40f, along_x ? 0.45f : 0.12f }, c);
  box((Vector3){ x + ax, 0.20f, z + az }, (Vector3){ along_x ? 0.12f : 0.45f, 0.40f, along_x ? 0.45f : 0.12f }, c);
}

static void fountain(void) {
  if (!fits(128)) return;
  float z = -14.0f;
  cylinder(8, (Vector3){ 0, 0, z }, 2.6f, 0.75f, jit(STONE, 6));
  refl_faces(gen.light->refl_water);   // work list item 8: the basin's water is the plaza's near mirror
  cylinder(8, (Vector3){ 0, 0.62f, z }, 2.15f, 0.16f, (Color){ 38, 110, 128, 255 });
  refl_faces(0.0f);
  cylinder(8, (Vector3){ 0, 0.78f, z }, 0.45f, 1.5f, jit(STONE, 4));
  cylinder(8, (Vector3){ 0, 2.13f, z }, 0.8f, 0.22f, jit(STONE, 4));
  add_collider(0, 0.38f, z, 5.2f, 0.75f, 5.2f, STONE);
}

static void arch(float x, float z) {
  if (!fits(88)) return;
  Color c = jit(STONE, 5);
  float r = 3.4f, t = 0.42f, hw = 0.34f;
  box((Vector3){ x - r - t * 0.5f, r * 0.5f, z }, (Vector3){ t + 0.3f, r, 2.0f * hw + 0.3f }, c);
  box((Vector3){ x + r + t * 0.5f, r * 0.5f, z }, (Vector3){ t + 0.3f, r, 2.0f * hw + 0.3f }, c);
  // One collider per pier: a single arch AABB would seal the street.
  add_collider(x - r - t * 0.5f, r * 0.5f, z, t + 0.3f, r, 2.0f * hw + 0.3f, c);
  add_collider(x + r + t * 0.5f, r * 0.5f, z, t + 0.3f, r, 2.0f * hw + 0.3f, c);
  int seg = 8;
  for (int i = 0; i < seg; i++) {
    float a0 = PI * (float)i / (float)seg, a1 = PI * (float)(i + 1) / (float)seg;
    float c0 = cr_cosf(a0), s0 = cr_sinf(a0), c1 = cr_cosf(a1), s1 = cr_sinf(a1);
    float ri0 = r, ro0 = r + t, ri1 = r, ro1 = r + t;
    Vector3 i0f = { x + ri0 * c0, r + ri0 * s0, z + hw }, o0f = { x + ro0 * c0, r + ro0 * s0, z + hw };
    Vector3 i1f = { x + ri1 * c1, r + ri1 * s1, z + hw }, o1f = { x + ro1 * c1, r + ro1 * s1, z + hw };
    Vector3 i0b = { i0f.x, i0f.y, z - hw }, o0b = { o0f.x, o0f.y, z - hw };
    Vector3 i1b = { i1f.x, i1f.y, z - hw }, o1b = { o1f.x, o1f.y, z - hw };
    quad(i0f, o0f, i1f, o1f, c);
    quad(i0b, i1b, o0b, o1b, c);
    quad(o0f, o0b, o1f, o1b, c);
    quad(i0f, i1f, i0b, i1b, c);
    // One convex block per arc segment, closed by the two radial end faces the render omits.
    Hull h;
    hull_reset(&h);
    hull_quad(&h, i0f, o0f, i1f, o1f);
    hull_quad(&h, i0b, i1b, o0b, o1b);
    hull_quad(&h, o0f, o0b, o1f, o1b);
    hull_quad(&h, i0f, i1f, i0b, i1b);
    hull_quad(&h, i0f, i0b, o0b, o0f);
    hull_quad(&h, i1f, o1f, o1b, i1b);
    hull_emit(&h);
  }
}

static void stairs(float x, float z, int along_x, int dir) {
  int steps = 5;
  if (!fits(12 * steps)) return;
  Color c = jit(STONE, 7);
  for (int i = 0; i < steps; i++) {
    float h = (float)(i + 1) * 0.30f;
    float t = (float)i * 0.42f;
    if (along_x) box((Vector3){ x + (float)dir * t, h * 0.5f, z }, (Vector3){ 0.5f, h, 2.4f }, c);
    else box((Vector3){ x, h * 0.5f, z + (float)dir * t }, (Vector3){ 2.4f, h, 0.5f }, c);
  }
}

static void lamp(float x, float z) {
  if (!fits(48)) return;
  cylinder(6, (Vector3){ x, 0, z }, 0.08f, 4.0f, jit(DARK, 6));
  box((Vector3){ x + 0.34f, 3.98f, z }, (Vector3){ 0.66f, 0.10f, 0.10f }, DARK);
  // The head is the emitter: the face glows and the same point lights the street below it. The
  // light sits just under the head, in the open, because a point inside the closed head box is
  // behind its own bottom face and would never reach anything.
  Vector3 head = { x + 0.62f, 3.80f, z };
  emit_faces(255);
  refl_faces(gen.light->refl_metal);   // work list item 8: the head is enamelled metal
  box(head, (Vector3){ 0.26f, 0.34f, 0.26f }, WARM);
  emit_faces(0);
  refl_faces(0.0f);
  Vector3 tint = light_tint(WARM);
  light_add((Vector3){ head.x, head.y - 0.25f, head.z },
            (Vector3){ tint.x * gen.light->lamp_intensity, tint.y * gen.light->lamp_intensity,
                       tint.z * gen.light->lamp_intensity });
  gen.lg->lamps++;
}

static void fence(float x, float z, int along_x) {
  if (!fits(48)) return;
  Color c = jit(WOOD, 12);
  float d = 1.8f;
  float px = along_x ? d : 0.0f, pz = along_x ? 0.0f : d;
  box((Vector3){ x - px, 0.55f, z - pz }, (Vector3){ 0.12f, 1.1f, 0.12f }, c);
  box((Vector3){ x + px, 0.55f, z + pz }, (Vector3){ 0.12f, 1.1f, 0.12f }, c);
  box((Vector3){ x, 0.88f, z }, along_x ? (Vector3){ 2.0f * d, 0.12f, 0.10f } : (Vector3){ 0.10f, 0.12f, 2.0f * d }, c);
  box((Vector3){ x, 0.50f, z }, along_x ? (Vector3){ 2.0f * d, 0.12f, 0.10f } : (Vector3){ 0.10f, 0.12f, 2.0f * d }, c);
}

static void crate(float x, float z, int stack) {
  int n = stack ? ri(2, 3) : 1;
  if (!fits(12 * n)) return;
  float s = rr(0.62f, 0.88f);
  Color c = pal();
  for (int i = 0; i < n; i++) {
    float ox = rr(-0.12f, 0.12f), oz = rr(-0.12f, 0.12f);
    box((Vector3){ x + ox, s * 0.5f + (float)i * s, z + oz }, (Vector3){ s, s, s }, jit(c, 8));
    add_collider(x + ox, (float)i * s + s * 0.5f, z + oz, s, s, s, c);
  }
}

static void barrel(float x, float z) {
  if (!fits(32)) return;
  float r = 0.42f, h = rr(0.8f, 1.0f);
  Color c = pal();
  refl_faces(gen.light->refl_metal);   // work list item 8: painted steel drum
  cylinder(8, (Vector3){ x, 0, z }, r, h, jit(c, 6));
  refl_faces(0.0f);
  add_collider(x, h * 0.5f, z, 2.0f * r, h, 2.0f * r, c);
}

static void tree(float x, float z) {
  int cones = 2 + ri(0, 1);
  if (!fits(20 + 12 * cones)) return;
  cylinder(5, (Vector3){ x, 0, z }, 0.18f, 2.2f, WOOD);
  float y = 1.55f, r = 1.75f;
  for (int i = 0; i < cones; i++) {
    cone(6, (Vector3){ x, y, z }, r, 2.0f, jit(LEAF, 14));
    y += 1.05f;
    r *= 0.72f;
  }
}

static void car(float x, float z, int along_z) {
  if (!fits(72)) return;
  Color body = pal();
  float lx = along_z ? 1.9f : 4.2f, lz = along_z ? 4.2f : 1.9f;
  refl_faces(gen.light->refl_metal);   // work list item 8: the body and the cabin are painted metal
  box((Vector3){ x, 0.55f, z }, (Vector3){ lx, 0.50f, lz }, body);
  box((Vector3){ x, 1.02f, z }, (Vector3){ lx * 0.82f, 0.50f, lz * 0.44f }, jit(body, 8));
  refl_faces(0.0f);
  float ax = along_z ? 0.92f : 1.45f, az = along_z ? 1.45f : 0.92f;
  for (int sx = -1; sx <= 1; sx += 2) {
    for (int sz = -1; sz <= 1; sz += 2) {
      box((Vector3){ x + (float)sx * ax, 0.28f, z + (float)sz * az },
          (Vector3){ along_z ? 0.22f : 0.62f, 0.56f, along_z ? 0.62f : 0.22f }, DARK);
    }
  }
  add_collider(x, 0.70f, z, lx + 0.1f, 1.40f, lz + 0.1f, body);
}

static void column(float x, float z) {
  if (!fits(56)) return;
  Color c = jit(STONE, 5);
  float h = rr(2.8f, 4.0f);
  box((Vector3){ x, 0.15f, z }, (Vector3){ 1.1f, 0.30f, 1.1f }, c);
  cylinder(8, (Vector3){ x, 0.30f, z }, 0.34f, h, c);
  box((Vector3){ x, h + 0.42f, z }, (Vector3){ 0.95f, 0.24f, 0.95f }, c);
  add_collider(x, (h + 0.3f) * 0.5f, z, 1.1f, h + 0.3f, 1.1f, c);
}

static void prop(float x, float z, int along_x) {
  if (x * x + z * z < 121.0f) return;   // no clutter in the spawn plaza
  switch (ri(0, 5)) {
    case 0: lamp(x, z); break;
    case 1: fence(x, z, along_x); break;
    case 2: crate(x, z, ri(0, 3) == 0); break;
    case 3: barrel(x, z); break;
    case 4: tree(x, z); break;
    default: column(x, z); break;
  }
}

static void block_props(int i, int j, const SceneSpec *sp, int pass) {
  float pitch = sp->block_size + sp->street_width;
  float cx = ((float)i + 0.5f - 0.5f * (float)sp->blocks_x) * pitch;
  float cz = ((float)j + 0.5f - 0.5f * (float)sp->blocks_z) * pitch;
  float h = 0.5f * sp->block_size;
  float span = sp->block_size - 2.0f;
  int slots = (int)(span / 1.7f) + 1;
  if (slots < 1) slots = 1;
  for (int side = 0; side < 4 && !gen.full; side++) {
    for (int k = 0; k < 2 && !gen.full; k++) {
      int slot = (pass * 3 + side * 7 + k * 5) % slots;
      float t = -h + 1.0f + ((float)slot + 0.5f) * (span / (float)slots);
      float off = (k ? 2.25f : 0.85f) + rr(-0.12f, 0.12f);
      int along_x;
      float x, z;
      if (side == 0) { x = cx + t; z = cz - h - off; along_x = 1; }
      else if (side == 1) { x = cx + h + off; z = cz + t; along_x = 0; }
      else if (side == 2) { x = cx + t; z = cz + h + off; along_x = 1; }
      else { x = cx - h - off; z = cz + t; along_x = 0; }
      prop(x, z, along_x);
    }
  }
}

// Work list item 10: the moving cars, as separate object-space meshes. Each instance gets its own
// mesh slice (a few boxes, one colour), so its BVH and its triangles live in object space and the
// top-level BVH only has to carry the instance box. Local +z is forward and the wheels' bottom is
// y = 0, so a transform that only yaws and translates keeps the car on the street.
static void car_mesh(Color body) {
  refl_faces(gen.light->refl_metal);   // painted metal, like the parked cars (unused by the car programs)
  box((Vector3){ 0, 0.55f, 0 }, (Vector3){ 1.9f, 0.50f, 4.2f }, body);
  box((Vector3){ 0, 1.02f, -0.15f }, (Vector3){ 1.56f, 0.50f, 1.85f }, jit(body, 8));
  refl_faces(0.0f);
  for (int sx = -1; sx <= 1; sx += 2) {
    for (int sz = -1; sz <= 1; sz += 2) {
      box((Vector3){ (float)sx * 0.92f, 0.28f, (float)sz * 1.45f },
          (Vector3){ 0.22f, 0.56f, 0.62f }, DARK);
    }
  }
}

// Streets at x, z = 0, +-26, +-52 m (block pitch 26, blocks 18 wide). Cars drive the side streets
// beside the spawn so they cross the view instead of driving through the player; the two lanes of
// the z = -26 street are 3 m apart, the street is 8 m wide.
static void cars_generate(Scene *s) {
  Cars *cs = &s->cars;
  if (!cs->tris) cs->tris = malloc(sizeof(Tri) * MAX_CAR_TRIS);
  if (!cs->tris) return;
  gen.tris = cs->tris;
  gen.cap = MAX_CAR_TRIS;
  gen.n = 0;
  gen.face_refl = s->world.face_refl;
  gen.emit = 0;
  gen.refl = 0.0f;
  gen.collide = 0;   // object space: a car's boxes are never world solids
  gen.faces = s->world.face_count;   // car face ids continue the town's, so the maps stay one texture
  cs->count = 7;   // every route below
  static const struct { int axis; float street, dir, phase; } route[MAX_CARS] = {
    { 0, -27.3f,  1.0f, -58.0f },   // street z = -26, eastbound lane
    { 0, -24.7f, -1.0f,  34.0f },   // the same street, westbound lane
    { 0,  24.7f, -1.0f,  -8.0f },   // street z = +26, behind the spawn
    { 1, -24.7f,  1.0f, -46.0f },   // street x = -26, northbound
    { 1,  27.3f, -1.0f,  22.0f },   // street x = +26, southbound
    // The central street crosses the spawn plaza, so these two pass close enough to be in the
    // clear part of the view: one toward the camera, one away, 2.9 m either side of the player.
    { 1, -2.9f,  1.0f, -20.0f },    // northbound, passes on the left
    { 1,  2.9f, -1.0f,   6.0f },    // southbound, passes on the right
  };
  for (int i = 0; i < cs->count; i++) {
    Car *c = &cs->items[i];
    c->tri_first = gen.n;
    c->face_base = gen.faces;
    car_mesh(pal());
    c->tri_count = gen.n - c->tri_first;
    c->tris = cs->tris + c->tri_first;
    c->axis = route[i].axis;
    c->street = route[i].street;
    c->dir = route[i].dir;
    c->phase = route[i].phase;
    c->speed = s->light.car_speed;   // one tunable, so the A/B has one number to change
  }
  cs->tri_total = gen.n;
  // Give the generator back to the town's arrays; generate_world ends here, but the next scene
  // load starts from gen.tris = world.tris again.
  gen.tris = s->world.tris;
  gen.cap = MAX_TRIANGLES;
  gen.faces = s->world.face_count;
  gen.face_refl = s->world.face_refl;
}

// Movement course (preset 5). Collision is the drawn triangles, so the slope quad IS the ramp:
// its contact normal tilts the capsule and moves the body up it. No collider boxes: a staircase of
// them would replace the slope with steps. Rises toward -z (the spawn's forward), from z = zl.
static void ramp(float x, float zl, float w, float h, float deg, Color col) {
  float len = h / cr_tanf(deg * (TAU / 360.0f));
  if (!fits(8)) return;
  float x0 = x - w * 0.5f, x1 = x + w * 0.5f, zh = zl - len;
  quad((Vector3){ x0, h, zh }, (Vector3){ x0, 0, zl }, (Vector3){ x1, h, zh }, (Vector3){ x1, 0, zl }, col);
  quad((Vector3){ x0, 0, zh }, (Vector3){ x0, h, zh }, (Vector3){ x1, 0, zh }, (Vector3){ x1, h, zh }, col);
  tri((Vector3){ x1, 0, zh }, (Vector3){ x1, h, zh }, (Vector3){ x1, 0, zl }, col);
  tri((Vector3){ x0, 0, zh }, (Vector3){ x0, 0, zl }, (Vector3){ x0, h, zh }, col);
  // One wedge: the slope is one plane all the way across, so its capsule never meets a diagonal.
  Hull hh;
  hull_reset(&hh);
  hull_quad(&hh, (Vector3){ x0, h, zh }, (Vector3){ x0, 0, zl }, (Vector3){ x1, h, zh }, (Vector3){ x1, 0, zl });
  hull_quad(&hh, (Vector3){ x0, 0, zh }, (Vector3){ x0, h, zh }, (Vector3){ x1, 0, zh }, (Vector3){ x1, h, zh });
  hull_tri(&hh, (Vector3){ x1, 0, zh }, (Vector3){ x1, h, zh }, (Vector3){ x1, 0, zl });
  hull_tri(&hh, (Vector3){ x0, 0, zh }, (Vector3){ x0, 0, zl }, (Vector3){ x0, h, zh });
  hull_quad(&hh, (Vector3){ x0, 0, zh }, (Vector3){ x1, 0, zh }, (Vector3){ x0, 0, zl }, (Vector3){ x1, 0, zl });
  hull_emit(&hh);
}

// Solid box with its collider, standing on y0.
static void solid(float x, float y0, float z, float sx, float sy, float sz, Color col) {
  if (!fits(12)) return;
  box((Vector3){ x, y0 + sy * 0.5f, z }, (Vector3){ sx, sy, sz }, col);
  add_collider(x, y0 + sy * 0.5f, z, sx, sy, sz, col);
}

// Fixed layout; the spawn at the origin looks down -z. Everything sits past the 10 m spawn disc.
static void movement_course(void) {
  Color rc = DEFAULT_PALETTE[2], wc = DEFAULT_PALETTE[7], lc = DEFAULT_PALETTE[0], tc = DEFAULT_PALETTE[1];
  // Ramps ahead: 3 m rise at 10, 20, 30, 40 and 50 degrees, 4 m wide, 3 m apart, each with a
  // 4 m deep top platform so a run can carry off the high end.
  static const float deg[] = { 10.0f, 20.0f, 30.0f, 40.0f, 50.0f };
  for (int i = 0; i < 5; i++) {
    float x = -14.0f + 7.0f * (float)i;
    float zl = -20.0f;
    float len = 3.0f / cr_tanf(deg[i] * (TAU / 360.0f));
    Color c = jit(rc, 14);
    ramp(x, zl, 4.0f, 3.0f, deg[i], c);
    solid(x, 0.0f, zl - len - 2.0f, 4.0f, 3.0f, 4.0f, c);
  }
  // Long ramp: 6 m rise at 15 degrees, for slide and bunny-hop runs.
  ramp(26.0f, -20.0f, 6.0f, 6.0f, 15.0f, jit(rc, 14));
  // Wall jumps, to the right: one 12 m wall 24 m long, a 4 m wide chimney of two 16 m walls
  // for chained jumps, and a three-wall corner.
  solid(30.0f, 0.0f, 10.0f, 0.6f, 12.0f, 24.0f, jit(wc, 10));
  solid(42.0f, 0.0f, 10.0f, 0.6f, 16.0f, 16.0f, jit(wc, 10));
  solid(46.6f, 0.0f, 10.0f, 0.6f, 16.0f, 16.0f, jit(wc, 10));
  solid(58.0f, 0.0f, 4.0f, 12.0f, 10.0f, 0.6f, jit(wc, 10));
  solid(52.3f, 0.0f, 10.0f, 0.6f, 10.0f, 12.0f, jit(wc, 10));
  solid(63.7f, 0.0f, 10.0f, 0.6f, 10.0f, 12.0f, jit(wc, 10));
  // Mantle ledges, to the left: 4 m blocks at 1, 1.6, 2.4, 3.2 and 4 m (the wiki's 64/96/128/160 u
  // climb-time buckets end at 1.63, 2.44, 3.25 and 4.06 m; mantle_max_h = 160 u), then 4.5 m,
  // out of reach from the floor.
  static const float ledge[] = { 1.0f, 1.6f, 2.4f, 3.2f, 4.0f, 4.5f };
  for (int i = 0; i < 6; i++)
    solid(-24.0f, 0.0f, 16.0f - 6.0f * (float)i, 4.0f, ledge[i], 4.0f, jit(lc, 14));
  // Mantle tower: 4 m per tier, just under mantle_max_h, so a chain of mantles climbs it.
  for (int i = 0; i < 4; i++) {
    float s = 12.0f - 2.5f * (float)i;
    solid(-40.0f, 0.0f, 0.0f, s, 4.0f * (float)(i + 1), s, jit(tc, 10));
  }
}

// ---- Scene 6: the jade agora ----
// A movement sandbox in Liangzhu cong and bi geometry. Plan axes: +x east, -z north; the spawn at
// the origin looks north up the stem street, which ends in a T on the cross street in front of the
// terrace. Every shape is a convex solid (or a set of them): a round bore or ring is cut into
// wedges, and each wedge is one hull, so the capsule test meets the same faces the tracer draws.
// Dimensions come from DEFAULT_AGORA; the notes behind them are in the synthesis on the box.
//
// Plan (x east, z south; metres):
//   stem street      x -8..8, z 112..-112: south gate, spawn at its midpoint, stoa roof lanes either side
//   cross street     z -112..-128, x -160..160: the stem ends on it (a T); bi gates at x +-136
//   terrace          x -48..48, z -160..-224: three 3.2 m tiers, 亞 ramps, 回 altar, three tall cong
//   cong court       x 28..94, z -15..-81: the great cong, the bi ring, tall cong (the ricochet core)
//   field            west of the stem: open earth, the diagonal dam, bi stacks, a stoa on its edge
//   Sanxingdui       south-east, on the 45 degree grid; courtyard (north-east), forum (north-west)
//   rampart          x +-206, z 154, with water-gate passes; hills to the north

static const Color JADE_PALE = { 214, 222, 196, 255 };
static const Color JADE = { 176, 200, 168, 255 };
static const Color JADE_DEEP = { 112, 148, 120, 255 };
static const Color EARTH = { 186, 160, 120, 255 };     // rammed earth
static const Color EARTH_RED = { 158, 78, 54, 255 };   // Yaoshan's red-earth core
static const Color GRAVEL = { 168, 166, 156, 255 };
static const Color BRONZE = { 176, 130, 72, 255 };     // fresh-cast bronze
static const Color PATINA = { 92, 128, 106, 255 };     // buried bronze
static const Color BORE = { 36, 40, 36, 255 };

enum { DRAW_SIDES = 1, DRAW_BOTTOM = 2, DRAW_TOP = 4, DRAW_ALL = 7 };

// One closed convex solid, built face by face. Each face loop is turned to face away from the
// solid's centre (Newell normal, so a near-collinear first corner cannot flip it), drawn as one
// flat fan with one face id, and becomes one plane of the hull.
typedef struct Solid {
  Hull h;
  Vector3 c;
  Color col;
} Solid;

static void solid_face(Solid *s, const Vector3 *in, int n, int draw) {
  if (n < 3 || n > CONV_MAX_FACE_VERTS) { s->h.full = 1; return; }
  Vector3 nr = { 0 }, ctr = { 0 };
  for (int i = 0; i < n; i++) {
    Vector3 a = in[i], b = in[(i + 1) % n];
    nr.x += (a.y - b.y) * (a.z + b.z);
    nr.y += (a.z - b.z) * (a.x + b.x);
    nr.z += (a.x - b.x) * (a.y + b.y);
    ctr = Vector3Add(ctr, a);
  }
  ctr = Vector3Scale(ctr, 1.0f / (float)n);
  int flip = Vector3DotProduct(nr, Vector3Subtract(ctr, s->c)) < 0.0f;
  Vector3 v[CONV_MAX_FACE_VERTS];
  for (int i = 0; i < n; i++) v[i] = in[flip ? n - 1 - i : i];
  if (draw) {
    int f = gen.faces++;
    for (int i = 1; i + 1 < n; i++) tri_face(v[0], v[i], v[i + 1], s->col, f);
  }
  hull_loop(&s->h, v, n);
}

// Two n-gons joined by n side quads. Either both are the same polygon moved (a prism), or the top is
// the bottom scaled about one point, or a rectangle scaled along its own axes, so every side is flat.
static void loft(const Vector3 *bot, const Vector3 *top, int n, Color col, int draw) {
  if (n < 3 || n > 8 || !fits(2 * n + 2 * (n - 2))) return;
  Vector3 c = { 0 };
  for (int i = 0; i < n; i++) c = Vector3Add(c, Vector3Add(bot[i], top[i]));
  Solid s = { .c = Vector3Scale(c, 0.5f / (float)n), .col = col };
  hull_reset(&s.h);
  for (int i = 0; i < n; i++) {
    int j = (i + 1) % n;
    Vector3 q[4] = { bot[i], bot[j], top[j], top[i] };
    solid_face(&s, q, 4, draw & DRAW_SIDES);
  }
  solid_face(&s, bot, n, draw & DRAW_BOTTOM);
  solid_face(&s, top, n, draw & DRAW_TOP);
  hull_emit(&s.h);
}

static void extrude(const Vector3 *base, int n, Vector3 d, Color col, int draw) {
  Vector3 top[8];
  for (int i = 0; i < n && i < 8; i++) top[i] = Vector3Add(base[i], d);
  loft(base, top, n, col, draw);
}

// A face on the ground is never seen, so it is not drawn; it stays a plane of the hull.
static int draw_from(float y0) { return y0 > 0.01f ? DRAW_ALL : (DRAW_SIDES | DRAW_TOP); }

// Rectangle about (cx, cz) with half sizes hu along (ux, uz) and hv across it.
static void rect_at(Vector3 *p, float cx, float cz, float hu, float hv, float ux, float uz, float y) {
  float vx = -uz, vz = ux;
  p[0] = (Vector3){ cx - ux * hu - vx * hv, y, cz - uz * hu - vz * hv };
  p[1] = (Vector3){ cx + ux * hu - vx * hv, y, cz + uz * hu - vz * hv };
  p[2] = (Vector3){ cx + ux * hu + vx * hv, y, cz + uz * hu + vz * hv };
  p[3] = (Vector3){ cx - ux * hu + vx * hv, y, cz - uz * hu + vz * hv };
}

// Truncated pyramid (覆斗, the upturned grain measure) on an oriented rectangle: bottom half sizes
// (bu, bv), top (tu, tv). Equal sizes make a plain block.
static void frustum(float cx, float cz, float ux, float uz, float bu, float bv, float tu, float tv,
                    float y0, float y1, Color col) {
  Vector3 b[4], t[4];
  rect_at(b, cx, cz, bu, bv, ux, uz, y0);
  rect_at(t, cx, cz, tu, tv, ux, uz, y1);
  loft(b, t, 4, col, draw_from(y0));
}

// Axis-aligned block from x0..x1, y0..y1, z0..z1; mantle marks it as a ledge for the climb.
static void block(float x0, float x1, float y0, float y1, float z0, float z1, Color col, int mantle) {
  frustum(0.5f * (x0 + x1), 0.5f * (z0 + z1), 1.0f, 0.0f, 0.5f * (x1 - x0), 0.5f * (z1 - z0),
          0.5f * (x1 - x0), 0.5f * (z1 - z0), y0, y1, col);
  if (mantle) add_collider(0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1), x1 - x0, y1 - y0, z1 - z0, col);
}

// Ramp rising along (dx, dz) from y0 at the low edge to y0 + h at the high edge; (cx, cz) is the
// centre of its footprint. One wedge, so the slope is one plane from edge to edge.
static void ramp_dir(float cx, float cz, float y0, float dx, float dz, float w, float len, float h, Color col) {
  if (!fits(8)) return;
  float px = -dz, pz = dx, hw = 0.5f * w, hl = 0.5f * len;
#define RP(u, v, y) (Vector3){ cx + px * (u) + dx * (v), (y), cz + pz * (u) + dz * (v) }
  Vector3 l0 = RP(-hw, -hl, y0), l1 = RP(hw, -hl, y0);
  Vector3 b0 = RP(-hw, hl, y0), b1 = RP(hw, hl, y0);
  Vector3 t0 = RP(-hw, hl, y0 + h), t1 = RP(hw, hl, y0 + h);
#undef RP
  Solid s = { .c = { cx + dx * hl * 0.33f, y0 + h * 0.33f, cz + dz * hl * 0.33f }, .col = col };
  hull_reset(&s.h);
  Vector3 slope[4] = { l0, l1, t1, t0 }, back[4] = { b0, b1, t1, t0 }, bot[4] = { l0, l1, b1, b0 };
  Vector3 s0[3] = { l0, b0, t0 }, s1[3] = { l1, b1, t1 };
  solid_face(&s, slope, 4, 1);
  solid_face(&s, back, 4, 1);
  solid_face(&s, s0, 3, 1);
  solid_face(&s, s1, 3, 1);
  solid_face(&s, bot, 4, 0);
  hull_emit(&s.h);
}

// Horizontal ring of seg wedges between radii ri and ro, y0..y1, over the angles a0..a1 (radians,
// x = cos, z = sin). ri = 0 makes pie wedges, a full disc.
static void ring_h(float cx, float cz, float ri, float ro, float y0, float y1, int seg, float a0, float a1, Color col) {
  for (int i = 0; i < seg && !gen.full; i++) {
    float t0 = a0 + (a1 - a0) * (float)i / (float)seg, t1 = a0 + (a1 - a0) * (float)(i + 1) / (float)seg;
    float c0 = cr_cosf(t0), s0 = cr_sinf(t0), c1 = cr_cosf(t1), s1 = cr_sinf(t1);
    Vector3 p[4];
    int n = 0;
    if (ri > 0.0f) {
      p[n++] = (Vector3){ cx + ri * c0, y0, cz + ri * s0 };
      p[n++] = (Vector3){ cx + ri * c1, y0, cz + ri * s1 };
    } else {
      p[n++] = (Vector3){ cx, y0, cz };
    }
    p[n++] = (Vector3){ cx + ro * c1, y0, cz + ro * s1 };
    p[n++] = (Vector3){ cx + ro * c0, y0, cz + ro * s0 };
    extrude(p, n, (Vector3){ 0, y1 - y0, 0 }, col, draw_from(y0));
  }
}

// Standing bi: a vertical ring in the plane across the street, centre (cx, cy, cz), facing along
// (nx, nz), thickness t. Wedges wholly under the ground are skipped; the rest sink into it.
static void bi_standing(float cx, float cy, float cz, float nx, float nz, float ri, float ro, float t, int seg, Color col) {
  float ux = -nz, uz = nx;
  for (int i = 0; i < seg && !gen.full; i++) {
    float t0 = TAU * (float)i / (float)seg, t1 = TAU * (float)(i + 1) / (float)seg;
    float c0 = cr_cosf(t0), s0 = cr_sinf(t0), c1 = cr_cosf(t1), s1 = cr_sinf(t1);
    if (cy + ro * fmaxf(s0, s1) <= 0.0f) continue;
    Vector3 p[4] = {
      { cx + ux * ri * c0 - nx * t * 0.5f, cy + ri * s0, cz + uz * ri * c0 - nz * t * 0.5f },
      { cx + ux * ri * c1 - nx * t * 0.5f, cy + ri * s1, cz + uz * ri * c1 - nz * t * 0.5f },
      { cx + ux * ro * c1 - nx * t * 0.5f, cy + ro * s1, cz + uz * ro * c1 - nz * t * 0.5f },
      { cx + ux * ro * c0 - nx * t * 0.5f, cy + ro * s0, cz + uz * ro * c0 - nz * t * 0.5f },
    };
    extrude(p, 4, (Vector3){ nx * t, 0, nz * t }, col, DRAW_ALL);
  }
}

// Render-only box: the caller emits one hull for a whole stack of these.
static void band(float x, float z, float w, float y0, float y1, Color col) {
  int keep = gen.collide;
  gen.collide = 0;
  box((Vector3){ x, 0.5f * (y0 + y1), z }, (Vector3){ w, y1 - y0, w }, col);
  gen.collide = keep;
}

// Tall cong: sections stacked rings, each a band and a recessed groove, narrowing toward the
// bottom; a round collar and its dark bore on top. One tapered hull for the body, plus a ledge.
static void cong_tall(float x, float y, float z, float w, float h, int sections, float taper, Color col) {
  if (!fits(sections * 24 + 64)) return;
  float wb = w * taper, hs = h / (float)sections;
  for (int k = 0; k < sections; k++) {
    float ws = wb + (w - wb) * ((float)k + 0.5f) / (float)sections;
    float y0 = y + (float)k * hs;
    band(x, z, ws, y0, y0 + hs * 0.84f, jit(col, 6));
    if (k + 1 < sections) band(x, z, ws * 0.93f, y0 + hs * 0.84f, y0 + hs, jit(JADE_DEEP, 6));
  }
  Vector3 b[4], t[4];
  rect_at(b, x, z, 0.5f * wb, 0.5f * wb, 1.0f, 0.0f, y);
  rect_at(t, x, z, 0.5f * w, 0.5f * w, 1.0f, 0.0f, y + h);
  loft(b, t, 4, col, 0);
  refl_faces(gen.light->refl_jade);
  cylinder(8, (Vector3){ x, y + h, z }, 0.44f * w, 0.4f * hs, jit(JADE_PALE, 4));
  refl_faces(0.0f);
  int keep = gen.collide;
  gen.collide = 0;
  cylinder(8, (Vector3){ x, y + h + 0.4f * hs, z }, 0.145f * w, 0.02f, BORE);
  gen.collide = keep;
  // The ledge reaches the collar's top: a mantle from a face lands on the collar, inside its circle.
  add_collider(x, y + 0.5f * (h + 0.4f * hs), z, w, h + 0.4f * hs, w, col);
}

// One quadrant wedge of the great cong's wall: between angles ta and tb of the bore, out to the
// square's edge at half width hw. The first and last wedge follow the slot lines instead of rays.
static void cong_wedge_poly(Vector3 *p, float r, float hw, float g, float ta, float tb, int first, int last,
                            float sx, float sz, float cx, float cz, float y) {
  float ca = cr_cosf(ta), sa = cr_sinf(ta), cb = cr_cosf(tb), sb = cr_sinf(tb);
  float pa = hw / fmaxf(fabsf(ca), fabsf(sa)), pb = hw / fmaxf(fabsf(cb), fabsf(sb));
  float q[4][2] = {
    { r * ca, r * sa },
    { first ? hw : pa * ca, first ? g : pa * sa },
    { last ? g : pb * cb, last ? hw : pb * sb },
    { r * cb, r * sb },
  };
  for (int i = 0; i < 4; i++) p[i] = (Vector3){ cx + sx * q[i][0], y, cz + sz * q[i][1] };
}

// The great cong, after the Cong King: a square body round inside, four registers with recessed
// joints between them, a vertical groove cut through the middle of each face, and a round collar
// standing proud of the top. The bore is the climbing chimney.
static void cong_great(float cx, float cz) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float w = a->cong_w, h = w * a->cong_h_ratio, r = 0.5f * w * a->cong_bore_ratio, g = 0.5f * a->slot_w;
  float hw = 0.5f * w, th0 = cr_atanf(g / sqrtf(r * r - g * g)), th1 = 0.5f * PI - th0;
  float edge[5] = { th0, 0.5f * (th0 + 0.25f * PI), 0.25f * PI, 0.5f * (0.25f * PI + th1), th1 };
  int regs = 4;
  float rh = h / (float)regs, joint = 0.16f;
  refl_faces(gen.light->refl_jade);
  for (int q = 0; q < 4; q++) {
    float sx = (q & 1) ? -1.0f : 1.0f, sz = (q & 2) ? -1.0f : 1.0f;
    for (int k = 0; k < regs; k++) {
      Color col = jit((k & 1) ? JADE : JADE_PALE, 5);
      for (int j = 0; j < 4; j++) {
        Vector3 p[4];
        float y0 = (float)k * rh, y1 = y0 + rh - (k + 1 < regs ? joint : 0.0f);
        cong_wedge_poly(p, r, hw, g, edge[j], edge[j + 1], j == 0, j == 3, sx, sz, cx, cz, y0);
        extrude(p, 4, (Vector3){ 0, y1 - y0, 0 }, col, draw_from(y0));
        if (k + 1 < regs) {
          cong_wedge_poly(p, r, hw - 0.2f, g, edge[j], edge[j + 1], j == 0, j == 3, sx, sz, cx, cz, y1);
          extrude(p, 4, (Vector3){ 0, joint, 0 }, jit(JADE_DEEP, 5), DRAW_SIDES);
        }
      }
    }
    // A ledge per corner block for the climb onto the top from outside.
    add_collider(cx + sx * 0.5f * (hw + g), 0.5f * h, cz + sz * 0.5f * (hw + g), hw - g, h, hw - g, JADE);
  }
  ring_h(cx, cz, r, 0.98f * hw, h, h + 0.7f, 16, 0.0f, TAU, jit(JADE_PALE, 4));
  refl_faces(0.0f);
}

// Square ding (方鼎) on a stone plinth, the fire in its mouth one of the scene's lights.
static void ding_plinth(float x, float z) {
  if (!fits(100)) return;
  float ph = 1.2f;
  block(x - 0.8f, x + 0.8f, 0.0f, ph, z - 0.8f, z + 0.8f, jit(GRAVEL, 6), 1);
  refl_faces(gen.light->refl_metal);
  Color bc = jit(BRONZE, 8);
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sz = -1; sz <= 1; sz += 2)
      block(x + 0.32f * (float)sx - 0.06f, x + 0.32f * (float)sx + 0.06f, ph, ph + 0.35f,
            z + 0.32f * (float)sz - 0.06f, z + 0.32f * (float)sz + 0.06f, bc, 0);
  block(x - 0.45f, x + 0.45f, ph + 0.35f, ph + 0.95f, z - 0.45f, z + 0.45f, bc, 0);
  block(x - 0.32f, x - 0.22f, ph + 0.95f, ph + 1.25f, z - 0.12f, z + 0.12f, bc, 0);
  block(x + 0.22f, x + 0.32f, ph + 0.95f, ph + 1.25f, z - 0.12f, z + 0.12f, bc, 0);
  refl_faces(0.0f);
  float y = ph + 0.96f;
  emit_faces(255);
  quad((Vector3){ x - 0.36f, y, z - 0.36f }, (Vector3){ x - 0.36f, y, z + 0.36f },
       (Vector3){ x + 0.36f, y, z - 0.36f }, (Vector3){ x + 0.36f, y, z + 0.36f }, WARM);
  emit_faces(0);
  Vector3 tint = light_tint(WARM);
  float k = gen.light->lamp_intensity;
  light_add((Vector3){ x, y + 0.6f, z }, (Vector3){ tint.x * k, tint.y * k, tint.z * k });
  gen.lg->lamps++;
}

// A banded pier standing on y0: three cong rings drawn, one block of collision.
static void pier(float x, float y0, float z, float w, float h) {
  if (!fits(40)) return;
  float s = h / 3.0f;
  for (int k = 0; k < 3; k++) {
    float y = y0 + (float)k * s;
    band(x, z, w, y, y + s * 0.86f, jit(JADE_PALE, 6));
    band(x, z, w * 0.9f, y + s * 0.86f, y + s, jit(JADE_DEEP, 6));
  }
  Vector3 b[4], t[4];
  rect_at(b, x, z, 0.5f * w, 0.5f * w, 1.0f, 0.0f, y0);
  rect_at(t, x, z, 0.5f * w, 0.5f * w, 1.0f, 0.0f, y0 + h);
  loft(b, t, 4, JADE, 0);
}

// ---- Scene 6's ground plan ----
// Everything here is a render-only flat decal a few cm over the one collision floor ground() lays
// (the floor hull is the only thing the capsule ever meets), so frictionless slides and bunny hops
// cannot catch on an inlay: there is nothing to catch on. Pieces that share ground never share a
// plane, and pieces on the same layer never overlap, so there is nothing to z-fight but the floor
// cell underneath, which the decal hides. A material here is an albedo plus one reflection factor
// (stone wet like the street, jade polished, bronze metal, earth matte); the renderer has no other
// per-face PBR channel, and the factor is the one it traces.
enum { GM_STONE, GM_STONE_LT, GM_STONE_DK, GM_JADE_PALE, GM_JADE_DEEP, GM_BRONZE, GM_RED, GM_EARTH };

static Color scale_col(Color c, float f) {
  float r = c.r * f, g = c.g * f, b = c.b * f;
  return (Color){ (unsigned char)(r > 255.0f ? 255.0f : r), (unsigned char)(g > 255.0f ? 255.0f : g),
                  (unsigned char)(b > 255.0f ? 255.0f : b), 255 };
}

// Sets the reflection factor for the faces that follow and returns the material's albedo.
static Color gm(int m, float tone) {
  const Lighting *l = gen.light;
  Color c = STONE;
  float r = 0.0f;
  switch (m) {
    case GM_STONE:     c = STONE; r = l->refl_ground; break;
    case GM_STONE_LT:  c = scale_col(STONE, 1.07f); r = l->refl_ground; break;   // [derived] a worn, paler course
    case GM_STONE_DK:  c = scale_col(STONE, 0.82f); r = l->refl_ground; break;   // [derived] the banded kerb's dark block
    case GM_JADE_PALE: c = JADE_PALE; r = l->refl_jade; break;
    case GM_JADE_DEEP: c = JADE_DEEP; r = l->refl_jade; break;
    case GM_BRONZE:    c = BRONZE; r = l->refl_metal; break;
    case GM_RED:       c = EARTH_RED; break;
    case GM_EARTH:     c = scale_col(EARTH, 0.9f); break;
  }
  refl_faces(r);
  return scale_col(c, tone);
}

// Position hash and value noise for tones: no gen.rng, so the plan can never move another piece's colour.
static float ghash(int x, int z) {
  uint32_t h = (uint32_t)x * 374761393u + (uint32_t)z * 668265263u + 0x9E3779B9u;
  h = (h ^ (h >> 13)) * 1274126177u;
  h ^= h >> 16;
  return (float)(h >> 8) * (1.0f / 16777216.0f);
}

static float gnoise(float x, float z, float scale) {
  float fx = x / scale, fz = z / scale;
  int ix = (int)floorf(fx), iz = (int)floorf(fz);
  float tx = fx - (float)ix, tz = fz - (float)iz;
  tx = tx * tx * (3.0f - 2.0f * tx);
  tz = tz * tz * (3.0f - 2.0f * tz);
  float a = ghash(ix, iz), b = ghash(ix + 1, iz), c = ghash(ix, iz + 1), d = ghash(ix + 1, iz + 1);
  return 2.0f * ((a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz) - 1.0f;
}

static void gp_tri(Vector3 a, Vector3 b, Vector3 c, Color col, int face) {
  Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
  if (n.y < 0.0f) { Vector3 t = b; b = c; c = t; }   // decals face up, whatever order the loop came in
  tri_face(a, b, c, col, face);
}

// A convex polygon as one flat face.
static void gp_fan(const Vector3 *p, int n, Color col) {
  if (!fits(n - 2)) return;
  int f = gen.faces++;
  for (int i = 1; i + 1 < n; i++) gp_tri(p[0], p[i], p[i + 1], col, f);
}

static void gp_rect(float x0, float x1, float z0, float z1, float y, Color col) {
  if (x1 - x0 < 1e-4f || z1 - z0 < 1e-4f) return;
  Vector3 p[4] = { { x0, y, z0 }, { x0, y, z1 }, { x1, y, z1 }, { x1, y, z0 } };
  gp_fan(p, 4, col);
}

// Ring (or disc, r0 = 0) of seg wedges; mb >= 0 alternates two materials, the cong band's rhythm.
static void gp_ring(float cx, float cz, float r0, float r1, int seg, float y, int ma, int mb) {
  for (int i = 0; i < seg && !gen.full; i++) {
    float t0 = TAU * (float)i / (float)seg, t1 = TAU * (float)(i + 1) / (float)seg;
    Vector3 p[4];
    int n = 0;
    if (r0 > 0.0f) {
      p[n++] = (Vector3){ cx + r0 * cr_cosf(t0), y, cz + r0 * cr_sinf(t0) };
      p[n++] = (Vector3){ cx + r0 * cr_cosf(t1), y, cz + r0 * cr_sinf(t1) };
    } else {
      p[n++] = (Vector3){ cx, y, cz };
    }
    p[n++] = (Vector3){ cx + r1 * cr_cosf(t1), y, cz + r1 * cr_sinf(t1) };
    p[n++] = (Vector3){ cx + r1 * cr_cosf(t0), y, cz + r1 * cr_sinf(t0) };
    gp_fan(p, n, gm((i & 1) && mb >= 0 ? mb : ma, 1.0f));
  }
}

// The square of half side `half` minus the inscribed circle of radius r: four corner fields, each a
// fan from its square corner over n arc steps (the whole arc is visible from the corner).
static void gp_spandrel(float cx, float cz, float half, float r, int n, float y, Color col) {
  for (int q = 0; q < 4 && !gen.full; q++) {
    float sx = (q & 1) ? -1.0f : 1.0f, sz = (q & 2) ? -1.0f : 1.0f;
    if (!fits(n + 2)) return;
    Vector3 corner = { cx + sx * half, y, cz + sz * half };
    int f = gen.faces++;
    Vector3 prev = { cx + sx * r, y, cz };
    gp_tri(corner, (Vector3){ cx + sx * half, y, cz }, prev, col, f);
    for (int k = 1; k <= n; k++) {
      float t = 0.5f * PI * (float)k / (float)n;
      Vector3 cur = { cx + sx * r * cr_cosf(t), y, cz + sz * r * cr_sinf(t) };
      gp_tri(corner, prev, cur, col, f);
      prev = cur;
    }
    gp_tri(corner, prev, (Vector3){ cx, y, cz + sz * half }, col, f);
  }
}

// Square wrapping circle wrapping a bi wrapping a square: a red-earth frame, earth-toned corner
// fields, a bronze circle line, the pale-jade bi at the early large-hole ratio, and in its hole a
// deep-jade square (the cong) holding a bronze disc. Used where the axis halts: the T, the spawn,
// the forum, the courtyard.
static void medallion(float cx, float cz, float half, float yb) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float inner = 0.9f * half, rc = a->medal_ratio * half, rh = a->bi_hole * rc;
  float y0 = yb, y1 = yb + (a->inlay_y - a->pave_y);   // base layer and inlay layer, one inlay step apart
  Color red = gm(GM_RED, 1.0f);
  gp_rect(cx - half, cx + half, cz + inner, cz + half, y1, red);
  gp_rect(cx - half, cx + half, cz - half, cz - inner, y1, red);
  gp_rect(cx - half, cx - inner, cz - inner, cz + inner, y1, red);
  gp_rect(cx + inner, cx + half, cz - inner, cz + inner, y1, red);
  gp_spandrel(cx, cz, inner, rc, 8, y0, gm(GM_STONE_DK, 1.0f));
  gp_ring(cx, cz, 0.9f * rc, rc, a->ring_seg, y1, GM_BRONZE, -1);
  gp_ring(cx, cz, rh, 0.9f * rc, a->ring_seg, y1, GM_JADE_PALE, -1);
  gp_ring(cx, cz, 0.0f, rh, a->ring_seg, y0, GM_STONE_LT, -1);
  float sq = rh * 0.70710678f;
  gp_rect(cx - sq, cx + sq, cz - sq, cz + sq, y1, gm(GM_JADE_DEEP, 1.0f));
  gp_ring(cx, cz, 0.0f, 0.5f * sq, 16, y1 + 0.015f, GM_BRONZE, -1);
}

// A street's cross-section runs from the axis out: a deep-jade ribbon, bronze lines, a cong band of
// red and pale bars, two lanes of paving courses in running bond, and the banded kerb. ax = 1 runs
// the street along x with its centre line at z = cl, 0 along z with it at x = cl; t runs along it.
static Vector3 st_pt(int ax, float cl, float t, float u, float y) {
  return ax ? (Vector3){ t, y, cl + u } : (Vector3){ cl + u, y, t };
}

static void st_rect(int ax, float cl, float t0, float t1, float u0, float u1, float y, Color col) {
  if (t1 - t0 < 1e-4f) return;
  Vector3 p[4] = { st_pt(ax, cl, t0, u0, y), st_pt(ax, cl, t0, u1, y), st_pt(ax, cl, t1, u1, y), st_pt(ax, cl, t1, u0, y) };
  gp_fan(p, 4, col);
}

// Courses of length len, banded by index parity, offset by off; mat0/mat1 alternate, tone varies.
static void st_courses(int ax, float cl, float t0, float t1, float u0, float u1, float len, float off, float y,
                       int mat0, int mat1, float var, int key) {
  int i0 = (int)floorf((t0 - off) / len), i1 = (int)ceilf((t1 - off) / len);
  for (int i = i0; i < i1 && !gen.full; i++) {
    float a = fmaxf(t0, off + (float)i * len), b = fminf(t1, off + (float)(i + 1) * len);
    st_rect(ax, cl, a, b, u0, u1, y, gm((i & 1) ? mat1 : mat0, 1.0f + var * (2.0f * ghash(i, key) - 1.0f)));
  }
}

static void street(int ax, float cl, float t0, float t1) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float sw = 0.5f * a->street_w, ah = 0.5f * a->axis_w, L = a->course_len;
  float u_fl = ah + a->line_w, u_band = u_fl + a->band_w, u_l2 = u_band + a->line_w;
  float u_out = sw - a->kerb_w - a->line_w, lane = 0.5f * (u_out - u_l2);
  int salt = ax * 7919 + (int)cl;
  st_rect(ax, cl, t0, t1, -ah, ah, a->inlay_y, gm(GM_JADE_DEEP, 1.0f));
  for (int s = -1; s <= 1; s += 2) {
    float f = (float)s;
    float bu0 = fminf(f * ah, f * u_fl), bu1 = fmaxf(f * ah, f * u_fl);
    st_rect(ax, cl, t0, t1, bu0, bu1, a->inlay_y, gm(GM_BRONZE, 1.0f));
    float lu0 = fminf(f * u_band, f * u_l2), lu1 = fmaxf(f * u_band, f * u_l2);
    st_rect(ax, cl, t0, t1, lu0, lu1, a->inlay_y, gm(GM_BRONZE, 1.0f));
    // The cong band's bars are two courses long, so they read as a slow ladder at 20 m/s, not a flicker.
    st_courses(ax, cl, t0, t1, fminf(f * u_fl, f * u_band), fmaxf(f * u_fl, f * u_band), 2.0f * L, 0.0f, a->pave_y,
               GM_RED, GM_STONE_LT, 0.0f, salt);
    st_courses(ax, cl, t0, t1, fminf(f * u_l2, f * (u_l2 + lane)), fmaxf(f * u_l2, f * (u_l2 + lane)), L, 0.0f, a->pave_y,
               GM_STONE, GM_STONE_LT, a->tone_var, salt + s * 3 + 1);
    st_courses(ax, cl, t0, t1, fminf(f * (u_l2 + lane), f * u_out), fmaxf(f * (u_l2 + lane), f * u_out), L, 0.5f * L,
               a->pave_y, GM_STONE, GM_STONE_LT, a->tone_var, salt + s * 3 + 2);
    st_rect(ax, cl, t0, t1, fminf(f * u_out, f * (u_out + a->line_w)), fmaxf(f * u_out, f * (u_out + a->line_w)),
            a->inlay_y, gm(GM_BRONZE, 1.0f));
    st_courses(ax, cl, t0, t1, fminf(f * (sw - a->kerb_w), f * sw), fmaxf(f * (sw - a->kerb_w), f * sw), L, 0.0f,
               a->kerb_y, GM_STONE_DK, GM_STONE, 0.0f, salt + s * 3 + 3);
  }
  // A bronze disc with a pale square in it on the axis every plinth pitch, clear of the ends.
  for (float t = ceilf(t0 / a->plinth_pitch) * a->plinth_pitch; t <= t1 + 1e-3f; t += a->plinth_pitch) {
    if (t - t0 < a->medal_r + 0.5f || t1 - t < a->medal_r + 0.5f) continue;
    Vector3 c = st_pt(ax, cl, t, 0.0f, 0.0f);
    gp_ring(c.x, c.z, 0.0f, a->medal_r, 12, a->inlay_y + 0.015f, GM_BRONZE, -1);
    float h = 0.5f * a->medal_r;
    gp_rect(c.x - h, c.x + h, c.z - h, c.z + h, a->inlay_y + 0.030f, gm(GM_JADE_PALE, 1.0f));
  }
}

// An oriented rectangle: t along (ux, uz), s across it.
static void gp_obb(float cx, float cz, float ux, float uz, float t0, float t1, float s0, float s1, float y, Color col) {
  if (t1 - t0 < 1e-4f || s1 - s0 < 1e-4f) return;
  float vx = -uz, vz = ux;
  Vector3 p[4] = { { cx + ux * t0 + vx * s0, y, cz + uz * t0 + vz * s0 }, { cx + ux * t0 + vx * s1, y, cz + uz * t0 + vz * s1 },
                   { cx + ux * t1 + vx * s1, y, cz + uz * t1 + vz * s1 }, { cx + ux * t1 + vx * s0, y, cz + uz * t1 + vz * s0 } };
  gp_fan(p, 4, col);
}

// A running lane's marks, centred (cx, cz), pointing along (ux, uz): a red-earth band on each edge, a
// dash of pale jade down the middle, and a deep-jade chevron every chevron_pitch pointing the way
// the lane runs, so a lane reads from the air as a road with a direction at 20 m/s.
static void lane_marks(float cx, float cz, float ux, float uz, float hl, float hw, float y) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float vx = -uz, vz = ux, e = a->lane_edge;
  Color red = gm(GM_RED, 1.0f);
  gp_obb(cx, cz, ux, uz, -hl, hl, hw - e, hw, y, red);
  gp_obb(cx, cz, ux, uz, -hl, hl, -hw, -hw + e, y, red);
  float cw = fminf(2.0f, hw - e - 0.3f), cd = 2.0f, ck = 1.13f;
  float ends = 3.6f;   // clear of the roof's ends
  Color deep = gm(GM_JADE_DEEP, 1.0f);
  for (float tc = -hl + 0.5f * a->chevron_pitch; tc < hl - ends; tc += a->chevron_pitch) {
    float tt = tc + 1.5f;   // the tip
    float ta = tt - cd, tk = ta - ck, tn = tt - ck;
    Vector3 T = { cx + ux * tt, y, cz + uz * tt };
    Vector3 A = { cx + ux * ta + vx * cw, y, cz + uz * ta + vz * cw }, Ak = { cx + ux * tk + vx * cw, y, cz + uz * tk + vz * cw };
    Vector3 B = { cx + ux * ta - vx * cw, y, cz + uz * ta - vz * cw }, Bk = { cx + ux * tk - vx * cw, y, cz + uz * tk - vz * cw };
    Vector3 N = { cx + ux * tn, y, cz + uz * tn };
    Vector3 q0[4] = { T, A, Ak, N }, q1[4] = { T, N, Bk, B };
    gp_fan(q0, 4, deep);
    gp_fan(q1, 4, deep);
  }
  Color pale = gm(GM_JADE_PALE, 1.0f);
  for (float td = -hl + 0.5f * a->lane_pitch; td < hl - 0.5f * a->lane_dash; td += a->lane_pitch) {
    float k = (td + hl - 0.5f * a->chevron_pitch) / a->chevron_pitch;
    float nc = -hl + 0.5f * a->chevron_pitch + floorf(k + 0.5f) * a->chevron_pitch;
    if (fabsf(td - nc) < 4.0f && nc < hl - ends && nc > -hl) continue;
    if (td < -hl + ends * 0.5f) continue;
    gp_obb(cx, cz, ux, uz, td - 0.5f * a->lane_dash, td + 0.5f * a->lane_dash, -a->line_w, a->line_w, y, pale);
  }
}

// ---- the plazas ----

// Courtyard medallion and the court rings read from the same pieces; the forum adds slabs.
static void forum_ground(float cx, float cz) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float x0 = cx - a->forum_hx + 2.0f, x1 = cx + a->forum_hx - 2.0f, z0 = cz - a->forum_hz, z1 = cz + a->forum_hz;
  // Travertine slabs in running bond: every second row starts half a slab in.
  int rows = (int)((z1 - z0) / a->slab_d + 0.5f);
  for (int r = 0; r < rows && !gen.full; r++) {
    float za = z0 + (float)r * a->slab_d, zb = za + a->slab_d;
    float off = (r & 1) ? 0.5f * a->slab_w : 0.0f;
    st_courses(1, 0.0f, x0, x1, za, zb, a->slab_w, off, a->pave_y, GM_STONE, GM_STONE_LT, 2.0f * a->tone_var, r + 101);
  }
  // A bronze border line, a metre and a half in, and the axis between the three medallions.
  float b = 1.5f, lw = a->line_w;
  Color bz = gm(GM_BRONZE, 1.0f);
  gp_rect(x0 + b, x1 - b, z0 + b, z0 + b + lw, a->inlay_y, bz);
  gp_rect(x0 + b, x1 - b, z1 - b - lw, z1 - b, a->inlay_y, bz);
  gp_rect(x0 + b, x0 + b + lw, z0 + b + lw, z1 - b - lw, a->inlay_y, bz);
  gp_rect(x1 - b - lw, x1 - b, z0 + b + lw, z1 - b - lw, a->inlay_y, bz);
  float half = 0.5f * a->street_w, mx[3] = { cx - 30.0f, cx, cx + 30.0f };
  for (int i = 0; i < 3 && !gen.full; i++) medallion(mx[i], cz, half, a->inlay_y);   // over the slabs, so a layer higher
  float ah = 0.5f * a->axis_w, ib = x0 + b + lw, ie = x1 - b - lw;
  Color jd = gm(GM_JADE_DEEP, 1.0f);
  float seg[4][2] = { { ib, mx[0] - half }, { mx[0] + half, mx[1] - half }, { mx[1] + half, mx[2] - half }, { mx[2] + half, ie } };
  for (int i = 0; i < 4; i++) gp_rect(seg[i][0], seg[i][1], cz - ah, cz + ah, a->inlay_y, jd);
  // The honorary columns stand on dark plinth squares.
  Color dk = gm(GM_STONE_DK, 1.0f);
  for (int i = 0; i < 7; i++) {
    float x = cx - 42.0f + 14.0f * (float)i, z = cz + a->forum_hz - 8.0f;
    gp_rect(x - 1.6f, x + 1.6f, z - 1.6f, z + 1.6f, a->inlay_y, dk);
  }
}

// The court: red-earth frame, earth corner fields round a cong-band ring (alternating deep and pale
// jade bars), a thin bronze ring, a bi ring, an altar band round the great cong, and stone paths
// through the gates, over the rings.
static void court_ground(float cx, float cz) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float in = a->court_half, f1 = in - 1.0f, f0 = f1 - 1.2f, R = a->court_ring_r;
  float yp = a->pave_y, yi = a->inlay_y, yh = a->inlay_y + 0.015f;
  Color red = gm(GM_RED, 1.0f);
  gp_rect(cx - f1, cx + f1, cz + f0, cz + f1, yi, red);
  gp_rect(cx - f1, cx + f1, cz - f1, cz - f0, yi, red);
  gp_rect(cx - f1, cx - f0, cz - f0, cz + f0, yi, red);
  gp_rect(cx + f0, cx + f1, cz - f0, cz + f0, yi, red);
  gp_spandrel(cx, cz, f0, R, 10, yp, gm(GM_EARTH, 1.0f));
  gp_ring(cx, cz, R - 1.3f, R, 40, yi, GM_JADE_DEEP, GM_JADE_PALE);
  gp_ring(cx, cz, 22.4f, 22.9f, a->ring_seg, yi, GM_BRONZE, -1);
  gp_ring(cx, cz, 16.0f, 17.2f, a->ring_seg, yi, GM_JADE_PALE, -1);
  float g0 = 0.5f * a->cong_w + 0.6f, g1 = g0 + 1.2f;
  gp_rect(cx - g1, cx + g1, cz + g0, cz + g1, yi, red);
  gp_rect(cx - g1, cx + g1, cz - g1, cz - g0, yi, red);
  gp_rect(cx - g1, cx - g0, cz - g0, cz + g0, yi, red);
  gp_rect(cx + g0, cx + g1, cz - g0, cz + g0, yi, red);
  // Paths 3.2 m wide: west and east through the gates, north and south through the 6 m gates.
  Color path = gm(GM_STONE_LT, 1.0f);
  float pw = 1.6f, mid = in + 0.5f * a->wall_t;
  gp_rect(cx - mid - 1.5f, cx - g1, cz - pw, cz + pw, yh, path);
  gp_rect(cx + g1, cx + mid + 1.5f, cz - pw, cz + pw, yh, path);
  for (int s = -1; s <= 1; s += 2) {
    float x = cx + 16.0f * (float)s;
    gp_rect(x - pw, x + pw, cz + 17.2f, cz + mid + 1.5f, yh, path);
    gp_rect(x - pw, x + pw, cz - mid - 1.5f, cz - 17.2f, yh, path);
  }
}

// ---- the terrace ----

// A ramp's ribbon rising toward -z from (z_lo, y_lo) to (z_hi, y_hi): a deep-jade centre strip with
// bronze flanks and bronze cross ticks, lying 3 cm over the slope (the slope is only a few degrees).
static void ramp_marks(float z_lo, float z_hi, float y_lo, float y_hi, float hw, float tick) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float lift = 0.03f, cw = 0.5f * a->axis_w, fw = cw + a->line_w;
  float len = z_lo - z_hi, rise = y_hi - y_lo;
#define RY(z) (y_lo + rise * (z_lo - (z)) / len + lift)
  Color jd = gm(GM_JADE_DEEP, 1.0f), bz = gm(GM_BRONZE, 1.0f);
  Vector3 p[4];
  float xa[3][2] = { { -cw, cw }, { cw, fw }, { -fw, -cw } };
  for (int i = 0; i < 3; i++) {
    p[0] = (Vector3){ xa[i][0], RY(z_lo), z_lo };
    p[1] = (Vector3){ xa[i][1], RY(z_lo), z_lo };
    p[2] = (Vector3){ xa[i][1], RY(z_hi), z_hi };
    p[3] = (Vector3){ xa[i][0], RY(z_hi), z_hi };
    gp_fan(p, 4, i ? bz : jd);
  }
  for (float z = z_lo - 0.5f * tick; z > z_hi + 0.5f * tick; z -= tick) {
    float za = z - 0.15f, zb = z + 0.15f;
    float xs[2][2] = { { fw + 0.3f, hw - 0.6f }, { -(hw - 0.6f), -(fw + 0.3f) } };
    for (int s = 0; s < 2; s++) {
      p[0] = (Vector3){ xs[s][0], RY(zb), zb };
      p[1] = (Vector3){ xs[s][1], RY(zb), zb };
      p[2] = (Vector3){ xs[s][1], RY(za), za };
      p[3] = (Vector3){ xs[s][0], RY(za), za };
      gp_fan(p, 4, bz);
    }
  }
#undef RY
}

static void terrace_ground(float cz_front) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float hw = 0.5f * a->terrace_w, d = a->terrace_d, th = a->tier_h;
  float z0 = cz_front, z1 = cz_front - d;
  // Each tier's top edge carries a red and pale banded rim, a metre wide in 4 m bars; the front rim
  // breaks for the axial ramp, and the lowest tier's sides for the east and west ramps.
  for (int k = 0; k < 3 && !gen.full; k++) {
    float ix = a->tier_inset_x * (float)k, iz = a->tier_inset_z * (float)k;
    float top = th * (float)(k + 1) - (k == 2 ? 0.8f : 0.0f), y = top + a->pave_y;
    float xa = -hw + ix, xb = hw - ix, za = z1 + iz, zb = z0 - iz, L = a->course_len;
    float gx = 4.2f, nx = 3.2f;   // the half gaps at the south ramp and the north ramp (k = 0 only)
    st_courses(1, zb, xa, -gx, -1.0f, 0.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 11 + k);
    st_courses(1, zb, gx, xb, -1.0f, 0.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 12 + k);
    float gn = (k == 0) ? nx : 0.0f;
    st_courses(1, za, xa, -gn, 0.0f, 1.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 13 + k);
    st_courses(1, za, gn, xb, 0.0f, 1.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 14 + k);
    // The sides: the strip's fixed coordinate is x, so run along z with x = const. The lowest tier's
    // side ramps are 5 and 4 m wide on the middle of the side.
    float zm = 0.5f * (z0 + z1), ge = (k == 0) ? 2.7f : 0.0f, gw = (k == 0) ? 2.2f : 0.0f;
    st_courses(0, xb, za + 1.0f, zm - ge, -1.0f, 0.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 15 + k);
    st_courses(0, xb, zm + ge, zb - 1.0f, -1.0f, 0.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 16 + k);
    st_courses(0, xa, za + 1.0f, zm - gw, 0.0f, 1.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 17 + k);
    st_courses(0, xa, zm + gw, zb - 1.0f, 0.0f, 1.0f, L, 0.0f, y, GM_RED, GM_STONE_LT, 0.0f, 18 + k);
  }
  ramp_marks(z0 + a->ramp_s, z0, 0.0f, th, 4.0f, 4.0f);
  for (int k = 1; k < 3; k++) {
    float iz = a->tier_inset_z * (float)k;
    ramp_marks(z0 - iz + a->tier_inset_z, z0 - iz, th * (float)k, th * (float)(k + 1), 4.0f, 2.5f);
  }
}

// ---- the dam ----

static void dam_ground(float x0, float z0, float x1, float z1) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz), ux = dx / len, uz = dz / len;
  float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
  float side = a->dam_h / cr_tanf(a->dam_side_deg * (TAU / 360.0f)), end = a->dam_h / cr_tanf(a->dam_end_deg * (TAU / 360.0f));
  float hl = 0.5f * len, hw = 0.5f * a->dam_top, fl = hl + end, fw = hw + side, tw = 0.8f;
  lane_marks(cx, cz, ux, uz, hl - 0.5f, hw, a->dam_h + a->inlay_y);
  Color red = gm(GM_RED, 1.0f);
  gp_obb(cx, cz, ux, uz, -fl - tw, fl + tw, fw, fw + tw, a->pave_y, red);
  gp_obb(cx, cz, ux, uz, -fl - tw, fl + tw, -fw - tw, -fw, a->pave_y, red);
  gp_obb(cx, cz, ux, uz, fl, fl + tw, -fw, fw, a->pave_y, red);
  gp_obb(cx, cz, ux, uz, -fl - tw, -fl, -fw, fw, a->pave_y, red);
}

// ---- the whole plan ----

static void agora_ground_plan(void) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float sw = 0.5f * a->street_w, cross_c = a->stem_n - sw;
  street(0, 0.0f, a->stem_n, -sw);   // the stem, either side of the spawn medallion
  street(0, 0.0f, sw, a->stem_s);
  street(1, cross_c, -a->cross_half, -sw);
  street(1, cross_c, sw, a->cross_half);
  medallion(0.0f, 0.0f, sw, a->pave_y);
  medallion(0.0f, cross_c, sw, a->pave_y);
  medallion(a->yard_x, a->yard_z + 7.0f, sw, a->pave_y);
  forum_ground(a->forum_x, a->forum_z);
  court_ground(agora_court_x(), AGORA_COURT_Z);
  terrace_ground(cross_c - sw - a->ramp_s);
  dam_ground(a->dam_x0, a->dam_z0, a->dam_x1, a->dam_z1);
  refl_faces(0.0f);
}

// Stoa on y0 over x0..x1, z0..z1, running along x or z: two rows of banded piers under one roof
// slab whose top is stoa_h above y0, a mantle from the floor; the slab is a running lane.
static void stoa(float x0, float x1, float z0, float z1, int along_x, float y0) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float slab = 0.6f, ph = a->stoa_h - slab;
  float len = along_x ? x1 - x0 : z1 - z0;
  int bays = (int)(len / a->stoa_bay + 0.5f);
  for (int i = 0; i <= bays && !gen.full; i++) {
    float t = (float)i / (float)bays;
    if (along_x) {
      float x = x0 + (x1 - x0) * t;
      pier(x, y0, z0 + 0.8f, 1.2f, ph);
      pier(x, y0, z1 - 0.8f, 1.2f, ph);
    } else {
      float z = z0 + (z1 - z0) * t;
      pier(x0 + 0.8f, y0, z, 1.2f, ph);
      pier(x1 - 0.8f, y0, z, 1.2f, ph);
    }
  }
  float ex = along_x ? 1.0f : 0.3f, ez = along_x ? 0.3f : 1.0f;
  block(x0 - ex, x1 + ex, y0 + ph, y0 + a->stoa_h, z0 - ez, z1 + ez, jit(EARTH, 6), 1);
  // The slab is a running lane: mark its edges, centre and direction (north on a stoa along z, east on one along x).
  if (len >= 24.0f) {
    float hl = 0.5f * len + (along_x ? ex : ez) - 0.6f, hw = 0.5f * (along_x ? z1 - z0 + 2.0f * ez : x1 - x0 + 2.0f * ex);
    lane_marks(0.5f * (x0 + x1), 0.5f * (z0 + z1), along_x ? 1.0f : 0.0f, along_x ? 0.0f : -1.0f, hl, hw,
               y0 + a->stoa_h + a->inlay_y);
  }
}

// Court wall run along x or z, with gaps; earth body, jade coping. Each piece is a ledge.
static void wall_run(int along_x, float fixed, float a0, float a1, Color col) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float t = 0.5f * a->wall_t, cap = 0.4f;
  if (a1 - a0 < 0.5f) return;
  if (along_x) {
    block(a0, a1, 0.0f, a->wall_h - cap, fixed - t, fixed + t, col, 0);
    block(a0, a1, a->wall_h - cap, a->wall_h, fixed - t - 0.15f, fixed + t + 0.15f, jit(JADE_PALE, 5), 1);
  } else {
    block(fixed - t, fixed + t, 0.0f, a->wall_h - cap, a0, a1, col, 0);
    block(fixed - t - 0.15f, fixed + t + 0.15f, a->wall_h - cap, a->wall_h, a0, a1, jit(JADE_PALE, 5), 1);
  }
}

// 一门三道: a gate of three passages (centre wider) between two piers and two wall ends, the
// lintel and a hipped roof over all of it. along_x: the gate's width runs along x.
static void gate3(float cx, float cz, int along_x, float depth, float h) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float m = 0.5f * a->gate_mid, p = a->gate_pier, sd = a->gate_side;
  float half = m + p + sd, hd = 0.5f * depth;
  float pier_at[2] = { m + 0.5f * p, -(m + 0.5f * p) };
  Color c = jit(EARTH, 6);
  for (int i = 0; i < 2; i++) {
    float u = pier_at[i];
    if (along_x) block(cx + u - 0.5f * p, cx + u + 0.5f * p, 0.0f, h, cz - hd, cz + hd, c, 1);
    else block(cx - hd, cx + hd, 0.0f, h, cz + u - 0.5f * p, cz + u + 0.5f * p, c, 1);
  }
  float e = 1.5f;   // the end posts beyond the side passages
  if (along_x) {
    block(cx - half - e, cx - half, 0.0f, h, cz - hd, cz + hd, c, 1);
    block(cx + half, cx + half + e, 0.0f, h, cz - hd, cz + hd, c, 1);
    block(cx - half - e - 0.5f, cx + half + e + 0.5f, h, h + 0.8f, cz - hd - 0.5f, cz + hd + 0.5f, jit(JADE_PALE, 5), 1);
    frustum(cx, cz, 1.0f, 0.0f, half + e + 0.5f, hd + 0.5f, half * 0.6f, 0.4f, h + 0.8f, h + 3.0f, jit(DARK, 8));
  } else {
    block(cx - hd, cx + hd, 0.0f, h, cz - half - e, cz - half, c, 1);
    block(cx - hd, cx + hd, 0.0f, h, cz + half, cz + half + e, c, 1);
    block(cx - hd - 0.5f, cx + hd + 0.5f, h, h + 0.8f, cz - half - e - 0.5f, cz + half + e + 0.5f, jit(JADE_PALE, 5), 1);
    frustum(cx, cz, 0.0f, 1.0f, half + e + 0.5f, hd + 0.5f, half * 0.6f, 0.4f, h + 0.8f, h + 3.0f, jit(DARK, 8));
  }
}

// The walled cong court (Erlitou's walled palace court in plan): the great cong in the middle,
// the bi ring track around it, tall cong and squat steps on the ring of 22.5 degree bearings,
// screen and corner cong, a 一门三道 gate facing the stem street, single gates on the other sides.
static void cong_court(float cx, float cz) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float in = a->court_half, mid = in + 0.5f * a->wall_t;
  float gh = 0.5f * a->gate_mid + a->gate_pier + a->gate_side + 1.5f;   // the west gate's half width
  Color wc = EARTH;
  // West wall around the triple gate, east wall around one 8 m gate, north and south walls with
  // two 6 m gates each (Erlitou's east wall had two).
  wall_run(0, cx - mid, cz - in - a->wall_t, cz - gh, jit(wc, 6));
  wall_run(0, cx - mid, cz + gh, cz + in + a->wall_t, jit(wc, 6));
  gate3(cx - mid, cz, 0, a->wall_t + 1.0f, 5.6f);
  wall_run(0, cx + mid, cz - in - a->wall_t, cz - 4.0f, jit(wc, 6));
  wall_run(0, cx + mid, cz + 4.0f, cz + in + a->wall_t, jit(wc, 6));
  for (int s = -1; s <= 1; s += 2) {
    float z = cz + (float)s * mid;
    wall_run(1, z, cx - in, cx - 19.0f, jit(wc, 6));
    wall_run(1, z, cx - 13.0f, cx + 13.0f, jit(wc, 6));
    wall_run(1, z, cx + 19.0f, cx + in, jit(wc, 6));
  }
  cong_great(cx, cz);
  // The bi ring track on eight bronze posts.
  refl_faces(gen.light->refl_jade);
  ring_h(cx, cz, a->ring_in, a->ring_out, a->ring_y - 0.5f, a->ring_y, 32, 0.0f, TAU, jit(JADE_PALE, 4));
  refl_faces(gen.light->refl_metal);
  float rm = 0.5f * (a->ring_in + a->ring_out);
  for (int i = 0; i < 8; i++) {
    float t = TAU * ((float)i + 0.5f) / 8.0f;
    cylinder(6, (Vector3){ cx + rm * cr_cosf(t), 0.0f, cz + rm * cr_sinf(t) }, 0.3f, a->ring_y - 0.5f, jit(PATINA, 6));
  }
  refl_faces(0.0f);
  // Bearings 22.5 + 45k at 20 m: tall cong and squat steps alternate. A step's top is one jump
  // under the ring's top, so the ring is reached from the floor in two hops.
  float tall_h = a->tall_w * a->tall_ratio;
  for (int i = 0; i < 8; i++) {
    float t = TAU * (22.5f + 45.0f * (float)i) / 360.0f;
    float x = cx + 20.0f * cr_cosf(t), z = cz + 20.0f * cr_sinf(t);
    if (i & 1) {
      cong_tall(x, 0.0f, z, 4.0f, 2.8f, 3, 1.0f, JADE);
    } else {
      cong_tall(x, 0.0f, z, a->tall_w, tall_h, a->tall_sections, a->tall_taper, JADE_PALE);
    }
  }
  // At 25 m: screens on the axes (the spirit screen inside each gate), medium cong on the
  // diagonals, each 2.1 m off a corner cong: a chimney.
  for (int i = 0; i < 8; i++) {
    float t = TAU * (45.0f * (float)i) / 360.0f;
    float x = cx + 25.0f * cr_cosf(t), z = cz + 25.0f * cr_sinf(t);
    if (i & 1) cong_tall(x, 0.0f, z, 2.4f, 9.6f, 9, 0.9f, JADE);
    else cong_tall(x, 0.0f, z, 2.4f, 7.2f, 7, 0.9f, JADE_PALE);
  }
  // Corner cong: wall height, 3 m off the walls (a second chimney), stepping stones onto them.
  for (int q = 0; q < 4; q++) {
    float sx = (q & 1) ? -1.0f : 1.0f, sz = (q & 2) ? -1.0f : 1.0f;
    cong_tall(cx + sx * 24.0f, 0.0f, cz + sz * 24.0f, 6.0f, a->wall_h, 2, 1.0f, JADE);
  }
}

// The terrace: Mojiaoshan's three stacked 覆斗 tiers, the unequal 亞 ramps of Xibeigang M1001 on
// the lowest tier, an axial ramp up each tier, and Yaoshan's 回 altar on top: a red-earth core in
// a ditch inside a gravel frame.
static void terrace(float cz_front) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float hw = 0.5f * a->terrace_w, d = a->terrace_d, th = a->tier_h;
  float z0 = cz_front, z1 = cz_front - d;   // south (front) and north edges
  for (int k = 0; k < 3; k++) {
    float ix = a->tier_inset_x * (float)k, iz = a->tier_inset_z * (float)k;
    Color c = jit(k == 2 ? GRAVEL : EARTH, 6);
    float top = th * (float)(k + 1) - (k == 2 ? 0.8f : 0.0f);
    block(-hw + ix, hw - ix, th * (float)k, top, z1 + iz, z0 - iz, c, k < 2);
    // Axial ramp up from the tier below onto this tier's front, except the lowest, whose ramp
    // runs off the cross street.
    if (k > 0)
      ramp_dir(0.0f, z0 - iz + 0.5f * a->tier_inset_z, th * (float)k, 0.0f, -1.0f, 8.0f, a->tier_inset_z, th, jit(EARTH, 8));
  }
  // M1001's ramps onto the lowest tier: S 30.7, N 19.5, E 14.2, W 11 m, south widest. The south
  // one is the stem's axis, carried up the terrace.
  Color rc = jit(EARTH, 8);
  ramp_dir(0.0f, z0 + 0.5f * a->ramp_s, 0.0f, 0.0f, -1.0f, 8.0f, a->ramp_s, th, rc);
  ramp_dir(0.0f, z1 - 0.5f * a->ramp_n, 0.0f, 0.0f, 1.0f, 6.0f, a->ramp_n, th, rc);
  ramp_dir(hw + 0.5f * a->ramp_e, 0.5f * (z0 + z1), 0.0f, -1.0f, 0.0f, 5.0f, a->ramp_e, th, rc);
  ramp_dir(-hw - 0.5f * a->ramp_w, 0.5f * (z0 + z1), 0.0f, 1.0f, 0.0f, 4.0f, a->ramp_w, th, rc);
  // The 回 altar on the top tier (Yaoshan, scaled 1.2): red core 9.1 x 7.2, a 2.4 m ditch 0.8 m
  // deep, a gravel frame out to the tier's edge.
  float ix = 2.0f * a->tier_inset_x, iz = 2.0f * a->tier_inset_z;
  float tx0 = -hw + ix, tx1 = hw - ix, tz0 = z1 + iz, tz1 = z0 - iz;
  float acz = 0.5f * (tz0 + tz1), ytop = 3.0f * th, ybase = ytop - 0.8f;
  float cxh = 4.56f, czh = 3.6f, dit = 2.4f;
  block(-cxh, cxh, ybase, ytop + 0.4f, acz - czh, acz + czh, jit(EARTH_RED, 6), 1);
  float fx = cxh + dit, fz = czh + dit;
  block(tx0, tx1, ybase, ytop, tz0, acz - fz, jit(GRAVEL, 5), 1);
  block(tx0, tx1, ybase, ytop, acz + fz, tz1, jit(GRAVEL, 5), 1);
  block(tx0, -fx, ybase, ytop, acz - fz, acz + fz, jit(GRAVEL, 5), 1);
  block(fx, tx1, ybase, ytop, acz - fz, acz + fz, jit(GRAVEL, 5), 1);
  block(-fx, fx, ybase, ybase + 0.02f, acz - fz, acz + fz, jit(DARK, 6), 0);
  // Three tall cong in 品 on the middle tier, after Mojiaoshan's three palace mounds: the tallest
  // behind the altar on the axis (24 m, the 19 sections of the BM 49.5 cm cong), so the stem's
  // view ends on it, two lower ones on the tier's side strips.
  float y2 = 2.0f * th, nz2 = 0.5f * ((z1 + a->tier_inset_z) + tz0);
  cong_tall(0.0f, y2, nz2, 4.0f, 4.0f * a->tall_ratio, 19, a->tall_taper, JADE_PALE);
  for (int s = -1; s <= 1; s += 2)
    cong_tall((float)s * (hw - 1.5f * a->tier_inset_x), y2, acz, a->tall_w, a->tall_w * a->tall_ratio,
              a->tall_sections, a->tall_taper, JADE);
}

// Diagonal dam (a Liangzhu embankment standing in for the Panathenaic Way) from (x0, z0) to
// (x1, z1): walkable sides, shallow ends a slide carries onto.
static void dam(float x0, float z0, float x1, float z1) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz);
  float ux = dx / len, uz = dz / len, h = a->dam_h;
  float side = h / cr_tanf(a->dam_side_deg * (TAU / 360.0f)), end = h / cr_tanf(a->dam_end_deg * (TAU / 360.0f));
  frustum(0.5f * (x0 + x1), 0.5f * (z0 + z1), ux, uz, 0.5f * len + end, 0.5f * a->dam_top + side,
          0.5f * len, 0.5f * a->dam_top, 0.0f, h, jit(EARTH, 6));
}

// Bi stack: discs piled smallest on top, as bi lay at the feet in the Fanshan tombs; a round
// stepped platform (the Agora's Tholos, the Forum's Vesta).
static void bi_stack(float x, float z, int n, float r0, float dr, float step) {
  refl_faces(gen.light->refl_jade);
  for (int i = 0; i < n && !gen.full; i++) {
    float r = r0 - dr * (float)i;
    ring_h(x, z, 0.0f, r, step * (float)i, step * (float)(i + 1), 16, 0.0f, TAU, jit((i & 1) ? JADE : JADE_PALE, 5));
  }
  refl_faces(0.0f);
  int keep = gen.collide;
  gen.collide = 0;
  cylinder(8, (Vector3){ x, step * (float)n, z }, 0.2f * (r0 - dr * (float)(n - 1)), 0.02f, BORE);
  gen.collide = keep;
}

// Sanxingdui's bronze sacred tree: a trunk with three disc collars and three tiers of three
// branches, a glowing bird on each tip, standing on a ring.
static void bronze_tree(float x, float z) {
  if (!fits(400)) return;
  float h = 18.0f;
  refl_faces(gen.light->refl_metal);
  ring_h(x, z, 2.2f, 3.4f, 0.0f, 0.5f, 8, 0.0f, TAU, jit(PATINA, 6));
  cylinder(8, (Vector3){ x, 0.0f, z }, 0.55f, h, jit(PATINA, 6));
  for (int tier = 0; tier < 3; tier++) {
    float y = 5.0f + 4.5f * (float)tier, reach = 4.2f - 0.9f * (float)tier;
    cylinder(8, (Vector3){ x, y, z }, 1.6f - 0.3f * (float)tier, 0.25f, jit(PATINA, 6));
    for (int b = 0; b < 3; b++) {
      float t = TAU * ((float)b / 3.0f + 0.17f * (float)tier);
      float c = cr_cosf(t), s = cr_sinf(t);
      float bx = x + c * reach * 0.5f, bz = z + s * reach * 0.5f;
      Vector3 p[4];
      rect_at(p, bx, bz, 0.5f * reach, 0.18f, c, s, y + 0.3f);
      extrude(p, 4, (Vector3){ 0, 0.3f, 0 }, jit(PATINA, 6), DRAW_ALL);
      float tx = x + c * reach, tz = z + s * reach;
      block(tx - 0.15f, tx + 0.15f, y + 0.3f, y + 2.2f, tz - 0.15f, tz + 0.15f, jit(PATINA, 6), 0);
      refl_faces(0.0f);
      emit_faces(255);
      block(tx - 0.25f, tx + 0.25f, y + 2.2f, y + 2.7f, tz - 0.25f, tz + 0.25f, WARM, 0);
      emit_faces(0);
      Vector3 tint = light_tint(WARM);
      float k = gen.light->lamp_intensity * 0.6f;
      light_add((Vector3){ tx, y + 3.1f, tz }, (Vector3){ tint.x * k, tint.y * k, tint.z * k });
      gen.lg->lamps++;
      refl_faces(gen.light->refl_metal);
    }
  }
  refl_faces(0.0f);
}

// Sanxingdui district, on the diagonal grid (四维 against the court's 四正): three mounds in a row
// and the crescent wall on their north-east side (三星伴月), and the bronze tree.
static void sanxingdui(void) {
  const float ux = 0.70710678f, uz = 0.70710678f;
  for (int i = 0; i < 3; i++) {
    float x = 60.0f + 24.0f * (float)i, z = 40.0f + 24.0f * (float)i;
    frustum(x, z, ux, uz, 10.0f, 10.0f, 4.0f, 4.0f, 0.0f, 4.0f, jit(EARTH, 8));
  }
  // Crescent: 16 wall wedges on a 40 m radius about the middle mound, 6 m high, facing north-east.
  float a0 = TAU * (-100.0f / 360.0f), a1 = TAU * (15.0f / 360.0f);
  ring_h(84.0f, 64.0f, 39.2f, 40.8f, 0.0f, 6.0f, 16, a0, a1, jit(EARTH, 6));
  bronze_tree(146.0f, 26.0f);
}

// Earthen rampart piece from (x0, z0) to (x1, z1) along its crest: wide walkable slopes on
// every side, so a gap between two pieces is a pass between two slopes.
static void rampart(float x0, float z0, float x1, float z1) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float dx = x1 - x0, dz = z1 - z0, len = sqrtf(dx * dx + dz * dz);
  float run = a->rampart_h / cr_tanf(a->rampart_deg * (TAU / 360.0f));
  frustum(0.5f * (x0 + x1), 0.5f * (z0 + z1), dx / len, dz / len, 0.5f * len + run, 0.5f * a->rampart_top + run,
          0.5f * len, 0.5f * a->rampart_top, 0.0f, a->rampart_h, jit(EARTH, 6));
}

// North-east: a courtyard compound after Huanbei F1 and Erlitou Foundation 1 (173 x 90 m, ~1.9 : 1):
// covered corridors on all four sides, their roofs one closed running loop, and the main hall on a
// low platform at the north of the court. Outer 96 x 50 m about (cx, cz).
static void courtyard(float cx, float cz) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float hx = a->yard_hx, hz = a->yard_hz, w = a->stoa_w;
  stoa(cx - hx, cx + hx, cz + hz - w, cz + hz, 1, 0.0f);   // south corridor (the gate side)
  stoa(cx - hx, cx + hx, cz - hz, cz - hz + w, 1, 0.0f);   // north corridor
  // The side corridors stop 0.1 m short of the long ones' slabs, so no two roof tops overlap.
  stoa(cx - hx, cx - hx + w, cz - hz + w + 1.4f, cz + hz - w - 1.4f, 0, 0.0f);
  stoa(cx + hx - w, cx + hx, cz - hz + w + 1.4f, cz + hz - w - 1.4f, 0, 0.0f);
  // Main hall: a 1.2 m platform (one hop) carrying its own colonnade; the hall roof is a mantle
  // from the platform and one jump above the corridor roofs.
  float py = 1.2f, hz0 = cz - hz + w + 2.0f;
  block(cx - 24.0f, cx + 24.0f, 0.0f, py, hz0, hz0 + 12.0f, jit(EARTH, 6), 1);
  stoa(cx - 20.0f, cx + 20.0f, hz0 + 1.0f, hz0 + 11.0f, 1, py);
}

// North-west: the Roman Forum's long piazza (130 x 50 m, 2.6 : 1, read here at 104 x 40) between
// two basilicas, a line of honorary columns before the south one (tall cong, a wall-jump slalom),
// the rostra at the west end and a podium at the east end; Vesta's round podium (15 m) sits off
// to the south-east as a bi stack.
static void forum(float cx, float cz) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float hx = a->forum_hx, hz = a->forum_hz, bd = a->forum_bd;
  stoa(cx - hx + 4.0f, cx + hx - 4.0f, cz - hz - bd, cz - hz, 1, 0.0f);   // Basilica Aemilia's side
  stoa(cx - hx + 4.0f, cx + hx - 4.0f, cz + hz, cz + hz + bd, 1, 0.0f);   // Basilica Julia's side
  for (int i = 0; i < 7; i++)
    cong_tall(cx - 42.0f + 14.0f * (float)i, 0.0f, cz + hz - 8.0f, 1.6f, 1.6f * a->tall_ratio, 13, a->tall_taper, JADE);
  block(cx - hx - 6.0f, cx - hx + 2.0f, 0.0f, a->tier_h, cz - 6.0f, cz + 6.0f, jit(GRAVEL, 6), 1);   // rostra
  block(cx + hx - 2.0f, cx + hx + 10.0f, 0.0f, a->tier_h, cz - 10.0f, cz + 10.0f, jit(EARTH, 6), 1);   // podium
  bi_stack(cx + hx + 4.0f, cz + hz + bd + 22.0f, 3, 7.5f, 1.8f, 1.0f);
}

static void agora(void) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float sw = 0.5f * a->street_w;
  float cross_c = a->stem_n - sw;   // the cross street's centre line; the stem ends on its south edge
  // Plinths and dings down both curbs of the stem, clear of the 10 m spawn disc, and along both
  // curbs of the cross street, leaving the stem's mouth and the terrace ramp open.
  for (float z = a->stem_n + a->plinth_pitch; z < a->stem_s - 4.0f; z += a->plinth_pitch) {
    if (fabsf(z) < 12.0f) continue;
    ding_plinth(-sw - 2.0f, z);
    ding_plinth(sw + 2.0f, z);
  }
  for (float x = -a->cross_half + 32.0f; x <= a->cross_half - 32.0f; x += a->plinth_pitch) {
    if (fabsf(x) > 12.0f) ding_plinth(x, cross_c - sw - 2.4f);
    if (fabsf(x) > sw + 6.0f) ding_plinth(x, cross_c + sw + 2.4f);
  }
  // South gate across the stem's end (Erlitou's 一门三道), the stoas beside the stem, their roof
  // lanes reached by ramps at the south end.
  gate3(0.0f, a->stem_s, 1, 4.0f, 5.6f);
  float sz0 = a->stem_n + 8.0f, sz1 = a->stem_s - 8.0f;
  float rl = a->stoa_h / cr_tanf(10.0f * (TAU / 360.0f));
  stoa(sw + 4.0f, sw + 4.0f + a->stoa_w, sz0, sz1, 0, 0.0f);
  stoa(-sw - 4.0f - a->stoa_w, -sw - 4.0f, sz0, sz1, 0, 0.0f);
  ramp_dir(sw + 4.0f + 0.5f * a->stoa_w, sz1 + 1.0f + 0.5f * rl, 0.0f, 0.0f, -1.0f, a->stoa_w - 1.0f, rl, a->stoa_h, jit(EARTH, 8));
  ramp_dir(-sw - 4.0f - 0.5f * a->stoa_w, sz1 + 1.0f + 0.5f * rl, 0.0f, 0.0f, -1.0f, a->stoa_w - 1.0f, rl, a->stoa_h, jit(EARTH, 8));
  // The cross street: a large-holed bi standing across it near each end, a 覆斗 mound closing
  // each end as a turn-around slope.
  float bri = 9.0f, bro = bri / a->bi_hole;
  refl_faces(gen.light->refl_jade);
  for (int s = -1; s <= 1; s += 2)
    bi_standing((float)s * (a->cross_half - 24.0f), 0.6f * bri, cross_c, 1.0f, 0.0f, bri, bro, 1.5f, 32, jit(JADE_PALE, 4));
  refl_faces(0.0f);
  for (int s = -1; s <= 1; s += 2)
    frustum((float)s * (a->cross_half + 16.0f), cross_c, 1.0f, 0.0f, 12.0f, 12.0f, 5.0f, 5.0f, 0.0f, 4.0f, jit(EARTH, 6));
  // North of the cross street: the terrace on the stem's axis.
  terrace(cross_c - sw - a->ramp_s);
  // East of the stem: the walled cong court, the compact core.
  cong_court(agora_court_x(), AGORA_COURT_Z);
  // West of the stem: the open field, crossed by the diagonal dam, three bi stacks, and a stoa
  // closing its west edge.
  dam(a->dam_x0, a->dam_z0, a->dam_x1, a->dam_z1);
  bi_stack(-100.0f, 40.0f, 4, 10.0f, 2.0f, 1.0f);
  bi_stack(-150.0f, 0.0f, 3, 8.0f, 2.5f, 1.0f);
  bi_stack(-70.0f, -64.0f, 5, 12.0f, 2.2f, 0.8f);
  stoa(-182.0f, -174.0f, -96.0f, 96.0f, 0, 0.0f);
  ramp_dir(-178.0f, 97.0f + 0.5f * rl, 0.0f, 0.0f, -1.0f, a->stoa_w - 1.0f, rl, a->stoa_h, jit(EARTH, 8));
  // South-east: the Sanxingdui district on the diagonal grid.
  sanxingdui();
  // North-east and north-west of the terrace: the courtyard compound and the forum.
  courtyard(a->yard_x, a->yard_z);
  forum(a->forum_x, a->forum_z);
  // The rampart, Liangzhu's low wide city wall, with two water-gate gaps on each side; the north
  // side is hills (以山为郭).
  float wx = a->rampart_x, sz = a->rampart_s, nz = a->rampart_n;
  // Crest gaps of 40 m leave ~18 m passes at the ground between the slopes.
  for (int s = -1; s <= 1; s += 2) {
    float x = (float)s * wx;
    rampart(x, nz, x, -108.0f);
    rampart(x, -68.0f, x, 22.0f);
    rampart(x, 62.0f, x, sz);
  }
  rampart(-wx, sz, -68.0f, sz);
  rampart(-28.0f, sz, 28.0f, sz);
  rampart(68.0f, sz, wx, sz);
  for (int i = -1; i <= 1; i++)
    frustum(120.0f * (float)i, -292.0f + 8.0f * (float)(i * i), 1.0f, 0.0f, 46.0f, 26.0f, 20.0f, 8.0f, 0.0f, 18.0f - 4.0f * (float)(i * i), jit(EARTH, 10));
}

void generate_world(Scene *s) {
  const SceneSpec *sp = &s->spec;
  if (!s->world.tris) s->world.tris = malloc(sizeof(Tri) * MAX_TRIANGLES);
  if (!s->world.face_refl) s->world.face_refl = malloc(sizeof(float) * MAX_TRIANGLES);
  gen.tris = s->world.tris;
  gen.face_refl = s->world.face_refl;
  gen.refl = 0.0f;
  gen.n = 0;
  gen.cap = sp->triangle_budget;
  if (gen.cap > MAX_TRIANGLES) gen.cap = MAX_TRIANGLES;
  if (gen.cap < 0) gen.cap = 0;
  gen.bs = &s->buildings;
  gen.lg = &s->gpu.light_grid;
  gen.light = &s->light;
  gen.emit = 0;
  gen.lg->count = 0;
  gen.lg->lamps = 0;
  gen.lg->windows = 0;
  gen.rng = (uint32_t)sp->seed * 2654435761u;
  if (gen.rng == 0) gen.rng = 1;
  gen.full = 0;
  gen.faces = 0;
  gen.solids = s->world.solids;
  gen.nsolids = 0;
  gen.cap_solids = s->world.solid_cap;
  gen.collide = 1;
  s->world.tri_count = 0;
  s->world.face_count = 0;
  s->world.solid_count = 0;
  s->buildings.count = 0;
  if (!gen.tris || !gen.face_refl) return;

  ground(sp);
  if (sp->layout == SCENE_AGORA) agora_ground_plan();

  if (sp->layout == SCENE_MOVEMENT || sp->layout == SCENE_AGORA) {
    if (sp->layout == SCENE_MOVEMENT) movement_course();
    else agora();
    s->world.tri_count = gen.n;
    s->world.face_count = gen.faces;
    s->world.solids = gen.solids;
    s->world.solid_count = gen.nsolids;
    s->world.solid_cap = gen.cap_solids;
    cars_generate(s);
    return;
  }

  // Plaza first, then the fixed block walk, then the fixed decor pieces.
  fountain();
  bench(4.2f, -14.0f, 0, -1);
  bench(-4.2f, -14.0f, 0, 1);
  bench(0.0f, -18.3f, 1, 1);
  bench(0.0f, -10.8f, 1, -1);

  for (int j = 0; j < sp->blocks_z && !gen.full; j++)
    for (int i = 0; i < sp->blocks_x && !gen.full; i++)
      building_block(i, j, sp);

  arch(0.0f, -34.0f);
  arch(0.0f, 34.0f);
  stairs(-7.0f, -12.0f, 0, -1);
  stairs(7.0f, -12.0f, 0, -1);
  stairs(9.0f, 8.0f, 1, 1);
  column(10.0f, 10.0f);
  column(-10.0f, 10.0f);
  column(10.0f, -10.0f);
  column(-10.0f, -10.0f);
  car(26.0f, -8.0f, 1);
  car(-26.0f, 16.0f, 1);
  car(1.2f, -24.0f, 1);

  for (int pass = 0; pass < 64 && !gen.full; pass++) {
    int before = gen.n;
    for (int j = 0; j < sp->blocks_z && !gen.full; j++)
      for (int i = 0; i < sp->blocks_x && !gen.full; i++)
        block_props(i, j, sp, pass);
    if (gen.n == before) break;
  }

  s->world.tri_count = gen.n;
  s->world.face_count = gen.faces;
  s->world.solids = gen.solids;
  s->world.solid_count = gen.nsolids;
  s->world.solid_cap = gen.cap_solids;
  cars_generate(s);   // work list item 10: separate object-space meshes, after the town's counts
}
