// kunai.c
// The kunai: a low-poly throwing knife built once from the proportions of the reference photo
// (fractions of the whole length, pommel ring outside to tip). Three parts:
//   blade  a diamond section with a spine ridge on each flat, split into inner flats and outer
//          honed bevels; widest a little ahead of the grip, tapering to the point
//   grip   an octagonal cord wrap with alternating rib rings, on a short steel neck
//   pommel a faceted ring with a rectangular section and a hole through it, in the blade's plane
// The mesh is pure data: knife.c uploads it for the draw, measurement/knife renders it on the CPU.
#include "kunai.h"
#include <math.h>
#include <stddef.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

// Whole length, pommel ring outside to tip.
#define KUNAI_HAND_SCALE 1.16f   // [chosen] sized so the ring clears the back of the fist (hand mesh ends 0.074 m behind the grip point)
#define KUNAI_LEN 0.29f          // [chosen] m: near the old tetrahedron's 0.25 m, a kunai's size in hand
// Stations along the length, as fractions of KUNAI_LEN from the pommel ring's outside.
#define KUNAI_RING_D 0.158f      // [doc] ring outer diameter / length (photo: 258 px of 1635)
#define KUNAI_GRIP_0 0.147f      // [doc] where the ring meets the neck
#define KUNAI_NECK_1 0.168f      // [chosen] where the steel neck disappears under the cord wrap
#define KUNAI_GRIP_1 0.380f      // [doc] where the cord wrap meets the blade's collar
#define KUNAI_WIDE 0.484f        // [doc] the blade's widest station
// Half sizes, as fractions of KUNAI_LEN.
#define KUNAI_RING_IN 0.0532f    // [doc] ring hole radius / length (photo: 174 px hole)
#define KUNAI_GRIP_R 0.0376f     // [doc] cord wrap radius / length (photo: ~123 px across)
#define KUNAI_COLLAR_W 0.0465f   // [doc] blade half width at the collar (photo: ~152 px)
#define KUNAI_WIDE_W 0.0660f     // [doc] blade half width at the widest station (photo: 216 px)
#define KUNAI_BLADE_T 0.30f      // [chosen] spine ridge height / blade half width: a thin diamond section
#define KUNAI_BEVEL_AT 0.55f     // [chosen] the bevel line, this far from the spine ridge to the edge
#define KUNAI_RIB 0.16f          // [chosen] rib rings: radius modulation of the cord wrap
#define KUNAI_GRIP_FLAT 0.86f    // [chosen] the wrap is slightly flattened along the blade's thickness

static int nt;
static KunaiTri *tris;

static void tri(const float a[3], const float b[3], const float c[3], int mat, const float out[3]) {
  // Wind counter-clockwise seen from the outside direction out.
  float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
  float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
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

// z of a length fraction, with the grip's middle at 0.
static float z_at(float f) { return (f - 0.5f * (KUNAI_GRIP_0 + KUNAI_GRIP_1)) * KUNAI_LEN; }

float kunai_tip_z(void) { return z_at(1.0f); }

// Blade cross-section at z, half width w: 8 points counter-clockwise seen from the tip, starting at
// the top spine ridge: ridge, bevel line, edge, bevel line, ridge, ...
static void blade_ring(float z, float w, float p[8][3]) {
  float t = w * KUNAI_BLADE_T;
  float bx = KUNAI_BEVEL_AT * w, by = (1.0f - KUNAI_BEVEL_AT) * t;
  const float s[8][2] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 1, -1 }, { 0, -1 }, { -1, -1 }, { -1, 0 }, { -1, 1 } };
  for (int k = 0; k < 8; k++) {
    int bevel = k & 1, edge = k == 2 || k == 6, ridge = k == 0 || k == 4;
    p[k][0] = s[k][0] * (bevel ? bx : edge ? w : 0.0f);
    p[k][1] = s[k][1] * (bevel ? by : ridge ? t : 0.0f);
    p[k][2] = z;
  }
}

static void blade(void) {
  // collar, widest, two stations on the taper, then the point
  const float f[4] = { KUNAI_GRIP_1, KUNAI_WIDE, 0.70f, 0.86f };
  const float w[4] = { KUNAI_COLLAR_W, KUNAI_WIDE_W, 0.0405f, 0.0215f };
  float r[4][8][3];
  for (int i = 0; i < 4; i++) blade_ring(z_at(f[i]), w[i] * KUNAI_LEN, r[i]);
  for (int i = 0; i < 3; i++)
    for (int k = 0; k < 8; k++) {
      int k1 = (k + 1) & 7;
      // Even k runs from a spine ridge to a bevel line (inner flat), odd k from there to an edge.
      int mat = (k & 1) ? KUNAI_BLADE_BEVEL : KUNAI_BLADE_FLAT;
      float out[3] = { r[i][k][0] + r[i][k1][0], r[i][k][1] + r[i][k1][1], 0.0f };
      quad(r[i][k], r[i][k1], r[i + 1][k1], r[i + 1][k], mat, out);
    }
  float tip[3] = { 0.0f, 0.0f, z_at(1.0f) };
  for (int k = 0; k < 8; k++) {
    int k1 = (k + 1) & 7;
    int mat = (k & 1) ? KUNAI_BLADE_BEVEL : KUNAI_BLADE_FLAT;
    float out[3] = { r[3][k][0] + r[3][k1][0], r[3][k][1] + r[3][k1][1], 0.3f };
    tri(r[3][k], r[3][k1], tip, mat, out);
  }
  // Collar cap, facing the grip.
  float c[3] = { 0.0f, 0.0f, r[0][0][2] }, back[3] = { 0.0f, 0.0f, -1.0f };
  for (int k = 1; k < 7; k++) tri(c, r[0][k], r[0][k + 1], KUNAI_BLADE_FLAT, back);
}

// Octagonal ring in the x-y plane.
static void oct_ring(float z, float rx, float ry, float p[8][3]) {
  for (int k = 0; k < 8; k++) {
    float a = (float)k * (PI / 4.0f) + PI / 8.0f;
    p[k][0] = rx * cosf(a); p[k][1] = ry * sinf(a); p[k][2] = z;
  }
}

// Sides between consecutive rings, and optionally the caps (a fan from the axis).
static void tube(float rings[][8][3], int n, const unsigned char mat[2], int cap_back, int cap_front) {
  for (int i = 0; i + 1 < n; i++)
    for (int k = 0; k < 8; k++) {
      int k1 = (k + 1) & 7;
      float out[3] = { rings[i][k][0] + rings[i][k1][0], rings[i][k][1] + rings[i][k1][1], 0.0f };
      quad(rings[i][k], rings[i][k1], rings[i + 1][k1], rings[i + 1][k], mat[i], out);
    }
  for (int e = 0; e < 2; e++) {
    if (!(e ? cap_front : cap_back)) continue;
    int i = e ? n - 1 : 0, m = e ? mat[n - 2] : mat[0];
    float c[3] = { 0.0f, 0.0f, rings[i][0][2] }, out[3] = { 0.0f, 0.0f, e ? 1.0f : -1.0f };
    for (int k = 1; k < 7; k++) tri(c, rings[i][k], rings[i][k + 1], m, out);
  }
}

static void grip(void) {
  // Ring 0: neck at the pommel; ring 1: neck under the wrap; rings 2..6: wrap stations, ribs alternate.
  enum { N = 7, WRAP = 5 };
  float rings[N][8][3];
  unsigned char mat[N - 1];
  float rg = KUNAI_GRIP_R * KUNAI_LEN;
  oct_ring(z_at(KUNAI_GRIP_0), rg * 0.70f, rg * 0.62f, rings[0]);
  oct_ring(z_at(KUNAI_NECK_1), rg * 0.80f, rg * 0.70f, rings[1]);
  mat[0] = KUNAI_STEEL;
  for (int i = 0; i < WRAP; i++) {
    float u = (float)i / (float)(WRAP - 1);
    float rib = (i & 1) ? 1.0f - KUNAI_RIB : 1.0f;
    float taper = 1.0f - 0.06f * u;   // the wrap narrows a little toward the blade
    oct_ring(z_at(KUNAI_NECK_1) + u * (z_at(KUNAI_GRIP_1) - z_at(KUNAI_NECK_1)), rg * rib * taper,
             rg * KUNAI_GRIP_FLAT * rib * taper, rings[2 + i]);
    mat[1 + i] = KUNAI_CORD;
  }
  tube(rings, N, mat, 0, 1);   // the neck's back sits inside the ring
}

static void ring(void) {
  // 10 segments around, a rectangular section (outer face, inner face, two flat sides): the hole runs along y.
  enum { S = 10 };
  float ro = 0.5f * KUNAI_RING_D * KUNAI_LEN, ri = KUNAI_RING_IN * KUNAI_LEN, h = 0.36f * (ro - ri);
  float zc = z_at(0.5f * KUNAI_RING_D);
  float v[S][4][3];
  for (int s = 0; s < S; s++) {
    float a = (float)s * (2.0f * PI / S), c = cosf(a), n = sinf(a);
    const float rr[4] = { ro, ro, ri, ri }, yy[4] = { h, -h, -h, h };
    for (int p = 0; p < 4; p++) {
      v[s][p][0] = rr[p] * c; v[s][p][1] = yy[p]; v[s][p][2] = zc + rr[p] * n;
    }
  }
  for (int s = 0; s < S; s++) {
    int s1 = (s + 1) % S;
    float am = ((float)s + 0.5f) * (2.0f * PI / S), c = cosf(am), n = sinf(am);
    // Outward per face of the section: radially out, -y, radially in, +y.
    const float out[4][3] = { { c, 0, n }, { 0, -1, 0 }, { -c, 0, -n }, { 0, 1, 0 } };
    for (int p = 0; p < 4; p++) {
      int p1 = (p + 1) & 3;
      quad(v[s][p], v[s][p1], v[s1][p1], v[s1][p], KUNAI_STEEL, out[p]);
    }
  }
}

int kunai_mesh(KunaiTri *out) {
  nt = 0;
  tris = out;
  ring();
  grip();
  blade();
  // Scale about the tip: the tip stays where the game has it (KNIFE_LEN ahead of the old
  // tetrahedron's base, in the palm), and the pommel ring ends past the back of the fist.
  float tip = z_at(1.0f), k = KUNAI_HAND_SCALE;
  for (int i = 0; i < nt; i++)
    for (int j = 0; j < 3; j++)
      for (int c = 0; c < 3; c++) tris[i].p[j][c] = c == 2 ? tip + (tris[i].p[j][2] - tip) * k : tris[i].p[j][c] * k;
  return nt;
}
