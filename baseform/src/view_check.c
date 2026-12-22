// view_check.c
// Native check of the first-person knife view model (not part of the web build; see view_check.sh).
// player_rig.c and update.c are compiled unchanged; raylib's drawing calls are stubbed.
//   view_check                 every frame of every move: joint limits, knife-hand penetration, knife attached until the release
//   view_check -v              the same, naming each failing frame
//   view_check keys            per key: the degrees the wrist's range turns the hand, and the back-of-hand direction and elbow swing that need none
//   view_check keys emit       every track as C source with those written in (~/sequences/knife_refs/polish2/bake_keys.py pastes it into player_rig.c)
//   view_check bench              microseconds per player_rig_view
//   view_check probe              stdin: `C` clears the aim's tracks, `R|L t p3 d3 n3 g spin ax curl lunge flip shift swv spread side roll drop pose` adds a key, `P n a20` sets row n of hand_pose, `E t` prints that frame (screen places, limits, pen, gap), `D out.obj` dumps it
//   view_check dump <clip> <s> out.obj    one held frame of a clip as an OBJ (arms + knife) and out.obj.frame (the hand joints' axes)
// Per frame:
//   limits   every joint angle of both arms inside the LIM_ ranges of player_rig.c (wrist, forearm turn, elbow, fingers,
//            thumb), the thumb's pad facing the grip, its tip out of the palm, no finger bone more than SELF_TOL inside
//            the palm or another digit.
//   pen      no triangle of the drawn knife, its section thinned by SKIN_TOL (the give of skin), crosses a triangle of
//            either arm's mesh. "raw" counts the frames where the unthinned knife does (contact shows there too).
//   attach   while the game says the hand has the knife: it is drawn in the hand and touches it (gap under TOUCH_TOL);
//            a throw's knife stays so until KNIFE_RELEASE of the throw clip, and on the first frame after it the drawn
//            projectile is the knife in that frame's hand.
//   bend     in the aim's hold the hand continues the forearm: no more than BEND_TOL between them.
#define VIEW_CLIP_QUAL
#include "player_rig.c"
#include "kunai.h"
#include <stdio.h>
#include <time.h>

void DrawMesh(Mesh mesh, Material material, Matrix transform) { (void)mesh; (void)material; (void)transform; }
int GetShaderLocation(Shader shader, const char *name) { (void)shader; (void)name; return -1; }
Material LoadMaterialDefault(void) { static MaterialMap maps[12]; return (Material){ .maps = maps }; }
Shader LoadShaderFromMemory(const char *vs, const char *fs) { (void)vs; (void)fs; return (Shader){ 0 }; }
void SetShaderValue(Shader shader, int loc, const void *value, int type) { (void)shader; (void)loc; (void)value; (void)type; }
void SetShaderValueV(Shader shader, int loc, const void *value, int type, int count) { (void)shader; (void)loc; (void)value; (void)type; (void)count; }
void UploadMesh(Mesh *mesh, bool dynamic) { (void)mesh; (void)dynamic; }
void bvh_build(Bvh *b, const Tri *tris, int n) { (void)b; (void)tris; (void)n; }
float GetFrameTime(void) { return 0.0f; }
int GetScreenWidth(void) { return 0; }
int GetScreenHeight(void) { return 0; }
bool IsKeyDown(int key) { (void)key; return false; }
bool IsKeyPressed(int key) { (void)key; return false; }
bool IsKeyReleased(int key) { (void)key; return false; }
bool IsMouseButtonPressed(int button) { (void)button; return false; }
bool IsMouseButtonDown(int button) { (void)button; return false; }
void rlUpdateTexture(unsigned int id, int x, int y, int w, int h, int format, const void *data) { (void)id; (void)x; (void)y; (void)w; (void)h; (void)format; (void)data; }

static const Vector3 EYE = { 0, 0, 0 }, RIGHT = { 1, 0, 0 }, UP = { 0, 1, 0 }, FWD = { 0, 0, -1 };
static KunaiTri ktri[KUNAI_MAX_TRIS];
static int kn;
static float wp[SOMA77_NV][3];

static void skin(void) {
  for (int v = 0; v < SOMA77_NV; v++) {
    const float *p = soma77_pos + 3 * v, *w = soma77_weight + 4 * v;
    float o[3] = { 0, 0, 0 };
    for (int k = 0; k < 4; k++) {
      if (w[k] == 0.0f) continue;
      const float *m = rig.view_bone[soma77_joint[4 * v + k]];
      for (int r = 0; r < 3; r++) o[r] += w[k] * (m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3]);
    }
    wp[v][0] = o[0]; wp[v][1] = o[1]; wp[v][2] = o[2];
  }
}
// Joint j's matrix to the world in the last view pose: its skinning matrix times its bind matrix.
static void joint_world(int j, float m[12]) {
  const float *ib = soma77_inv_bind + j * 12;
  float hb[12];
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 3; c++) hb[r * 4 + c] = ib[c * 4 + r];
    hb[r * 4 + 3] = -(ib[r] * ib[3] + ib[4 + r] * ib[7] + ib[8 + r] * ib[11]);
  }
  mul34(rig.view_bone[j], hb, m);
}
static int arm_tri(int t) {   // 0 none, 1 right, 2 left: all three corners led by joints of one arm
  int side = 0;
  for (int c = 0; c < 3; c++) {
    int v = soma77_index[3 * t + c], best = 0;
    for (int k = 1; k < 4; k++) if (soma77_weight[4 * v + k] > soma77_weight[4 * v + best]) best = k;
    int j = soma77_joint[4 * v + best];
    int s = j >= SOMA77_RIGHT_SHOULDER + 1 && j < SOMA77_RIGHT_SHOULDER + 1 + VIEW_ARM ? 1 : j >= VIEW_LEFT_ARM && j < VIEW_LEFT_ARM + VIEW_ARM ? 2 : 0;
    if (!s || (side && s != side)) return 0;
    side = s;
  }
  return side;
}
static void dump_obj(const char *path, const Vector3 v[4], int knife) {
  FILE *f = fopen(path, "w");
  skin();
  for (int i = 0; i < SOMA77_NV; i++) fprintf(f, "v %f %f %f\n", wp[i][0], wp[i][1], wp[i][2]);
  Vector3 o = Vector3Subtract(v[0], Vector3Scale(v[1], kunai_tip_z()));
  for (int i = 0; i < kn; i++) for (int c = 0; c < 3; c++) {
    const float *p = ktri[i].p[c];
    fprintf(f, "v %f %f %f\n", o.x + v[2].x * p[0] + v[3].x * p[1] + v[1].x * p[2], o.y + v[2].y * p[0] + v[3].y * p[1] + v[1].y * p[2], o.z + v[2].z * p[0] + v[3].z * p[1] + v[1].z * p[2]);
  }
  for (int t = 0; t < RIG_MESH_NT; t++) { int s = arm_tri(t); if (s) fprintf(f, "g arm%d\nf %d %d %d\n", s, soma77_index[3 * t] + 1, soma77_index[3 * t + 1] + 1, soma77_index[3 * t + 2] + 1); }
  if (knife) for (int i = 0; i < kn; i++) fprintf(f, "g knife%d\nf %d %d %d\n", ktri[i].mat, SOMA77_NV + 3 * i + 1, SOMA77_NV + 3 * i + 2, SOMA77_NV + 3 * i + 3);
  fclose(f);
  // The two hand joints' frames (origin, then the x, y, z axes; right hand first), for hand-local views; then
  // per hand the knuckle and the tip of index, middle, ring, pinky, and the thumb's tip (18 rows).
  char fp[512];
  snprintf(fp, sizeof fp, "%s.frame", path);
  f = fopen(fp, "w");
  for (int h = 0; h < 2; h++) {
    float m[12];
    joint_world(h ? VIEW_LEFT_ARM + 2 : SOMA77_RIGHT_SHOULDER + 3, m);
    fprintf(f, "%f %f %f\n", m[3], m[7], m[11]);
    for (int c = 0; c < 3; c++) fprintf(f, "%f %f %f\n", m[c], m[4 + c], m[8 + c]);
  }
  for (int h = 0; h < 2; h++) {
    int hand = h ? VIEW_LEFT_ARM + 2 : SOMA77_RIGHT_SHOULDER + 3;
    float m[12];
    for (int d = 0; d < 4; d++) for (int e = 0; e < 2; e++) { joint_world(hand + 5 + 5 * d + (e ? 4 : 1), m); fprintf(f, "%f %f %f\n", m[3], m[7], m[11]); }
    joint_world(hand + 4, m);
    fprintf(f, "%f %f %f\n", m[3], m[7], m[11]);
  }
  fclose(f);
}


#define ANG_TOL 0.5f      // degrees past a range that still passes: float noise of the decomposition
#define SKIN_TOL 0.0025f  // m the knife's section is thinned by for the penetration test
#define SELF_TOL 0.006f   // m a digit's bone may sit inside the palm or another digit (the proxies are rounder than the mesh)
#define TOUCH_TOL 0.004f  // m between the knife and the nearest part of the hand that still counts as held
#define BEND_TOL 15.0f    // [chosen] degrees between the hand and the forearm in the aim's hold: LIM_WRIST_ alone lets a hold through that no arm would keep
#define FPS 60.0f

static int verbose;
typedef struct { const char *name; int frames, lim, pen, raw, att, shown, deep_j; float deep, turn, lift, gap, jump, flex[2], dev[2], pron[2]; } Tally;
static void tally_init(Tally *t, const char *name) { *t = (Tally){ .name = name, .flex = { 1e9f, -1e9f }, .dev = { 1e9f, -1e9f }, .pron = { 1e9f, -1e9f } }; }

static int out_of(float v, float lo, float hi) { return v < lo - ANG_TOL || v > hi + ANG_TOL; }
#define FAIL(...) do { n++; if (verbose) { printf("    " __VA_ARGS__); printf("\n"); } } while (0)

// Degrees between the right forearm's line and the hand's.
static float wrist_bend(void) {
  const float (*q)[4] = rig.view_lq[1], *ow = soma77_offset + (SOMA77_RIGHT_SHOULDER + 3) * 3, along[3] = { -1.0f, 0.0f, 0.0f };
  float gf[4], gh[4], f[3], h[3];
  qmul(q[0], q[1], gf);
  qmul(gf, q[2], gh);
  qrot(gf, ow, f);
  norm3(f);
  qrot(gh, along, h);
  return acosf(fminf(fmaxf(f[0] * h[0] + f[1] * h[1] + f[2] * h[2], -1.0f), 1.0f)) / DEG;
}

// One arm's joint angles against the ranges; the arm as a right arm. Returns the count of violations.
static int check_limits(int left, Tally *tl) {
  int n = 0, ua = left ? VIEW_LEFT_ARM : SOMA77_RIGHT_SHOULDER + 1;
  float q[VIEW_ARM][4];
  memcpy(q, rig.view_lq[left ? 0 : 1], sizeof q);
  if (left) for (int i = 0; i < VIEW_ARM; i++) { q[i][1] = -q[i][1]; q[i][2] = -q[i][2]; }
  float oe[3], ow[3], e[3], w[3], v[3], gf[4], gh[4], a[3];
  memcpy(oe, soma77_offset + (ua + 1) * 3, sizeof oe);
  memcpy(ow, soma77_offset + (ua + 2) * 3, sizeof ow);
  if (left) { oe[0] = -oe[0]; ow[0] = -ow[0]; }
  static const float zero[3] = { 0, 0, 0 };
  qrot(q[0], oe, e);
  qmul(q[0], q[1], gf);
  qrot(gf, ow, v);
  for (int r = 0; r < 3; r++) w[r] = e[r] + v[r];
  qmul(gf, q[2], gh);
  wrist_angles(zero, e, w, gh, a, 0, 1.0f);
  const char *side = left ? "left" : "right";
  if (out_of(a[0], -LIM_SUPINATE, LIM_PRONATE)) FAIL("%s forearm turn %.1f", side, a[0]);
  float lf = a[1] > 0.0f ? LIM_WRIST_FLEX : LIM_WRIST_EXT, ld = a[2] > 0.0f ? LIM_WRIST_RADIAL : LIM_WRIST_ULNAR;
  if (sqrtf(a[1] * a[1] / (lf * lf) + a[2] * a[2] / (ld * ld)) > 1.0f + ANG_TOL / 20.0f) FAIL("%s wrist flex %.1f dev %.1f", side, a[1], a[2]);
  float ed = -(e[0] * (w[0] - e[0]) + e[1] * (w[1] - e[1]) + e[2] * (w[2] - e[2])) / (norm3(oe) * norm3(ow));
  float elbow = 180.0f - acosf(fminf(fmaxf(ed, -1.0f), 1.0f)) / DEG;   // 0 straight
  if (out_of(elbow, 0.0f, LIM_ELBOW)) FAIL("%s elbow %.1f", side, elbow);
  if (!left) {
    tl->pron[0] = fminf(tl->pron[0], a[0]); tl->pron[1] = fmaxf(tl->pron[1], a[0]);
    tl->flex[0] = fminf(tl->flex[0], a[1]); tl->flex[1] = fmaxf(tl->flex[1], a[1]);
    tl->dev[0] = fminf(tl->dev[0], a[2]); tl->dev[1] = fmaxf(tl->dev[1], a[2]);
  }
  // Fingers: the metacarpal still, the knuckle = splay about y then flexion about z, the two joints pure flexion.
  float fp[4][4][3], tp[4][3];
  for (int f = 0; f < 4; f++) {
    const float (*d)[4] = q + 3 + 4 + 5 * f;
    static const float lo[3] = { LIM_MCP_LO, LIM_PIP_LO, LIM_DIP_LO }, hi[3] = { LIM_MCP_HI, LIM_PIP_HI, LIM_DIP_HI };
    static const char *nm[3] = { "knuckle", "middle", "end" };
    if (fabsf(d[0][3]) < 0.999f || fabsf(d[4][3]) < 0.999f) FAIL("%s finger %d metacarpal or tip turned", side, f);
    float acc[4];
    const float *o = soma77_offset + (SOMA77_RIGHT_SHOULDER + 8 + 5 * f) * 3;
    for (int r = 0; r < 3; r++) fp[f][0][r] = o[r] + o[3 + r];
    memcpy(acc, d[1], sizeof acc);
    for (int j = 0; j < 3; j++) {
      float flex = 2.0f * atan2f(d[1 + j][2], d[1 + j][3]) / DEG, splay = 2.0f * atan2f(d[1 + j][1], d[1 + j][3]) / DEG;
      float off = j ? hypotf(d[1 + j][0], d[1 + j][1]) : fabsf(d[1][0] - sinf(0.5f * splay * DEG) * sinf(0.5f * flex * DEG));
      if (out_of(flex, lo[j], hi[j])) FAIL("%s finger %d %s %.1f", side, f, nm[j], flex);
      if (off > 0.01f) FAIL("%s finger %d %s off its axis %.3f", side, f, nm[j], off);
      if (!j && out_of(splay, -LIM_SPLAY, LIM_SPLAY)) FAIL("%s finger %d splay %.1f", side, f, splay);
      qrot(acc, o + 6 + 3 * j, v);
      for (int r = 0; r < 3; r++) fp[f][j + 1][r] = fp[f][j][r] + v[r];
      if (j < 2) qmul(acc, d[2 + j], acc);
    }
  }
  // Thumb.
  {
    const float (*d)[4] = q + 3;
    const float *o1 = soma77_offset + (SOMA77_RIGHT_SHOULDER + 4) * 3, *o2 = o1 + 3;
    float v0[3] = { o2[0], o2[1], o2[2] }, l = norm3(v0), m[3], p0[3] = { v0[1] * v0[0], v0[1] * v0[1] - 1.0f, v0[1] * v0[2] }, p1[3], acc[4];
    norm3(p0);
    qrot(d[0], v0, m);
    qrot(d[0], p0, p1);
    float palmar = asinf(fminf(fmaxf(-m[1], -1.0f), 1.0f)) / DEG, radial = atan2f(m[2], -m[0]) / DEG;
    if (out_of(palmar, LIM_THUMB_PALMAR_LO, LIM_THUMB_PALMAR_HI)) FAIL("%s thumb metacarpal below the palm %.1f", side, palmar);
    if (out_of(radial, LIM_THUMB_RADIAL_LO, LIM_THUMB_RADIAL_HI)) FAIL("%s thumb metacarpal to the side %.1f", side, radial);
    float c[3] = { HAND_GRIP_X - o1[0] - l * m[0], HAND_FACE_Y - o1[1] - l * m[1], HAND_GRIP_Z - o1[2] - l * m[2] };
    float cm = c[0] * m[0] + c[1] * m[1] + c[2] * m[2];
    for (int r = 0; r < 3; r++) c[r] -= cm * m[r];
    norm3(c);
    float pad = acosf(fminf(fmaxf(p1[0] * c[0] + p1[1] * c[1] + p1[2] * c[2], -1.0f), 1.0f)) / DEG;
    if (pad > LIM_THUMB_PAD + ANG_TOL) FAIL("%s thumb pad %.1f degrees from facing the grip", side, pad);
    float f2 = 2.0f * atan2f(d[1][2], d[1][3]) / DEG, f3 = 2.0f * atan2f(d[2][2], d[2][3]) / DEG;
    if (out_of(f2, LIM_THUMB_MCP_LO, LIM_THUMB_MCP_HI)) FAIL("%s thumb knuckle %.1f", side, f2);
    if (out_of(f3, LIM_THUMB_IP_LO, LIM_THUMB_IP_HI)) FAIL("%s thumb end joint %.1f", side, f3);
    if (hypotf(d[1][0], d[1][1]) > 0.01f || hypotf(d[2][0], d[2][1]) > 0.01f) FAIL("%s thumb joint off its axis", side);
    memcpy(tp[0], o1, sizeof tp[0]);
    memcpy(acc, d[0], sizeof acc);
    for (int j = 1; j < 4; j++) {
      qrot(acc, o1 + 3 * j, v);
      for (int r = 0; r < 3; r++) tp[j][r] = tp[j - 1][r] + v[r];
      if (j < 3) qmul(acc, d[j], acc);
    }
    // Folded into the palm: the tip under the palm with no room for a finger or a grip between.
    if (tp[3][0] > palm_lo[0] && tp[3][0] < palm_hi[0] && tp[3][2] > palm_lo[2] && tp[3][2] < 0.03f && tp[3][1] > palm_lo[1] - 0.017f)
      FAIL("%s thumb tip folded into the palm (%.3f %.3f %.3f)", side, tp[3][0], tp[3][1], tp[3][2]);
  }
  // No bone deep in the palm or in another digit.
  for (int f = -1; f < 4; f++) for (int s = 1; s < 3; s++) for (int i = 0; i < 3; i++) {
    const float (*p)[3] = f < 0 ? tp : fp[f];
    float t = 0.3f + 0.35f * (float)i, at[3], r = f < 0 ? thumb_r[s] : finger_r[s];
    for (int k = 0; k < 3; k++) at[k] = p[s][k] + (p[s + 1][k] - p[s][k]) * t;
    float pd = palm_dist_to(at, f < 0 ? palm_lo[1] : PALM_HOLLOW_Y);
    if (pd < r - SELF_TOL) FAIL("%s digit %d bone %d in the palm by %.4f", side, f, s, r - pd);
    if (f < 0) for (int g = 0; g < 4; g++) for (int b = 0; b < 3; b++)
      if (seg_dist(at, fp[g][b], fp[g][b + 1]) < r + finger_r[b] - SELF_TOL) FAIL("%s thumb bone %d in finger %d by %.4f", side, s, g, r + finger_r[b] - seg_dist(at, fp[g][b], fp[g][b + 1]));
  }
  return n;
}

// m between the knife and the nearest part of the right hand's proxies (digits and the palm's underside).
static float knife_gap(void) {
  float q[VIEW_ARM][4], gap = 1e9f;
  memcpy(q, rig.view_lq[1], sizeof q);
  for (int f = -1; f < 4; f++) {
    const float (*d)[4] = q + 3 + (f < 0 ? 0 : 5 + 5 * f);
    const float *o = soma77_offset + (SOMA77_RIGHT_SHOULDER + (f < 0 ? 4 : 9 + 5 * f)) * 3;
    float p[4][3], acc[4], v[3];
    if (f < 0) memcpy(p[0], o, sizeof p[0]); else for (int r = 0; r < 3; r++) p[0][r] = o[r - 3] + o[r];
    memcpy(acc, d[0], sizeof acc);
    for (int j = 1; j < 4; j++) {
      qrot(acc, o + 3 * j, v);
      for (int r = 0; r < 3; r++) p[j][r] = p[j - 1][r] + v[r];
      if (j < 3) qmul(acc, d[j], acc);
    }
    for (int s = 0; s < 3; s++) for (int i = 0; i < 3; i++) {
      float t = 0.3f + 0.35f * (float)i, at[3];
      for (int k = 0; k < 3; k++) at[k] = p[s][k] + (p[s + 1][k] - p[s][k]) * t;
      gap = fminf(gap, knife_dist(&rig.view_kn, at) - (f < 0 ? thumb_r[s] : finger_r[s]));
    }
  }
  for (int i = 0; i <= 8; i++) for (int j = 0; j <= 8; j++) {
    float at[3] = { palm_lo[0] + (palm_hi[0] - palm_lo[0]) * (float)i / 8.0f, palm_lo[1], palm_lo[2] + (palm_hi[2] - palm_lo[2]) * (float)j / 8.0f };
    gap = fminf(gap, knife_dist(&rig.view_kn, at));
  }
  return gap;
}

// m the deepest vertex of the right arm's mesh sits inside the knife's solid (0 or less: none inside); *joint its leading joint.
static float knife_depth(int *joint) {
  float m[12], deep = 0.0f;
  joint_world(SOMA77_RIGHT_SHOULDER + 3, m);
  for (int v = 0; v < SOMA77_NV; v++) {
    int best = 0;
    for (int k = 1; k < 4; k++) if (soma77_weight[4 * v + k] > soma77_weight[4 * v + best]) best = k;
    int j = soma77_joint[4 * v + best];
    if (j < SOMA77_RIGHT_SHOULDER + 2 || j >= SOMA77_RIGHT_SHOULDER + 1 + VIEW_ARM) continue;
    float d[3] = { wp[v][0] - m[3], wp[v][1] - m[7], wp[v][2] - m[11] }, l[3];
    for (int c = 0; c < 3; c++) l[c] = m[c] * d[0] + m[4 + c] * d[1] + m[8 + c] * d[2];
    float in = -knife_dist(&rig.view_kn, l);
    if (in > deep) { deep = in; *joint = j - SOMA77_RIGHT_SHOULDER; }
  }
  return deep;
}

// m from the skin of a right digit's last bone (f: -1 the thumb, 0 the index ...) to the knife's surface, negative inside: the mesh's
// triangles led by its last two joints, sampled, since the nearest point is seldom a vertex of so coarse a mesh.
static float pad_gap(int f) {
  int last = SOMA77_RIGHT_SHOULDER + (f < 0 ? 7 : 12 + 5 * f);
  float m[12], gap = 1e9f;
  joint_world(SOMA77_RIGHT_SHOULDER + 3, m);
  for (int t = 0; t < RIG_MESH_NT; t++) {
    float c[3][3];
    int in = 1;
    for (int k = 0; k < 3 && in; k++) {
      int v = soma77_index[3 * t + k], best = 0;
      for (int i = 1; i < 4; i++) if (soma77_weight[4 * v + i] > soma77_weight[4 * v + best]) best = i;
      int j = soma77_joint[4 * v + best];
      in = j == last || j == last - 1;
      float d[3] = { wp[v][0] - m[3], wp[v][1] - m[7], wp[v][2] - m[11] };
      for (int r = 0; r < 3; r++) c[k][r] = m[r] * d[0] + m[4 + r] * d[1] + m[8 + r] * d[2];
    }
    for (int a = 0; in && a <= 8; a++) for (int b = 0; a + b <= 8; b++) {
      float x = (float)a / 8.0f, y = (float)b / 8.0f, p[3];
      for (int r = 0; r < 3; r++) p[r] = c[0][r] + (c[1][r] - c[0][r]) * x + (c[2][r] - c[0][r]) * y;
      gap = fminf(gap, knife_dist(&rig.view_kn, p));
    }
  }
  return gap;
}

// Segment a-b through triangle t (Moller-Trumbore).
static int seg_tri(const float a[3], const float b[3], const float t[3][3]) {
  float d[3], e1[3], e2[3], h[3], s[3], qv[3];
  for (int r = 0; r < 3; r++) { d[r] = b[r] - a[r]; e1[r] = t[1][r] - t[0][r]; e2[r] = t[2][r] - t[0][r]; s[r] = a[r] - t[0][r]; }
  h[0] = d[1] * e2[2] - d[2] * e2[1]; h[1] = d[2] * e2[0] - d[0] * e2[2]; h[2] = d[0] * e2[1] - d[1] * e2[0];
  float det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
  if (fabsf(det) < 1e-14f) return 0;
  float u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) / det;
  if (u < 0.0f || u > 1.0f) return 0;
  qv[0] = s[1] * e1[2] - s[2] * e1[1]; qv[1] = s[2] * e1[0] - s[0] * e1[2]; qv[2] = s[0] * e1[1] - s[1] * e1[0];
  float v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) / det;
  if (v < 0.0f || u + v > 1.0f) return 0;
  float k = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) / det;
  return k >= 0.0f && k <= 1.0f;
}
static int tri_tri(const float a[3][3], const float b[3][3]) {
  for (int i = 0; i < 3; i++) if (seg_tri(a[i], a[(i + 1) % 3], b) || seg_tri(b[i], b[(i + 1) % 3], a)) return 1;
  return 0;
}

// Pairs of (knife triangle, arm triangle) that cross; the knife's section thinned by tol. v as player_rig_view gives it.
static int knife_cuts(const Vector3 v[4], float tol, int *where) {
  static float kt[KUNAI_MAX_TRIS][3][3], at[RIG_MESH_NT][3][3], klo[KUNAI_MAX_TRIS][3], khi[KUNAI_MAX_TRIS][3];
  static int side[RIG_MESH_NT], init;
  if (!init) { for (int t = 0; t < RIG_MESH_NT; t++) side[t] = arm_tri(t); init = 1; }
  float ks = Vector3Length(v[1]), lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
  Vector3 o = Vector3Subtract(v[0], Vector3Scale(v[1], kunai_tip_z()));
  for (int i = 0; i < kn; i++) for (int c = 0; c < 3; c++) {
    const float *p = ktri[i].p[c];
    float x = copysignf(fmaxf(fabsf(p[0]) - tol / ks, 0.0f), p[0]), y = copysignf(fmaxf(fabsf(p[1]) - tol / ks, 0.0f), p[1]);
    kt[i][c][0] = o.x + v[2].x * x + v[3].x * y + v[1].x * p[2];
    kt[i][c][1] = o.y + v[2].y * x + v[3].y * y + v[1].y * p[2];
    kt[i][c][2] = o.z + v[2].z * x + v[3].z * y + v[1].z * p[2];
  }
  for (int i = 0; i < kn; i++) for (int r = 0; r < 3; r++) {
    klo[i][r] = fminf(kt[i][0][r], fminf(kt[i][1][r], kt[i][2][r]));
    khi[i][r] = fmaxf(kt[i][0][r], fmaxf(kt[i][1][r], kt[i][2][r]));
    lo[r] = fminf(lo[r], klo[i][r]); hi[r] = fmaxf(hi[r], khi[i][r]);
  }
  int n = 0;
  for (int t = 0; t < RIG_MESH_NT; t++) {
    if (!side[t] || rig.view_hide[side[t] - 1]) continue;
    float tlo[3], thi[3];
    int outside = 0;
    for (int c = 0; c < 3; c++) memcpy(at[t][c], wp[soma77_index[3 * t + c]], sizeof at[t][c]);
    for (int r = 0; r < 3; r++) {
      tlo[r] = fminf(at[t][0][r], fminf(at[t][1][r], at[t][2][r]));
      thi[r] = fmaxf(at[t][0][r], fmaxf(at[t][1][r], at[t][2][r]));
      if (tlo[r] > hi[r] || thi[r] < lo[r]) outside = 1;
    }
    if (outside) continue;
    for (int i = 0; i < kn; i++) {
      if (tlo[0] > khi[i][0] || thi[0] < klo[i][0] || tlo[1] > khi[i][1] || thi[1] < klo[i][1] || tlo[2] > khi[i][2] || thi[2] < klo[i][2]) continue;
      if (tri_tri(kt[i], at[t])) { n++; if (where) *where = 16 * side[t] + ktri[i].mat; }
    }
  }
  return n;
}

// One posed frame (after player_rig_view): limits, penetration, contact. held: the knife is drawn in the hand.
static void check_frame(Tally *tl, const char *what, float t, const Vector3 v[4], int held) {
  tl->frames++;
  int before = verbose;
  if (verbose && tl->shown >= 6) verbose = 0;
  int lim = 0, pen = 0, raw = 0, att = 0, where = 0;
  if (before) { verbose = 0; }
  // count first, then print the frame's header and the details once
  for (int a = 0; a < 2; a++) if (!rig.view_hide[a]) lim += check_limits(a, tl);
  tl->turn = fmaxf(tl->turn, fmaxf(rig.view_hide[0] ? 0.0f : rig.view_turn[0], rig.view_hide[1] ? 0.0f : rig.view_turn[1]));
  int drawn = held && !rig.view_hide[0] && Vector3LengthSqr(v[1]) > 0.0f;
  float gap = 0.0f;
  if (drawn) {
    skin();
    pen = knife_cuts(v, SKIN_TOL, &where);
    raw = knife_cuts(v, 0.0f, 0);
    int dj = 0;
    float deep = knife_depth(&dj);
    if (deep > tl->deep) { tl->deep = deep; tl->deep_j = dj; }
    gap = knife_gap();
    tl->gap = fmaxf(tl->gap, gap);
    tl->lift = fmaxf(tl->lift, HAND_GRIP_Y - rig.view_kn.o[1]);
    if (gap > TOUCH_TOL) att = 1;
  } else if (held && !rig.view_hide[0]) att = 1;   // the hand has it and shows, the knife does not
  verbose = before;
  if (lim) tl->lim++;
  if (pen) tl->pen++;
  if (raw) tl->raw++;
  if (att) tl->att++;
  if (verbose && (lim || pen || att) && tl->shown < 6) {
    tl->shown++;
    printf("  FAIL %s t=%.3f: limits %d, pen pairs %d (arm %d, knife part %d), gap %.4f; knife ang %.0f ax %.2f curl %.2f lift %.4f, clamp turned %.1f\n", what, t, lim, pen, where / 16, where % 16, gap,
           rig.view_cur[0].ang, rig.view_cur[0].ax, rig.view_cur[0].curl, HAND_GRIP_Y - rig.view_kn.o[1], rig.view_turn[0]);
    for (int a = 0; a < 2; a++) if (!rig.view_hide[a]) { Tally dummy; tally_init(&dummy, ""); check_limits(a, &dummy); }
  }
}

static void report(const Tally *t, int n, const char *title) {
  printf("\n%s\n%-12s %6s %6s %6s %6s %6s | %5s %6s %6s %9s %4s | wrist flex      dev        forearm turn\n", title, "move", "frames", "limits", "pen", "attach", "raw", "turn", "lift", "gap", "deep@jnt", "jump");
  for (int i = 0; i < n; i++) {
    if (!t[i].frames) continue;
    printf("%-12s %6d %6d %6d %6d %6d | %5.1f %6.4f %6.4f %6.4f@%-2d %4.0f | %5.0f..%-5.0f %5.0f..%-5.0f %5.0f..%-5.0f\n", t[i].name, t[i].frames, t[i].lim, t[i].pen, t[i].att, t[i].raw,
           t[i].turn, t[i].lift, t[i].gap, t[i].deep, t[i].deep_j, t[i].jump, t[i].flex[0], t[i].flex[1], t[i].dev[0], t[i].dev[1], t[i].pron[0], t[i].pron[1]);
  }
}

static const char *clip_name[VC_N] = { "idle", "draw", "holster", "swipe-L-R", "swipe-R-L", "swipe-up", "charge", "stab+twirl", "aim", "throw", "aim-cancel" };
static float clip_len(int c) { return fmaxf(view_clip[c].k[0][view_clip[c].n[0] - 1].t, view_clip[c].k[1][view_clip[c].n[1] - 1].t); }

// Every clip held at every 1/240 s: the keyed poses without cross-fades.
static int sweep(void) {
  Tally tl[VC_N];
  int bad = 0;
  for (int c = 0; c < VC_N; c++) {
    tally_init(&tl[c], clip_name[c]);
    int n = (int)(clip_len(c) * 240.0f) + 2;
    for (int i = 0; i < n; i++) {
      Vector3 v[4];
      float t = (float)i / 240.0f;
      player_rig_view_debug(c, t);
      player_rig_view(EYE, RIGHT, UP, FWD, 0.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
      check_frame(&tl[c], clip_name[c], t, v, c != VC_THROW || t < KNIFE_RELEASE);
    }
    bad += tl[c].lim + tl[c].pen + tl[c].att;
    if (c == VC_AIM) {   // the loop ends past the last key: the hold is posed
      float bend = wrist_bend();
      printf("aim hold: hand %.1f degrees off the forearm%s\n", bend, bend > BEND_TOL ? "  FAIL" : "");
      bad += bend > BEND_TOL;
    }
  }
  player_rig_view_debug(-1, 0.0f);
  report(tl, VC_N, "Clips held at every 1/240 s (no cross-fades)");
  return bad;
}

// The game played: knife_tick at the tick rate under scripted buttons, the view posed at 60 fps as main.c does.
enum { M_DRAW, M_IDLE, M_HOLSTER, M_SWIPE_LR, M_SWIPE_RL, M_SWIPE_UP, M_CHARGE, M_STAB, M_TWIRL, M_AIM, M_THROW, M_CANCEL, M_CATCH, M_MIXED, M_FUZZ, M_N };
static const char *move_name[M_N] = { "draw", "idle", "holster", "swipe-L-R", "swipe-R-L", "swipe-up", "charge", "stab", "twirl", "aim", "throw", "aim-cancel", "catch", "mixed", "random" };
typedef struct { float t; unsigned keys; int holster; int move; } Step;   // from t on: the buttons down, the holster flag, the move the frames count under
#define FUZZ_STEPS 400   // random button changes after the scripted moves: 0.03 to 0.6 s apart, about 2 minutes
static Step script[64 + FUZZ_STEPS] = {
  { 0.00f, 0, 0, M_DRAW }, { 0.60f, 0, 0, M_IDLE },
  { 1.50f, 0, 1, M_HOLSTER }, { 2.10f, 0, 0, M_DRAW }, { 2.70f, 0, 0, M_IDLE },
  { 3.00f, BIND_ATTACK, 0, M_SWIPE_LR }, { 3.03f, 0, 0, M_SWIPE_LR },
  { 3.90f, BIND_ATTACK, 0, M_SWIPE_RL }, { 3.93f, 0, 0, M_SWIPE_RL },
  { 4.80f, BIND_ATTACK, 0, M_SWIPE_UP }, { 4.83f, 0, 0, M_SWIPE_UP }, { 5.70f, 0, 0, M_IDLE },
  { 6.50f, BIND_ATTACK, 0, M_CHARGE }, { 7.30f, 0, 0, M_STAB }, { 8.05f, 0, 0, M_TWIRL }, { 8.70f, 0, 0, M_IDLE },
  { 9.00f, BIND_AIM, 0, M_AIM }, { 10.00f, 0, 0, M_CANCEL }, { 10.70f, 0, 0, M_IDLE },
  { 11.00f, BIND_AIM, 0, M_AIM }, { 11.80f, BIND_AIM | BIND_ATTACK, 0, M_THROW }, { 11.86f, BIND_AIM, 0, M_THROW }, { 12.00f, 0, 0, M_THROW },
  { 12.60f, 0, 0, M_CATCH }, { 15.00f, 0, 0, M_IDLE },
  // Interrupted and chained moves.
  { 16.00f, BIND_ATTACK, 0, M_MIXED }, { 16.03f, 0, 0, M_MIXED }, { 16.30f, BIND_ATTACK, 0, M_MIXED }, { 16.33f, 0, 0, M_MIXED },
  { 16.60f, BIND_ATTACK, 0, M_MIXED }, { 16.63f, 0, 0, M_MIXED }, { 16.90f, BIND_AIM, 0, M_MIXED }, { 17.10f, 0, 0, M_MIXED },
  { 17.25f, BIND_ATTACK, 0, M_MIXED }, { 17.60f, BIND_AIM, 0, M_MIXED }, { 17.80f, BIND_AIM | BIND_ATTACK, 0, M_MIXED }, { 17.83f, BIND_ATTACK, 0, M_MIXED },
  { 18.60f, 0, 0, M_MIXED }, { 19.00f, 0, 1, M_MIXED }, { 19.10f, BIND_AIM, 0, M_MIXED }, { 19.30f, BIND_ATTACK, 0, M_MIXED }, { 20.10f, 0, 0, M_MIXED },
  { 20.40f, BIND_AIM, 0, M_MIXED }, { 20.50f, BIND_AIM | BIND_ATTACK, 0, M_MIXED }, { 20.60f, 0, 0, M_MIXED },
  { 24.50f, 0, 0, M_FUZZ },
};

static int live(void) {
  Tally tl[M_N];
  for (int m = 0; m < M_N; m++) tally_init(&tl[m], move_name[m]);
  InitGame();
  Scene *s = &g;
  s->spec = DEFAULT_SCENE_PRESETS[1];
  generate_world(s);
  collide_build(s);
  Player *pl = &s->player;
  pl->feet = (Vector3){ 0, 0, 0 }; pl->vel = (Vector3){ 0, 0, 0 }; pl->eye_h = s->params.stand_eye_h; pl->yaw = 0.0f; pl->pitch = 0.10f;
  pl->prev_eye = eye_of(pl);
  s->move = (MoveState){ .mode = MODE_WALK, .grounded = 1, .stamina = s->params.stamina_max };
  s->air = (Air){ .last_crouch_tick = -100000 };
  s->knife = (Knife){ 0 };
  rig.view_clip = -1; rig.view_mode = -1;
  float tick = s->params.tick_dt;
  {
    // The random part: a fixed sequence (xorshift), every button and the holster.
    int n = 0;
    while (script[n].move != M_FUZZ) n++;
    unsigned x = 2463534242u;
    float t = script[n].t;
    for (int i = 0; i < FUZZ_STEPS; i++, n++) {
      x ^= x << 13; x ^= x >> 17; x ^= x << 5;
      script[n] = (Step){ t, ((x & 3) == 0 ? BIND_ATTACK : 0) | ((x >> 2 & 3) == 0 ? BIND_AIM : 0), (x >> 4 & 15) == 0, M_FUZZ };
      t += (x >> 8 & 1) ? 0.03f + (float)(x >> 9 & 63) * 0.002f : 0.1f + (float)(x >> 9 & 255) * 0.002f;
    }
    script[n] = (Step){ t, 0, 0, M_N };
  }
  unsigned prev = 0, pressed_acc = 0;
  int step = 0, was_held = 1, throws = 0, releases = 0, rel_bad = 0, early = 0, bad = 0;
  float throw_ct = -1.0f, last_q[4] = { 0, 0, 0, 1 };
  int last_hid = 1;
  for (int f = 0; script[step].move != M_N; f++) {
    float t = (float)f / FPS;
    while (script[step + 1].t <= t && script[step].move != M_N) step++;
    if (script[step].move == M_N) break;
    unsigned down = script[step].keys;
    pressed_acc |= down & ~prev;
    prev = down;
    s->move.accum += 1.0f / FPS;
    while (s->move.accum >= tick) {
      move_tick(s, down, pressed_acc);
      pressed_acc = 0;
      s->move.accum -= tick;
    }
    const Knife *k = &s->knife;
    float cp = cosf(pl->pitch), sp = sinf(pl->pitch), sy = sinf(pl->yaw), cy = cosf(pl->yaw), vu;
    Vector3 fwd = { sy * cp, sp, -cy * cp }, right = { cy, 0.0f, sy }, up = { -sy * sp, cp, cy * sp };
    Vector3 eye = Vector3Lerp(pl->prev_eye, eye_of(pl), s->move.accum / tick), v[4];
    int vm = player_rig_view_mode(k, s->params.beat, tick, s->move.accum, (down & BIND_AIM) != 0, script[step].holster && !(down & (BIND_ATTACK | BIND_AIM)), &vu);
    player_rig_view(eye, right, up, fwd, t, 0.0f, VIEW_TANV, vm, vu, k->held, v);
    int m = script[step].move;
    char what[64];
    snprintf(what, sizeof what, "live %s (clip %s %.3f)", move_name[m], clip_name[rig.view_clip], rig.view_ct);
    check_frame(&tl[m], what, t, v, k->held);
    {
      // The right hand's turn since the last frame: a pop shows as a turn no swing has.
      float hm[12], hq[4];
      joint_world(SOMA77_RIGHT_SHOULDER + 3, hm);
      const float x[3] = { hm[0], hm[4], hm[8] }, y[3] = { hm[1], hm[5], hm[9] }, z[3] = { hm[2], hm[6], hm[10] };
      qbasis(x, y, z, hq);
      float turn = 2.0f * acosf(fminf(fabsf(hq[0] * last_q[0] + hq[1] * last_q[1] + hq[2] * last_q[2] + hq[3] * last_q[3]), 1.0f)) / DEG;
      if (!rig.view_hide[0] && !last_hid && f) {
        if (turn > tl[m].jump) tl[m].jump = turn;
        if (verbose && turn > 60.0f) printf("  turn %.0f degrees in one frame: %s t=%.3f\n", turn, what, t);
      }
      memcpy(last_q, hq, sizeof last_q);
      last_hid = rig.view_hide[0];
    }
    // The throw: in the hand until KNIFE_RELEASE of the throw clip; the projectile starts as that frame's knife in the hand.
    if (k->held && k->throw_t > 0.0f) {
      if (throw_ct < 0.0f) throws++;
      throw_ct = rig.view_ct;
      if (rig.view_clip != VC_THROW) { early++; if (verbose) printf("  FAIL throw wind-up at %.3f plays clip %s\n", t, clip_name[rig.view_clip]); }
    }
    if ((k->state == KNIFE_FLYING || k->state == KNIFE_STUCK) && vm != RIG_VIEW_HOLSTER && (vm != RIG_VIEW_THROWN || rig.view_clip != VC_THROW)) {   // the holster key overrides
      early++;
      if (verbose) printf("  FAIL knife in flight at %.3f: view mode %d, clip %s\n", t, vm, clip_name[rig.view_clip]);
    }
    if (!k->held && k->state != KNIFE_FLYING && k->state != KNIFE_STUCK && vm != RIG_VIEW_HOLSTER && (vm != RIG_VIEW_CATCH || rig.view_clip != VC_DRAW)) {
      early++;
      if (verbose) printf("  FAIL knife coming back at %.3f: view mode %d, clip %s\n", t, vm, clip_name[rig.view_clip]);
    }
    if (was_held && !k->held) {
      releases++;
      Vector3 tip = Vector3Lerp(k->prev_pos, k->pos, s->move.accum / tick), d = k->dir;
      Vector3 u = fabsf(d.y) < 0.9f ? (Vector3){ 0, 1, 0 } : (Vector3){ 1, 0, 0 }, r = Vector3Normalize(Vector3CrossProduct(d, u));
      u = Vector3CrossProduct(d, r);
      Vector3 tv[4] = { tip, d, Vector3CrossProduct(u, d), u };
      int on = player_rig_view_thrown(tv);
      float off = Vector3Distance(tv[0], v[0]), ang = acosf(fminf(Vector3DotProduct(Vector3Normalize(tv[1]), Vector3Normalize(v[1])), 1.0f)) / DEG;
      int ok = on && rig.view_clip == VC_THROW && rig.view_ct >= KNIFE_RELEASE - 1e-4f && rig.view_ct < KNIFE_RELEASE + 1.5f / FPS + tick && !rig.view_hide[0] && off < 1e-3f && ang < 0.5f;
      if (!ok) rel_bad++;
      printf("release at %.3f s: throw clip %.4f s (release %.3f), wind-up frames in hand to clip %.4f, projectile from the hand: %.5f m, %.2f degrees off%s\n",
             t, rig.view_ct, KNIFE_RELEASE, throw_ct, off, ang, ok ? "" : "  FAIL");
      throw_ct = -1.0f;
    }
    was_held = k->held;
  }
  for (int m = 0; m < M_N; m++) bad += tl[m].lim + tl[m].pen + tl[m].att;
  report(tl, M_N, "The game played at 60 fps (knife_tick at 128 Hz, scripted buttons, cross-fades as in play)");
  printf("throws started %d, releases %d, release frames failing %d, wind-up, flight or return frames on the wrong clip %d\n", throws, releases, rel_bad, early);
  return bad + rel_bad + early + (throws != releases);
}

// A float as C source.
static const char *fnum(float v) {
  static char buf[16][24];
  static int at;
  char *o = buf[at++ & 15];
  snprintf(o, 20, "%g", v);
  if (!strchr(o, '.') && !strchr(o, 'e')) strcat(o, ".0");
  strcat(o, "f");
  return o;
}

static float key_elbow;   // m the elbow of the last key_turn stands above the upper arm joint
// One key solved: the degrees the wrist's range turns the hand; *seen = the elbow shows in the frame.
static float key_turn(const VKey *k, int a, float lean, float shift, int *seen) {
  VArm arm;
  VKnife kn;
  float q[VIEW_ARM][4];
  view_key(k, a, &arm);
  view_solve(&arm, a, lean, shift, q, a ? 0 : &kn, 0);
  int ua = a ? VIEW_LEFT_ARM : SOMA77_RIGHT_SHOULDER + 1;
  float s[3] = { 0, 0, 0 }, oe[3], e[3];
  for (int j = ua; j >= 0; j = soma77_parent[j]) for (int r = 0; r < 3; r++) s[r] += soma77_offset[j * 3 + r];
  memcpy(oe, soma77_offset + (ua + 1) * 3, sizeof oe);
  qrot(q[0], oe, e);
  float x = fabsf(s[0] + e[0]), y = s[1] + e[1] - VIEW_EYE_Y, z = s[2] + e[2] - VIEW_EYE_Z + lean;
  *seen = z > 0.05f && x < z * VIEW_TANV * VIEW_ASPECT && fabsf(y) < z * VIEW_TANV;
  key_elbow = e[1];
  return rig.view_turn[a];
}

// Per key: the turn the wrist's range forces, and the nearest back-of-hand direction (the key's n turned about
// its d) and elbow swing that need none. With emit, every track as C source with those written in.
static void keys(int emit) {
  static const char *arr[VC_N] = { "idle", "draw", "holster", "swipe_lr", "swipe_rl", "swipe_up", "charge", "stab", "aim", "throw", "cancel" };
  for (int c = 0; c < VC_N; c++) for (int a = 0; a < 2; a++) {
    if (emit) printf("@ vk_%s_%c\n", arr[c], a ? 'l' : 'r');
    float prev_swv = 0.0f;
    for (int i = 0; i < view_clip[c].n[a]; i++) {
      VKey k = view_clip[c].k[a][i], out = k;
      VArm ra;
      int seen;
      view_track(view_clip[c].k[0], view_clip[c].n[0], 0, k.t, &ra);
      float lean = VIEW_FWD + ra.lunge, d[3] = { k.d[0], k.d[1], k.d[2] }, n0[3] = { k.n[0], k.n[1], k.n[2] };
      norm3(d);
      float nd = n0[0] * d[0] + n0[1] * d[1] + n0[2] * d[2];
      for (int r = 0; r < 3; r++) n0[r] -= nd * d[r];
      norm3(n0);
      float m0[3] = { d[1] * n0[2] - d[2] * n0[1], d[2] * n0[0] - d[0] * n0[2], d[0] * n0[1] - d[1] * n0[0] };
      float turn0 = key_turn(&k, a, lean, ra.shift, &seen), best = 1e9f, bturn = turn0, brho = 0.0f;
      for (int w = -9; w <= 12; w++) for (int j = -36; j < 36; j++) {
        VKey t = k;
        float rho = (float)j * 5.0f, swv = k.swv + (float)w * 10.0f;
        if (swv < -90.0f || swv > 120.0f) continue;
        for (int r = 0; r < 3; r++) t.n[r] = n0[r] * cosf(rho * DEG) + m0[r] * sinf(rho * DEG);
        t.swv = swv;
        float turn = key_turn(&t, a, lean, ra.shift, &seen);
        float cost = 3.0f * turn + 0.05f * fabsf(rho) + 0.08f * fabsf(swv) + 0.05f * fabsf(swv - prev_swv) + (seen && k.p[2] >= 0.0f ? 50.0f : 0.0f) + 150.0f * fmaxf(key_elbow + 0.05f, 0.0f);   // the elbow stays under the shoulder
        if (cost < best) { best = cost; bturn = turn; brho = rho; out = t; }
      }
      if (turn0 < 0.05f) { out = k; bturn = turn0; brho = 0.0f; }   // a key that needs no turn stays as it is
      prev_swv = out.swv;
      if (!emit) {
        if (turn0 > 0.05f) printf("%-11s %s key %2d t=%.3f: turned %5.1f; n {%.2f, %.2f, %.2f} (rolled %4.0f) swv %3.0f leaves %.1f\n", clip_name[c], a ? "L" : "R", i, k.t, turn0, out.n[0], out.n[1], out.n[2], brho, out.swv, bturn);
        continue;
      }
      char gs[32];
      if (out.g == HAND_GRIP_FWD) snprintf(gs, sizeof gs, "HAND_GRIP_FWD"); else if (out.g == HAND_GRIP_REV) snprintf(gs, sizeof gs, "HAND_GRIP_REV"); else snprintf(gs, sizeof gs, "%g", out.g);
      printf("  { %.3ff, { %s, %s, %s }, { %s, %s, %s }, { %.2ff, %.2ff, %.2ff }, %s, %g, %s, %s, %s, %g, %s, %g, %s, %s, %g, %s, %g },\n", out.t, fnum(out.p[0]), fnum(out.p[1]), fnum(out.p[2]),
             fnum(out.d[0]), fnum(out.d[1]), fnum(out.d[2]), out.n[0], out.n[1], out.n[2], gs, out.spin, fnum(out.ax), fnum(out.curl), fnum(out.lunge), out.flip, fnum(out.shift), out.swv, fnum(out.spread), fnum(out.side), out.roll, fnum(out.drop), out.pose);
    }
  }
}

// A clip's frame on a 960x540 screen at the view model's field: the knife's tip, heel and pommel end, the blade's angle
// (0 tip left, 90 tip up), its direction in the view (right, up, ahead), the right and left hand joints, the clamp's turn.
static void screen_line(int clip, float t) {
  Vector3 v[4];
  player_rig_view_debug(clip, t);
  player_rig_view(EYE, RIGHT, UP, FWD, 0.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
  player_rig_view(EYE, RIGHT, UP, FWD, 0.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
  const float f = 270.0f / VIEW_TANV;
  Vector3 d = Vector3Normalize(v[1]), pt[5] = { v[0], Vector3Subtract(v[0], Vector3Scale(d, (1.0f - KUNAI_GRIP_1) * VK_L)), Vector3Subtract(v[0], Vector3Scale(d, VK_L)) };
  float m[12], sx[5], sy[5];
  joint_world(SOMA77_RIGHT_SHOULDER + 3, m); pt[3] = (Vector3){ m[3], m[7], m[11] };
  joint_world(VIEW_LEFT_ARM + 2, m); pt[4] = (Vector3){ m[3], m[7], m[11] };
  for (int i = 0; i < 5; i++) { sx[i] = 480.0f + f * pt[i].x / -pt[i].z; sy[i] = 270.0f - f * pt[i].y / -pt[i].z; }
  printf("t %.3f tip %4.0f %4.0f heel %4.0f %4.0f pommel %4.0f %4.0f ang %6.1f d %5.2f %5.2f %5.2f z tip %.2f heel %.2f | R wrist %4.0f %4.0f z %.2f L wrist %4.0f %4.0f z %.2f | turn %.1f %.1f lift %.4f\n", t,
         sx[0], sy[0], sx[1], sy[1], sx[2], sy[2], atan2f(sy[1] - sy[0], sx[1] - sx[0]) / DEG, d.x, d.y, -d.z, -pt[0].z, -pt[1].z, sx[3], sy[3], -pt[3].z, sx[4], sy[4], -pt[4].z,
         rig.view_turn[0], rig.view_turn[1], HAND_GRIP_Y - rig.view_kn.o[1]);
}

// probe: the aim clip's tracks replaced by keys from stdin, a frame of them measured (~/sequences/knife_refs/aimloop/fit.py drives it).
static void probe(void) {
  static VKey pk[2][128];
  enum { POSES = sizeof hand_pose / sizeof hand_pose[0] };
  int pn[2] = { 0, 0 };
  char line[1024];
  const float f = 270.0f / VIEW_TANV;
  while (fgets(line, sizeof line, stdin)) {
    if (line[0] == 'C') { pn[0] = pn[1] = 0; continue; }
    if (line[0] == 'R' || line[0] == 'L') {
      int a = line[0] == 'L';
      float *v = (float *)&pk[a][pn[a]];
      char *s = line + 1;
      for (int i = 0; i < (int)(sizeof(VKey) / sizeof(float)); i++) v[i] = strtof(s, &s);
      if (pn[a] < 127) pn[a]++;
      continue;
    }
    if (line[0] == 'P') {
      char *s = line + 1;
      int n = (int)strtol(s, &s, 10);
      if (n > 0 && n < POSES) for (int i = 0; i < 20; i++) hand_pose[n][i / 4][i % 4] = strtof(s, &s);
      continue;
    }
    static Vector3 v[4];
    if (line[0] == 'D') { char *e = line + strlen(line); while (e > line && (e[-1] == '\n' || e[-1] == ' ')) *--e = 0; dump_obj(line + 2, v, Vector3LengthSqr(v[1]) > 0.0f); printf("ok\n"); fflush(stdout); continue; }
    if (line[0] != 'E') continue;
    for (int a = 0; a < 2; a++) if (pn[a]) { view_clip[VC_AIM].k[a] = pk[a]; view_clip[VC_AIM].n[a] = (unsigned char)pn[a]; }
    float t = strtof(line + 1, 0);
    player_rig_view_debug(VC_AIM, t);
    player_rig_view(EYE, RIGHT, UP, FWD, 0.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
    player_rig_view(EYE, RIGHT, UP, FWD, 0.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
    Vector3 d = Vector3Normalize(v[1]), pt[3] = { v[0], Vector3Subtract(v[0], Vector3Scale(d, (1.0f - KUNAI_GRIP_1) * VK_L)), Vector3Subtract(v[0], Vector3Scale(d, VK_L)) };
    printf("%.3f", t);
    for (int i = 0; i < 3; i++) printf(" %.1f %.1f %.3f", 480.0f + f * pt[i].x / -pt[i].z, 270.0f - f * pt[i].y / -pt[i].z, -pt[i].z);
    for (int h = 0; h < 2; h++) {   // per hand: wrist, thumb tip, four finger tips, four knuckles
      int hand = h ? VIEW_LEFT_ARM + 2 : SOMA77_RIGHT_SHOULDER + 3, js[10] = { hand, hand + 4 };
      for (int g = 0; g < 4; g++) { js[2 + g] = hand + 5 + 5 * g + 4; js[6 + g] = hand + 5 + 5 * g + 1; }
      for (int i = 0; i < 10; i++) { float m[12]; joint_world(js[i], m); printf(" %.1f %.1f %.3f", 480.0f + f * m[3] / -m[11], 270.0f - f * m[7] / -m[11], -m[11]); }
    }
    Tally tl; tally_init(&tl, "probe");
    int sv = verbose; verbose = 0;
    int lim = check_limits(0, &tl) , liml = check_limits(1, &tl), where = 0;
    skin();
    int pen = knife_cuts(v, SKIN_TOL, &where);
    verbose = sv;
    printf(" %d %d %d %.4f %.1f %.1f %.3f %.3f %.3f %.3f %.3f %.3f %.4f %.4f\n", lim, liml, pen, knife_gap(), rig.view_turn[0], rig.view_turn[1], d.x, d.y, -d.z, v[3].x, v[3].y, -v[3].z, pad_gap(-1), pad_gap(0));   // last: the flat's normal, the thumb's and the index finger's skin to the knife
    fflush(stdout);
  }
}

int main(int argc, char **argv) {
  kn = kunai_mesh(ktri);
  if (argc >= 2 && !strcmp(argv[1], "probe")) { probe(); return 0; }
  if (argc >= 4 && !strcmp(argv[1], "track")) {   // track <clip> <end s>: screen_line at every 1/60 s
    for (int i = 0; (float)i / FPS <= (float)atof(argv[3]) + 1e-4f; i++) screen_line(atoi(argv[2]), (float)i / FPS);
    return 0;
  }
  if (argc >= 5 && !strcmp(argv[1], "dump")) {
    Vector3 v[4];
    player_rig_view_debug(atoi(argv[2]), (float)atof(argv[3]));
    player_rig_view(EYE, RIGHT, UP, FWD, 0.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
    player_rig_view(EYE, RIGHT, UP, FWD, 0.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
    dump_obj(argv[4], v, Vector3LengthSqr(v[1]) > 0.0f);
    {   // the right hand as a row of hand_pose, and the knife's place in it as a key's drop
      const float (*q)[4] = rig.view_lq[1] + 3;
      float m[3], v0[3];
      memcpy(v0, soma77_offset + (SOMA77_RIGHT_SHOULDER + 5) * 3, sizeof v0);
      norm3(v0);
      qrot(q[0], v0, m);
#define FLEX(i) (2.0f * atan2f(q[i][2], q[i][3]) / DEG)
      printf("pose { %.3f, %.3f, %.3f, %.3f }", asinf(-m[1]) / DEG, FLEX(1), FLEX(2), atan2f(m[2], -m[0]) / DEG);
      for (int f = 0; f < 4; f++) printf(", { %.3f, %.3f, %.3f, %.3f }", FLEX(5 + 5 * f), FLEX(6 + 5 * f), FLEX(7 + 5 * f), 2.0f * atan2f(q[5 + 5 * f][1], q[5 + 5 * f][3]) / DEG);
#undef FLEX
      printf(" drop %.5f\n", HAND_GRIP_Y - rig.view_kn.o[1]);
    }
    if (Vector3LengthSqr(v[1]) > 0.0f) printf("skin to the knife: thumb %.4f, index %.4f m\n", pad_gap(-1), pad_gap(0));
    for (int h = 0; h < 2; h++) {
      const float (*q)[4] = rig.view_lq[h ? 0 : 1] + 3;
      printf("%s hand flexion: thumb %.0f %.0f", h ? "left" : "right", 2.0f * atan2f(fabsf(q[1][2]), q[1][3]) / DEG, 2.0f * atan2f(fabsf(q[2][2]), q[2][3]) / DEG);
      for (int f = 0; f < 4; f++) printf("; %.0f %.0f %.0f", 2.0f * atan2f(fabsf(q[5 + 5 * f][2]), q[5 + 5 * f][3]) / DEG, 2.0f * atan2f(fabsf(q[6 + 5 * f][2]), q[6 + 5 * f][3]) / DEG, 2.0f * atan2f(fabsf(q[7 + 5 * f][2]), q[7 + 5 * f][3]) / DEG);
      printf("\n");
    }
    return 0;
  }
  if (argc >= 2 && !strcmp(argv[1], "bench")) {
    // us per player_rig_view: the idle held, then the stab clip swept (every frame a new pose).
    Vector3 v[4];
    for (int mode = 0; mode < 2; mode++) {
      struct timespec t0, t1;
      int n = 200000;
      clock_gettime(CLOCK_MONOTONIC, &t0);
      for (int i = 0; i < n; i++) {
        player_rig_view_debug(mode ? VC_STAB : VC_IDLE, mode ? (float)(i % 300) / 240.0f : 0.0f);
        player_rig_view(EYE, RIGHT, UP, FWD, (float)i / 60.0f, 0.0f, VIEW_TANV, RIG_VIEW_IDLE, 0.0f, 1, v);
      }
      clock_gettime(CLOCK_MONOTONIC, &t1);
      printf("%s: %.2f us per call (native -O2)\n", mode ? "stab clip swept" : "idle held", ((double)(t1.tv_sec - t0.tv_sec) * 1e6 + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-3) / n);
    }
    return 0;
  }
  if (argc >= 2 && !strcmp(argv[1], "keys")) { keys(argc >= 3 && !strcmp(argv[2], "emit")); return 0; }
  verbose = argc >= 2 && !strcmp(argv[1], "-v");
  printf("limits: wrist flex %g ext %g radial %g ulnar %g, forearm pronate %g supinate %g, elbow 0..%g; fingers MCP %g..%g PIP %g..%g DIP %g..%g splay %g;\n"
         "thumb CMC palmar %g..%g radial %g..%g pad %g, MCP %g..%g, IP %g..%g. Tolerances: angle %g deg, skin %g m, self %g m, touch %g m.\n",
         LIM_WRIST_FLEX, LIM_WRIST_EXT, LIM_WRIST_RADIAL, LIM_WRIST_ULNAR, LIM_PRONATE, LIM_SUPINATE, LIM_ELBOW, LIM_MCP_LO, LIM_MCP_HI, LIM_PIP_LO, LIM_PIP_HI, LIM_DIP_LO, LIM_DIP_HI, LIM_SPLAY,
         LIM_THUMB_PALMAR_LO, LIM_THUMB_PALMAR_HI, LIM_THUMB_RADIAL_LO, LIM_THUMB_RADIAL_HI, LIM_THUMB_PAD, LIM_THUMB_MCP_LO, LIM_THUMB_MCP_HI, LIM_THUMB_IP_LO, LIM_THUMB_IP_HI,
         ANG_TOL, SKIN_TOL, SELF_TOL, TOUCH_TOL);
  int bad = sweep();
  bad += live();
  printf("\n%s\n", bad ? "FAIL" : "PASS: every frame inside the limits, no knife-hand penetration, knife in the hand until the release");
  return bad != 0;
}
