// generate.c
// Procedural low-poly town, the movement course, the jade agora and the vertical court: render triangles, one convex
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
  unsigned char emit;     // the current material's emit, as the vertex alpha it is stamped as
  FaceMaterial fmat;      // the current material in its per-face texel form
  FaceMaterial *face_mat; // one per flat face, read back by draw.c's corner map
  Convex *solids;         // the scene's convex collision solids, grown as shapes are emitted
  int nsolids, cap_solids;
  int collide;            // 0 while a render-only shape must not be a world solid
  Terrain *terrain;       // scene 5's heightfield, filled by map_ground and read by collision.c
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
  // Alpha is already the emitter's, so the rest of the material travels in its own per-face array
  // and corner map instead of more vertex channels that every world program would have to fetch.
  if (face >= 0 && face < MAX_TRIANGLES) gen.face_mat[face] = gen.fmat;
}

static unsigned char unit_byte(float v) {
  v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
  return (unsigned char)(v * 255.0f + 0.5f);
}

// The material of the next faces. Every shape that sets one restores MAT_MATTE after itself, so
// structural geometry never inherits a neighbour's lacquer or glow.
static void material_faces(const SurfaceMaterial *m) {
  gen.emit = unit_byte(m->emit);
  gen.fmat = (FaceMaterial){ unit_byte(m->roughness), unit_byte(m->metallic), unit_byte(m->clearcoat),
                             (unsigned char)m->grain };
}

// A material's own colour in the display-space form the vertex colour carries.
static Color material_color(const SurfaceMaterial *m) {
  return (Color){ unit_byte(cr_powf(m->albedo.x, 1.0f / 2.2f)), unit_byte(cr_powf(m->albedo.y, 1.0f / 2.2f)),
                  unit_byte(cr_powf(m->albedo.z, 1.0f / 2.2f)), 255 };
}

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

// The agora's ground reads its plan: paved streets, a gravel court, rammed earth everywhere else
// (the field included), darker outside the rampart. Cell centres decide; the cells are 16 m.
// The cong court's centre x: east of the stem, past the stoa and an 8 m lane. Its z is fixed.
#define AGORA_COURT_Z (-48.0f)
static float agora_court_x(void) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  return 0.5f * a->street_w + 4.0f + a->stoa_w + 8.0f + a->court_half + a->wall_t;
}

// The agora's ground: each area is one flat colour of its material (DEFAULT_AGORA.ground_*), with no
// grid, pattern or variation. It only recolours the existing ground cells, so no geometry is added.
// The cell still takes one jit() draw from the generator's stream, so every piece generated after
// the ground keeps the colour it had.
static Color agora_ground(float x, float z) {
  const AgoraSpec *a = &DEFAULT_AGORA;
  float sw = 0.5f * a->street_w, cz = a->stem_n - sw;
  int stem = fabsf(x) < sw && z > a->stem_n && z < a->stem_s + 8.0f;
  int cross = fabsf(z - cz) < sw && fabsf(x) < a->cross_half;
  int court = fabsf(x - agora_court_x()) < a->court_half && fabsf(z - AGORA_COURT_Z) < a->court_half;
  int outside = fabsf(x) > a->rampart_x || z > a->rampart_s || z < a->rampart_n;
  int forum = fabsf(x + 128.0f) < 52.0f && fabsf(z + 196.0f) < 20.0f;   // the piazza between the basilicas
  int yard = fabsf(x - 134.0f) < 48.0f && fabsf(z + 200.0f) < 25.0f;    // inside the courtyard corridors
  if (stem || cross) return a->ground_street;
  if (forum) return a->ground_forum;
  if (yard) return a->ground_yard;
  if (court) return a->ground_court;
  if (outside) return a->ground_outside;
  return a->ground_dirt;
}

// A flat agora surface colour that still spends the jit() draw the old colour spent, so the
// generator's stream, and every later colour, stays as it was.
static Color flat_keep_jit(Color flat, Color old, int amt) {
  (void)jit(old, amt);
  return flat;
}

// Scene 4's ground: 25 flat rectangles, cut where the colour changes. The street (x +-street_half) runs the
// length of the footprint, the court (+-court_half) is gravel across it, everything else is earth. No cells, so
// the ground costs 50 triangles. One convex slab under it is the floor, as for the other scenes.
static void vertical_ground(void) {
  const VerticalSpec *v = &DEFAULT_VERTICAL;
  float wo = v->half + v->wall_t, ex = wo + 4.0f;
  float xs[6] = { -ex, -v->court_half, -v->street_half, v->street_half, v->court_half, ex };
  float zs[6] = { -ex, -wo, -v->court_half, v->court_half, wo, ex };
  material_faces(&MAT_WET_STONE);
  for (int i = 0; i < 5; i++) {
    for (int k = 0; k < 5; k++) {
      float cx = 0.5f * (xs[i] + xs[i + 1]), cz = 0.5f * (zs[k] + zs[k + 1]);
      Color col = v->ground_earth;
      if (fabsf(cx) < v->court_half && fabsf(cz) < v->court_half) col = v->ground_court;
      else if (fabsf(cx) < v->street_half && fabsf(cz) < wo) col = v->ground_street;
      quad((Vector3){ xs[i], 0, zs[k] }, (Vector3){ xs[i], 0, zs[k + 1] }, (Vector3){ xs[i + 1], 0, zs[k] },
           (Vector3){ xs[i + 1], 0, zs[k + 1] }, col);
    }
  }
  material_faces(&MAT_MATTE);
  Hull h;
  hull_reset(&h);
  hull_box(&h, (Vector3){ 0.0f, -0.5f, 0.0f }, (Vector3){ 2.0f * ex, 1.0f, 2.0f * ex });
  hull_emit(&h);
}

// ---- Scene 5: the island map ----
// One heightfield over the whole map and one water plane at sea level. Every biome is a range of
// the same height function: the west's hills, the desert plateau, the river's valley, the lake, the
// north massif and the coast are all contours of map_height(), so the shoreline and the snow line
// meet the water and the air at exactly the level they are drawn at.

// Value noise: a hash at every integer corner, smoothed bilinearly. Pure and independent of the
// generator's stream, because collision.c samples the field this fills and both must agree.
static uint32_t map_hash(int x, int z) {
  uint32_t h = (uint32_t)x * 0x8DA6B343u ^ (uint32_t)z * 0xD8163841u;
  h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
  return h;
}

static float map_rand(int x, int z) { return (float)(map_hash(x, z) & 0xFFFFFFu) * (1.0f / 16777215.0f); }

static float map_noise(float x, float z) {
  float fx = floorf(x), fz = floorf(z);
  int i = (int)fx, j = (int)fz;
  float u = x - fx, v = z - fz;
  u = u * u * (3.0f - 2.0f * u);
  v = v * v * (3.0f - 2.0f * v);
  float a = map_rand(i, j), b = map_rand(i + 1, j), c = map_rand(i, j + 1), d = map_rand(i + 1, j + 1);
  float lo = a + (b - a) * u, hi = c + (d - c) * u;
  return lo + (hi - lo) * v;
}

// Fractal sum of the value noise, normalised to 0..1.
static float map_fbm(float x, float z, int octaves) {
  float sum = 0.0f, amp = 0.5f, norm = 0.0f;
  for (int i = 0; i < octaves; i++) {
    sum += amp * map_noise(x, z);
    norm += amp;
    x = x * 2.03f + 17.0f;
    z = z * 2.03f + 31.0f;
    amp *= 0.5f;
  }
  return sum / norm;
}

// 0 at a, 1 at b, smooth between: every blend in the map uses this one shape.
static float map_ramp(float v, float a, float b) {
  float t = (v - a) / (b - a);
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  return t * t * (3.0f - 2.0f * t);
}

// The height at (x, z), sea level 0, and the biome that owns the point. One function decides both,
// so the region mask and the relief cannot disagree. Layout, north at -z:
//   north        the snowy massif (west and centre) and the volcano (east)
//   west         a forest on a 30 m shelf under the massif; the shelf's south cliff drops a
//                waterfall into the lake; rolling hills round the lake; jungle in the south
//   centre       the river, from the massif's foot to the south coast
//   east         desert: mesas, then the canyon running east from the river, then the dune field
//   all round    sea, with four islands in the map's corners
static float map_site(const MapSpec *m, float x, float z, int *biome) {
  // The river's centre line; the valley is carved near the end, through whatever stands on it.
  float xr = m->river_x + 14.0f * cr_sinf(z * 0.012f) + 7.0f * cr_sinf(z * 0.033f + 1.3f);
  float half = 0.5f * m->river_w, dr = fabsf(x - xr);
  float east = map_ramp(x - xr, 0.0f, 70.0f);
  // West: rolling hills 6-26 m, calmer and lower under the jungle.
  float south = map_ramp(z, m->jungle_z - 30.0f, m->jungle_z + 30.0f);
  float hills = 6.0f + (20.0f - 11.0f * south) * map_fbm(x * 0.011f + 11.0f, z * 0.011f + 3.0f, 3)
                     + 2.5f * map_fbm(x * 0.03f, z * 0.03f, 2);
  // East: the desert floor, rising as it runs east; in the south it drops into the dune field,
  // whose crests run north-west to south-east and bend with a slow noise.
  float desert = m->desert_h + 6.0f * map_ramp(x - xr, 40.0f, 170.0f)
                             + 3.0f * map_fbm(x * 0.02f + 5.0f, z * 0.02f + 9.0f, 3);
  float dune = map_ramp(z, m->dune_z - 25.0f, m->dune_z + 15.0f);
  if (dune > 0.0f) {
    float s = cr_sinf(TAU * (0.8f * x + 0.6f * z) / m->dune_len
                      + 5.0f * map_fbm(x * 0.012f + 40.0f, z * 0.012f + 7.0f, 2));
    desert += (9.0f + m->dune_h * (1.0f - fabsf(s)) - desert) * dune;
  }
  float h = hills + (desert - hills) * east;
  // The spawn meadow: flat at 9 m within 14 m, blended into the hills out to 50 m.
  float sx = x - m->spawn_x, sz = z - m->spawn_z;
  h += (9.0f - h) * (1.0f - map_ramp(sqrtf(sx * sx + sz * sz), 14.0f, 50.0f));
  // The lake: a bowl with a wobbling rim, and the waterfall's plunge pool joined to its north shore.
  float lx = x - m->lake_x, lz = z - m->lake_z;
  float lake = 1.0f - map_ramp(sqrtf(lx * lx + lz * lz) / (m->lake_r * (0.85f + 0.3f * map_fbm(x * 0.02f, z * 0.02f, 2))),
                               0.38f, 1.0f);
  float px = x - m->fall_x, pz = z - (m->cliff_z + 10.0f);
  float pool = 1.0f - map_ramp(sqrtf(px * px + pz * pz) / 16.0f, 0.4f, 1.0f);
  if (pool > lake) lake = pool;
  h += (m->lake_bed - h) * lake;
  // The forest shelf: everything north of the cliff line in the west stands at cliff_h. The cliff is
  // one cell deep in plan (z = cliff_z .. cliff_z + cell), so its face is a single row of facets;
  // the shelf's east end is a 40 m walkable ramp down to the hills.
  float shelf = (1.0f - map_ramp(z, m->cliff_z, m->cliff_z + m->cell)) * map_ramp(x, -52.0f, -92.0f);
  h += (m->cliff_h + 2.0f * map_fbm(x * 0.03f + 3.0f, z * 0.03f + 8.0f, 2) - h) * shelf;
  // The massif: a ridge whose crest wanders with x, fading out towards the volcano in the east.
  float dm = 1.0f - fabsf(z - (m->massif_z + 12.0f * cr_sinf(x * 0.02f))) / m->massif_w;
  float massif = 0.0f;
  if (dm > 0.0f) {
    massif = dm * dm * (3.0f - 2.0f * dm) * map_ramp(x, 75.0f, 25.0f);
    h += m->massif_h * massif * (0.35f + 0.65f * map_fbm(x * 0.016f + 3.0f, z * 0.016f, 3));
  }
  // The stream: a level channel across the shelf from the massif's foot to the cliff's lip, 1.5 m
  // under the shelf, so one flat water quad fills it (map_water).
  float chan = 0.0f;
  if (z <= m->cliff_z) {
    chan = (1.0f - map_ramp(fabsf(px), m->fall_w / 3.0f, m->fall_w / 1.5f)) * map_ramp(z, m->stream_z - 8.0f, m->stream_z);
    h += (m->cliff_h - 1.5f - h) * chan;
  }
  // The volcano: a concave cone with a crater 12 m deep, and two lava flows down its south flanks.
  float vx = x - m->volcano_x, vz = z - m->volcano_z, vd = sqrtf(vx * vx + vz * vz);
  float vt = 1.0f - vd / m->volcano_r;
  int lava = 0;
  if (vt > 0.0f) {
    float cone = m->volcano_h * vt * sqrtf(vt);
    if (vd < m->crater_r) {
      float rt = 1.0f - m->crater_r / m->volcano_r;
      cone = m->volcano_h * rt * sqrtf(rt) - 12.0f * (1.0f - map_ramp(vd, 0.3f * m->crater_r, m->crater_r));
      lava = vd < 0.8f * m->crater_r;
    }
    h += cone;
    static const float flow[2][2] = { { -0.6f, 0.8f }, { 0.75f, 0.66f } };   // unit directions: south-west, south-east
    for (int i = 0; i < 2 && !lava; i++) {
      float along = vx * flow[i][0] + vz * flow[i][1], side = vx * flow[i][1] - vz * flow[i][0];
      lava = along > 0.0f && vd < 0.85f * m->volcano_r
             && fabsf(side + 5.0f * cr_sinf(along * 0.15f)) < 3.5f + 0.03f * along;
    }
  }
  // The mesas: flat tops at fixed heights, walls a fifth of the radius wide, outlines bent by noise.
  static const struct { float x, z, rx, rz, top; } mesas[] = {
    { 104.0f, -14.0f, 24.0f, 20.0f, 50.0f },
    { 150.0f, -4.0f, 30.0f, 22.0f, 58.0f },
    { 168.0f, -46.0f, 18.0f, 18.0f, 46.0f },
    { 120.0f, 24.0f, 16.0f, 12.0f, 44.0f },
    { 82.0f, 6.0f, 12.0f, 14.0f, 40.0f },
  };
  float mesa = 0.0f;
  for (int i = 0; i < (int)(sizeof mesas / sizeof mesas[0]); i++) {
    float dx = (x - mesas[i].x) / mesas[i].rx, dz = (z - mesas[i].z) / mesas[i].rz;
    if (dx * dx + dz * dz > 1.3f) continue;
    float k = 1.0f - sqrtf(dx * dx + dz * dz) + 0.16f * (map_fbm(x * 0.05f + 7.0f * (float)i, z * 0.05f, 2) - 0.5f);
    if (k <= 0.0f) continue;
    h += (mesas[i].top - h) * map_ramp(k, 0.0f, 0.22f);
    if (k > mesa) mesa = k;
  }
  // The canyon: a flat-floored cut through the desert from the river's east bank to the east coast.
  float zc = m->canyon_z + 14.0f * cr_sinf(x * 0.035f) + 6.0f * cr_sinf(x * 0.09f + 1.0f);
  float canyon = (1.0f - map_ramp(fabsf(z - zc), 0.5f * m->canyon_w, 0.5f * m->canyon_w + 7.0f))
                 * map_ramp(x - xr, 4.0f, 24.0f);   // fully cut where the river's own bank is still low: an open mouth
  h += (m->canyon_floor - h) * canyon;
  // The river: one valley from its head in the massif's south face to the sea, with a 34 m bank up
  // to the hills on one side and to the desert on the other.
  float valley = (1.0f - map_ramp(dr, half, half + 34.0f)) * map_ramp(z, m->massif_z + 10.0f, m->massif_z + 55.0f);
  h += (m->river_bed - h) * valley;
  // The coast: the island is an ellipse in the map's own coordinates, its edge pushed in and out by
  // the noise. Land eases down to a beach 1 m over the water across the 26 m inside the edge (only
  // downward, so the river's mouth stays open), and everything past the edge falls to the sea bed.
  float nx = x / m->half, nz = z / m->half;
  float d = sqrtf(nx * nx + nz * nz) + 0.07f * (map_fbm(x * 0.02f, z * 0.02f, 3) - 0.5f);
  if (h > 1.0f) h += (1.0f - h) * map_ramp(d, m->coast - 0.10f, m->coast);
  h += (m->sea_bed - h) * map_ramp(d, m->coast, m->coast + m->coast_band);
  // Islands in the map's corners, past the coast's shelf.
  static const struct { float x, z, r, h; } isles[] = {
    { -218.0f, -150.0f, 36.0f, 17.0f },
    { 214.0f, 152.0f, 32.0f, 13.0f },
    { -198.0f, 204.0f, 26.0f, 10.0f },
    { 194.0f, -208.0f, 24.0f, 9.0f },
  };
  int isle = 0;
  for (int i = 0; i < (int)(sizeof isles / sizeof isles[0]); i++) {
    float dx = x - isles[i].x, dz = z - isles[i].z;
    float k = 1.0f - sqrtf(dx * dx + dz * dz) / isles[i].r;
    if (k <= 0.0f) continue;
    float ih = m->sea_bed + (isles[i].h - m->sea_bed) * k * (2.0f - k);   // a dome: most of the radius is dry
    if (ih > h) { h = ih; isle = 1; }
  }
  if (!biome) return h;
  // The owner. Water first (anything under sea level), then the features in the order they overwrite
  // each other above, then the three green regions by latitude with a noisy border.
  float wob = 24.0f * (map_fbm(x * 0.03f + 50.0f, z * 0.03f, 2) - 0.5f);
  int b;
  if (h < m->sea_level) b = lake > 0.3f ? BIOME_LAKE : valley > 0.3f && d < m->coast + 0.02f ? BIOME_RIVER : BIOME_SEA;
  else if (isle) b = BIOME_ISLAND;
  else if (chan > 0.5f || (fabsf(px) < 0.6f * m->fall_w && z > m->cliff_z && z < m->cliff_z + 7.0f)) b = BIOME_WATERFALL;
  else if (h < 1.8f) b = BIOME_BEACH;
  else if (vt > 0.04f) b = lava ? BIOME_LAVA : BIOME_VOLCANO;
  else if (massif > 0.06f) b = BIOME_SNOW;
  else if (mesa > 0.0f) b = BIOME_MESA;
  else if (canyon > 0.25f) b = BIOME_CANYON;
  else if (x > xr + half) b = dune > 0.5f ? BIOME_DUNES : BIOME_DESERT;
  else if (z > m->jungle_z + wob) b = BIOME_JUNGLE;
  else if (shelf > 0.5f || z < m->forest_z + wob) b = BIOME_FOREST;
  else b = BIOME_HILLS;
  *biome = b;
  return h;
}

// The region mask's texel under (x, z); sea past the map's edge.
static int map_biome_at(const Terrain *t, float x, float z) {
  float k = (float)t->bn / ((float)t->n * t->cell);
  int i = (int)floorf((x - t->x0) * k), j = (int)floorf((z - t->z0) * k);
  if (i < 0 || j < 0 || i >= t->bn || j >= t->bn) return BIOME_SEA;
  return t->biome[j * t->bn + i];
}

// The drawn surface's height and facet normal at (x, z): the two planes per cell of map_ground.
static float map_surface(const Terrain *t, float x, float z, float *ny) {
  float fx = (x - t->x0) / t->cell, fz = (z - t->z0) / t->cell;
  int ix = (int)fx, iz = (int)fz;
  ix = ix < 0 ? 0 : ix > t->n - 1 ? t->n - 1 : ix;
  iz = iz < 0 ? 0 : iz > t->n - 1 ? t->n - 1 : iz;
  float u = fx - (float)ix, v = fz - (float)iz;
  const float *row = t->h + iz * (t->n + 1) + ix;
  float h00 = row[0], h10 = row[1], h01 = row[t->n + 1], h11 = row[t->n + 2];
  int second = u + v > 1.0f;
  float dx = second ? h11 - h01 : h10 - h00, dz = second ? h11 - h10 : h01 - h00;
  *ny = t->cell / sqrtf(dx * dx + dz * dz + t->cell * t->cell);
  return second ? h11 - (1.0f - u) * dx - (1.0f - v) * dz : h00 + u * dx + v * dz;
}

// Scene 5's ground materials, picked per facet by biome, height and slope.
enum { MAP_GRASS, MAP_SAND, MAP_ROCK, MAP_SNOW, MAP_JUNGLE, MAP_SANDSTONE, MAP_ASH, MAP_LAVA };
static const SurfaceMaterial *const MAP_MATS[] = { &MAT_GRASS, &MAT_SAND, &MAT_ROCK, &MAT_SNOW,
                                                   &MAT_JUNGLE, &MAT_SANDSTONE, &MAT_ASH, &MAT_LAVA };

// A facet's flat colour and material from its biome. Steep facets are bare: grey rock in the green
// half and the massif, banded red sandstone in the desert (the bands follow height, so mesa walls
// and the canyon show strata), basalt on the volcano.
static Color map_facet_color(const MapSpec *m, int biome, float x, float z, float h, float ny, int salt, int *mat) {
  static const Color ROCK = { 118, 112, 102, 255 };
  int steep = ny < m->rock_slope;
  float v = map_fbm(x * 0.045f + 7.0f, z * 0.045f + 3.0f, 2);   // patches about 20 m across
  Color strata = ((int)floorf(h / 3.5f) & 1) ? (Color){ 172, 88, 56, 255 } : (Color){ 208, 132, 86, 255 };
  Color c;
  switch (biome) {
  case BIOME_SNOW:
    if (h > m->snow_line) { c = (Color){ 236, 240, 246, 255 }; *mat = MAP_SNOW; }
    else if (steep) { c = (Color){ 104, 102, 104, 255 }; *mat = MAP_ROCK; }
    else { c = (Color){ 132, 134, 122, 255 }; *mat = MAP_ROCK; }   // scree under the snow line
    break;
  case BIOME_LAVA:
    c = (Color){ 255, (unsigned char)(84.0f + 80.0f * v), 18, 255 };
    *mat = MAP_LAVA;
    break;
  case BIOME_VOLCANO:
    c = steep ? (Color){ 54, 48, 50, 255 } : (Color){ 84, 76, 76, 255 };
    *mat = MAP_ASH;
    break;
  case BIOME_MESA:
    c = steep ? strata : (Color){ 196, 120, 76, 255 };
    *mat = MAP_SANDSTONE;
    break;
  case BIOME_CANYON:
    if (steep) { c = strata; *mat = MAP_SANDSTONE; }
    else { c = (Color){ 216, 184, 132, 255 }; *mat = MAP_SAND; }
    break;
  case BIOME_DUNES:
    v = Clamp((h - 9.0f) / m->dune_h, 0.0f, 1.0f);   // pale crests over darker, redder troughs
    c = (Color){ (unsigned char)(196.0f + 46.0f * v), (unsigned char)(150.0f + 66.0f * v), (unsigned char)(92.0f + 68.0f * v), 255 };
    *mat = MAP_SAND;
    break;
  case BIOME_DESERT:
    if (steep) { c = strata; *mat = MAP_SANDSTONE; }
    else {
      c = (Color){ (unsigned char)(198.0f + 20.0f * v), (unsigned char)(158.0f + 22.0f * v), (unsigned char)(104.0f + 18.0f * v), 255 };
      *mat = MAP_SAND;
    }
    break;
  case BIOME_HILLS:
    if (steep) { c = ROCK; *mat = MAP_ROCK; }
    else {
      c = (Color){ (unsigned char)(122.0f + 34.0f * v), (unsigned char)(164.0f + 28.0f * v), (unsigned char)(78.0f + 20.0f * v), 255 };
      *mat = MAP_GRASS;
    }
    break;
  case BIOME_FOREST:
    if (steep) { c = ROCK; *mat = MAP_ROCK; }
    else {
      c = (Color){ (unsigned char)(70.0f + 20.0f * v), (unsigned char)(108.0f + 20.0f * v), (unsigned char)(60.0f + 14.0f * v), 255 };
      *mat = MAP_GRASS;
    }
    break;
  case BIOME_JUNGLE:
    if (steep) { c = ROCK; *mat = MAP_ROCK; }
    else {
      c = (Color){ (unsigned char)(40.0f + 22.0f * v), (unsigned char)(112.0f + 26.0f * v), (unsigned char)(48.0f + 16.0f * v), 255 };
      *mat = MAP_JUNGLE;
    }
    break;
  case BIOME_ISLAND:
    if (h < 2.5f) { c = (Color){ 226, 210, 166, 255 }; *mat = MAP_SAND; }
    else if (steep) { c = ROCK; *mat = MAP_ROCK; }
    else { c = (Color){ 112, 168, 80, 255 }; *mat = MAP_GRASS; }
    break;
  case BIOME_WATERFALL:
    c = (Color){ 92, 96, 102, 255 };   // the wet stream bed and the rock behind the fall
    *mat = MAP_ROCK;
    break;
  default:   // the beach and every bed under the water plane
    c = (Color){ 222, 206, 162, 255 };
    *mat = MAP_SAND;
    break;
  }
  int j = (int)(map_hash(salt, salt * 7 + 3) % 19u) - 9;   // +-9 a channel: neighbouring facets differ in tone
  int cc[3] = { c.r + j, c.g + j, c.b + j };
  for (int i = 0; i < 3; i++) cc[i] = cc[i] < 0 ? 0 : cc[i] > 255 ? 255 : cc[i];
  return (Color){ (unsigned char)cc[0], (unsigned char)cc[1], (unsigned char)cc[2], 255 };
}

// Draw one facet with its own material, so the face map and the face-aware filter see a plane.
static void map_facet(Vector3 a, Vector3 b, Vector3 c, Color col, int mat) {
  material_faces(MAP_MATS[mat]);
  tri(a, b, c, col);
}

// The water: the sea, the river and the lake are one plane at sea level; the stream on the forest
// shelf, the fall's sheet and the foam at its foot are three quads of their own.
static void map_water(const MapSpec *m) {
  material_faces(&MAT_WATER);
  // Far past the map's edge, so the horizon is water wherever the sky box starts.
  float e = 1024.0f, y = m->sea_level - 0.02f;   // 2 cm low, so a facet at exactly 0 cannot z-fight
  quad((Vector3){ -e, y, -e }, (Vector3){ -e, y, e }, (Vector3){ e, y, -e }, (Vector3){ e, y, e },
       material_color(&MAT_WATER));
  // The stream lies 0.7 m under the shelf, 0.8 m over its channel's floor.
  float x0 = m->fall_x - 0.5f * m->fall_w, x1 = m->fall_x + 0.5f * m->fall_w, ys = m->cliff_h - 0.7f;
  quad((Vector3){ x0, ys, m->stream_z }, (Vector3){ x0, ys, m->cliff_z }, (Vector3){ x1, ys, m->stream_z },
       (Vector3){ x1, ys, m->cliff_z }, (Color){ 58, 128, 150, 255 });
  // The sheet leaves the lip and lands 5 m out. The cliff under it is the line from the channel's
  // floor at the lip to the pool's bed one cell south, which lies below the sheet all the way.
  material_faces(&MAT_FOAM);
  float zf = m->cliff_z + 5.0f;
  quad((Vector3){ x0, ys, m->cliff_z }, (Vector3){ x0, y, zf }, (Vector3){ x1, ys, m->cliff_z }, (Vector3){ x1, y, zf },
       (Color){ 206, 228, 238, 255 });
  // Foam on the pool, 0.25 m over the water plane so the two do not z-fight from across the lake.
  float yf = m->sea_level + 0.25f;
  quad((Vector3){ x0 - 2.0f, yf, zf - 1.5f }, (Vector3){ x0 - 2.0f, yf, zf + 6.0f }, (Vector3){ x1 + 2.0f, yf, zf - 1.5f },
       (Vector3){ x1 + 2.0f, yf, zf + 6.0f }, (Color){ 226, 240, 244, 255 });
  material_faces(&MAT_MATTE);
}

// One tree, 11 triangles with no collision: a three-sided trunk spike and a canopy. A conifer's
// canopy is two stacked four-sided cones whose skirt nearly reaches the ground; a broadleaf's is a
// four-sided double pyramid on a taller trunk. Open undersides are never seen: the conifer's is at
// knee height and the broadleaf's lower pyramid closes it.
static void map_tree(float x, float y, float z, int broadleaf, uint32_t r) {
  float u0 = (float)(r & 255u) / 255.0f, u1 = (float)((r >> 8) & 255u) / 255.0f, u2 = (float)((r >> 16) & 255u) / 255.0f;
  float hgt = broadleaf ? 9.0f + 7.0f * u0 : 7.0f + 5.0f * u0;
  float rad = broadleaf ? 3.0f + 2.0f * u1 : 1.9f + 0.9f * u1;
  float rot = TAU * u2, cs = cr_cosf(rot), sn = cr_sinf(rot);
  int tone = (int)((r >> 24) & 31u) - 15;
  Vector3 q[4];
  // Trunk: its foot is sunk 0.4 m, so it stays in the ground on a slope.
  float tr = broadleaf ? 0.55f : 0.35f;
  for (int i = 0; i < 3; i++) {
    float a = rot + TAU * (float)i / 3.0f;
    q[i] = (Vector3){ x + tr * cr_cosf(a), y - 0.4f, z + tr * cr_sinf(a) };
  }
  Vector3 top = { x, y + 0.65f * hgt, z };
  material_faces(&MAT_OAK);
  Color bark = { (unsigned char)(96 + tone), (unsigned char)(68 + tone), (unsigned char)(44 + tone / 2), 255 };
  for (int i = 0; i < 3; i++) tri(top, q[(i + 1) % 3], q[i], bark);
  if (broadleaf) {
    material_faces(&MAT_JUNGLE);
    Color leaf = { (unsigned char)(50 + tone), (unsigned char)(134 + tone), (unsigned char)(52 + tone / 2), 255 };
    Color under = { (unsigned char)(34 + tone / 2), (unsigned char)(96 + tone), (unsigned char)(40 + tone / 2), 255 };
    float yr = y + 0.7f * hgt;
    q[0] = (Vector3){ x + rad * cs, yr, z + rad * sn };
    q[1] = (Vector3){ x - rad * sn, yr, z + rad * cs };
    q[2] = (Vector3){ x - rad * cs, yr, z - rad * sn };
    q[3] = (Vector3){ x + rad * sn, yr, z - rad * cs };
    Vector3 up = { x, y + hgt, z }, dn = { x, y + 0.48f * hgt, z };
    for (int i = 0; i < 4; i++) {
      tri(up, q[(i + 1) & 3], q[i], leaf);
      tri(dn, q[i], q[(i + 1) & 3], under);
    }
  } else {
    material_faces(&MAT_PINE);
    for (int tier = 0; tier < 2; tier++) {
      float rr0 = tier ? 0.62f * rad : rad, yb = y + (tier ? 0.48f * hgt : 0.9f), ya = y + (tier ? hgt : 0.7f * hgt);
      int tn = tone + 8 * tier;
      Color leaf = { (unsigned char)(40 + tn), (unsigned char)(84 + tn), (unsigned char)(58 + tn), 255 };
      q[0] = (Vector3){ x + rr0 * cs, yb, z + rr0 * sn };
      q[1] = (Vector3){ x - rr0 * sn, yb, z + rr0 * cs };
      q[2] = (Vector3){ x - rr0 * cs, yb, z - rr0 * sn };
      q[3] = (Vector3){ x + rr0 * sn, yb, z - rr0 * cs };
      Vector3 apex = { x, ya, z };
      for (int i = 0; i < 4; i++) tri(apex, q[(i + 1) & 3], q[i], leaf);
    }
  }
}

// The trees: one candidate per cell of a jittered grid, kept where the region mask says forest,
// jungle or island and the ground is dry and walkable. Positions come from the cell's own hash, so
// the stand is the same on every load and independent of the generator's stream.
static void map_trees(const MapSpec *m) {
  const Terrain *t = gen.terrain;
  int cells = (int)(2.0f * m->half / m->tree_step);
  for (int j = 0; j < cells; j++) {
    for (int i = 0; i < cells; i++) {
      uint32_t r = map_hash(i * 3 + 101, j * 5 + 977);
      float x = -m->half + ((float)i + (float)(r & 1023u) / 1024.0f) * m->tree_step;
      float z = -m->half + ((float)j + (float)((r >> 10) & 1023u) / 1024.0f) * m->tree_step;
      float keep = (float)(r >> 20) / 4096.0f;
      int biome = map_biome_at(t, x, z);
      float fill = biome == BIOME_FOREST ? m->forest_fill : biome == BIOME_JUNGLE ? m->jungle_fill
                 : biome == BIOME_ISLAND ? 0.3f : biome == BIOME_HILLS ? 0.03f : 0.0f;
      if (keep >= fill) continue;
      float ny, y = map_surface(t, x, z, &ny);
      if (y < 2.0f || ny < 0.85f) continue;
      if (!fits(11)) return;
      map_tree(x, y, z, biome == BIOME_JUNGLE || biome == BIOME_ISLAND, map_hash(j + 31, i + 57));
    }
  }
  material_faces(&MAT_MATTE);
}

// The map's ground: the region mask, the heightfield, the water, the trees. Each cell is drawn as the
// two triangles collision.c samples: (a, c, b) over u + v <= 1 and (d, b, c) over the rest, split
// along b-c.
static void map_ground(void) {
  const MapSpec *m = &DEFAULT_MAP;
  Terrain *t = gen.terrain;
  int n = (int)(2.0f * m->half / m->cell + 0.5f);
  if (n < 1) return;
  int bn = (int)(2.0f * m->half + 0.5f);   // one mask texel per metre
  t->h = malloc(sizeof(float) * (size_t)(n + 1) * (size_t)(n + 1));
  t->biome = malloc((size_t)bn * (size_t)bn);
  if (!t->h || !t->biome) {
    free(t->h);
    free(t->biome);
    *t = (Terrain){ 0 };
    return;
  }
  t->n = n;
  t->bn = bn;
  t->x0 = t->z0 = -m->half;
  t->cell = m->cell;
  for (int iz = 0; iz <= n; iz++)
    for (int ix = 0; ix <= n; ix++)
      t->h[iz * (n + 1) + ix] = map_site(m, t->x0 + (float)ix * m->cell, t->z0 + (float)iz * m->cell, 0);
  float texel = 2.0f * m->half / (float)bn;
  for (int j = 0; j < bn; j++)
    for (int i = 0; i < bn; i++) {
      int b = BIOME_SEA;
      map_site(m, t->x0 + ((float)i + 0.5f) * texel, t->z0 + ((float)j + 0.5f) * texel, &b);
      t->biome[j * bn + i] = (unsigned char)b;
    }
  for (int iz = 0; iz < n && !gen.full; iz++) {
    for (int ix = 0; ix < n; ix++) {
      if (gen.n + 2 > gen.cap) { gen.full = 1; break; }
      float x0 = t->x0 + (float)ix * m->cell, x1 = x0 + m->cell;
      float z0 = t->z0 + (float)iz * m->cell, z1 = z0 + m->cell;
      const float *row = t->h + iz * (n + 1) + ix;
      float h00 = row[0], h10 = row[1], h01 = row[n + 1], h11 = row[n + 2];
      Vector3 a = { x0, h00, z0 }, b = { x1, h10, z0 }, c = { x0, h01, z1 }, d = { x1, h11, z1 };
      // Each facet's own plane normal, for the slope test, and the mask under its centroid.
      float ny0 = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(c, a), Vector3Subtract(b, a))).y;
      float ny1 = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, d), Vector3Subtract(c, d))).y;
      float xa = x0 + 0.33f * m->cell, za = z0 + 0.33f * m->cell, xd = x1 - 0.33f * m->cell, zd = z1 - 0.33f * m->cell;
      int salt = iz * (n + 1) + ix, mat0, mat1;
      Color c0 = map_facet_color(m, map_biome_at(t, xa, za), xa, za, (h00 + h10 + h01) / 3.0f, ny0, salt, &mat0);
      Color c1 = map_facet_color(m, map_biome_at(t, xd, zd), xd, zd, (h11 + h10 + h01) / 3.0f, ny1, salt + 1, &mat1);
      map_facet(a, c, b, c0, mat0);
      map_facet(d, b, c, c1, mat1);
    }
  }
  map_water(m);
  map_trees(m);
  material_faces(&MAT_MATTE);
}

// Ground grid: the only ground, emitted before every other face.
static void ground(const SceneSpec *sp) {
  if (sp->layout == SCENE_VERTICAL) { vertical_ground(); return; }
  if (sp->layout == SCENE_MAP) { map_ground(); return; }
  float pitch = sp->block_size + sp->street_width;
  float ex = 0.5f * (float)sp->blocks_x * pitch + 40.0f;
  float ez = 0.5f * (float)sp->blocks_z * pitch + 40.0f;
  float cell = sp->ground_cell;
  // The agora's stem street is centred on x = 0, so its cells shift half a cell in x to put the
  // street's kerbs on cell edges; its cross street already sits on z cell edges.
  float ox = sp->layout == SCENE_AGORA ? 0.5f * cell : 0.0f;
  int i0 = (int)floorf((-ex - ox) / cell), i1 = (int)ceilf((ex - ox) / cell);
  int k0 = (int)floorf(-ez / cell), k1 = (int)ceilf(ez / cell);
  // The street is wet, so every ground cell carries a water film. It is the largest glossy surface
  // in frame, which is what makes the M toggle read at the spawn view.
  material_faces(&MAT_WET_STONE);
  for (int i = i0; i < i1; i++) {
    for (int k = k0; k < k1; k++) {
      float x0 = (float)i * cell + ox, x1 = x0 + cell;
      float z0 = (float)k * cell, z1 = z0 + cell;
      Color base = ((i + k) & 1) ? STONE : (Color){ 182, 176, 160, 255 };
      if (sp->layout == SCENE_AGORA) {
        (void)jit(base, 10);
        quad((Vector3){ x0, 0, z0 }, (Vector3){ x0, 0, z1 }, (Vector3){ x1, 0, z0 }, (Vector3){ x1, 0, z1 },
             agora_ground(0.5f * (x0 + x1), 0.5f * (z0 + z1)));
        continue;
      }
      quad((Vector3){ x0, 0, z0 }, (Vector3){ x0, 0, z1 }, (Vector3){ x1, 0, z0 }, (Vector3){ x1, 0, z1 }, jit(base, 10));
    }
  }
  material_faces(&MAT_MATTE);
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
    material_faces(&MAT_WINDOW);
    if (face == 0) { float zz = z + ud; quad((Vector3){ x0, wy, zz }, (Vector3){ x1, wy, zz }, (Vector3){ x0, wy + wh, zz }, (Vector3){ x1, wy + wh, zz }, wc);
      window_light((Vector3){ x, wyc, zz }, (Vector3){ 0.0f, 0.0f, 1.0f }, area, wc); }
    if (face == 1) { float zz = z - ud; quad((Vector3){ x0, wy, zz }, (Vector3){ x0, wy + wh, zz }, (Vector3){ x1, wy, zz }, (Vector3){ x1, wy + wh, zz }, wc);
      window_light((Vector3){ x, wyc, zz }, (Vector3){ 0.0f, 0.0f, -1.0f }, area, wc); }
    if (face == 2) { float xx = x + uw; quad((Vector3){ xx, wy, z0 }, (Vector3){ xx, wy + wh, z0 }, (Vector3){ xx, wy, z1 }, (Vector3){ xx, wy + wh, z1 }, wc);
      window_light((Vector3){ xx, wyc, z }, (Vector3){ 1.0f, 0.0f, 0.0f }, area, wc); }
    if (face == 3) { float xx = x - uw; quad((Vector3){ xx, wy, z0 }, (Vector3){ xx, wy, z1 }, (Vector3){ xx, wy + wh, z0 }, (Vector3){ xx, wy + wh, z1 }, wc);
      window_light((Vector3){ xx, wyc, z }, (Vector3){ -1.0f, 0.0f, 0.0f }, area, wc); }
    material_faces(&MAT_MATTE);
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

static void bench(float x, float z, int along_x, int face, const SurfaceMaterial *m) {
  if (!fits(48)) return;
  material_faces(m);
  Color c = jit(material_color(m), 14);
  float lx = along_x ? 1.8f : 0.5f, lz = along_x ? 0.5f : 1.8f;
  box((Vector3){ x, 0.45f, z }, (Vector3){ lx, 0.12f, lz }, c);
  box((Vector3){ x + (along_x ? 0.0f : -0.24f * (float)face), 0.78f, z + (along_x ? -0.24f * (float)face : 0.0f) },
      (Vector3){ along_x ? 1.8f : 0.10f, 0.55f, along_x ? 0.10f : 1.8f }, c);
  float ax = along_x ? 0.72f : 0.0f, az = along_x ? 0.0f : 0.72f;
  box((Vector3){ x - ax, 0.20f, z - az }, (Vector3){ along_x ? 0.12f : 0.45f, 0.40f, along_x ? 0.45f : 0.12f }, c);
  box((Vector3){ x + ax, 0.20f, z + az }, (Vector3){ along_x ? 0.12f : 0.45f, 0.40f, along_x ? 0.45f : 0.12f }, c);
  material_faces(&MAT_MATTE);
}

static void fountain(void) {
  if (!fits(128)) return;
  float z = -14.0f;
  cylinder(8, (Vector3){ 0, 0, z }, 2.6f, 0.75f, jit(STONE, 6));
  material_faces(&MAT_WATER);
  cylinder(8, (Vector3){ 0, 0.62f, z }, 2.15f, 0.16f, material_color(&MAT_WATER));
  material_faces(&MAT_MATTE);
  cylinder(8, (Vector3){ 0, 0.78f, z }, 0.45f, 1.5f, jit(STONE, 4));
  // The top dish is the brushed-metal demo, at eye height in the spawn view.
  material_faces(&MAT_BRUSHED_STEEL);
  cylinder(8, (Vector3){ 0, 2.13f, z }, 0.8f, 0.22f, material_color(&MAT_BRUSHED_STEEL));
  material_faces(&MAT_MATTE);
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
  material_faces(&MAT_BRUSHED_STEEL);
  Color steel = material_color(&MAT_BRUSHED_STEEL);
  cylinder(6, (Vector3){ x, 0, z }, 0.08f, 4.0f, steel);
  box((Vector3){ x + 0.34f, 3.98f, z }, (Vector3){ 0.66f, 0.10f, 0.10f }, steel);
  // The head is the emitter: the face glows and the same point lights the street below it. The
  // light sits just under the head, in the open, because a point inside the closed head box is
  // behind its own bottom face and would never reach anything.
  Vector3 head = { x + 0.62f, 3.80f, z };
  material_faces(&MAT_LAMP_HEAD);
  box(head, (Vector3){ 0.26f, 0.34f, 0.26f }, WARM);
  material_faces(&MAT_MATTE);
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
  material_faces(&MAT_PAINTED_METAL);
  cylinder(8, (Vector3){ x, 0, z }, r, h, jit(c, 6));
  material_faces(&MAT_MATTE);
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
  material_faces(&MAT_PAINTED_METAL);
  box((Vector3){ x, 0.55f, z }, (Vector3){ lx, 0.50f, lz }, body);
  box((Vector3){ x, 1.02f, z }, (Vector3){ lx * 0.82f, 0.50f, lz * 0.44f }, jit(body, 8));
  material_faces(&MAT_MATTE);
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

// Movement course (scene 2). Collision is the drawn triangles, so the slope quad IS the ramp:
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
  // Material demo in front of the spawn, left of the view model so neither is hidden: a 1 m block
  // of oak beside a 1 m cube of brushed steel.
  material_faces(&MAT_OAK);
  box((Vector3){ -3.2f, 0.5f, -6.0f }, (Vector3){ 1.0f, 1.0f, 1.0f }, material_color(&MAT_OAK));
  material_faces(&MAT_BRUSHED_STEEL);
  box((Vector3){ -1.4f, 0.5f, -6.0f }, (Vector3){ 1.0f, 1.0f, 1.0f }, material_color(&MAT_BRUSHED_STEEL));
  material_faces(&MAT_MATTE);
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

// ---- Scene 3: the jade agora ----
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
  material_faces(&MAT_JADE);
  cylinder(8, (Vector3){ x, y + h, z }, 0.44f * w, 0.4f * hs, jit(JADE_PALE, 4));
  material_faces(&MAT_MATTE);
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
  material_faces(&MAT_JADE);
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
  material_faces(&MAT_MATTE);
}

// Square ding (方鼎) on a stone plinth, the fire in its mouth one of the scene's lights.
static void ding_plinth(float x, float z) {
  if (!fits(100)) return;
  float ph = 1.2f;
  block(x - 0.8f, x + 0.8f, 0.0f, ph, z - 0.8f, z + 0.8f, jit(GRAVEL, 6), 1);
  material_faces(&MAT_BRONZE);
  Color bc = jit(BRONZE, 8);
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sz = -1; sz <= 1; sz += 2)
      block(x + 0.32f * (float)sx - 0.06f, x + 0.32f * (float)sx + 0.06f, ph, ph + 0.35f,
            z + 0.32f * (float)sz - 0.06f, z + 0.32f * (float)sz + 0.06f, bc, 0);
  block(x - 0.45f, x + 0.45f, ph + 0.35f, ph + 0.95f, z - 0.45f, z + 0.45f, bc, 0);
  block(x - 0.32f, x - 0.22f, ph + 0.95f, ph + 1.25f, z - 0.12f, z + 0.12f, bc, 0);
  block(x + 0.22f, x + 0.32f, ph + 0.95f, ph + 1.25f, z - 0.12f, z + 0.12f, bc, 0);
  material_faces(&MAT_MATTE);
  float y = ph + 0.96f;
  material_faces(&MAT_EMITTER);
  quad((Vector3){ x - 0.36f, y, z - 0.36f }, (Vector3){ x - 0.36f, y, z + 0.36f },
       (Vector3){ x + 0.36f, y, z - 0.36f }, (Vector3){ x + 0.36f, y, z + 0.36f }, WARM);
  material_faces(&MAT_MATTE);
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
  block(x0 - ex, x1 + ex, y0 + ph, y0 + a->stoa_h, z0 - ez, z1 + ez, flat_keep_jit(DEFAULT_AGORA.ground_roof, EARTH, 6), 1);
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
  material_faces(&MAT_JADE);
  ring_h(cx, cz, a->ring_in, a->ring_out, a->ring_y - 0.5f, a->ring_y, 32, 0.0f, TAU, jit(JADE_PALE, 4));
  material_faces(&MAT_BRONZE);
  float rm = 0.5f * (a->ring_in + a->ring_out);
  for (int i = 0; i < 8; i++) {
    float t = TAU * ((float)i + 0.5f) / 8.0f;
    cylinder(6, (Vector3){ cx + rm * cr_cosf(t), 0.0f, cz + rm * cr_sinf(t) }, 0.3f, a->ring_y - 0.5f, jit(PATINA, 6));
  }
  material_faces(&MAT_MATTE);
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
    Color c = flat_keep_jit(a->ground_terrace, k == 2 ? GRAVEL : EARTH, 6);
    float top = th * (float)(k + 1) - (k == 2 ? 0.8f : 0.0f);
    block(-hw + ix, hw - ix, th * (float)k, top, z1 + iz, z0 - iz, c, k < 2);
    // Axial ramp up from the tier below onto this tier's front, except the lowest, whose ramp
    // runs off the cross street.
    if (k > 0)
      ramp_dir(0.0f, z0 - iz + 0.5f * a->tier_inset_z, th * (float)k, 0.0f, -1.0f, 8.0f, a->tier_inset_z, th, flat_keep_jit(a->ground_terrace, EARTH, 8));
  }
  // M1001's ramps onto the lowest tier: S 30.7, N 19.5, E 14.2, W 11 m, south widest. The south
  // one is the stem's axis, carried up the terrace.
  Color rc = flat_keep_jit(a->ground_terrace, EARTH, 8);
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
          0.5f * len, 0.5f * a->dam_top, 0.0f, h, flat_keep_jit(DEFAULT_AGORA.ground_dam, EARTH, 6));
}

// Bi stack: discs piled smallest on top, as bi lay at the feet in the Fanshan tombs; a round
// stepped platform (the Agora's Tholos, the Forum's Vesta).
static void bi_stack(float x, float z, int n, float r0, float dr, float step) {
  material_faces(&MAT_JADE);
  for (int i = 0; i < n && !gen.full; i++) {
    float r = r0 - dr * (float)i;
    ring_h(x, z, 0.0f, r, step * (float)i, step * (float)(i + 1), 16, 0.0f, TAU, jit((i & 1) ? JADE : JADE_PALE, 5));
  }
  material_faces(&MAT_MATTE);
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
  material_faces(&MAT_BRONZE);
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
      material_faces(&MAT_EMITTER);
      block(tx - 0.25f, tx + 0.25f, y + 2.2f, y + 2.7f, tz - 0.25f, tz + 0.25f, WARM, 0);
      material_faces(&MAT_MATTE);
      Vector3 tint = light_tint(WARM);
      float k = gen.light->lamp_intensity * 0.6f;
      light_add((Vector3){ tx, y + 3.1f, tz }, (Vector3){ tint.x * k, tint.y * k, tint.z * k });
      gen.lg->lamps++;
      material_faces(&MAT_BRONZE);
    }
  }
  material_faces(&MAT_MATTE);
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
  float hx = 48.0f, hz = 25.0f, w = a->stoa_w;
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
  float hx = 52.0f, hz = 20.0f, bd = 16.0f;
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
  material_faces(&MAT_JADE);
  for (int s = -1; s <= 1; s += 2)
    bi_standing((float)s * (a->cross_half - 24.0f), 0.6f * bri, cross_c, 1.0f, 0.0f, bri, bro, 1.5f, 32, jit(JADE_PALE, 4));
  material_faces(&MAT_MATTE);
  for (int s = -1; s <= 1; s += 2)
    frustum((float)s * (a->cross_half + 16.0f), cross_c, 1.0f, 0.0f, 12.0f, 12.0f, 5.0f, 5.0f, 0.0f, 4.0f, jit(EARTH, 6));
  // North of the cross street: the terrace on the stem's axis.
  terrace(cross_c - sw - a->ramp_s);
  // East of the stem: the walled cong court, the compact core.
  cong_court(agora_court_x(), AGORA_COURT_Z);
  // West of the stem: the open field, crossed by the diagonal dam, three bi stacks, and a stoa
  // closing its west edge.
  dam(-156.0f, -96.0f, -40.0f, 92.0f);
  bi_stack(-100.0f, 40.0f, 4, 10.0f, 2.0f, 1.0f);
  bi_stack(-150.0f, 0.0f, 3, 8.0f, 2.5f, 1.0f);
  bi_stack(-70.0f, -64.0f, 5, 12.0f, 2.2f, 0.8f);
  stoa(-182.0f, -174.0f, -96.0f, 96.0f, 0, 0.0f);
  ramp_dir(-178.0f, 97.0f + 0.5f * rl, 0.0f, 0.0f, -1.0f, a->stoa_w - 1.0f, rl, a->stoa_h, jit(EARTH, 8));
  // South-east: the Sanxingdui district on the diagonal grid.
  sanxingdui();
  // North-east and north-west of the terrace: the courtyard compound and the forum.
  courtyard(134.0f, -200.0f);
  forum(-128.0f, -196.0f);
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

// ---- Scene 4: the vertical court ----
// 64 x 64 m, four levels: the ground, then tiers at 1, 2 and 3 x tier_h. Plan (x east, z south; metres; the
// west half is this plan turned 180 degrees about the spawn):
//   street        x -3..3, z -32..32 at the ground, closed by the perimeter wall at both ends
//   court         x -12..12, z -12..12: the ricochet court, 9.6 m tower walls east and west, a pillar in each corner
//   tier 1 (3.2)  east: shops x 3..14, z 12..32 (a mantle from the street); a ramp up from the court's north-east
//                 corner (x 3..12, z -12..-21) to a platform at z -21..-32
//   tier 2 (6.4)  east: halls x 14..24 (south) and x 12..24 (north); bridges cross the street at z +-26
//   tier 3 (9.6)  east: the tower x 12..32, z -12..12, and the rooftop lane x 24..32 along the wall, in three
//                 pieces with a 6 m jump gap either side of the tower; ramps up from the halls to the tower roof
//   perimeter     a 4 m wall 14.4 m high round the footprint
// Every piece is a disjoint box or wedge: they touch but never overlap, so no two faces share a plane in view.

// The plan mirrored through the spawn when sg < 0.
static void vblk(int sg, float x0, float x1, float y0, float y1, float z0, float z1, Color col, int mantle) {
  float ax = (float)sg * x0, bx = (float)sg * x1, az = (float)sg * z0, bz = (float)sg * z1;
  block(fminf(ax, bx), fmaxf(ax, bx), y0, y1, fminf(az, bz), fmaxf(az, bz), col, mantle);
}

// One glowing block of the vertical court: drawn, never collided, and one light of the lamp grid just
// off the face that points along (dx, dy, dz). (x, y, z) is the block's centre.
static void vlight(float x, float y, float z, float dx, float dy, float dz, float intensity, Color col) {
  const VerticalSpec *v = &DEFAULT_VERTICAL;
  if (!fits(12)) return;
  int keep = gen.collide;
  gen.collide = 0;
  material_faces(&MAT_EMITTER);
  box((Vector3){ x, y, z }, (Vector3){ v->light_w, v->light_h, v->light_w }, col);
  material_faces(&MAT_MATTE);
  gen.collide = keep;
  float off = 0.5f * (dy != 0.0f ? v->light_h : v->light_w) + v->light_clear;
  Vector3 tint = light_tint(col);
  light_add((Vector3){ x + dx * off, y + dy * off, z + dz * off },
            (Vector3){ tint.x * intensity, tint.y * intensity, tint.z * intensity });
  gen.lg->lamps++;
}

static void vertical(void) {
  const VerticalSpec *v = &DEFAULT_VERTICAL;
  float H = v->half, T = v->tier_h, sh = v->street_half, ch = v->court_half, so = v->shop_out, si = v->spine_in;
  float L1 = T, L2 = 2.0f * T, L3 = 3.0f * T;
  float len = T / cr_tanf(v->ramp_deg * (TAU / 360.0f));
  for (int sg = 1; sg >= -1; sg -= 2) {
    // South: shops on the street, a hall behind them, then the rooftop lane in two pieces round a gap.
    vblk(sg, sh, so, 0.0f, L1, ch, H, v->col_low, 1);
    vblk(sg, so, si, 0.0f, L2, ch, H, v->col_mid, 1);
    vblk(sg, si, H, 0.0f, L2, ch, ch + v->gap, v->col_mid, 1);
    vblk(sg, si, H, 0.0f, L3, ch + v->gap, H, v->col_high, 1);
    ramp_dir((float)sg * 0.5f * (so + si), (float)sg * (ch + 0.5f * len), L2, 0.0f, (float)sg * -1.0f, si - so - 4.0f, len, T, v->col_low);
    // The tower is the court's east wall and a 20 x 24 m roof.
    vblk(sg, ch, H, 0.0f, L3, -ch, ch, v->col_high, 1);
    // North: a ramp out of the court's corner onto a platform, a hall, and the rooftop lane.
    ramp_dir((float)sg * 0.5f * (sh + ch), (float)sg * -(ch + 0.5f * len), 0.0f, 0.0f, (float)sg * -1.0f, ch - sh, len, T, v->col_low);
    vblk(sg, sh, ch, 0.0f, L1, -H, -(ch + len), v->col_low, 1);
    vblk(sg, ch, si, 0.0f, L2, -H, -ch, v->col_mid, 1);
    vblk(sg, si, H, 0.0f, L2, -(ch + v->gap), -ch, v->col_mid, 1);
    vblk(sg, si, H, 0.0f, L3, -H, -(ch + v->gap), v->col_high, 1);
    // A bridge across the street between this half's hall and the other half's.
    vblk(sg, -ch, so, L2 - v->bridge_t, L2, v->bridge_z - 0.5f * v->bridge_w, v->bridge_z + 0.5f * v->bridge_w, v->col_bridge, 0);
    // A court pillar in each of this half's corners.
    for (int k = -1; k <= 1; k += 2)
      vblk(sg, v->pillar_at - 0.5f * v->pillar_w, v->pillar_at + 0.5f * v->pillar_w, 0.0f, L2,
           (float)k * v->pillar_at - 0.5f * v->pillar_w, (float)k * v->pillar_at + 0.5f * v->pillar_w, v->col_pillar, 0);
  }
  // The perimeter wall, the corners owned by the north and south sides.
  float wo = H + v->wall_t;
  block(-wo, wo, 0.0f, v->wall_h, -wo, -H, v->col_wall, 0);
  block(-wo, wo, 0.0f, v->wall_h, H, wo, v->col_wall, 0);
  block(H, wo, 0.0f, v->wall_h, -H, H, v->col_wall, 0);
  block(-wo, -H, 0.0f, v->wall_h, -H, H, v->col_wall, 0);
  // Lights. Pillar tops: one block on each of the four pillars, lighting down over the court.
  float lh = 0.5f * v->light_h;
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sz = -1; sz <= 1; sz += 2)
      vlight((float)sx * v->pillar_at, L2 + lh, (float)sz * v->pillar_at, 0.0f, 1.0f, 0.0f, v->pillar_light, v->light_warm);
  // Under the bridges: one block hung under each deck's underside, centred on the street, lighting down.
  for (int sz = -1; sz <= 1; sz += 2)
    vlight(0.0f, L2 - v->bridge_t - lh, (float)sz * v->bridge_z, 0.0f, -1.0f, 0.0f, v->bridge_light, v->light_warm);
  // Roof-lane gap edges: two blocks on each roof lip, one near each lane edge, on both lanes.
  for (int sx = -1; sx <= 1; sx += 2)
    for (int sz = -1; sz <= 1; sz += 2)
      for (int side = 0; side < 2; side++) {
        // side 0: the lip on the tower side of the gap; side 1: the lip on the lane piece's side.
        float z = (float)sz * (side ? ch + v->gap + v->lane_from_gap : ch - v->lane_from_gap);
        for (int e = 0; e < 2; e++) {
          float x = (float)sx * (e ? H - v->lane_inset : si + v->lane_inset);
          vlight(x, L3 + lh, z, 0.0f, 1.0f, 0.0f, v->lane_light, v->light_lane);
        }
      }
}

void generate_world(Scene *s) {
  const SceneSpec *sp = &s->spec;
  if (!s->world.tris) s->world.tris = malloc(sizeof(Tri) * MAX_TRIANGLES);
  if (!s->world.face_mat) s->world.face_mat = malloc(sizeof(FaceMaterial) * MAX_TRIANGLES);
  gen.tris = s->world.tris;
  gen.face_mat = s->world.face_mat;
  gen.terrain = &s->world.terrain;
  free(s->world.terrain.h);
  free(s->world.terrain.biome);
  s->world.terrain = (Terrain){ 0 };
  material_faces(&MAT_MATTE);
  gen.n = 0;
  gen.cap = sp->triangle_budget;
  if (gen.cap > MAX_TRIANGLES) gen.cap = MAX_TRIANGLES;
  if (gen.cap < 0) gen.cap = 0;
  gen.bs = &s->buildings;
  gen.lg = &s->gpu.light_grid;
  gen.light = &s->light;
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
  if (!gen.tris || !gen.face_mat) return;

  ground(sp);

  if (sp->layout != SCENE_TOWN) {
    if (sp->layout == SCENE_MOVEMENT) movement_course();
    else if (sp->layout == SCENE_AGORA) agora();
    else if (sp->layout == SCENE_VERTICAL) vertical();
    // SCENE_MAP is the heightfield, its water and its trees: ground() has built all of it.
    s->world.tri_count = gen.n;
    s->world.face_count = gen.faces;
    s->world.solids = gen.solids;
    s->world.solid_count = gen.nsolids;
    s->world.solid_cap = gen.cap_solids;
    return;
  }

  // Plaza first, then the fixed block walk, then the fixed decor pieces.
  fountain();
  // The four benches are the material demo at the spawn view: bare oak facing varnished walnut.
  bench(4.2f, -14.0f, 0, -1, &MAT_OAK);
  bench(-4.2f, -14.0f, 0, 1, &MAT_OAK);
  bench(0.0f, -18.3f, 1, 1, &MAT_VARNISHED_WOOD);
  bench(0.0f, -10.8f, 1, -1, &MAT_VARNISHED_WOOD);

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
}
