// kunai.c
// The kunai: a simple low-poly throwing knife from the proportions of the reference photo
// (fractions of the whole length, pommel ring outside to tip). Three parts:
//   blade  a 4-plane diamond spearhead: one ridge down the top and bottom, sloping straight to the
//          left and right edges; widest at a shoulder close to the grip, short heel back to the grip
//   grip   a straight octagonal cord wrap
//   pommel a faceted ring with a rectangular section and a hole through it, joined straight to the grip
// The mesh is pure data: knife.c uploads it for the draw, measurement/knife renders it on the CPU.
#include "kunai.h"
#include <math.h>
#include <stddef.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

// Whole length, pommel ring outside to tip.
#define KUNAI_HAND_SCALE 1.16f   // [chosen] sized so the ring clears the back of the fist (hand mesh ends 0.074 m behind the grip point)
#define KUNAI_LEN 0.29f          // [chosen] m: the kunai's length before the hand scale
// Stations along the length, as fractions of KUNAI_LEN from the pommel ring's outside.
#define KUNAI_RING_D 0.17f       // [chosen] ring outer diameter / length (photo: 258 px of 1635 = 0.158)
#define KUNAI_GRIP_0 0.155f      // [chosen] where the grip meets the ring, just inside the ring's front
#define KUNAI_GRIP_1 0.395f      // [chosen] where the grip meets the blade: ring 15.5%, grip 24%, blade 60.5%
#define KUNAI_SHOULDER 0.15f     // [chosen] the widest station, this far along the blade from the grip
// Half sizes, as fractions of KUNAI_LEN.
#define KUNAI_RING_IN 0.056f     // [doc] ring hole radius / length (photo: 174 px hole = 0.053)
#define KUNAI_GRIP_R 0.0475f     // [chosen] cord wrap radius / length: width ~9.5% of the length
#define KUNAI_HEEL_W 0.052f      // [chosen] blade half width where it meets the grip
#define KUNAI_WIDE_W 0.0775f     // [chosen] blade half width at the shoulder: width ~15.5% of the length
#define KUNAI_BLADE_T 0.26f      // [chosen] ridge height / blade half width: a thin diamond section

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

// Diamond section at z, half width w: top ridge, right edge, bottom ridge, left edge.
static void diamond(float z, float w, float p[4][3]) {
  float t = w * KUNAI_BLADE_T;
  const float s[4][2] = { { 0, t }, { w, 0 }, { 0, -t }, { -w, 0 } };
  for (int k = 0; k < 4; k++) { p[k][0] = s[k][0]; p[k][1] = s[k][1]; p[k][2] = z; }
}

static void blade(void) {
  float heel[4][3], sh[4][3], tip[3] = { 0.0f, 0.0f, z_at(1.0f) };
  float blade_len = 1.0f - KUNAI_GRIP_1;
  diamond(z_at(KUNAI_GRIP_1), KUNAI_HEEL_W * KUNAI_LEN, heel);
  diamond(z_at(KUNAI_GRIP_1 + KUNAI_SHOULDER * blade_len), KUNAI_WIDE_W * KUNAI_LEN, sh);
  for (int k = 0; k < 4; k++) {
    int k1 = (k + 1) & 3;
    float out[3] = { sh[k][0] + sh[k1][0], sh[k][1] + sh[k1][1], 0.0f };
    quad(heel[k], heel[k1], sh[k1], sh[k], KUNAI_BLADE, out);   // heel: grip to shoulder
    out[2] = 0.3f;
    tri(sh[k], sh[k1], tip, KUNAI_BLADE, out);                  // shoulder to tip
  }
  // Heel cap, facing the grip.
  float c[3] = { 0.0f, 0.0f, heel[0][2] }, back[3] = { 0.0f, 0.0f, -1.0f };
  tri(c, heel[0], heel[1], KUNAI_BLADE, back);
  tri(c, heel[2], heel[3], KUNAI_BLADE, back);
}

static void grip(void) {
  // One straight octagonal prism from the ring to the blade.
  float a[8][3], b[8][3], rg = KUNAI_GRIP_R * KUNAI_LEN;
  for (int k = 0; k < 8; k++) {
    float t = (float)k * (PI / 4.0f) + PI / 8.0f;
    a[k][0] = b[k][0] = rg * cosf(t);
    a[k][1] = b[k][1] = rg * 0.9f * sinf(t);
    a[k][2] = z_at(KUNAI_GRIP_0);
    b[k][2] = z_at(KUNAI_GRIP_1);
  }
  for (int k = 0; k < 8; k++) {
    int k1 = (k + 1) & 7;
    float out[3] = { a[k][0] + a[k1][0], a[k][1] + a[k1][1], 0.0f };
    quad(a[k], a[k1], b[k1], b[k], KUNAI_CORD, out);
  }
  // Front cap against the blade; the back end sits inside the ring.
  float c[3] = { 0.0f, 0.0f, b[0][2] }, fwd[3] = { 0.0f, 0.0f, 1.0f };
  for (int k = 1; k < 7; k++) tri(c, b[k], b[k + 1], KUNAI_CORD, fwd);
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
