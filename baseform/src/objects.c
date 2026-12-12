// objects.c
// Work list item 10: moving objects. Each car is its own object-space mesh with its own small BVH;
// every frame a top-level BVH is built over the instance boxes, uploaded with the instance
// transforms, and the tracer walks the two levels (world tree for the static town, then the
// instance tree and the car's tree with the ray taken into object space). The cars also drive the
// motion-vector pass: a second raster of the same meshes with the previous transform, depth-tested
// against the frame that was just drawn, so TAA and SVGF reproject a moving pixel through the
// transform that actually moved it instead of smearing its history behind it.
#include "game.h"
#include <emscripten.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// Object-space BVH. The cars are a few dozen triangles each, so a median split on the longest
// centroid axis is enough: a full SAH costs more CPU than it saves in rays at this size, and the
// whole tree is rebuilt only when the scene changes (the geometry never does).
typedef struct CarPrim {
  Vector3 lo, hi, c;
} CarPrim;

static Vector3 vmin(Vector3 a, Vector3 b) { return (Vector3){ fminf(a.x, b.x), fminf(a.y, b.y), fminf(a.z, b.z) }; }
static Vector3 vmax(Vector3 a, Vector3 b) { return (Vector3){ fmaxf(a.x, b.x), fmaxf(a.y, b.y), fmaxf(a.z, b.z) }; }
static float vax(Vector3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }

static void car_node(Bvh *b, const CarPrim *p, int ni, int first, int count, int depth) {
  BvhNode *nd = &b->nodes[ni];
  Vector3 lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
  Vector3 clo = lo, chi = hi;
  for (int i = first; i < first + count; i++) {
    const CarPrim *q = &p[b->order[i]];
    lo = vmin(lo, q->lo); hi = vmax(hi, q->hi);
    clo = vmin(clo, q->c); chi = vmax(chi, q->c);
  }
  nd->lo = lo; nd->hi = hi;
  nd->left_or_first = (float)first; nd->count = (float)count;
  if (depth > b->depth) b->depth = depth;
  if (count <= 2 || depth >= 16) return;
  // Longest centroid axis, then a median split. Insertion sort: the slices are two or three
  // dozen entries, so it beats a libc qsort call at every node.
  Vector3 ext = { chi.x - clo.x, chi.y - clo.y, chi.z - clo.z };
  int ax = ext.x >= ext.y ? (ext.x >= ext.z ? 0 : 2) : (ext.y >= ext.z ? 1 : 2);
  for (int i = first + 1; i < first + count; i++) {
    int t = b->order[i], j = i - 1;
    float k = vax(p[t].c, ax);
    while (j >= first && vax(p[b->order[j]].c, ax) > k) { b->order[j + 1] = b->order[j]; j--; }
    b->order[j + 1] = t;
  }
  int mid = count / 2;
  int left = b->node_count;
  b->node_count += 2;
  nd->left_or_first = (float)left; nd->count = 0;
  car_node(b, p, left, first, mid, depth + 1);
  car_node(b, p, left + 1, first + mid, count - mid, depth + 1);
}

static void car_build(Bvh *b, const Tri *tris, int n) {
  if (b->nodes) free(b->nodes);
  if (b->order) free(b->order);
  b->nodes = calloc((size_t)2 * (size_t)(n > 0 ? n : 1), sizeof(BvhNode));
  b->order = malloc(sizeof(int) * (size_t)(n > 0 ? n : 1));
  b->node_count = 1;
  b->depth = 0;
  b->build_ms = 0.0f;
  if (!b->nodes || !b->order || n <= 0) { b->node_count = 0; return; }
  CarPrim *p = malloc(sizeof(CarPrim) * (size_t)n);
  if (!p) { b->node_count = 0; return; }
  double t0 = emscripten_get_now();
  for (int i = 0; i < n; i++) {
    const Tri *t = &tris[i];
    p[i].lo = vmin(vmin(t->a, t->b), t->c);
    p[i].hi = vmax(vmax(t->a, t->b), t->c);
    p[i].c = (Vector3){ (t->a.x + t->b.x + t->c.x) / 3.0f,
                        (t->a.y + t->b.y + t->c.y) / 3.0f,
                        (t->a.z + t->b.z + t->c.z) / 3.0f };
    b->order[i] = i;
  }
  car_node(b, p, 0, 0, n, 0);
  b->build_ms = (float)(emscripten_get_now() - t0);
  free(p);
}

// ---------------------------------------------------------------------------------------------
// Transform helpers. The car transform is a yaw and a translation only, so its inverse is the
// transposed rotation with the translation folded in, and a ray direction keeps its length: the
// object-space t is the world-space t.

static Matrix car_matrix(Vector3 pos, float yaw) {
  float c = cosf(yaw), s = sinf(yaw);
  // Column-major, matching raylib: p_world = R * p + pos, with R_y mapping +z to (s, 0, c).
  // raymath declares the struct row-wise (m0, m4, m8, m12), so an aggregate initialiser would
  // scramble the columns; the fields are named here.
  Matrix m = { 0 };
  m.m0 = c;  m.m2 = -s;
  m.m5 = 1.0f;
  m.m8 = s;  m.m10 = c;
  m.m12 = pos.x; m.m13 = pos.y; m.m14 = pos.z;
  m.m15 = 1.0f;
  return m;
}

// World-to-object rows: p_obj = R^T (p_world - pos).
static void car_inverse_rows(Matrix xf, float rows[4][4]) {
  rows[0][0] = xf.m0; rows[0][1] = xf.m1; rows[0][2] = xf.m2; rows[0][3] = 0.0f;
  rows[1][0] = 0.0f;  rows[1][1] = 1.0f; rows[1][2] = 0.0f;  rows[1][3] = 0.0f;
  rows[2][0] = xf.m8; rows[2][1] = xf.m9; rows[2][2] = xf.m10; rows[2][3] = 0.0f;
  rows[3][0] = 0.0f;  rows[3][1] = 0.0f; rows[3][2] = 0.0f;  rows[3][3] = 1.0f;
  Vector3 t = { xf.m12, xf.m13, xf.m14 };
  rows[0][3] = -(rows[0][0] * t.x + rows[0][1] * t.y + rows[0][2] * t.z);
  rows[2][3] = -(rows[2][0] * t.x + rows[2][1] * t.y + rows[2][2] * t.z);
}

static void car_world_box(const Car *c, Vector3 *lo, Vector3 *hi) {
  Vector3 a = { 1e30f, 1e30f, 1e30f }, b = { -1e30f, -1e30f, -1e30f };
  for (int i = 0; i < 8; i++) {
    Vector3 o = { (i & 1) ? c->local_hi.x : c->local_lo.x,
                  (i & 2) ? c->local_hi.y : c->local_lo.y,
                  (i & 4) ? c->local_hi.z : c->local_lo.z };
    Vector3 p = { c->xf.m0 * o.x + c->xf.m4 * o.y + c->xf.m8 * o.z + c->xf.m12,
                  c->xf.m1 * o.x + c->xf.m5 * o.y + c->xf.m9 * o.z + c->xf.m13,
                  c->xf.m2 * o.x + c->xf.m6 * o.y + c->xf.m10 * o.z + c->xf.m14 };
    a = vmin(a, p); b = vmax(b, p);
  }
  *lo = a; *hi = b;
}

// ---------------------------------------------------------------------------------------------
// Per-frame top-level BVH: a median split over the instance box centres, every leaf one instance.
static Vector3 tlas_lo[MAX_CARS], tlas_hi[MAX_CARS], tlas_c[MAX_CARS];

static void tlas_node(Cars *cs, int ni, int *idx, int first, int count, int depth) {
  BvhNode *nd = &cs->tlas[ni];
  Vector3 lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
  Vector3 clo = lo, chi = hi;
  for (int i = first; i < first + count; i++) {
    int k = idx[i];
    lo = vmin(lo, tlas_lo[k]); hi = vmax(hi, tlas_hi[k]);
    clo = vmin(clo, tlas_c[k]); chi = vmax(chi, tlas_c[k]);
  }
  nd->lo = lo; nd->hi = hi;
  if (count <= 1 || depth >= 8) {
    nd->left_or_first = (float)idx[first]; nd->count = 1.0f;
    return;
  }
  Vector3 ext = { chi.x - clo.x, chi.y - clo.y, chi.z - clo.z };
  int ax = ext.x >= ext.y ? (ext.x >= ext.z ? 0 : 2) : (ext.y >= ext.z ? 1 : 2);
  for (int i = first + 1; i < first + count; i++) {
    int t = idx[i], j = i - 1;
    float k = vax(tlas_c[t], ax);
    while (j >= first && vax(tlas_c[idx[j]], ax) > k) { idx[j + 1] = idx[j]; j--; }
    idx[j + 1] = t;
  }
  int mid = count / 2;
  int left = cs->tlas_nodes;
  cs->tlas_nodes += 2;
  nd->left_or_first = (float)left; nd->count = 0.0f;
  tlas_node(cs, left, idx, first, mid, depth + 1);
  tlas_node(cs, left + 1, idx, first + mid, count - mid, depth + 1);
}

static int tlas_build(Cars *cs) {
  int idx[MAX_CARS];
  for (int i = 0; i < cs->count; i++) {
    tlas_lo[i] = cs->items[i].lo;
    tlas_hi[i] = cs->items[i].hi;
    tlas_c[i] = (Vector3){ (tlas_lo[i].x + tlas_hi[i].x) * 0.5f,
                           (tlas_lo[i].y + tlas_hi[i].y) * 0.5f,
                           (tlas_lo[i].z + tlas_hi[i].z) * 0.5f };
    idx[i] = i;
  }
  cs->tlas_nodes = 1;
  if (cs->count <= 0) return 1;
  tlas_node(cs, 0, idx, 0, cs->count, 0);
  return cs->tlas_nodes;
}

// ---------------------------------------------------------------------------------------------
// GPU data

static Texture2D data_tex(int w, int h) {
  Texture2D t = (Texture2D){ rlLoadTexture(NULL, w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1), w, h, 1,
                             PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
  rlTextureParameters(t.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(t.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(t.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(t.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  return t;
}

static void unload_cars_gpu(Cars *cs) {
  if (cs->geo.id) rlUnloadTexture(cs->geo.id);
  if (cs->dyn.id) rlUnloadTexture(cs->dyn.id);
  cs->geo = (Texture2D){ 0 };
  cs->dyn = (Texture2D){ 0 };
  cs->geo_ready = 0;
}

// Rasterise one car's triangles into a raylib model, object space. The material's shader is
// chosen per pass at draw time, so the model is only geometry here.
static void build_car_mesh(Car *c) {
  if (c->mesh.meshes) { UnloadModel(c->mesh); c->mesh = (Model){ 0 }; }
  int n = c->tri_count;
  if (n <= 0) return;
  Mesh m = { 0 };
  m.vertexCount = 3 * n;
  m.triangleCount = n;
  m.vertices = malloc(sizeof(Vector3) * 3 * (size_t)n);
  m.colors = malloc(sizeof(Color) * 3 * (size_t)n);
  m.indices = malloc(sizeof(unsigned short) * 3 * (size_t)n);
  if (!m.vertices || !m.colors || !m.indices) return;
  Vector3 *v = (Vector3 *)m.vertices;
  Color *col = (Color *)m.colors;
  for (int k = 0; k < n; k++) {
    const Tri *t = &c->tris[k];
    v[3 * k + 0] = t->a; v[3 * k + 1] = t->b; v[3 * k + 2] = t->c;
    // Car triangles carry alpha 0: they are not emitters in the light-grid pass.
    col[3 * k + 0] = (Color){ t->col.r, t->col.g, t->col.b, t->col.a };
    col[3 * k + 1] = col[3 * k];
    col[3 * k + 2] = col[3 * k];
    m.indices[3 * k + 0] = (unsigned short)(3 * k + 0);
    m.indices[3 * k + 1] = (unsigned short)(3 * k + 1);
    m.indices[3 * k + 2] = (unsigned short)(3 * k + 2);
  }
  UploadMesh(&m, false);
  c->mesh = LoadModelFromMesh(m);
}

// Build the per-car trees and the packed static object texture (nodes first, then triangles).
void cars_build(Scene *s) {
  Cars *cs = &s->cars;
  unload_cars_gpu(cs);
  if (cs->count <= 0 || !cs->tris) return;
  int entries = 0;
  for (int i = 0; i < cs->count; i++) {
    Car *c = &cs->items[i];
    car_build(&c->bvh, c->tris, c->tri_count);
    c->local_lo = (Vector3){ 1e30f, 1e30f, 1e30f };
    c->local_hi = (Vector3){ -1e30f, -1e30f, -1e30f };
    for (int j = 0; j < c->tri_count; j++) {
      c->local_lo = vmin(c->local_lo, vmin(vmin(c->tris[j].a, c->tris[j].b), c->tris[j].c));
      c->local_hi = vmax(c->local_hi, vmax(vmax(c->tris[j].a, c->tris[j].b), c->tris[j].c));
    }
    int inner = 0;
    for (int k = 0; k < c->bvh.node_count; k++) if (c->bvh.nodes[k].count == 0.0f) inner++;
    entries += inner > 0 ? inner : 1;   // a root leaf still needs one wide entry
    build_car_mesh(c);
  }
  cs->tri_base = 4 * entries;
  int texels = cs->tri_base + 3 * cs->tri_total;
  int rows = (texels + DATA_TEX_W - 1) / DATA_TEX_W;
  if (rows < 1) rows = 1;
  float *geo = calloc((size_t)DATA_TEX_W * (size_t)rows * 4, sizeof(float));
  if (!geo) return;

  int entry_base = 0;
  for (int i = 0; i < cs->count; i++) {
    Car *c = &cs->items[i];
    Bvh *b = &c->bvh;
    int n = b->node_count;
    int *gid = malloc(sizeof(int) * (size_t)(n > 0 ? n : 1));
    if (!gid) { free(geo); return; }
    int inner = 0;
    for (int k = 0; k < n; k++) gid[k] = b->nodes[k].count == 0.0f ? entry_base + inner++ : -1;
    int root_leaf = n == 1 && b->nodes[0].count > 0.0f;
    c->root_entry = root_leaf ? entry_base : gid[0];
    // A root leaf gets its own entry whose two child slots hold the same leaf: testing it twice is
    // harmless and the tracer's entry walk stays one shape.
    if (root_leaf) {
      BvhNode leaf = b->nodes[0];
      for (int side = 0; side < 2; side++) {
        float *p = geo + 4 * 4 * (c->root_entry) + 8 * side;
        p[0] = leaf.lo.x; p[1] = leaf.lo.y; p[2] = leaf.lo.z; p[3] = (float)(c->tri_first + (int)leaf.left_or_first);
        p[4] = leaf.hi.x; p[5] = leaf.hi.y; p[6] = leaf.hi.z; p[7] = leaf.count;
      }
    }
    for (int k = 0; k < n; k++) {
      if (b->nodes[k].count != 0.0f) continue;
      int base = 4 * gid[k];
      for (int side = 0; side < 2; side++) {
        int ci = (int)b->nodes[k].left_or_first + side;
        BvhNode ch = b->nodes[ci];
        float ref, cnt = ch.count;
        if (cnt > 0.0f) ref = (float)(c->tri_first + (int)ch.left_or_first);
        else ref = (float)gid[ci];
        float *p = geo + 4 * base + 8 * side;
        p[0] = ch.lo.x; p[1] = ch.lo.y; p[2] = ch.lo.z; p[3] = ref;
        p[4] = ch.hi.x; p[5] = ch.hi.y; p[6] = ch.hi.z; p[7] = cnt;
      }
    }
    free(gid);
    entry_base += inner + (root_leaf ? 1 : 0);
    // Triangles in leaf order, exactly the order the leaf refs index (like bvh_upload's town data).
    for (int pos = 0; pos < c->tri_count; pos++) {
      const Tri *t = &c->tris[b->order[pos]];
      float *p = geo + 4 * (cs->tri_base + 3 * (c->tri_first + pos));
      p[0] = t->a.x; p[1] = t->a.y; p[2] = t->a.z; p[3] = t->col.r / 255.0f;
      p[4] = t->b.x - t->a.x; p[5] = t->b.y - t->a.y; p[6] = t->b.z - t->a.z; p[7] = t->col.g / 255.0f;
      p[8] = t->c.x - t->a.x; p[9] = t->c.y - t->a.y; p[10] = t->c.z - t->a.z; p[11] = t->col.b / 255.0f;
    }
  }
  cs->geo = data_tex(DATA_TEX_W, rows);
  rlUpdateTexture(cs->geo.id, 0, 0, DATA_TEX_W, rows, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, geo);
  free(geo);
  cs->dyn = data_tex(CAR_DYN_W, 2);
  cs->geo_ready = 1;
  cs->prev_valid = 0;
  cs->clock = 0.0f;
  for (int i = 0; i < cs->count; i++) cs->items[i].prev_xf = cs->items[i].xf;
}

// One frame of driving: recompute each car's transform and world box, rebuild the top-level tree
// and upload the instance records with it. Nothing here runs while the toggle is off.
void cars_update(Scene *s, float dt) {
  Cars *cs = &s->cars;
  if (!s->light.cars || !cs->geo_ready || cs->count <= 0) return;
  cs->clock += dt;
  for (int i = 0; i < cs->count; i++) {
    Car *c = &cs->items[i];
    if (cs->prev_valid) c->prev_xf = c->xf;
    float span = 140.0f;   // -70..70 m: the streets run past the last block and then wrap
    float u = fmodf(c->phase + c->dir * c->speed * cs->clock + 70.0f, span);
    if (u < 0.0f) u += span;
    float a = u - 70.0f;
    Vector3 pos = c->axis == 0 ? (Vector3){ a, 0.0f, c->street } : (Vector3){ c->street, 0.0f, a };
    float yaw = c->axis == 0 ? (c->dir > 0.0f ? PI * 0.5f : -PI * 0.5f)
                             : (c->dir > 0.0f ? 0.0f : PI);
    c->xf = car_matrix(pos, yaw);
    c->mesh.transform = c->xf;
    car_world_box(c, &c->lo, &c->hi);
    if (!cs->prev_valid) c->prev_xf = c->xf;   // first frame: a zero motion vector, not a jump
  }
  cs->prev_valid = 1;
  int entries = tlas_build(cs);

  static float dyn[CAR_DYN_W * 2 * 4];
  memset(dyn, 0, sizeof(dyn));
  for (int i = 0; i < cs->count; i++) {
    Car *c = &cs->items[i];
    float rows[4][4];
    car_inverse_rows(c->xf, rows);
    float *p = dyn + 4 * (CAR_INST_TEXELS * i);
    p[0] = c->lo.x; p[1] = c->lo.y; p[2] = c->lo.z; p[3] = (float)c->root_entry;
    p[4] = c->hi.x; p[5] = c->hi.y; p[6] = c->hi.z; p[7] = 0.0f;
    for (int r = 0; r < 4; r++) {
      float *q = p + 4 * (2 + r);
      q[0] = rows[r][0]; q[1] = rows[r][1]; q[2] = rows[r][2]; q[3] = rows[r][3];
    }
    // The previous object-to-world rows, for the resolves' per-pixel motion vector: the transform
    // is a yaw and a translation, so its rows carry R and the translation in w.
    Matrix m = c->prev_xf;
    float *pv = p + 4 * 6;
    pv[0] = m.m0; pv[1] = m.m4; pv[2] = m.m8;  pv[3] = m.m12;
    pv[4] = m.m1; pv[5] = m.m5; pv[6] = m.m9;  pv[7] = m.m13;
    pv[8] = m.m2; pv[9] = m.m6; pv[10] = m.m10; pv[11] = m.m14;
  }
  // Wide entries, exactly the layout the world tree uses: the shader tests both children's boxes
  // and only pushes inner children. A leaf's ref is the instance index.
  int gid[2 * MAX_CARS], inner = 0;
  for (int k = 0; k < entries; k++) gid[k] = cs->tlas[k].count == 0.0f ? inner++ : -1;
  int root_leaf = entries == 1 && cs->tlas[0].count > 0.0f;
  if (root_leaf) {
    BvhNode leaf = cs->tlas[0];
    for (int side = 0; side < 2; side++) {
      float *p = dyn + 4 * (CAR_TLAS_BASE + 2 * side);
      p[0] = leaf.lo.x; p[1] = leaf.lo.y; p[2] = leaf.lo.z; p[3] = leaf.left_or_first;
      p[4] = leaf.hi.x; p[5] = leaf.hi.y; p[6] = leaf.hi.z; p[7] = leaf.count;
    }
  }
  for (int k = 0; k < entries; k++) {
    if (cs->tlas[k].count != 0.0f) continue;
    int base = 4 * gid[k];
    for (int side = 0; side < 2; side++) {
      int ci = (int)cs->tlas[k].left_or_first + side;
      BvhNode ch = cs->tlas[ci];
      float ref = ch.count > 0.0f ? ch.left_or_first : (float)gid[ci];
      float *p = dyn + 4 * (CAR_TLAS_BASE + base + 2 * side);
      p[0] = ch.lo.x; p[1] = ch.lo.y; p[2] = ch.lo.z; p[3] = ref;
      p[4] = ch.hi.x; p[5] = ch.hi.y; p[6] = ch.hi.z; p[7] = ch.count;
    }
  }
  if (cs->dyn.id)
    rlUpdateTexture(cs->dyn.id, 0, 0, CAR_DYN_W, 2, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, dyn);
}
