// knife.c
// Draws the kunai (kunai.c) with its PBR shader (shaders/knife.vs, knife.fs) wherever the knife is:
// held in first person, held in the body's right hand in third person, and thrown, stuck or flying back.
#include "game.h"
#include "kunai.h"
#include "rlgl.h"
#include <GLES3/gl3.h>
#include <stdlib.h>

static const char knife_vs[] = {
#embed "knife.vs"
, 0 };
static const char knife_fs[] = {
#embed "knife.fs"
, 0 };

// Linear albedo, roughness, metallic, brushed grain. The reference kunai: dark gunmetal blade flats,
// bright honed bevels, matte black cord, dark brushed steel ring and neck.
static const struct { float albedo[3], rough, metal, grain; } KUNAI_MAT[KUNAI_MATERIALS] = {
  [KUNAI_BLADE_FLAT]  = { { 0.13f, 0.135f, 0.145f }, 0.45f, 1.0f, 1.0f },   // [chosen] dark gunmetal
  [KUNAI_BLADE_BEVEL] = { { 0.56f, 0.57f, 0.58f }, 0.20f, 1.0f, 1.0f },     // [chosen] honed steel, MAT_BRUSHED_STEEL's F0
  [KUNAI_CORD]        = { { 0.045f, 0.042f, 0.040f }, 0.92f, 0.0f, 0.0f },  // [chosen] matte black paracord
  [KUNAI_STEEL]       = { { 0.30f, 0.305f, 0.315f }, 0.30f, 1.0f, 1.0f },   // [chosen] dark brushed gunmetal
};

static struct {
  Mesh mesh;
  Material mat;
  int view_loc, exposure_loc, sky_loc;
  float tip_z;
} kn;

void knife_init(void) {
  static KunaiTri t[KUNAI_MAX_TRIS];
  int n = kunai_mesh(t);
  Mesh *m = &kn.mesh;
  m->triangleCount = n;
  m->vertexCount = n * 3;
  m->vertices = malloc(sizeof(float) * 3 * m->vertexCount);
  m->texcoords = malloc(sizeof(float) * 2 * m->vertexCount);
  m->texcoords2 = malloc(sizeof(float) * 2 * m->vertexCount);
  m->colors = malloc(4 * m->vertexCount);
  for (int i = 0; i < n; i++)
    for (int j = 0; j < 3; j++) {
      int v = 3 * i + j;
      
      for (int k = 0; k < 3; k++) {
        m->vertices[3 * v + k] = t[i].p[j][k];
        m->colors[4 * v + k] = (unsigned char)(255.0f * KUNAI_MAT[t[i].mat].albedo[k] + 0.5f);
      }
      m->colors[4 * v + 3] = 255;
      m->texcoords[2 * v] = KUNAI_MAT[t[i].mat].rough;
      m->texcoords[2 * v + 1] = KUNAI_MAT[t[i].mat].metal;
      m->texcoords2[2 * v] = KUNAI_MAT[t[i].mat].grain;
      m->texcoords2[2 * v + 1] = 0.0f;
    }
  UploadMesh(m, false);
  kn.mat = LoadMaterialDefault();
  kn.mat.shader = LoadShaderFromMemory(knife_vs, knife_fs);
  kn.mat.shader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(kn.mat.shader, "matModel");
  GLuint sky = glGetUniformBlockIndex(kn.mat.shader.id, "Sky");
  if (sky != GL_INVALID_INDEX) glUniformBlockBinding(kn.mat.shader.id, sky, 0);
  kn.view_loc = GetShaderLocation(kn.mat.shader, "viewPos");
  kn.exposure_loc = GetShaderLocation(kn.mat.shader, "u_exposure");
  kn.sky_loc = GetShaderLocation(kn.mat.shader, "u_sky_gain");
  kn.tip_z = kunai_tip_z();
}

// Place the kunai with its tip at tip, pointing along d, its width along r and its thickness along u.
void knife_draw(const Scene *s, Vector3 eye, Vector3 tip, Vector3 d, Vector3 r, Vector3 u) {
  // Local z runs to the tip, x across the width, y across the thickness. Columns of the model matrix.
  Vector3 o = Vector3Subtract(tip, Vector3Scale(d, kn.tip_z));
  Matrix m = { 0 };
  m.m0 = r.x; m.m1 = r.y; m.m2 = r.z;
  m.m4 = u.x; m.m5 = u.y; m.m6 = u.z;
  m.m8 = d.x; m.m9 = d.y; m.m10 = d.z;
  m.m12 = o.x; m.m13 = o.y; m.m14 = o.z; m.m15 = 1.0f;
  Shader sh = kn.mat.shader;
  SetShaderValue(sh, kn.view_loc, &eye, SHADER_UNIFORM_VEC3);
  SetShaderValue(sh, kn.exposure_loc, &s->light.exposure, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, kn.sky_loc, &s->light.sky_gain, SHADER_UNIFORM_FLOAT);
  DrawMesh(kn.mesh, kn.mat, m);
  rlDrawRenderBatchActive();
}
