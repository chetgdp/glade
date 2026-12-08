// light.c
// Work list item 3: many small lights. generate.c records one light per emissive face it emits;
// this file turns that list into the two textures the shading pass reads: for each cell of the town
// grid the nearest few light indices, and one record per light. The town is static, so both are
// built once per scene load. Only the night programs (draw.c) ever sample them.
//
// Work list item 9 adds a third texture: the same cells, but the eight nearest lights instead of
// four, as the reservoir passes' proposal set. It is built in the same pass, so it costs one wider
// insertion sort over the same candidate distances, and the shading grid's four stay the four it
// always picked.
#include "game.h"
#include <math.h>
#include <stdlib.h>

// Grid resolution cap. 6 m cells over scene 4's 236 m ground are 40x40, so this only guards a
// pathological light_cell from asking for a texture the GPU would refuse.
#define LIGHT_CELLS_MAX 256

static void light_unload(Scene *s) {
  LightGrid *g = &s->gpu.light_grid;
  if (g->index.id) UnloadTexture(g->index);
  if (g->data.id) UnloadTexture(g->data);
  if (g->prop.id) UnloadTexture(g->prop);
  g->index = (Texture2D){ 0 };
  g->data = (Texture2D){ 0 };
  g->prop = (Texture2D){ 0 };
  g->w = g->h = 0;
}

static void index_texture(Texture2D *t, const float *data, int w, int h) {
  *t = (Texture2D){ rlLoadTexture(data, w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1), w, h, 1,
                    PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
  rlTextureParameters(t->id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(t->id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(t->id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(t->id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
}

// One texel per cell, LIGHT_GRID_K indices into the data texture, -1 for an empty lane. The set is
// the nearest lights to the cell's centre, not to the shaded pixel: interpolating between cells
// would cost four fetches and four sets, and a point light's reach is a couple of cells, so the
// nearest four to the centre are the ones that matter over the whole cell.
//
// The same sort runs LIGHT_PROP_K deep for the reservoir's proposal grid. One pass, so the shading
// grid is byte for byte the four nearest it always was (the first four of a sorted eight are the
// sorted four) and the wider grid costs no extra distance work.
static void build_index(Scene *s, float ex, float ez) {
  LightGrid *g = &s->gpu.light_grid;
  g->cell = s->light.light_cell > 0.5f ? s->light.light_cell : 0.5f;
  int w = (int)ceilf(2.0f * ex / g->cell), h = (int)ceilf(2.0f * ez / g->cell);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (w > LIGHT_CELLS_MAX) w = LIGHT_CELLS_MAX;
  if (h > LIGHT_CELLS_MAX) h = LIGHT_CELLS_MAX;
  g->w = w;
  g->h = h;
  g->origin_x = -ex;
  g->origin_z = -ez;

  const int slots = (LIGHT_PROP_K + 3) / 4;   // RGBA32F texels the proposal grid needs per cell
  int cells = w * h;
  float *idx = malloc((size_t)cells * LIGHT_GRID_K * sizeof(float));
  float *prop = malloc((size_t)cells * slots * 4 * sizeof(float));
  if (!idx || !prop) { free(idx); free(prop); return; }
  for (int c = 0; c < cells; c++) {
    float cx = g->origin_x + ((float)(c % w) + 0.5f) * g->cell;
    float cz = g->origin_z + ((float)(c / w) + 0.5f) * g->cell;
    int best[LIGHT_PROP_K];
    float bd[LIGHT_PROP_K];
    for (int k = 0; k < LIGHT_PROP_K; k++) { best[k] = -1; bd[k] = 1e30f; }
    for (int i = 0; i < g->count; i++) {
      float dx = g->items[i].pos.x - cx, dz = g->items[i].pos.z - cz;
      float d2 = dx * dx + dz * dz;
      for (int k = 0; k < LIGHT_PROP_K; k++) {
        if (d2 >= bd[k]) continue;
        for (int j = LIGHT_PROP_K - 1; j > k; j--) { bd[j] = bd[j - 1]; best[j] = best[j - 1]; }
        bd[k] = d2;
        best[k] = i;
        break;
      }
    }
    for (int k = 0; k < LIGHT_GRID_K; k++) idx[LIGHT_GRID_K * c + k] = (float)best[k];
    for (int k = 0; k < LIGHT_PROP_K; k++) prop[(c * slots + k / 4) * 4 + (k % 4)] = (float)best[k];
  }
  index_texture(&g->index, idx, w, h);
  index_texture(&g->prop, prop, w * slots, h);
  free(idx);
  free(prop);
}

// Two RGBA32F texels per light: (position, 0) (linear radiance * area, 0). A pixel that samples
// four lights fetches eight texels, all of them in flight at once.
static void build_data(Scene *s) {
  LightGrid *g = &s->gpu.light_grid;
  int texels = 2 * g->count;
  int w = LIGHT_TEX_W, h = (texels + w - 1) / w;
  float *data = calloc((size_t)w * (size_t)h * 4, sizeof(float));   // 4 floats per RGBA32F texel
  if (!data) return;
  for (int i = 0; i < g->count; i++) {
    float *t = data + 8 * i;
    t[0] = g->items[i].pos.x;
    t[1] = g->items[i].pos.y;
    t[2] = g->items[i].pos.z;
    t[3] = 0.0f;
    t[4] = g->items[i].rgb.x;
    t[5] = g->items[i].rgb.y;
    t[6] = g->items[i].rgb.z;
    t[7] = 0.0f;
  }
  g->data = (Texture2D){ rlLoadTexture(data, w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1), w, h, 1,
                         PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
  free(data);
  rlTextureParameters(g->data.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(g->data.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(g->data.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(g->data.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
}

// Call after generate_world: the light list is complete, so the grid can be laid out.
void light_build(Scene *s) {
  light_unload(s);
  // The ground grid's own extent: nothing outside it has a lit surface.
  float pitch = s->spec.block_size + s->spec.street_width;
  float ex = 0.5f * (float)s->spec.blocks_x * pitch + 40.0f;
  float ez = 0.5f * (float)s->spec.blocks_z * pitch + 40.0f;
  // Built even with no lights recorded (scene 1 spends its budget on the plaza before any street prop
  // exists): every index lane is -1, so the shading pass reads an empty cell instead of a stale one,
  // and the grid constants are published either way.
  build_index(s, ex, ez);
  if (s->gpu.light_grid.count > 0) build_data(s);
  s->gpu.light_grid.uniforms_dirty = 1;
}

// Publish the grid's cell space once per scene load, and hand both textures to their units every
// frame: the SVGF temporal pass binds its history and its luma moments to the same two units, so the
// lights are rebound after the filter chain and before the only pass that reads them.
void light_bind(Scene *s) {
  LightGrid *g = &s->gpu.light_grid;
  if (g->uniforms_dirty) {
    g->uniforms_dirty = 0;
    struct Lit *progs[4 + 4 + 3 + 3 + 3];
    int n = 0;
    for (int p = 0; p < 4; p++) {
      progs[n++] = &s->gpu.lit_night[p];
      progs[n++] = &s->gpu.lit_path_night[p];
    }
    progs[n++] = &s->gpu.lit_vgi_night;
    progs[n++] = &s->gpu.lit_face_night;
    progs[n++] = &s->gpu.lit_path_face_night;
    // Work list item 8: the dusk mirror variants are compiled after the first toggle, so they only
    // exist here once refl_ready is set (which also marks the grid constants dirty).
    if (s->gpu.refl_ready) {
      progs[n++] = &s->gpu.lit_refl_night;
      progs[n++] = &s->gpu.lit_inline_refl_night;
      progs[n++] = &s->gpu.lit_vgi_refl_night;
    }
    // Work list item 10's follow-up: the object-aware dusk mirror programs sample the same grid.
    if (s->gpu.refl_obj_ready) {
      progs[n++] = &s->gpu.lit_refl_night_obj;
      progs[n++] = &s->gpu.lit_inline_refl_night_obj;
      progs[n++] = &s->gpu.lit_vgi_refl_night_obj;
    }
    float origin[2] = { g->origin_x, g->origin_z };
    int dim[2] = { g->w, g->h };
    for (int i = 0; i < n; i++) {
      struct Lit *l = progs[i];
      int gu = LIGHT_GRID_UNIT, du = LIGHT_DATA_UNIT;
      SetShaderValue(l->sh, l->light_grid_loc, &gu, SHADER_UNIFORM_SAMPLER2D);
      SetShaderValue(l->sh, l->light_data_loc, &du, SHADER_UNIFORM_SAMPLER2D);
      SetShaderValue(l->sh, l->light_origin_loc, origin, SHADER_UNIFORM_VEC2);
      SetShaderValue(l->sh, l->light_cell_loc, &g->cell, SHADER_UNIFORM_FLOAT);
      SetShaderValue(l->sh, l->light_dim_loc, dim, SHADER_UNIFORM_IVEC2);
    }
  }
  rlActiveTextureSlot(LIGHT_GRID_UNIT);
  if (g->index.id) rlEnableTexture(g->index.id); else rlDisableTexture();
  rlActiveTextureSlot(LIGHT_DATA_UNIT);
  if (g->data.id) rlEnableTexture(g->data.id); else rlDisableTexture();
  rlActiveTextureSlot(0);
}
