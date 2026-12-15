// vgi.c
// Per-vertex GI (work list item 1): weld the mesh corners into vertices, trace one bounce ray per
// vertex per pass into a vertex light texture, and let the world vertex shader interpolate the
// result across the faces. The bounce is view independent, so the first sweep is a one-time cost per
// scene, paid in budget slices so no single frame carries all of it. The day-night cycle moves the
// key light, so after that first sweep the tracer keeps going while the key moves, blending each
// new pass in as an exponential moving average (vgi_frame), and stops once the key holds still.
#include "game.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <GLES3/gl3.h>

// Corners of one flat face share a position and a face normal, so the weld key is that pair on a
// coarse grid: fine enough that a crease never joins (the normal quantises to ~0.5 degrees),
// coarse enough that the two triangles of a quad always land on the same keys.
static void corner_key(const Tri *t, int corner, int32_t q[4]) {
  Vector3 p = corner == 0 ? t->a : corner == 1 ? t->b : t->c;
  Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(t->b, t->a), Vector3Subtract(t->c, t->a)));
  q[0] = (int32_t)lroundf(p.x * 1024.0f);
  q[1] = (int32_t)lroundf(p.y * 1024.0f);
  q[2] = (int32_t)lroundf(p.z * 1024.0f);
  int r = (int)lroundf(n.x * 127.0f) + 128;
  int g = (int)lroundf(n.y * 127.0f) + 128;
  int b = (int)lroundf(n.z * 127.0f) + 128;
  q[3] = r | (g << 8) | (b << 16);
}

static uint32_t key_hash(const int32_t q[4]) {
  uint32_t h = (uint32_t)q[0] * 0x9E3779B1u;
  h ^= h >> 15; h += (uint32_t)q[1] * 0x85EBCA6Bu;
  h ^= h >> 13; h += (uint32_t)q[2] * 0xC2B2AE35u;
  h ^= h >> 16; h += (uint32_t)q[3] * 0x27D4EB2Fu;
  h ^= h >> 15;
  return h;
}

// One float per corner or slot, padded to whole DATA_TEX_W rows so the shader's texel maths stays a
// shift and a mask. R32F holds every index here exactly; the shader rounds before an int cast.
static Texture2D index_texture(const float *data, int count) {
  Texture2D t = { 0 };
  if (count <= 0) return t;
  int w = DATA_TEX_W, h = (count + w - 1) / w;
  float *pad = calloc((size_t)w * (size_t)h, sizeof(float));
  if (!pad) return t;
  memcpy(pad, data, sizeof(float) * (size_t)count);
  t = (Texture2D){ rlLoadTexture(pad, w, h, PIXELFORMAT_UNCOMPRESSED_R32, 1), w, h, 1,
                   PIXELFORMAT_UNCOMPRESSED_R32 };
  free(pad);
  rlTextureParameters(t.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(t.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(t.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(t.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
  return t;
}

static void vgi_unload(Scene *s) {
  VgiAccum *v = &s->gpu.vgi;
  if (v->accum.id) UnloadRenderTexture(v->accum);
  if (v->map.id) UnloadTexture(v->map);
  if (v->raw.id) UnloadTexture(v->raw);
  v->accum = (RenderTexture2D){ 0 };
  v->map = (Texture2D){ 0 };
  v->raw = (Texture2D){ 0 };
  v->slots = 0;
  v->rows = 0;
  v->pass = 0;
  v->row = 0;
  v->ready = 0;
}

// Weld every mesh corner to a vertex slot, then rebuild the vertex light texture it indexes.
// A quad's two triangles share their diagonal corners, so their interpolated light meets exactly
// and no face seams along the diagonal; a crease keeps two slots because the normals differ.
void vgi_build(Scene *s) {
  VgiAccum *v = &s->gpu.vgi;
  vgi_unload(s);
  int corners = 3 * s->world.tri_count;
  if (corners <= 0) return;
  uint32_t cap = 4096;
  while (cap < (uint32_t)corners * 2u) cap <<= 1;
  uint32_t *tab = calloc(cap, sizeof(uint32_t));   // 0 empty, else slot + 1
  float *map = malloc(sizeof(float) * (size_t)corners);
  float *raw = calloc((size_t)corners, sizeof(float));
  if (!tab || !map || !raw) { free(tab); free(map); free(raw); return; }
  int slots = 0;
  int32_t q[4], k[4];
  for (int c = 0; c < corners; c++) {
    corner_key(&s->world.tris[c / 3], c % 3, q);
    uint32_t i = key_hash(q) & (cap - 1);
    for (;;) {
      uint32_t e = tab[i];
      if (e == 0) {
        tab[i] = (uint32_t)(slots + 1);
        raw[slots] = (float)c;
        map[c] = (float)slots;
        slots++;
        break;
      }
      int owner = (int)raw[e - 1];
      corner_key(&s->world.tris[owner / 3], owner % 3, k);
      if (k[0] == q[0] && k[1] == q[1] && k[2] == q[2] && k[3] == q[3]) { map[c] = (float)(e - 1); break; }
      i = (i + 1) & (cap - 1);
    }
  }
  free(tab);
  v->map = index_texture(map, corners);
  v->raw = index_texture(raw, slots);
  v->slots = slots;
  v->rows = (slots + DATA_TEX_W - 1) / DATA_TEX_W;
  v->accum = load_color_target(DATA_TEX_W, v->rows, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
  free(map);
  free(raw);
  SetShaderValue(v->trace, v->sky_loc, &s->light.sky_gain, SHADER_UNIFORM_FLOAT);
  int bvh = (int)TRACE_BVH;   // closest_hit walks the BVH only, so the tracer never brute forces
  SetShaderValue(v->trace, v->tri_count_loc, &s->world.tri_count, SHADER_UNIFORM_INT);
  SetShaderValue(v->trace, v->trace_mode_loc, &bvh, SHADER_UNIFORM_INT);
  vgi_reset(s);
}

// Drop the accumulated light: the next frame starts a fresh sweep from the first row.
void vgi_reset(Scene *s) {
  VgiAccum *v = &s->gpu.vgi;
  v->pass = 0;
  v->row = 0;
  v->ready = 0;
  if (!v->accum.id) return;
  rlEnableFramebuffer(v->accum.id);
  rlActiveDrawBuffers(1);
  ClearBackground((Color){ 0, 0, 0, 0 });   // glClear is not a blend, so the blend state is untouched
  rlDisableFramebuffer();
}

static int key_moved(const VgiAccum *v, const SkyBlock *b) {
  for (int i = 0; i < 3; i++)
    if (v->baked_key[i] != b->key_dir[i] || v->baked_key[3 + i] != b->key[i]) return 1;
  return 0;
}

// Trace one budget slice. rgb sums the radiance and a counts the samples, so the world shader
// divides by the count and a half-swept vertex still shows a mean rather than a hole.
//
// The first vgi_samples passes add (dst + src): the exact mean of one sample per elevation stratum,
// as before the cycle. Every pass after that blends dst * (1 - 1/N) + src, with N = vgi_samples, an
// exponential moving average whose count settles at N, so the old light fades out over about one
// full sweep and the vertex light trails a moving key by that much. The stratum and the random
// numbers repeat every N passes, so a still key converges to the same N-sample estimate instead of
// gaining noise. The sweep stops once a whole pass ran against an unchanged key (paused cycle).
void vgi_frame(Scene *s) {
  VgiAccum *v = &s->gpu.vgi;
  if (!v->accum.id) return;
  const SkyBlock *b = &s->sky.block;
  if (v->ready) {
    if (!key_moved(v, b)) return;
    v->ready = 0;   // the key moved since the sweep stopped: refresh by blending, no clear
  }
  int rows = s->light.vgi_budget / DATA_TEX_W;
  if (rows < 1) rows = 1;
  int row0 = v->row, row1 = row0 + rows;
  if (row1 > v->rows) row1 = v->rows;
  int samples = s->light.vgi_samples;
  int span = row1 - row0, pass = v->pass % samples, slots = v->slots;
  if (row0 == 0) {   // a pass starts: remember the key it traces against
    for (int i = 0; i < 3; i++) { v->baked_key[i] = b->key_dir[i]; v->baked_key[3 + i] = b->key[i]; }
  }
  Shader sh = v->trace;
  SetShaderValue(sh, v->pass_loc, &pass, SHADER_UNIFORM_INT);
  SetShaderValue(sh, v->samples_loc, &samples, SHADER_UNIFORM_INT);
  SetShaderValue(sh, v->row0_loc, &row0, SHADER_UNIFORM_INT);
  SetShaderValue(sh, v->rows_loc, &span, SHADER_UNIFORM_INT);
  SetShaderValue(sh, v->count_loc, &slots, SHADER_UNIFORM_INT);
  // The texture is the target: it must not also be bound for sampling. The quad is only a
  // carrier, its unit 0 texture is never sampled.
  rlActiveTextureSlot(VGI_UNIT);
  rlDisableTexture();
  rlActiveTextureSlot(VGI_RAW_UNIT);
  rlEnableTexture(v->raw.id);
  rlActiveTextureSlot(0);
  BeginTextureMode(v->accum);
  rlActiveDrawBuffers(1);
  rlEnableColorBlend();
  float keep = v->pass < samples ? 1.0f : 1.0f - 1.0f / (float)samples;
  glBlendColor(0.0f, 0.0f, 0.0f, keep);
  rlSetBlendFactors(GL_ONE, GL_CONSTANT_ALPHA, GL_FUNC_ADD);
  rlSetBlendMode(RL_BLEND_CUSTOM);
  BeginShaderMode(sh);
  DrawTextureRec(s->gpu.blue, (Rectangle){ 0, 0, (float)v->accum.texture.width, (float)v->accum.texture.height },
                 (Vector2){ 0, 0 }, WHITE);
  EndShaderMode();
  rlSetBlendMode(RL_BLEND_ALPHA);
  // The frame draws the world and the HUD with blending on, so leave it on: an unblended glyph
  // quad is a solid block, and nothing else in this path re-enables it.
  rlEnableColorBlend();
  EndTextureMode();
  rlActiveTextureSlot(VGI_RAW_UNIT);
  rlDisableTexture();
  rlActiveTextureSlot(0);
  v->row = row1;
  if (row1 >= v->rows) {
    v->row = 0;
    v->pass++;
    // Done once every stratum is in and the pass just finished saw a still key. The pass count
    // stops growing past 2N so it cannot overflow over a long session; only pass >= N matters.
    if (v->pass >= samples && !key_moved(v, b)) v->ready = 1;
    if (v->pass >= 2 * samples) v->pass = samples + v->pass % samples;
  }
}

// Hand the light and the corner map to the world vertex shader.
void vgi_bind(Scene *s) {
  VgiAccum *v = &s->gpu.vgi;
  int ready = (v->accum.id && v->map.id) ? 1 : 0;
  SetShaderValue(s->gpu.lit_vgi.sh, s->gpu.lit_vgi.vgi_ready_loc, &ready, SHADER_UNIFORM_INT);
  SetShaderValue(s->gpu.lit_vgi_night.sh, s->gpu.lit_vgi_night.vgi_ready_loc, &ready, SHADER_UNIFORM_INT);
  // Work list item 10: the object-aware per-vertex variants read the same light, so they need the
  // same ready flag while the cars are on.
  if (s->gpu.obj_ready) {
    SetShaderValue(s->gpu.lit_vgi_obj.sh, s->gpu.lit_vgi_obj.vgi_ready_loc, &ready, SHADER_UNIFORM_INT);
    SetShaderValue(s->gpu.lit_vgi_night_obj.sh, s->gpu.lit_vgi_night_obj.vgi_ready_loc, &ready,
                   SHADER_UNIFORM_INT);
  }
  // Work list item 8: the mirror variant reads the same light, so it needs the same flag.
  if (s->gpu.refl_ready) {
    SetShaderValue(s->gpu.lit_vgi_refl.sh, s->gpu.lit_vgi_refl.vgi_ready_loc, &ready, SHADER_UNIFORM_INT);
    SetShaderValue(s->gpu.lit_vgi_refl_night.sh, s->gpu.lit_vgi_refl_night.vgi_ready_loc, &ready,
                   SHADER_UNIFORM_INT);
  }
  // Work list item 10's follow-up: the mirror variant with the object walk reads it too.
  if (s->gpu.refl_obj_ready) {
    SetShaderValue(s->gpu.lit_vgi_refl_obj.sh, s->gpu.lit_vgi_refl_obj.vgi_ready_loc, &ready,
                   SHADER_UNIFORM_INT);
    SetShaderValue(s->gpu.lit_vgi_refl_night_obj.sh, s->gpu.lit_vgi_refl_night_obj.vgi_ready_loc, &ready,
                   SHADER_UNIFORM_INT);
  }
  rlActiveTextureSlot(VGI_UNIT);
  if (v->accum.id) rlEnableTexture(v->accum.texture.id); else rlDisableTexture();
  rlActiveTextureSlot(VGI_MAP_UNIT);
  if (v->map.id) rlEnableTexture(v->map.id); else rlDisableTexture();
  rlActiveTextureSlot(0);
}

// Depth-only prepass with the per-vertex pass's own vertex shader, so the shading pass that follows
// with depth EQUAL transforms every vertex with the same source and the same arithmetic.
void vgi_draw_depth(Scene *s) {
  Shader sh = s->gpu.sh_depth_vgi_refl;
  for (int i = 0; i < s->world.model_count; i++) {
    int base = i * MESH_CHUNK_TRIS * 3;
    SetShaderValue(sh, s->gpu.depth_vgi_refl_base_loc, &base, SHADER_UNIFORM_INT);
    s->world.models[i].materials[0].shader = sh;
    DrawModel(s->world.models[i], (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
  }
}

// World pass with the per-vertex light. Chunks are drawn in upload order, so each one only needs
// the corner index its first vertex has in the corner map.
void vgi_draw_world(Scene *s) {
  // Work list item 10: with the cars on, the world's shadow and bounce rays meet them. The mirror
  // variants carry the object walk too (item 10's follow-up), so V + Q + M picks that pair.
  int cars = s->light.cars && s->gpu.obj_ready;
  struct Lit *l;
  if (reflections_on(s)) {
    int obj = cars && s->gpu.refl_obj_ready;
    if (s->light.lights) l = obj ? &s->gpu.lit_vgi_refl_night_obj : &s->gpu.lit_vgi_refl_night;
    else l = obj ? &s->gpu.lit_vgi_refl_obj : &s->gpu.lit_vgi_refl;
  } else if (cars) {
    l = s->light.lights ? &s->gpu.lit_vgi_night_obj : &s->gpu.lit_vgi_obj;
  } else {
    l = s->light.lights ? &s->gpu.lit_vgi_night : &s->gpu.lit_vgi;
  }
  Shader sh = l->sh;
  for (int i = 0; i < s->world.model_count; i++) {
    int base = i * MESH_CHUNK_TRIS * 3;
    SetShaderValue(sh, l->vgi_base_loc, &base, SHADER_UNIFORM_INT);
    s->world.models[i].materials[0].shader = sh;
    DrawModel(s->world.models[i], (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
  }
}
