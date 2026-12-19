// celery.c
// Celery Man enemy body: pose from the baked dance, skinning, and knife hits on per-bone capsules.
// No GL here, so the native sim build links it for the same hit results as the game.
#include "game.h"
#include "celery_data.h"
#include <math.h>

#define CM 0.01f   // the rig is in centimetres

// Capsule radius in metres of the bone that ends at each joint; 0 = no capsule. The head bone
// (Head to HeadEnd) is the crit zone; eyes and jaw sit inside it.
static const float bone_r[CELERY_NJ] = {
  0, 0, 0.14f, 0.14f, 0.14f, 0.06f, 0.06f, 0, 0.11f, 0, 0, 0,
  0.07f, 0.06f, 0.06f, 0.05f, 0.07f, 0.06f, 0.06f, 0.05f,
  0.10f, 0.08f, 0.07f, 0.05f, 0.04f, 0.10f, 0.08f, 0.07f, 0.05f, 0.04f,
};
#define CELERY_HEAD_END 8

// 3x4 row-major affine: rows of [R | t].
static void mul34(const float a[12], const float b[12], float o[12]) {
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 3; c++) o[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c];
    o[r * 4 + 3] = a[r * 4] * b[3] + a[r * 4 + 1] * b[7] + a[r * 4 + 2] * b[11] + a[r * 4 + 3];
  }
}

static Vector3 xform(const float m[12], const float p[3]) {
  return (Vector3){ m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3], m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
                    m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11] };
}

void celery_pose(float t, Vector3 feet, Vector3 face, CeleryPose *out) {
  // Held poses at 24 fps read as hand-drawn animation; the clip is baked at 30 fps.
  int f = (int)((int)floorf(t * 24.0f) * (30.0f / 24.0f)) % CELERY_NF;
  if (f < 0) f += CELERY_NF;  // motion-blur ghosts sample before t = 0
  const float *a = celery_anim + f * CELERY_FS;
  // World = feet + yaw (model +Z onto face) * CM * model.
  float fx = face.x, fz = face.z;
  const float w[12] = { fz * CM, 0, fx * CM, feet.x, 0, CM, 0, feet.y, -fx * CM, 0, fz * CM, feet.z };
  float g[CELERY_NJ][12];
  for (int i = 0; i < CELERY_NJ; i++) {
    const float *r = a + 3 + i * 9;   // column-major: r[0..2] is column 0
    const float *jp = celery_rest + i * 3;
    int p = celery_parent[i];
    float tr[3];
    for (int k = 0; k < 3; k++) tr[k] = p >= 0 ? jp[k] - celery_rest[p * 3 + k] : jp[k] + a[k];
    const float l[12] = { r[0], r[3], r[6], tr[0], r[1], r[4], r[7], tr[1], r[2], r[5], r[8], tr[2] };
    if (p >= 0) mul34(g[p], l, g[i]); else for (int k = 0; k < 12; k++) g[i][k] = l[k];
    float sk[12];
    for (int k = 0; k < 12; k++) sk[k] = g[i][k];
    for (int row = 0; row < 3; row++)
      sk[row * 4 + 3] -= g[i][row * 4] * jp[0] + g[i][row * 4 + 1] * jp[1] + g[i][row * 4 + 2] * jp[2];
    mul34(w, sk, out->skin[i]);
    out->joint[i] = xform(out->skin[i], jp);
  }
}

void celery_skin(const CeleryPose *p, float *pos) {
  for (int v = 0; v < CELERY_NV; v++) {
    const float *src = celery_pos + v * 3;
    Vector3 s = { 0, 0, 0 };
    for (int k = 0; k < 4; k++) {
      float wk = celery_weight[v * 4 + k];
      if (wk == 0.0f) continue;
      Vector3 q = xform(p->skin[celery_joint[v * 4 + k]], src);
      s.x += wk * q.x; s.y += wk * q.y; s.z += wk * q.z;
    }
    pos[v * 3] = s.x; pos[v * 3 + 1] = s.y; pos[v * 3 + 2] = s.z;
  }
}

// Closest points of a+s*u and c+t*v for s, t in [0, 1]; returns s, *dist the gap.
static float seg_seg(Vector3 a, Vector3 u, Vector3 c, Vector3 v, float *dist) {
  Vector3 w0 = Vector3Subtract(a, c);
  float A = Vector3DotProduct(u, u), B = Vector3DotProduct(u, v), C = Vector3DotProduct(v, v);
  float D = Vector3DotProduct(u, w0), E = Vector3DotProduct(v, w0);
  float den = A * C - B * B, s = 0.0f, t;
  if (den > 1e-12f) s = Clamp((B * E - C * D) / den, 0.0f, 1.0f);
  t = C > 1e-12f ? Clamp((B * s + E) / C, 0.0f, 1.0f) : 0.0f;
  if (A > 1e-12f) s = Clamp((B * t - D) / A, 0.0f, 1.0f);
  Vector3 d = Vector3Subtract(Vector3Add(a, Vector3Scale(u, s)), Vector3Add(c, Vector3Scale(v, t)));
  *dist = Vector3Length(d);
  return s;
}

// Entry fraction along a->b into the nearest bone capsule (2 = miss); *crit when it is the head.
float celery_hit(const CeleryPose *p, Vector3 a, Vector3 b, int *crit) {
  Vector3 dv = Vector3Subtract(b, a);
  float len = Vector3Length(dv), best = 2.0f;
  *crit = 0;
  if (len < 1e-6f) return best;
  for (int i = 1; i < CELERY_NJ; i++) {
    float r = bone_r[i];
    if (r == 0.0f) continue;
    Vector3 c = p->joint[celery_parent[i]];
    float d, s = seg_seg(a, dv, c, Vector3Subtract(p->joint[i], c), &d);
    if (d >= r) continue;
    // Back off from the closest point to where the segment crosses the capsule surface.
    float f = fmaxf(0.0f, s - sqrtf(r * r - d * d) / len);
    if (f < best) { best = f; *crit = i == CELERY_HEAD_END; }
  }
  return best;
}

int celery_vertex_count(void) { return CELERY_NV; }

const unsigned short *celery_indices(int *count) {
  *count = CELERY_NI;
  return celery_index;
}

int celery_bone_parent(int j) { return celery_parent[j]; }
