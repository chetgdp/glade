// generate.c
// Procedural low-poly town: render triangles plus one AABB collider per solid.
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

// Ground grid: the only ground, emitted before every other face.
static void ground(const SceneSpec *sp) {
  float pitch = sp->block_size + sp->street_width;
  float ex = 0.5f * (float)sp->blocks_x * pitch + 40.0f;
  float ez = 0.5f * (float)sp->blocks_z * pitch + 40.0f;
  float cell = sp->ground_cell;
  int i0 = (int)floorf(-ex / cell), i1 = (int)ceilf(ex / cell);
  int k0 = (int)floorf(-ez / cell), k1 = (int)ceilf(ez / cell);
  // Work list item 8: the street is wet, so every ground cell is a weak mirror. It is the largest
  // reflective surface in frame, which is what makes the toggle read at the spawn view.
  refl_faces(gen.light->refl_ground);
  for (int i = i0; i < i1; i++) {
    for (int k = k0; k < k1; k++) {
      float x0 = (float)i * cell, x1 = x0 + cell;
      float z0 = (float)k * cell, z1 = z0 + cell;
      Color base = ((i + k) & 1) ? STONE : (Color){ 182, 176, 160, 255 };
      quad((Vector3){ x0, 0, z0 }, (Vector3){ x0, 0, z1 }, (Vector3){ x1, 0, z0 }, (Vector3){ x1, 0, z1 }, jit(base, 10));
    }
  }
  refl_faces(0.0f);
  // The floor is one convex slab under the whole grid, so every cell's capsule meets the same floor
  // plane the render cells draw without carrying a solid per cell.
  Hull h;
  hull_reset(&h);
  hull_box(&h, (Vector3){ (float)(i0 + i1) * 0.5f * cell, -0.5f, (float)(k0 + k1) * 0.5f * cell },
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

  if (sp->layout == SCENE_MOVEMENT) {
    movement_course();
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
