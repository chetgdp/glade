// player_rig.c
// The player's body: the SOMA xlo mesh on the 77 joints of SOMASkeleton77, skinned on the GPU.
// Pose is the T-pose (identity local rotations) or the baked Kimodo clip. Movement and collision
// do not read it. Shadow rays do: the same pose is skinned on the CPU into a small tree that
// trace.fs walks (see player_rig_pose).
#include "game.h"
#include "rlgl.h"
#include "soma77_data.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char skin_vs[] = {
#embed "skin.vs"
, 0 };
static const char skin_fs[] = {
#embed "skin.fs"
, 0 };

#define RIG_NT (SOMA77_NI / 3)
// The body's rows: a triangle is 3 texels and may start up to 2 texels into its row; the nodes
// are one header entry plus at most RIG_NT - 1 inner entries of 4 texels.
_Static_assert(3 * RIG_NT + 2 <= BODY_TRI_ROWS * DATA_TEX_W, "body triangles must fit their rows");
_Static_assert(4 * RIG_NT <= BODY_NODE_ROWS * DATA_TEX_W, "body nodes must fit their rows");

static struct {
  Mesh mesh;
  Material mat;
  int bone_loc, light_loc;
  float bone[SOMA77_NJ][12];     // this frame's bind-to-world joint matrices
  // The traced copy. The tree is built once over the bind pose and keeps its shape; each frame
  // only refits the boxes, which holds up because triangles that are neighbours on the skin stay
  // neighbours in every pose.
  Bvh bvh;
  BvhNode nodes[2 * RIG_NT];
  int order[RIG_NT];
  short gid[2 * RIG_NT];         // inner node -> its entry in the texture, as in bvh_upload
  int inner;
  int traced;                    // what the textures hold: -1 unknown, 0 no body, 1 the pose in sent
  float sent[SOMA77_NJ][12];
  float tri_buf[BODY_TRI_ROWS * DATA_TEX_W * 4];
  float node_buf[BODY_NODE_ROWS * DATA_TEX_W * 4];
} rig = { .traced = -1 };

// 3x4 row-major affine: rows of [R | t].
static void mul34(const float a[12], const float b[12], float o[12]) {
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 3; c++) o[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c];
    o[r * 4 + 3] = a[r * 4] * b[3] + a[r * 4 + 1] * b[7] + a[r * 4 + 2] * b[11] + a[r * 4 + 3];
  }
}

// Local joint transform from a baked quaternion and a translation. The bake stores x, y, z scaled
// by 32767 and keeps w >= 0, so w is the rest of the unit length.
static void local34(const short q[3], const float t[3], float o[12]) {
  float x = q[0] / 32767.0f, y = q[1] / 32767.0f, z = q[2] / 32767.0f;
  float w = sqrtf(fmaxf(0.0f, 1.0f - x * x - y * y - z * z));
  const float s = 2.0f;
  o[0] = 1.0f - s * (y * y + z * z); o[1] = s * (x * y - z * w); o[2] = s * (x * z + y * w); o[3] = t[0];
  o[4] = s * (x * y + z * w); o[5] = 1.0f - s * (x * x + z * z); o[6] = s * (y * z - x * w); o[7] = t[1];
  o[8] = s * (x * z - y * w); o[9] = s * (y * z + x * w); o[10] = 1.0f - s * (x * x + y * y); o[11] = t[2];
}

void player_rig_init(void) {
  // The baked arrays are uploaded as they are; the mesh is never unloaded, so nothing frees them.
  rig.mesh.vertexCount = SOMA77_NV;
  rig.mesh.triangleCount = SOMA77_NI / 3;
  rig.mesh.vertices = (float *)soma77_pos;
  rig.mesh.indices = (unsigned short *)soma77_index;
  rig.mesh.boneIndices = (unsigned char *)soma77_joint;
  rig.mesh.boneWeights = (float *)soma77_weight;
  UploadMesh(&rig.mesh, false);
  rig.mat = LoadMaterialDefault();
  rig.mat.shader = LoadShaderFromMemory(skin_vs, skin_fs);
  rig.mat.maps[MATERIAL_MAP_DIFFUSE].color = (Color){ 184, 199, 219, 255 };   // the traced capsule's colour
  rig.bone_loc = GetShaderLocation(rig.mat.shader, "u_bone");
  rig.light_loc = GetShaderLocation(rig.mat.shader, "u_light");

  Tri *t = malloc(sizeof(Tri) * RIG_NT);
  for (int i = 0; i < RIG_NT; i++) {
    const float *a = soma77_pos + 3 * soma77_index[3 * i], *b = soma77_pos + 3 * soma77_index[3 * i + 1],
                *c = soma77_pos + 3 * soma77_index[3 * i + 2];
    t[i] = (Tri){ { a[0], a[1], a[2] }, { b[0], b[1], b[2] }, { c[0], c[1], c[2] }, WHITE, 0 };
  }
  // bvh_build only allocates when it is handed no storage.
  rig.bvh.nodes = rig.nodes;
  rig.bvh.order = rig.order;
  bvh_build(&rig.bvh, t, RIG_NT);
  free(t);
  for (int i = 0; i < rig.bvh.node_count; i++) rig.gid[i] = rig.nodes[i].count == 0 ? (short)rig.inner++ : -1;
  assert(rig.inner > 0 && rig.inner < RIG_NT);
}

void player_rig_reset(void) { rig.traced = -1; }

// The body's rows of the two textures. Layout, in texels from the start of each block of rows:
//   nodes: 0 = (box lo, root entry), 1 = (box hi, 0), 4 + 4 g = entry g, as bvh_upload writes them
//   tris:  pad + 3 k = triangle k in leaf order, pad chosen so the triangle's index is whole
static void trace_upload(const Bvh *world) {
  static float wp[SOMA77_NV][3];
  for (int v = 0; v < SOMA77_NV; v++) {
    const float *p = soma77_pos + 3 * v, *w = soma77_weight + 4 * v;
    float o[3] = { 0, 0, 0 };
    for (int k = 0; k < 4; k++) {
      if (w[k] == 0.0f) continue;
      const float *m = rig.bone[soma77_joint[4 * v + k]];
      for (int r = 0; r < 3; r++) o[r] += w[k] * (m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3]);
    }
    wp[v][0] = o[0]; wp[v][1] = o[1]; wp[v][2] = o[2];
  }
  int tri_row = world->tri_tex.height - BODY_TRI_ROWS, node_row = world->node_tex.height - BODY_NODE_ROWS;
  int tri0 = (tri_row * DATA_TEX_W + 2) / 3;            // index of the body's first triangle
  int pad = 3 * tri0 - tri_row * DATA_TEX_W;
  int entry0 = node_row * (DATA_TEX_W / 4) + 1;         // entry of the body's root
  // Leaves first: the triangle texels, and each triangle's box into lo/hi by leaf position.
  static float lo[RIG_NT][3], hi[RIG_NT][3];
  for (int k = 0; k < RIG_NT; k++) {
    const unsigned short *ix = soma77_index + 3 * rig.order[k];
    const float *a = wp[ix[0]], *b = wp[ix[1]], *c = wp[ix[2]];
    float *o = rig.tri_buf + 4 * (pad + 3 * k);
    for (int r = 0; r < 3; r++) {
      o[r] = a[r]; o[4 + r] = b[r] - a[r]; o[8 + r] = c[r] - a[r];
      lo[k][r] = fminf(a[r], fminf(b[r], c[r]));
      hi[k][r] = fmaxf(a[r], fmaxf(b[r], c[r]));
    }
  }
  // Refit. A node's children were allocated after it, so the reverse order visits them first.
  for (int i = rig.bvh.node_count - 1; i >= 0; i--) {
    BvhNode *nd = &rig.nodes[i];
    int f = (int)nd->left_or_first;
    if (nd->count > 0) {
      nd->lo = (Vector3){ lo[f][0], lo[f][1], lo[f][2] };
      nd->hi = (Vector3){ hi[f][0], hi[f][1], hi[f][2] };
      for (int k = f + 1; k < f + (int)nd->count; k++) {
        nd->lo = Vector3Min(nd->lo, (Vector3){ lo[k][0], lo[k][1], lo[k][2] });
        nd->hi = Vector3Max(nd->hi, (Vector3){ hi[k][0], hi[k][1], hi[k][2] });
      }
    } else {
      nd->lo = Vector3Min(rig.nodes[f].lo, rig.nodes[f + 1].lo);
      nd->hi = Vector3Max(rig.nodes[f].hi, rig.nodes[f + 1].hi);
    }
  }
  BvhNode *out = (BvhNode *)rig.node_buf;
  out[0] = (BvhNode){ rig.nodes[0].lo, (float)entry0, rig.nodes[0].hi, 0.0f };
  for (int i = 0; i < rig.bvh.node_count; i++) {
    if (rig.gid[i] < 0) continue;
    int f = (int)rig.nodes[i].left_or_first;
    for (int c = 0; c < 2; c++) {
      BvhNode ch = rig.nodes[f + c];
      ch.left_or_first = ch.count == 0 ? (float)(entry0 + rig.gid[f + c]) : (float)(tri0 + (int)ch.left_or_first);
      out[2 + 2 * rig.gid[i] + c] = ch;
    }
  }
  // The triangles go first: between the two calls nothing draws, so no ray sees half a body.
  rlUpdateTexture(world->tri_tex.id, 0, tri_row, DATA_TEX_W, BODY_TRI_ROWS, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, rig.tri_buf);
  rlUpdateTexture(world->node_tex.id, 0, node_row, DATA_TEX_W, BODY_NODE_ROWS, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, rig.node_buf);
}

void player_rig_untrace(const Bvh *world) {
  if (rig.traced == 0) return;
  const float none[8] = { 0 };
  rlUpdateTexture(world->node_tex.id, 0, world->node_tex.height - BODY_NODE_ROWS, 2, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, none);
  rig.traced = 0;
}

void player_rig_pose(const Bvh *world, int trace, Vector3 feet, float yaw, int clip, float t) {
  // Clip frames are held, as the enemy's are; the clip is not a loop, so it jumps where it wraps.
  int f = clip ? (int)(t * SOMA77_FPS) % SOMA77_NF : 0;
  const short identity[3] = { 0, 0, 0 };
  const short *q[SOMA77_NJ];
  for (int j = 0; j < SOMA77_NJ; j++) q[j] = clip ? soma77_still_q + j * 3 : identity;
  if (clip)
    for (int a = 0; a < SOMA77_NA; a++) q[soma77_anim_joint[a]] = soma77_anim_q + (f * SOMA77_NA + a) * 3;
  // World = feet + yaw * model: the model's +Z (its front) onto the facing direction.
  float fx = sinf(yaw), fz = -cosf(yaw);
  const float w[12] = { fz, 0, fx, feet.x, 0, 1, 0, feet.y, -fx, 0, fz, feet.z };
  float g[SOMA77_NJ][12];
  for (int j = 0; j < SOMA77_NJ; j++) {
    int p = soma77_parent[j];
    float l[12];
    // The root's offset is its T-pose position; the clip replaces it with the root track.
    local34(q[j], p < 0 && clip ? soma77_anim_root + f * 3 : soma77_offset + j * 3, l);
    if (p >= 0) mul34(g[p], l, g[j]); else mul34(w, l, g[j]);
    mul34(g[j], soma77_inv_bind + j * 12, rig.bone[j]);
  }
  if (!trace) { player_rig_untrace(world); return; }
  // A body that has not moved is already in the textures.
  if (rig.traced == 1 && memcmp(rig.sent, rig.bone, sizeof rig.bone) == 0) return;
  trace_upload(world);
  memcpy(rig.sent, rig.bone, sizeof rig.bone);
  rig.traced = 1;
}

void player_rig_draw(const float light[3]) {
  SetShaderValueV(rig.mat.shader, rig.bone_loc, rig.bone, SHADER_UNIFORM_VEC4, SOMA77_NJ * 3);
  SetShaderValue(rig.mat.shader, rig.light_loc, light, SHADER_UNIFORM_VEC3);
  DrawMesh(rig.mesh, rig.mat, MatrixIdentity());
}
