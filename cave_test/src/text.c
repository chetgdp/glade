// text.c
// The article as traced geometry. Input: the article, the two ET Book faces and the screen size.
// Output: the two textures the world programs walk (trace.fs LIT_OBJECTS):
//   geo  one small tree per glyph mesh (the outline, flattened, triangulated and extruded), em units
//   dyn  one instance per glyph of the laid-out article, (offset, scale) and its glyph's root entry,
//        under one top-level tree in page space
// Both change only when the layout does (resize). The scroll is one number per frame (text_frame).
#include "game.h"
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "external/stb_truetype.h"   // raylib's copy; rtext.c keeps its own static instance

// ET Book (MIT, Edward Tufte / github.com/edwardtufte/et-book), from nixpkgs#et-book.
// Title is Bold (line figures). Body is Roman (old-style figures), the same face as the notes site.
// build.sh copies them to obj/.
static const unsigned char body_ttf[] = {
#embed "body.ttf"
};
static const unsigned char title_ttf[] = {
#embed "title.ttf"
};

typedef struct Face {
  stbtt_fontinfo info;
  float scale;      // font units to em
  float ascent;     // em
} Face;
static Face faces[2];

// --- UTF-8 ----------------------------------------------------------------------------------------

static int utf8(const char *s, int *len) {
  const unsigned char *u = (const unsigned char *)s;
  if (u[0] < 0x80) { *len = 1; return u[0]; }
  if ((u[0] & 0xE0) == 0xC0 && u[1]) { *len = 2; return ((u[0] & 0x1F) << 6) | (u[1] & 0x3F); }
  if ((u[0] & 0xF0) == 0xE0 && u[1] && u[2]) { *len = 3; return ((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F); }
  if ((u[0] & 0xF8) == 0xF0 && u[1] && u[2] && u[3]) {
    *len = 4;
    return ((u[0] & 0x07) << 18) | ((u[1] & 0x3F) << 12) | ((u[2] & 0x3F) << 6) | (u[3] & 0x3F);
  }
  *len = 1;
  return '?';
}

// --- glyph meshes -----------------------------------------------------------------------------------

#define MAX_PTS 4096
#define MAX_CONTOURS 64
typedef struct V2 { float x, y; } V2;

static V2 pts[MAX_PTS];                 // every contour's points, one after another
static int c_first[MAX_CONTOURS], c_n[MAX_CONTOURS], c_depth[MAX_CONTOURS];
static float c_area[MAX_CONTOURS];
static int n_contours, n_pts;

static float cross2(V2 o, V2 a, V2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

static void push_pt(float x, float y) {
  if (n_pts >= MAX_PTS || n_contours == 0) return;
  int c = n_contours - 1;
  if (c_n[c] > 0) {
    V2 l = pts[n_pts - 1];
    if (fabsf(l.x - x) < 1e-6f && fabsf(l.y - y) < 1e-6f) return;
  }
  pts[n_pts++] = (V2){ x, y };
  c_n[c]++;
}

// Outline of one glyph into contours, curves flattened to tol (em).
static void outline(const Face *f, int gi, float tol) {
  stbtt_vertex *v;
  int nv = stbtt_GetGlyphShape(&f->info, gi, &v);
  n_contours = 0;
  n_pts = 0;
  float px = 0, py = 0, k = f->scale;
  for (int i = 0; i < nv; i++) {
    float x = v[i].x * k, y = v[i].y * k;
    if (v[i].type == STBTT_vmove) {
      if (n_contours >= MAX_CONTOURS) break;
      c_first[n_contours] = n_pts;
      c_n[n_contours] = 0;
      n_contours++;
      push_pt(x, y);
    } else if (v[i].type == STBTT_vline) {
      push_pt(x, y);
    } else if (v[i].type == STBTT_vcurve) {
      float cx = v[i].cx * k, cy = v[i].cy * k;
      float dx = px - 2 * cx + x, dy = py - 2 * cy + y;
      // A quadratic's chord error at n segments is |p0 - 2c + p1| / (4 n^2).
      int n = (int)ceilf(sqrtf(sqrtf(dx * dx + dy * dy) / (4.0f * tol)));
      if (n < 1) n = 1;
      if (n > 16) n = 16;
      for (int s = 1; s <= n; s++) {
        float t = (float)s / (float)n, a = (1 - t) * (1 - t), b = 2 * (1 - t) * t, c = t * t;
        push_pt(a * px + b * cx + c * x, a * py + b * cy + c * y);
      }
    } else if (v[i].type == STBTT_vcubic) {
      float c1x = v[i].cx * k, c1y = v[i].cy * k, c2x = v[i].cx1 * k, c2y = v[i].cy1 * k;
      for (int s = 1; s <= 12; s++) {
        float t = (float)s / 12.0f, u = 1 - t;
        push_pt(u * u * u * px + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * x,
                u * u * u * py + 3 * u * u * t * c1y + 3 * u * t * t * c2y + t * t * t * y);
      }
    }
    px = x; py = y;
  }
  stbtt_FreeShape(&f->info, v);
  // Drop the closing duplicate and the contours that enclose nothing.
  int keep = 0;
  for (int c = 0; c < n_contours; c++) {
    int a = c_first[c], n = c_n[c];
    if (n > 1 && fabsf(pts[a].x - pts[a + n - 1].x) < 1e-6f && fabsf(pts[a].y - pts[a + n - 1].y) < 1e-6f) n--;
    float area = 0;
    for (int i = 0; i < n; i++) {
      V2 p = pts[a + i], q = pts[a + (i + 1) % n];
      area += p.x * q.y - q.x * p.y;
    }
    area *= 0.5f;
    if (n < 3 || fabsf(area) < 1e-7f) continue;
    c_first[keep] = a; c_n[keep] = n; c_area[keep] = area;
    keep++;
  }
  n_contours = keep;
}

static int inside(V2 p, int c) {
  int a = c_first[c], n = c_n[c], in = 0;
  for (int i = 0, j = n - 1; i < n; j = i++) {
    V2 u = pts[a + i], w = pts[a + j];
    if ((u.y > p.y) != (w.y > p.y) && p.x < (w.x - u.x) * (p.y - u.y) / (w.y - u.y) + u.x) in = !in;
  }
  return in;
}

// Segments ab and cd cross at a point interior to both (shared endpoints do not count).
static int seg_cross(V2 a, V2 b, V2 c, V2 d) {
  float d1 = cross2(a, b, c), d2 = cross2(a, b, d), d3 = cross2(c, d, a), d4 = cross2(c, d, b);
  return ((d1 > 1e-9f && d2 < -1e-9f) || (d1 < -1e-9f && d2 > 1e-9f)) &&
         ((d3 > 1e-9f && d4 < -1e-9f) || (d3 < -1e-9f && d4 > 1e-9f));
}

#define MAX_POLY 8192
static V2 poly[MAX_POLY];
static int poly_n;

// Does the bridge m-v cross any edge of the polygon so far or of a contour still to merge?
static int bridge_blocked(V2 m, V2 v, const int *todo, int ntodo) {
  for (int i = 0; i < poly_n; i++)
    if (seg_cross(m, v, poly[i], poly[(i + 1) % poly_n])) return 1;
  for (int t = 0; t < ntodo; t++) {
    int a = c_first[todo[t]], n = c_n[todo[t]];
    for (int i = 0; i < n; i++)
      if (seg_cross(m, v, pts[a + i], pts[a + (i + 1) % n])) return 1;
  }
  return 0;
}

// Merge holes into the outer polygon with zero-width bridges, rightmost hole first, each to the
// nearest polygon vertex it can see.
static void merge_holes(int outer, int *holes, int nh) {
  poly_n = 0;
  for (int i = 0; i < c_n[outer] && poly_n < MAX_POLY; i++) poly[poly_n++] = pts[c_first[outer] + i];
  for (int a = 0; a < nh; a++)          // sort by rightmost x, descending
    for (int b = a + 1; b < nh; b++) {
      float xa = -1e30f, xb = -1e30f;
      for (int i = 0; i < c_n[holes[a]]; i++) xa = fmaxf(xa, pts[c_first[holes[a]] + i].x);
      for (int i = 0; i < c_n[holes[b]]; i++) xb = fmaxf(xb, pts[c_first[holes[b]] + i].x);
      if (xb > xa) { int t = holes[a]; holes[a] = holes[b]; holes[b] = t; }
    }
  for (int h = 0; h < nh; h++) {
    int c = holes[h], a = c_first[c], n = c_n[c];
    int mi = 0;
    for (int i = 1; i < n; i++) if (pts[a + i].x > pts[a + mi].x) mi = i;
    V2 m = pts[a + mi];
    int best = -1;
    float bd = 1e30f;
    for (int i = 0; i < poly_n; i++) {
      float dx = poly[i].x - m.x, dy = poly[i].y - m.y, d = dx * dx + dy * dy;
      if (d >= bd) continue;
      if (bridge_blocked(m, poly[i], holes + h, nh - h)) continue;
      bd = d;
      best = i;
    }
    if (best < 0) best = 0;
    if (poly_n + n + 2 > MAX_POLY) break;
    // poly[0..best], hole from m round to m, m, poly[best], poly[best+1..]
    memmove(poly + best + 1 + n + 2, poly + best + 1, sizeof(V2) * (size_t)(poly_n - best - 1));
    for (int i = 0; i <= n; i++) poly[best + 1 + i] = pts[a + (mi + i) % n];
    poly[best + 1 + n + 1] = poly[best];
    poly_n += n + 2;
  }
}

typedef struct TriOut { Tri *tris; int n, cap; Color col; float half; } TriOut;

static void emit(TriOut *o, V2 a, V2 b, V2 c, float za, float zb, float zc) {
  if (o->n >= o->cap) return;
  o->tris[o->n++] = (Tri){ { a.x, a.y, za }, { b.x, b.y, zb }, { c.x, c.y, zc }, o->col, 0 };
}

static int in_tri(V2 p, V2 a, V2 b, V2 c) {
  if ((p.x == a.x && p.y == a.y) || (p.x == b.x && p.y == b.y) || (p.x == c.x && p.y == c.y)) return 0;
  float d1 = cross2(a, b, p), d2 = cross2(b, c, p), d3 = cross2(c, a, p);
  return d1 >= 0 && d2 >= 0 && d3 >= 0;
}

// Ear clipping of poly (counter-clockwise), front and back caps. Ends in a bounded number of
// steps whatever the input: when no clean ear is left, the next convex corner is cut anyway.
static void ear_clip(TriOut *o) {
  static int idx[MAX_POLY];
  int n = poly_n;
  for (int i = 0; i < n; i++) idx[i] = i;
  int guard = 0;
  while (n > 3 && guard < 4 * MAX_POLY) {
    int cut = -1;
    for (int i = 0; i < n && cut < 0; i++) {
      V2 a = poly[idx[(i + n - 1) % n]], b = poly[idx[i]], c = poly[idx[(i + 1) % n]];
      float cr = cross2(a, b, c);
      if (fabsf(cr) < 1e-10f) { cut = i; break; }   // collinear or a bridge's spike: drop the corner
      if (cr < 0) continue;
      int clean = 1;
      for (int j = 0; j < n && clean; j++) {
        int k = idx[j];
        if (j == i || j == (i + n - 1) % n || j == (i + 1) % n) continue;
        if (in_tri(poly[k], a, b, c)) clean = 0;
      }
      if (clean) cut = i;
    }
    if (cut < 0)
      for (int i = 0; i < n && cut < 0; i++)
        if (cross2(poly[idx[(i + n - 1) % n]], poly[idx[i]], poly[idx[(i + 1) % n]]) > 0) cut = i;
    if (cut < 0) cut = 0;
    V2 a = poly[idx[(cut + n - 1) % n]], b = poly[idx[cut]], c = poly[idx[(cut + 1) % n]];
    if (fabsf(cross2(a, b, c)) >= 1e-10f) {
      emit(o, a, b, c, o->half, o->half, o->half);
      emit(o, a, c, b, -o->half, -o->half, -o->half);
    }
    memmove(idx + cut, idx + cut + 1, sizeof(int) * (size_t)(n - cut - 1));
    n--;
    guard++;
  }
  if (n == 3) {
    V2 a = poly[idx[0]], b = poly[idx[1]], c = poly[idx[2]];
    if (fabsf(cross2(a, b, c)) >= 1e-10f) {
      emit(o, a, b, c, o->half, o->half, o->half);
      emit(o, a, c, b, -o->half, -o->half, -o->half);
    }
  }
}

// One glyph's triangles: caps from the merged polygons, side walls from the original contours.
static void glyph_mesh(TriOut *o) {
  for (int c = 0; c < n_contours; c++) {
    V2 p = pts[c_first[c]];
    c_depth[c] = 0;
    for (int d = 0; d < n_contours; d++)
      if (d != c && inside(p, d)) c_depth[c]++;
  }
  // Even depth: an outer contour, counter-clockwise. Odd: a hole, clockwise.
  for (int c = 0; c < n_contours; c++) {
    int want_ccw = (c_depth[c] % 2) == 0;
    if ((c_area[c] > 0) != want_ccw) {
      int a = c_first[c], n = c_n[c];
      for (int i = 0; i < n / 2; i++) { V2 t = pts[a + i]; pts[a + i] = pts[a + n - 1 - i]; pts[a + n - 1 - i] = t; }
      c_area[c] = -c_area[c];
    }
  }
  for (int c = 0; c < n_contours; c++) {
    if (c_depth[c] % 2) continue;
    int holes[MAX_CONTOURS], nh = 0;
    for (int h = 0; h < n_contours; h++) {
      if (c_depth[h] != c_depth[c] + 1 || !inside(pts[c_first[h]], c)) continue;
      // The innermost outer that holds it owns it.
      int owner = c;
      for (int d = 0; d < n_contours; d++)
        if (d != c && c_depth[d] == c_depth[c] && inside(pts[c_first[h]], d) && fabsf(c_area[d]) < fabsf(c_area[owner])) owner = d;
      if (owner == c) holes[nh++] = h;
    }
    merge_holes(c, holes, nh);
    ear_clip(o);
  }
  for (int c = 0; c < n_contours; c++) {
    int a = c_first[c], n = c_n[c];
    for (int i = 0; i < n; i++) {
      V2 p = pts[a + i], q = pts[a + (i + 1) % n];
      emit(o, p, q, q, o->half, o->half, -o->half);
      emit(o, p, q, p, o->half, -o->half, -o->half);
    }
  }
}

// --- trees ------------------------------------------------------------------------------------------

// A child slot of a node entry: a leaf (count > 0, ref = first item) or an inner node (ref = entry).
typedef struct Slot { Vector3 lo, hi; int ref, count; } Slot;

typedef struct Tree {
  BvhNode *entries;   // two per entry: the left and right child slots
  int n, cap;
  int depth;
} Tree;

static int alloc_entry(Tree *t) {
  if (t->n >= t->cap) {
    t->cap = t->cap ? 2 * t->cap : 1024;
    t->entries = realloc(t->entries, sizeof(BvhNode) * 2 * (size_t)t->cap);
  }
  return t->n++;
}
static void put(Tree *t, int e, int side, Slot s) {
  t->entries[2 * e + side] = (BvhNode){ s.lo, (float)s.ref, s.hi, (float)s.count };
}

// Item boxes and centroids for the builders.
static Vector3 *it_lo, *it_hi;
static int *it_ord;

static int axis_of(int first, int n) {
  Vector3 lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
  for (int i = first; i < first + n; i++) {
    int k = it_ord[i];
    Vector3 c = Vector3Scale(Vector3Add(it_lo[k], it_hi[k]), 0.5f);
    lo = Vector3Min(lo, c);
    hi = Vector3Max(hi, c);
  }
  Vector3 e = Vector3Subtract(hi, lo);
  return e.x >= e.y && e.x >= e.z ? 0 : e.y >= e.z ? 1 : 2;
}
static int sort_axis;
static int by_centroid(const void *a, const void *b) {
  int i = *(const int *)a, j = *(const int *)b;
  float ci = (sort_axis == 0 ? it_lo[i].x + it_hi[i].x : sort_axis == 1 ? it_lo[i].y + it_hi[i].y : it_lo[i].z + it_hi[i].z);
  float cj = (sort_axis == 0 ? it_lo[j].x + it_hi[j].x : sort_axis == 1 ? it_lo[j].y + it_hi[j].y : it_lo[j].z + it_hi[j].z);
  return ci < cj ? -1 : ci > cj;
}

// Median split over it_ord[first .. first + n). sorted: reorder by the longest centroid axis
// (glyph meshes); otherwise keep the given order (the article's reading order is already a
// spatial order: line after line, left to right).
static Slot build(Tree *t, int first, int n, int depth, int leaf, int max_depth, int sorted) {
  Slot s = { { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f }, first, n };
  for (int i = first; i < first + n; i++) {
    s.lo = Vector3Min(s.lo, it_lo[it_ord[i]]);
    s.hi = Vector3Max(s.hi, it_hi[it_ord[i]]);
  }
  if (n <= leaf || depth >= max_depth) { if (depth > t->depth) t->depth = depth; return s; }
  if (sorted) { sort_axis = axis_of(first, n); qsort(it_ord + first, (size_t)n, sizeof(int), by_centroid); }
  int e = alloc_entry(t);
  int h = n / 2;
  Slot l = build(t, first, h, depth + 1, leaf, max_depth, sorted);
  Slot r = build(t, first + h, n - h, depth + 1, leaf, max_depth, sorted);
  put(t, e, 0, l);
  put(t, e, 1, r);
  s.ref = e;
  s.count = 0;
  return s;
}

// A whole tree whose root entry is the next one allocated. A tree of one leaf puts it in both slots.
static int build_root(Tree *t, int first, int n, int leaf, int max_depth, int sorted) {
  int e = alloc_entry(t);
  if (n <= leaf) {
    Slot s = build(t, first, n, 1, leaf, max_depth, sorted);
    put(t, e, 0, s);
    put(t, e, 1, s);
    return e;
  }
  if (sorted) { sort_axis = axis_of(first, n); qsort(it_ord + first, (size_t)n, sizeof(int), by_centroid); }
  int h = n / 2;
  Slot l = build(t, first, h, 1, leaf, max_depth, sorted);
  Slot r = build(t, first + h, n - h, 1, leaf, max_depth, sorted);
  put(t, e, 0, l);
  put(t, e, 1, r);
  return e;
}

static Texture2D upload(const float *texels, int count) {
  int h = (count + DATA_TEX_W - 1) / DATA_TEX_W;
  if (h < 1) h = 1;
  float *pad = calloc((size_t)DATA_TEX_W * (size_t)h * 4, sizeof(float));
  if (!pad) return (Texture2D){ 0 };
  memcpy(pad, texels, sizeof(float) * 4 * (size_t)count);
  unsigned id = rlLoadTexture(pad, DATA_TEX_W, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1);
  free(pad);
  rlTextureParameters(id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  return (Texture2D){ id, DATA_TEX_W, h, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
}

// --- glyph table ------------------------------------------------------------------------------------

// Codepoint to slot, per face: the wrap measures every candidate line, so this is a table.
#define CP_MAP 0x2100
static short cp_map[2][CP_MAP];

static int glyph_find(const Text *T, int font, int cp) {
  if (cp >= 0 && cp < CP_MAP) return cp_map[font][cp];
  for (int i = 0; i < T->glyph_count; i++)
    if (T->glyphs[i].font == font && T->glyphs[i].cp == cp) return i;
  return -1;
}

static Tree glyph_tree;

// Mesh, tree and record for one (font, codepoint); returns its slot.
static int glyph_add(Scene *s, int font, int cp) {
  Text *T = &s->text;
  int g = glyph_find(T, font, cp);
  if (g >= 0 || T->glyph_count >= TEXT_MAX_GLYPHS) return g;
  const Face *f = &faces[font];
  Glyph *G = &T->glyphs[T->glyph_count];
  *G = (Glyph){ font, cp, -1, 0, { 0, 0, 0 }, { 0, 0, 0 } };
  int gi = stbtt_FindGlyphIndex(&f->info, cp);
  int adv, lsb;
  stbtt_GetGlyphHMetrics(&f->info, gi, &adv, &lsb);
  G->adv = (float)adv * f->scale;
  if (gi > 0 && !stbtt_IsGlyphEmpty(&f->info, gi)) {
    const Page *P = &s->page;
    Vector3 la = P->letter_albedo;
    Color col = { (unsigned char)lroundf(powf(la.x, 1 / 2.2f) * 255), (unsigned char)lroundf(powf(la.y, 1 / 2.2f) * 255),
                  (unsigned char)lroundf(powf(la.z, 1 / 2.2f) * 255), 255 };
    static Tri scratch[16384];
    TriOut o = { scratch, 0, 16384, col, 0.5f * P->letter_depth_em };
    outline(f, gi, P->flatten_tol_em);
    glyph_mesh(&o);
    if (o.n > 0 && T->tri_count + o.n <= TEXT_MAX_GLYPH_TRIS) {
      // Tree over this glyph's triangles, then the triangles appended in leaf order, so a leaf's
      // ref is a global triangle index.
      it_lo = malloc(sizeof(Vector3) * (size_t)o.n);
      it_hi = malloc(sizeof(Vector3) * (size_t)o.n);
      it_ord = malloc(sizeof(int) * (size_t)o.n);
      G->lo = (Vector3){ 1e30f, 1e30f, 1e30f };
      G->hi = (Vector3){ -1e30f, -1e30f, -1e30f };
      for (int i = 0; i < o.n; i++) {
        Tri *t = &o.tris[i];
        it_lo[i] = Vector3Min(t->a, Vector3Min(t->b, t->c));
        it_hi[i] = Vector3Max(t->a, Vector3Max(t->b, t->c));
        it_ord[i] = i;
        G->lo = Vector3Min(G->lo, it_lo[i]);
        G->hi = Vector3Max(G->hi, it_hi[i]);
      }
      int e0 = glyph_tree.n;
      G->root = build_root(&glyph_tree, 0, o.n, TEXT_GLYPH_LEAF, TEXT_GLYPH_DEPTH - 1, 1);
      // Leaf refs are local to it_ord; shift them to the global triangle index.
      for (int e = e0; e < glyph_tree.n; e++)
        for (int k = 0; k < 2; k++)
          if (glyph_tree.entries[2 * e + k].count > 0) glyph_tree.entries[2 * e + k].left_or_first += (float)T->tri_count;
      for (int i = 0; i < o.n; i++) T->tris[T->tri_count + i] = o.tris[it_ord[i]];
      T->tri_count += o.n;
      free(it_lo); free(it_hi); free(it_ord);
    }
  }
  if (cp >= 0 && cp < CP_MAP) cp_map[font][cp] = (short)T->glyph_count;
  return T->glyph_count++;
}

void text_init(Scene *s) {
  Text *T = &s->text;
  const unsigned char *ttf[2] = { body_ttf, title_ttf };
  for (int i = 0; i < 2; i++) {
    stbtt_InitFont(&faces[i].info, ttf[i], stbtt_GetFontOffsetForIndex(ttf[i], 0));
    faces[i].scale = stbtt_ScaleForMappingEmToPixels(&faces[i].info, 1.0f);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&faces[i].info, &asc, &desc, &gap);
    faces[i].ascent = (float)asc * faces[i].scale;
  }
  if (!T->tris) T->tris = malloc(sizeof(Tri) * TEXT_MAX_GLYPH_TRIS);
  if (!T->tris) return;
  T->glyph_count = 0;
  T->tri_count = 0;
  for (int f = 0; f < 2; f++)
    for (int c = 0; c < CP_MAP; c++) cp_map[f][c] = -1;
  glyph_tree.n = 0;
  glyph_tree.depth = 0;
  // Every codepoint the article uses, in the body face; the title lines' in the title face too.
  const Page *P = &s->page;
  int title = 0, bol = 1;
  for (int i = 0; i < P->src_len;) {
    if (bol) title = (i + 1 < P->src_len && P->src[i] == '#' && P->src[i + 1] == ' ');
    int len, cp = utf8(P->src + i, &len);
    bol = cp == '\n';
    if (cp >= 32) {
      glyph_add(s, 0, cp);
      if (title) glyph_add(s, 1, cp);
    }
    i += len;
  }
  // geo: entries (4 texels each), then the triangles (3 texels each).
  T->entries = glyph_tree.n;
  T->tri_base = 4 * T->entries;
  int texels = T->tri_base + 3 * T->tri_count;
  float *buf = calloc((size_t)texels * 4, sizeof(float));
  if (!buf) return;
  memcpy(buf, glyph_tree.entries, sizeof(BvhNode) * 2 * (size_t)T->entries);
  for (int j = 0; j < T->tri_count; j++) {
    const Tri *t = &T->tris[j];
    float *p = buf + 4 * T->tri_base + 12 * j;
    p[0] = t->a.x; p[1] = t->a.y; p[2] = t->a.z; p[3] = t->col.r / 255.0f;
    p[4] = t->b.x - t->a.x; p[5] = t->b.y - t->a.y; p[6] = t->b.z - t->a.z; p[7] = t->col.g / 255.0f;
    p[8] = t->c.x - t->a.x; p[9] = t->c.y - t->a.y; p[10] = t->c.z - t->a.z; p[11] = t->col.b / 255.0f;
  }
  if (T->geo.id) rlUnloadTexture(T->geo.id);
  T->geo = upload(buf, texels);
  free(buf);
  free(glyph_tree.entries);
  glyph_tree = (Tree){ 0 };
}

// --- line wrap --------------------------------------------------------------------------------------
// Input: the article and a column width in em. Output: Page.lines and Page.buf.

typedef struct Style { int font; float size_em; float pitch_em; int centre; } Style;

static Style style_of(const Page *P, int kind) {
  if (kind == LINE_TITLE) return (Style){ 1, P->title_em, P->title_em * 1.2f, 1 };
  if (kind == LINE_SUBTITLE) return (Style){ 0, P->subtitle_em, P->subtitle_em * P->line_h, 1 };
  return (Style){ 0, 1.0f, P->line_h, 0 };
}

static float width_em(const Text *T, const Style *st, const char *text) {
  const Face *f = &faces[st->font];
  float w = 0;
  int prev = 0;
  for (const char *p = text; *p;) {
    int len, cp = utf8(p, &len);
    int g = glyph_find(T, st->font, cp);
    if (prev) w += (float)stbtt_GetCodepointKernAdvance(&f->info, prev, cp) * f->scale;
    if (g >= 0) w += T->glyphs[g].adv;
    prev = cp;
    p += len;
  }
  return w * st->size_em;
}

static void emit_line(Scene *s, int *used, float *y, int kind, const char *text, int len) {
  Page *P = &s->page;
  if (P->count >= MAX_LINES || *used + len + 1 > LINE_BUF) return;
  Line *L = &P->lines[P->count++];
  L->off = *used;
  memcpy(P->buf + *used, text, (size_t)len);
  P->buf[*used + len] = 0;
  *used += len + 1;
  Style st = style_of(P, kind);
  L->kind = (unsigned char)kind;
  L->y = *y;
  L->x = st.centre ? 0.5f * (P->col_em - width_em(&s->text, &st, P->buf + L->off)) : 0.0f;
  *y += st.pitch_em;
}

// Greedy wrap of one paragraph.
static void wrap_block(Scene *s, int *used, float *y, int kind, const char *p, int n) {
  Page *P = &s->page;
  Style st = style_of(P, kind);
  static char line[1024], cand[1024];
  int len = 0;
  int i = 0;
  while (i < n) {
    while (i < n && p[i] == ' ') i++;
    int j = i;
    while (j < n && p[j] != ' ') j++;
    if (j == i) break;
    int wl = j - i;
    int cl = 0;
    if (len) { memcpy(cand, line, (size_t)len); cand[len] = ' '; cl = len + 1; }
    if (cl + wl >= (int)sizeof cand) wl = (int)sizeof cand - cl - 1;
    memcpy(cand + cl, p + i, (size_t)wl);
    cand[cl + wl] = 0;
    if (len && width_em(&s->text, &st, cand) > P->col_em) {
      emit_line(s, used, y, kind, line, len);
      memcpy(line, p + i, (size_t)wl);
      len = wl;
    } else {
      memcpy(line, cand, (size_t)(cl + wl));
      len = cl + wl;
    }
    i = j;
  }
  if (len) emit_line(s, used, y, kind, line, len);
}

static void wrap_article(Scene *s) {
  Page *P = &s->page;
  P->count = 0;
  int used = 0;
  float y = 0.0f;
  const char *c = P->src, *end = P->src + P->src_len;
  static char para[LINE_BUF];
  int pl = 0;
  int kind = LINE_BODY;
  while (c <= end) {
    const char *nl = c;
    while (nl < end && *nl != '\n') nl++;
    int n = (int)(nl - c);
    if (n == 0 || c == end) {                        // blank line or end: close the paragraph
      if (pl) {
        wrap_block(s, &used, &y, kind, para, pl);
        y += (kind == LINE_SUBTITLE) ? 2.0f * P->para_gap : P->para_gap;
      }
      pl = 0;
      kind = LINE_BODY;
    } else if (!pl && n > 3 && !strncmp(c, "## ", 3)) {
      kind = LINE_SUBTITLE; memcpy(para, c + 3, (size_t)(n - 3)); pl = n - 3;
      wrap_block(s, &used, &y, kind, para, pl); pl = 0;
      y += 2.0f * P->para_gap; kind = LINE_BODY;
    } else if (!pl && n > 2 && !strncmp(c, "# ", 2)) {
      kind = LINE_TITLE; memcpy(para, c + 2, (size_t)(n - 2)); pl = n - 2;
      wrap_block(s, &used, &y, kind, para, pl); pl = 0;
      y += 0.3f * P->para_gap; kind = LINE_BODY;
    } else {                                         // body text: join hard-wrapped lines with a space
      if (pl && pl < LINE_BUF - 1) para[pl++] = ' ';
      int k = n < LINE_BUF - 1 - pl ? n : LINE_BUF - 1 - pl;
      memcpy(para + pl, c, (size_t)k);
      pl += k;
    }
    if (nl >= end) break;
    c = nl + 1;
  }
  if (pl) wrap_block(s, &used, &y, kind, para, pl);
  P->total_em = y;
}

// --- instances --------------------------------------------------------------------------------------
// Each glyph of each line at its pen position, in page space: the article at scroll 0. Line top y
// (em) maps down from the window's top edge on the plane; one em is em / shadow_scale metres there.

static void build_instances(Scene *s) {
  Text *T = &s->text;
  Page *P = &s->page;
  if (!T->inst) {
    T->inst = malloc(sizeof(float) * 8 * TEXT_MAX_INST);
    T->inst_lo = malloc(sizeof(Vector3) * TEXT_MAX_INST);
    T->inst_hi = malloc(sizeof(Vector3) * TEXT_MAX_INST);
  }
  if (!T->inst || !T->inst_lo || !T->inst_hi) return;
  double t0 = emscripten_get_now();
  float emp = P->em / P->shadow_scale;     // plane metres per body em
  float top = P->y0 + P->h;                // the window's top edge on the plane
  int n = 0;
  for (int i = 0; i < P->count && n < TEXT_MAX_INST; i++) {
    const Line *L = &P->lines[i];
    Style st = style_of(P, L->kind);
    const Face *f = &faces[st.font];
    float base = top - (L->y + P->lead_em + f->ascent * st.size_em) * emp;
    float pen = P->pad_em + L->x;           // body em from the window's left edge
    int prev = 0;
    for (const char *p = P->buf + L->off; *p && n < TEXT_MAX_INST;) {
      int len, cp = utf8(p, &len);
      p += len;
      if (prev) pen += (float)stbtt_GetCodepointKernAdvance(&f->info, prev, cp) * f->scale * st.size_em;
      prev = cp;
      int g = glyph_find(T, st.font, cp);
      if (g < 0) continue;
      const Glyph *G = &T->glyphs[g];
      if (G->root >= 0) {
        float sc = st.size_em * emp;
        Vector3 off = { P->x0 + pen * emp, base, P->occ_z };
        float *r = T->inst + 8 * n;
        r[0] = off.x; r[1] = off.y; r[2] = off.z; r[3] = sc;
        r[4] = (float)G->root; r[5] = r[6] = r[7] = 0.0f;
        T->inst_lo[n] = Vector3Add(off, Vector3Scale(G->lo, sc));
        T->inst_hi[n] = Vector3Add(off, Vector3Scale(G->hi, sc));
        n++;
      }
      pen += G->adv * st.size_em;
    }
  }
  T->count = n;

  // The top-level tree, in reading order (no sort: line after line is already spatial).
  Tree tl = { 0 };
  it_lo = T->inst_lo;
  it_hi = T->inst_hi;
  it_ord = malloc(sizeof(int) * (size_t)(n > 0 ? n : 1));
  for (int i = 0; i < n; i++) it_ord[i] = i;
  if (n > 0) build_root(&tl, 0, n, TEXT_TLAS_LEAF, TEXT_TLAS_DEPTH - 1, 0);
  free(it_ord);
  T->tlas_entries = tl.n;
  T->depth = tl.depth;
  T->inst_base = 4 * tl.n;
  int texels = T->inst_base + 2 * n;
  float *buf = calloc((size_t)(texels > 0 ? texels : 1) * 4, sizeof(float));
  if (buf) {
    if (tl.n) memcpy(buf, tl.entries, sizeof(BvhNode) * 2 * (size_t)tl.n);
    memcpy(buf + 4 * T->inst_base, T->inst, sizeof(float) * 8 * (size_t)n);
    if (T->dyn.id) rlUnloadTexture(T->dyn.id);
    T->dyn = upload(buf, texels > 0 ? texels : 1);
    free(buf);
  }
  free(tl.entries);
  T->build_ms = (float)(emscripten_get_now() - t0);
}

// --- fit ----------------------------------------------------------------------------------------------
// From the output end: the screen size sets how much wall is visible; the text must stay at a
// readable size, so the column narrows on narrow screens. The window of letters is the visible
// wall (plus a margin) divided by the shadow scale, about the fire's light.

void fit_layout(Scene *s) {
  View *v = &s->view;
  Page *P = &s->page;
  Scroll *sc = &s->scroll;
  int sw = s->input.width > 0 ? s->input.width : GetScreenWidth();
  int sh = s->input.height > 0 ? s->input.height : GetScreenHeight();
  float frac = sc->max > 0.0f ? sc->pos / sc->max : 0.0f;

  // Visible wall, measured square-on at the eye's distance (the slight upward look is ignored).
  float aspect = (sh > 0) ? (float)sw / (float)sh : 1.0f;
  float tan_v = tanf(0.5f * v->fovy * DEG2RAD);
  v->visible_h = 2.0f * v->eye.z * tan_v;
  v->visible_w = v->visible_h * aspect;
  v->px_per_m = (float)sw / v->visible_w;
  v->fit_w = sw; v->fit_h = sh;

  float avail = P->col_fill * v->visible_w;                     // m of wall for the column and its margins
  float edge_em = 2.0f * P->pad_em;
  float em = fminf(P->em_max, avail / (P->min_col_em + edge_em));
  P->em = em;
  float col_m = fminf(P->max_col_em * em, avail - edge_em * em);
  P->col_em = col_m / em;
  wrap_article(s);

  float win_m = v->visible_h * (1.0f + P->win_margin);          // wall metres the window spans
  P->win_em = win_m / em;
  P->lead_em = P->lead_frac * P->win_em;
  sc->max = fmaxf(0.0f, P->total_em + P->lead_em - P->end_frac * P->win_em);

  // Window on the wall: the column and margins, centred on the eye, spanning win_m around the
  // look target, projected onto the plane through the fire's resting centroid.
  Fire *f = &s->fire;
  float M = P->shadow_scale = f->base.z / (f->base.z - P->occ_z);
  Vector3 Lp = { f->base.x, f->base.y + f->light_y, f->base.z };
  float half = 0.5f * col_m + P->pad_em * em;
  float wall_y0 = v->target.y - 0.5f * win_m;
  P->x0 = Lp.x + (v->eye.x - half - Lp.x) / M;
  P->y0 = Lp.y + (wall_y0 - Lp.y) / M;
  P->w = 2.0f * half / M;
  P->h = win_m / M;

  build_instances(s);
  sc->pos = sc->prev = sc->target = frac * sc->max;
}

void text_frame(Scene *s, float scroll) {
  Text *T = &s->text;
  const Page *P = &s->page;
  T->offset_y = scroll * P->em / P->shadow_scale;
  T->band_lo = P->y0;
  T->band_hi = P->y0 + P->h;
  // Walking, the whole wall can be seen, not only the window the seated view had: the letters
  // cast their shadow wherever the fire's rays through them land. They only exist where the cave
  // has room for them (the rock hides the rest), so a wide band costs the tree walk, not the look.
  if (s->esc.free) { T->band_lo = -1.0e4f; T->band_hi = 1.0e4f; }
}
