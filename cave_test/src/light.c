// light.c
// The L key: the fire as a cluster of small lights. The core keeps core_frac of the intensity and
// stays the light the per-pixel shadow and every bounce are traced against; the tongues carry the
// rest. The raytrace town's light grid is the machinery: per cell the nearest few light indices,
// and one record per light. The cave's lights all sit in the fire, so every cell holds the same
// set; what changes is the records, re-uploaded every frame because the tongues move.
//
// The reservoir passes' proposal grid is built in the same sort, eight deep.
#include "game.h"
#include <math.h>
#include <stdlib.h>

// Grid resolution cap; only guards a pathological light_cell from asking for a texture the GPU
// would refuse.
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

// Two RGBA32F texels per light: (position, 0) (linear intensity, 0).
static void pack(const LightGrid *g, float *data) {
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
}

static void build_data(Scene *s) {
  LightGrid *g = &s->gpu.light_grid;
  int texels = 2 * g->count;
  int w = LIGHT_TEX_W, h = (texels + w - 1) / w;
  float *data = calloc((size_t)w * (size_t)h * 4, sizeof(float));   // 4 floats per RGBA32F texel
  if (!data) return;
  pack(g, data);
  g->data = (Texture2D){ rlLoadTexture(data, w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1), w, h, 1,
                         PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
  free(data);
  rlTextureParameters(g->data.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(g->data.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(g->data.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(g->data.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
}

static void tongues(Scene *s) {
  LightGrid *g = &s->gpu.light_grid;
  if (!g->items) {
    g->cap = FIRE_TONGUES;
    g->items = calloc(FIRE_TONGUES, sizeof(Light));
    if (!g->items) { g->cap = 0; return; }
  }
  g->count = FIRE_TONGUES;
  for (int i = 0; i < FIRE_TONGUES; i++) g->items[i] = (Light){ s->fire.tongue_pos[i], s->fire.tongue_rgb[i] };
}

// Call after generate_world. The grid spans the room's floor plan with a margin, so the fire
// (behind the prisoner) and every lit surface fall inside it.
void light_build(Scene *s) {
  light_unload(s);
  tongues(s);
  const Room *R = &s->room;
  float ex = fmaxf(fabsf(R->x0), fabsf(R->x1)) + 1.0f;
  float ez = R->depth + 1.0f;
  build_index(s, ex, ez);
  if (s->gpu.light_grid.count > 0) build_data(s);
  s->gpu.light_grid.uniforms_dirty = 1;
}

// Per frame while L is on: the tongues moved this tick, so their records go up again. Sixteen
// texels; the index grid does not change (every cell holds all of them).
void light_update(Scene *s) {
  LightGrid *g = &s->gpu.light_grid;
  if (!s->light.lights || !g->data.id) return;
  tongues(s);
  static float data[8 * FIRE_TONGUES];
  pack(g, data);
  rlUpdateTexture(g->data.id, 0, 0, 2 * g->count, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, data);
}

// Publish the grid's cell space once per scene load, and hand both textures to their units every
// frame: the SVGF temporal pass binds its history and its luma moments to the same two units, so the
// lights are rebound after the filter chain and before the only pass that reads them.
void light_bind(Scene *s) {
  LightGrid *g = &s->gpu.light_grid;
  if (g->uniforms_dirty) {
    g->uniforms_dirty = 0;
    struct Lit *progs[4 + 4 + 3 + 3 + 3 + 2];
    int n = 0;
    for (int p = 0; p < 4; p++) {
      progs[n++] = &s->gpu.lit_night[p];
      progs[n++] = &s->gpu.lit_path_night[p];
    }
    progs[n++] = &s->gpu.lit_vgi_night;
    progs[n++] = &s->gpu.lit_face_night;
    progs[n++] = &s->gpu.lit_path_face_night;
    // The cluster mirror variants are compiled after the first toggle, so they only
    // exist here once refl_ready is set (which also marks the grid constants dirty).
    if (s->gpu.refl_ready) {
      progs[n++] = &s->gpu.lit_refl_night;
      progs[n++] = &s->gpu.lit_inline_refl_night;
      progs[n++] = &s->gpu.lit_vgi_refl_night;
    }
    // The letters pass's night variants, once compiled.
    for (int p = 2; p < 4; p++) if (s->gpu.lit_letters[p].sh.id) progs[n++] = &s->gpu.lit_letters[p];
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
