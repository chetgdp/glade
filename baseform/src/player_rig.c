// player_rig.c
// The player's body: the SOMA xlo mesh on the 77 joints of SOMASkeleton77, skinned on the GPU.
// Pose is the T-pose (identity local rotations) or the baked Kimodo clip. Visual only: movement,
// collision and the traced capsule do not read it.
#include "game.h"
#include "soma77_data.h"
#include <math.h>

static const char skin_vs[] = {
#embed "skin.vs"
, 0 };
static const char skin_fs[] = {
#embed "skin.fs"
, 0 };

static struct {
  Mesh mesh;
  Material mat;
  int bone_loc, light_loc;
} rig;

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
}

void player_rig_draw(Vector3 feet, float yaw, int clip, float t, const float light[3]) {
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
  float g[SOMA77_NJ][12], bone[SOMA77_NJ][12];
  for (int j = 0; j < SOMA77_NJ; j++) {
    int p = soma77_parent[j];
    float l[12];
    // The root's offset is its T-pose position; the clip replaces it with the root track.
    local34(q[j], p < 0 && clip ? soma77_anim_root + f * 3 : soma77_offset + j * 3, l);
    if (p >= 0) mul34(g[p], l, g[j]); else mul34(w, l, g[j]);
    mul34(g[j], soma77_inv_bind + j * 12, bone[j]);
  }
  SetShaderValueV(rig.mat.shader, rig.bone_loc, bone, SHADER_UNIFORM_VEC4, SOMA77_NJ * 3);
  SetShaderValue(rig.mat.shader, rig.light_loc, light, SHADER_UNIFORM_VEC3);
  DrawMesh(rig.mesh, rig.mat, MatrixIdentity());
}
