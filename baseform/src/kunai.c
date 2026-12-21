// kunai.c
// The kunai as a 3D version of the approved flat SVG (measurement/knife/kunai.svg): a thin flat
// stamped steel throwing knife. Proportions are fractions of the whole length L, u = 0 at the back
// of the pommel ring, u = 1 at the tip.
//   ring   12-sided flat steel ring, one plate thick, with a short flat collar into the grip
//   grip   slim cord wrap, a chamfered flattened section over the flat tang
//   blade  on each side a flat centre triangle, and upper and lower ground bevels sloping from the
//          grind lines and the centre ridge out to the sharp convex edge
// The mesh is pure data: knife.c uploads it for the draw, measurement/knife renders it on the CPU.
#include "kunai.h"
#include <math.h>
#include <stddef.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#define KUNAI_L 0.326f        // [chosen] m: tip to back of ring; leaves 0.076 m behind the grip point, past the fist's back (0.074 m)
#define KUNAI_HALF_T 0.0075f       // [chosen] steel plate half thickness / L (about 4.9 mm thick)
// Ring and collar, from kunai.svg (L_svg 1134 px, back of ring x = 31, centre line y = 120).
#define KUNAI_RING_U 0.0785f  // [doc] ring centre
#define KUNAI_RING_OUT 0.0785f // [doc] outer radius (89 px)
#define KUNAI_RING_IN 0.0529f // [doc] hole radius (60 px)
#define KUNAI_COLLAR_0 0.145f // [doc] collar start (x 196)
#define KUNAI_COLLAR_1 0.158f // [doc] collar end, where the wrap starts
#define KUNAI_COLLAR_W 0.032f // [doc] collar half width (36 px)
// Grip.
#define KUNAI_GRIP_0 0.158f   // [doc] wrap start (x 210)
#define KUNAI_GRIP_1 0.387f   // [doc] wrap end, the blade's heel (x 470)
#define KUNAI_GRIP_W 0.0370f  // [doc] wrap half width in the blade plane
#define KUNAI_GRIP_T 0.018f   // [chosen] wrap half thickness across the blade plane: a slim flattened wrap
#define KUNAI_GRIP_CHAMFER 0.35f // [chosen] chamfer of the wrap's section, as a share of its half thickness
// Blade.
#define KUNAI_HEEL_W 0.0370f  // [doc] blade half width at the heel
#define KUNAI_APEX_U 0.727f   // [doc] where the two grind lines meet on the centre line (x 855)

static int nt;
static KunaiTri *tris;

// Local frame: x = width, y = thickness, z = length. u along the length.
static float z_of(float u) { return u * KUNAI_L; }
static float xl(float w) { return w * KUNAI_L; }

static void tri(const float a[3], const float b[3], const float c[3], int mat, const float out[3]) {
  float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
  float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
  float area = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  if (area < 1e-12f) return;   // degenerate
  int flip = n[0] * out[0] + n[1] * out[1] + n[2] * out[2] < 0.0f;
  const float *p = flip ? c : b, *q = flip ? b : c;
  KunaiTri *t = &tris[nt++];
  for (int k = 0; k < 3; k++) { t->p[0][k] = a[k]; t->p[1][k] = p[k]; t->p[2][k] = q[k]; }
  t->mat = (unsigned char)mat;
}

static void quad(const float a[3], const float b[3], const float c[3], const float d[3], int mat, const float out[3]) {
  tri(a, b, c, mat, out);
  tri(a, c, d, mat, out);
}

static void pt(float p[3], float w, float t, float u) { p[0] = xl(w); p[1] = t * KUNAI_L; p[2] = z_of(u); }

float kunai_tip_z(void) { return z_of(1.0f); }

// The sharp outer edge from kunai.svg: the heel, the shoulder (x 552, y 46), then the cubic
// C 665 48, 860 65, 1165 120 sampled along u. Half width in units of L.
static const float EDGE[][2] = {
  { 0.387f, 0.0370f }, { 0.460f, 0.0653f }, { 0.510f, 0.0634f }, { 0.560f, 0.0603f }, { 0.610f, 0.0561f },
  { 0.660f, 0.0508f }, { 0.727f, 0.0428f }, { 0.775f, 0.0363f }, { 0.820f, 0.0298f }, { 0.865f, 0.0229f },
  { 0.910f, 0.0156f }, { 0.955f, 0.0080f }, { 1.000f, 0.0000f },
};
#define NEDGE ((int)(sizeof EDGE / sizeof EDGE[0]))

// Inner boundary of a bevel on side sy (+1/-1) of the plate, at station i: on the straight grind
// line from the heel corner to the apex until KUNAI_APEX_U, then on the centre ridge that drops
// from the plate face to the tip.
static void bevel_inner(int i, float sw, float sy, float p[3]) {
  float u = EDGE[i][0], h = KUNAI_HALF_T;
  if (u <= KUNAI_APEX_U + 1e-6f) {
    float w = KUNAI_HEEL_W * (KUNAI_APEX_U - u) / (KUNAI_APEX_U - KUNAI_GRIP_1);
    pt(p, sw * w, sy * h, u);
  } else {
    pt(p, 0.0f, sy * h * (1.0f - u) / (1.0f - KUNAI_APEX_U), u);
  }
}

static void blade(void) {
  float h = KUNAI_HALF_T;
  for (int sy = -1; sy <= 1; sy += 2) {
    // Face 1: the flat centre triangle.
    float a[3], b[3], c[3], out[3] = { 0, (float)sy, 0 };
    pt(a, KUNAI_HEEL_W, sy * h, KUNAI_GRIP_1);
    pt(b, -KUNAI_HEEL_W, sy * h, KUNAI_GRIP_1);
    pt(c, 0.0f, sy * h, KUNAI_APEX_U);
    tri(a, b, c, KUNAI_BLADE, out);
    // Faces 2 and 3: bevels on both edges.
    for (int sw = -1; sw <= 1; sw += 2)
      for (int i = 0; i + 1 < NEDGE; i++) {
        float i0[3], i1[3], e0[3], e1[3];
        bevel_inner(i, (float)sw, (float)sy, i0);
        bevel_inner(i + 1, (float)sw, (float)sy, i1);
        pt(e0, sw * EDGE[i][1], 0.0f, EDGE[i][0]);
        pt(e1, sw * EDGE[i + 1][1], 0.0f, EDGE[i + 1][0]);
        float o[3] = { (float)sw * 0.3f, (float)sy, 0.0f };
        quad(i0, i1, e1, e0, KUNAI_BLADE, o);
      }
  }
  // Heel face, toward the grip: the centre flats' back edge and the two heel edge lines.
  float p[6][3];
  pt(p[0], KUNAI_HEEL_W, h, KUNAI_GRIP_1);
  pt(p[1], KUNAI_HEEL_W, 0.0f, KUNAI_GRIP_1);
  pt(p[2], KUNAI_HEEL_W, -h, KUNAI_GRIP_1);
  pt(p[3], -KUNAI_HEEL_W, -h, KUNAI_GRIP_1);
  pt(p[4], -KUNAI_HEEL_W, 0.0f, KUNAI_GRIP_1);
  pt(p[5], -KUNAI_HEEL_W, h, KUNAI_GRIP_1);
  float back[3] = { 0, 0, -1 };
  for (int k = 1; k < 5; k++) tri(p[0], p[k], p[k + 1], KUNAI_BLADE, back);
}

// A chamfered, flattened box from u0 to u1: half width w, half thickness t.
static void box(float u0, float u1, float w, float t, float ch, int mat, int cap_back) {
  float s[8][2] = { { w, t - ch }, { w - ch, t }, { -w + ch, t }, { -w, t - ch },
                    { -w, -t + ch }, { -w + ch, -t }, { w - ch, -t }, { w, -t + ch } };
  float a[8][3], b[8][3];
  for (int k = 0; k < 8; k++) { pt(a[k], s[k][0], s[k][1], u0); pt(b[k], s[k][0], s[k][1], u1); }
  for (int k = 0; k < 8; k++) {
    int k1 = (k + 1) & 7;
    float out[3] = { a[k][0] + a[k1][0], a[k][1] + a[k1][1], 0.0f };
    if (fabsf(out[0]) + fabsf(out[1]) < 1e-9f) { out[0] = a[k][0]; out[1] = a[k][1]; }
    quad(a[k], a[k1], b[k1], b[k], mat, out);
  }
  for (int e = 0; e < 2; e++) {
    if (!e && !cap_back) continue;
    float (*r)[3] = e ? b : a, c[3] = { 0, 0, r[0][2] }, out[3] = { 0, 0, e ? 1.0f : -1.0f };
    for (int k = 1; k < 7; k++) tri(c, r[k], r[k + 1], mat, out);
  }
}

static void ring(void) {
  enum { S = 12 };
  float ro = KUNAI_RING_OUT, ri = KUNAI_RING_IN, h = KUNAI_HALF_T, uc = KUNAI_RING_U;
  float v[S][4][3];
  for (int s = 0; s < S; s++) {
    float a = (float)s * (2.0f * PI / S), c = cosf(a), n = sinf(a);
    const float rr[4] = { ro, ro, ri, ri }, yy[4] = { h, -h, -h, h };
    for (int p = 0; p < 4; p++) pt(v[s][p], rr[p] * c, yy[p], uc + rr[p] * n);
  }
  for (int s = 0; s < S; s++) {
    int s1 = (s + 1) % S;
    float am = ((float)s + 0.5f) * (2.0f * PI / S), c = cosf(am), n = sinf(am);
    const float out[4][3] = { { c, 0, n }, { 0, -1, 0 }, { -c, 0, -n }, { 0, 1, 0 } };
    for (int p = 0; p < 4; p++) quad(v[s][p], v[s][(p + 1) & 3], v[s1][(p + 1) & 3], v[s1][p], KUNAI_STEEL, out[p]);
  }
}

int kunai_mesh(KunaiTri *out) {
  nt = 0;
  tris = out;
  ring();
  box(KUNAI_COLLAR_0, KUNAI_COLLAR_1, KUNAI_COLLAR_W, KUNAI_HALF_T, 0.0015f, KUNAI_STEEL, 0);
  box(KUNAI_GRIP_0, KUNAI_GRIP_1, KUNAI_GRIP_W, KUNAI_GRIP_T, KUNAI_GRIP_T * KUNAI_GRIP_CHAMFER, KUNAI_CORD, 1);
  blade();
  return nt;
}
