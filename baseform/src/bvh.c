#include "game.h"
#include "rlgl.h"
#include <assert.h>
#include <emscripten.h>
#include <float.h>
#include <stdlib.h>
#include <string.h>

#define NODE_CAP (2 * MAX_TRIANGLES)

typedef struct Prim { Vector3 c, lo, hi; } Prim;
static Prim prims[MAX_TRIANGLES];

typedef struct Bin { Vector3 lo, hi; int n; } Bin;

static Vector3 vmin(Vector3 a, Vector3 b) { return (Vector3){ fminf(a.x, b.x), fminf(a.y, b.y), fminf(a.z, b.z) }; }
static Vector3 vmax(Vector3 a, Vector3 b) { return (Vector3){ fmaxf(a.x, b.x), fmaxf(a.y, b.y), fmaxf(a.z, b.z) }; }
static float vax(Vector3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }
static float area(Vector3 lo, Vector3 hi) {
  Vector3 d = { hi.x - lo.x, hi.y - lo.y, hi.z - lo.z };
  if (d.x < 0) return 0;
  return d.x * d.y + d.y * d.z + d.z * d.x;
}

static void build(Bvh *b, int ni, int first, int count, int depth) {
  BvhNode *nd = &b->nodes[ni];
  Vector3 lo = { FLT_MAX, FLT_MAX, FLT_MAX }, hi = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
  Vector3 clo = lo, chi = hi;
  for (int i = first; i < first + count; i++) {
    Prim *p = &prims[b->order[i]];
    lo = vmin(lo, p->lo); hi = vmax(hi, p->hi);
    clo = vmin(clo, p->c); chi = vmax(chi, p->c);
  }
  nd->lo = lo; nd->hi = hi;
  nd->left_or_first = (float)first; nd->count = (float)count;
  assert(depth <= BVH_MAX_DEPTH - 1);
  if (depth > b->depth) b->depth = depth;
  if (count <= BVH_LEAF_TRIS || depth == BVH_MAX_DEPTH - 1) return;

  Vector3 ext = { chi.x - clo.x, chi.y - clo.y, chi.z - clo.z };
  // Sweep every axis: the longest centroid axis alone often misses the cheapest SAH split.
  float best = FLT_MAX;
  int split = -1, ax = -1;
  float bemin = 0, bscale = 0;
  for (int a = 0; a < 3; a++) {
    float emin = vax(clo, a), e = vax(ext, a);
    if (e <= 1e-6f * fmaxf(1.0f, fabsf(emin))) continue;
    Bin bins[BVH_BINS];
    for (int k = 0; k < BVH_BINS; k++) bins[k] = (Bin){ { FLT_MAX, FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX, -FLT_MAX }, 0 };
    float scale = BVH_BINS / e;
    for (int i = first; i < first + count; i++) {
      Prim *p = &prims[b->order[i]];
      int k = (int)((vax(p->c, a) - emin) * scale);
      if (k > BVH_BINS - 1) k = BVH_BINS - 1;
      bins[k].lo = vmin(bins[k].lo, p->lo); bins[k].hi = vmax(bins[k].hi, p->hi); bins[k].n++;
    }
    float right_cost[BVH_BINS];
    Vector3 rlo = bins[BVH_BINS - 1].lo, rhi = bins[BVH_BINS - 1].hi;
    int rn = bins[BVH_BINS - 1].n;
    for (int k = BVH_BINS - 2; k >= 0; k--) {
      right_cost[k] = area(rlo, rhi) * rn; // plane after bin k
      rlo = vmin(rlo, bins[k].lo); rhi = vmax(rhi, bins[k].hi); rn += bins[k].n;
    }
    int ln = 0;
    Vector3 llo = { FLT_MAX, FLT_MAX, FLT_MAX }, lhi = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
    for (int k = 0; k < BVH_BINS - 1; k++) {
      llo = vmin(llo, bins[k].lo); lhi = vmax(lhi, bins[k].hi); ln += bins[k].n;
      if (ln == 0 || ln == count) continue;
      float c = area(llo, lhi) * ln + right_cost[k];
      if (c < best) { best = c; split = k; ax = a; bemin = emin; bscale = scale; }
    }
  }
  if (split < 0 || best + BVH_SAH_TRAVERSE * area(lo, hi) >= area(lo, hi) * count) return;

  int i = first, j = first + count - 1;
  while (i <= j) {
    int k = (int)((vax(prims[b->order[i]].c, ax) - bemin) * bscale);
    if (k > BVH_BINS - 1) k = BVH_BINS - 1;
    if (k <= split) i++;
    else { int t = b->order[i]; b->order[i] = b->order[j]; b->order[j--] = t; }
  }
  int left = b->node_count;
  b->node_count += 2;
  nd->left_or_first = (float)left; nd->count = 0;
  build(b, left, first, i - first, depth + 1);
  build(b, left + 1, i, first + count - i, depth + 1);
}

void bvh_build(Bvh *b, const Tri *tris, int n) {
  double t0 = emscripten_get_now();
  if (!b->nodes) {
    b->nodes = malloc(sizeof(BvhNode) * NODE_CAP);
    b->order = malloc(sizeof(int) * MAX_TRIANGLES);
  }
  for (int i = 0; i < n; i++) {
    const Tri *t = &tris[i];
    prims[i].lo = vmin(vmin(t->a, t->b), t->c);
    prims[i].hi = vmax(vmax(t->a, t->b), t->c);
    prims[i].c = (Vector3){ (t->a.x + t->b.x + t->c.x) / 3, (t->a.y + t->b.y + t->c.y) / 3, (t->a.z + t->b.z + t->c.z) / 3 };
    b->order[i] = i;
  }
  b->node_count = 1;
  b->depth = 0;
  build(b, 0, 0, n, 0);
  b->build_ms = (float)(emscripten_get_now() - t0);
}

static Texture2D data_tex(void *data, int h) {
  unsigned id = rlLoadTexture(data, DATA_TEX_W, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1);
  rlTextureParameters(id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  return (Texture2D){ id, DATA_TEX_W, h, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
}

void bvh_upload(Bvh *b, const Tri *tris, int n) {
  if (b->node_tex.id) rlUnloadTexture(b->node_tex.id);
  if (b->tri_tex.id) rlUnloadTexture(b->tri_tex.id);

  // GPU layout: one entry per inner node holding both children's boxes, so a visit is one
  // 4-texel read and leaves are tested from their parent without a visit of their own.
  // A child's left_or_first is its first triangle (leaf) or its GPU entry (inner).
  int *gid = malloc(sizeof(int) * b->node_count);
  int inner = 0;
  for (int i = 0; i < b->node_count; i++) gid[i] = b->nodes[i].count == 0 ? inner++ : -1;
  int entries = inner > 0 ? inner : 1;
  // The body's rows start zeroed: a header with root entry 0 is "no body" in trace.fs.
  int nh = (4 * entries + DATA_TEX_W - 1) / DATA_TEX_W + BODY_NODE_ROWS;
  BvhNode *wide = calloc((size_t)nh * DATA_TEX_W / 2, sizeof(BvhNode));
  if (inner == 0) {
    // Root is a leaf: both slots hold it; testing it twice is harmless.
    wide[0] = b->nodes[0];
    wide[1] = b->nodes[0];
  }
  for (int i = 0; i < b->node_count; i++) {
    if (gid[i] < 0) continue;
    int first = (int)b->nodes[i].left_or_first;
    for (int c = 0; c < 2; c++) {
      BvhNode ch = b->nodes[first + c];
      if (ch.count == 0) ch.left_or_first = (float)gid[first + c];
      wide[2 * gid[i] + c] = ch;
    }
  }
  b->node_tex = data_tex(wide, nh);
  free(wide);
  free(gid);

  int th = (3 * n + DATA_TEX_W - 1) / DATA_TEX_W + BODY_TRI_ROWS;
  float *buf = calloc((size_t)DATA_TEX_W * th * 4, sizeof(float));
  for (int j = 0; j < n; j++) {
    const Tri *t = &tris[b->order[j]];
    float *p = buf + 12 * j;
    p[0] = t->a.x; p[1] = t->a.y; p[2] = t->a.z; p[3] = t->col.r / 255.0f;
    p[4] = t->b.x - t->a.x; p[5] = t->b.y - t->a.y; p[6] = t->b.z - t->a.z; p[7] = t->col.g / 255.0f;
    p[8] = t->c.x - t->a.x; p[9] = t->c.y - t->a.y; p[10] = t->c.z - t->a.z; p[11] = t->col.b / 255.0f;
  }
  b->tri_tex = data_tex(buf, th);
  free(buf);
}
