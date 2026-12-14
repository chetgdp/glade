// ris.c
// Work list item 9: importance sampling of the many lights, then ReSTIR spatial and temporal
// reuse. light.c has already laid the lights out as one record per emitter; here the shading pass
// stops reading the town grid's four nearest lights and instead reads a reservoir a few small
// passes build at the bounce target's resolution:
//
//   ris_gen      draw light_ris_candidates lights per bounce texel from the proposal grid's eight
//                nearest, trace one shadow ray each, keep one weighted reservoir
//   ris_spatial  merge the 3x3 block of reservoirs around each texel (no rays)
//   ris_temporal merge last frame's reprojected reservoir (no rays)
//
// The screen pass then traces one more ray, for the winning light, so the lamp shadows stay at
// full resolution. RIS_CANDIDATES rays at bounce resolution is about one a pixel; the grid's four
// a pixel become one or two, and lights past the grid's fourth join the estimate. Mode 0 never
// runs any of this and draws the item-3 grid, so its image and cost are untouched.
#include "game.h"
#include <stdio.h>

// Concatenated in front of each stage, the same way draw.c builds its lit programs.
static const char common_fs[] = {
#embed "common.fs"
, 0 };
static const char trace_fs[] = {
#embed "trace.fs"
, 0 };
static const char lit_vs[] = {
#embed "lit.vs"
, 0 };
static const char ris_common_fs[] = {
#embed "ris_common.fs"
, 0 };
static const char gen_fs[] = {
#embed "ris_gen.fs"
, 0 };
static const char spatial_fs[] = {
#embed "ris_spatial.fs"
, 0 };
static const char temporal_fs[] = {
#embed "ris_temporal.fs"
, 0 };

static char ris_src[sizeof(common_fs) + sizeof(trace_fs) + 160 + sizeof(ris_common_fs) + 16384];

static void append(char **p, const char *s) {
  for (; *s; s++) *(*p)++ = *s;
}

// common.fs carries the #version line and the precision, trace.fs the shadow walk the candidate
// stage needs, ris_common.fs the target and the texel reconstruction, then the stage's body.
static Shader load_ris(const char *defs, const char *body, int rays) {
  char *p = ris_src;
  append(&p, common_fs);
  if (rays) append(&p, trace_fs);
  append(&p, defs);
  append(&p, ris_common_fs);
  append(&p, body);
  *p = 0;
  return LoadShaderFromMemory(lit_vs, ris_src);
}

// Uniform locations are per program, so each stage keeps its own set.
static void ris_locs(Shader sh, struct RisLoc *l) {
  l->aux = GetShaderLocation(sh, "u_aux");
  l->src = GetShaderLocation(sh, "u_src");
  l->hist = GetShaderLocation(sh, "u_hist");
  l->data = GetShaderLocation(sh, "u_light_data");
  l->prop = GetShaderLocation(sh, "u_light_prop");
  l->count = GetShaderLocation(sh, "u_light_count");
  l->inv_vp = GetShaderLocation(sh, "u_inv_vp");
  l->eye = GetShaderLocation(sh, "u_eye");
  l->prev_vp = GetShaderLocation(sh, "u_prev_vp");
  l->prev_eye = GetShaderLocation(sh, "u_prev_eye");
  l->has_hist = GetShaderLocation(sh, "u_has_history");
  l->frame = GetShaderLocation(sh, "u_frame");
  l->m_max = GetShaderLocation(sh, "u_history_max");
  l->origin = GetShaderLocation(sh, "u_light_origin");
  l->cell = GetShaderLocation(sh, "u_light_cell");
  l->dim = GetShaderLocation(sh, "u_light_dim");
  l->nodes = GetShaderLocation(sh, "u_nodes");
  l->tris = GetShaderLocation(sh, "u_tris");
  l->trace_mode = GetShaderLocation(sh, "u_trace_mode");
  l->tri_count = GetShaderLocation(sh, "u_tri_count");
  // Work list item 10's follow-up: -1 in every stage but the object-aware candidate pass.
  l->obj_geo = GetShaderLocation(sh, "u_obj_geo");
  l->obj_dyn = GetShaderLocation(sh, "u_obj_dyn");
  l->obj_count = GetShaderLocation(sh, "u_obj_count");
  l->obj_tri_base = GetShaderLocation(sh, "u_obj_tri_base");
  l->pill_a = GetShaderLocation(sh, "u_pill_a");
  l->pill_b = GetShaderLocation(sh, "u_pill_b");
  l->pill_col = GetShaderLocation(sh, "u_pill_col");
}

// One set of uniform names across the three stages; a stage that compiles one out reads -1 and
// setting -1 is a no-op.
static void ris_bind_static(Shader sh, struct RisLoc *l) {
  int au = RIS_AUX_UNIT, du = LIGHT_DATA_UNIT, pu = RIS_SRC_UNIT, su = RIS_SRC_UNIT, hu = RIS_HIST_UNIT;
  int nu = NODE_UNIT, tu = TRI_UNIT;
  SetShaderValue(sh, l->aux, &au, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->data, &du, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->prop, &pu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->src, &su, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->hist, &hu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->nodes, &nu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->tris, &tu, SHADER_UNIFORM_SAMPLER2D);
  // Work list item 10's follow-up: the object-aware candidate stage walks the cars' trees. The top
  // level goes on its own unit because the aux plane already holds RIS_AUX_UNIT, and the world
  // pass rebinds that unit before anything else samples it. Both are -1 in the other stages.
  int og = OBJ_GEO_UNIT, od = RIS_OBJ_DYN_UNIT;
  SetShaderValue(sh, l->obj_geo, &og, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->obj_dyn, &od, SHADER_UNIFORM_SAMPLER2D);
}

// The #defines of every stage: the candidate count and the proposal depth of the light grid. The
// candidate count is clamped once, so the object variant compiles the same loop bound.
static int ris_candidate_count(const Scene *s) {
  int n = s->light.light_ris_candidates;
  return n < 1 ? 1 : n > 16 ? 16 : n;
}

static void ris_defs(char *defs, size_t cap, int n, const char *extra) {
  snprintf(defs, cap, "#define RIS_CANDIDATES %d\n#define RIS_LANES %d\n%s", n, LIGHT_PROP_K,
           extra ? extra : "");
}

// Compile the three reservoir passes. Called on the first Y press that selects a sampling mode,
// beside the two screen programs in draw.c, so a page that never asks keeps its exact startup.
int ris_init_programs(Scene *s) {
  Ris *r = &s->gpu.ris;
  if (r->gen.id && r->spatial.id && r->temporal.id) return 1;
  char defs[96];
  ris_defs(defs, sizeof defs, ris_candidate_count(s), NULL);
  r->gen = load_ris(defs, gen_fs, 1);
  r->spatial = load_ris(defs, spatial_fs, 0);
  r->temporal = load_ris(defs, temporal_fs, 0);
  if (!r->gen.id || !r->spatial.id || !r->temporal.id) return 0;
  Shader sh[3] = { r->gen, r->spatial, r->temporal };
  for (int i = 0; i < 3; i++) {
    ris_locs(sh[i], &r->loc[i]);
    ris_bind_static(sh[i], &r->loc[i]);
  }
  return 1;
}

// Work list item 10's follow-up: the candidate stage again with LIT_OBJECTS, so a car's shadow ray
// enters the reservoir's weights exactly as the world's tree does in the plain stage. Its own
// program, because the three stages above are the ones a Q-off page draws; compiled by draw.c when
// both Y and Q are selected. The reuse stages carry no rays, so they need no variant.
int ris_init_object_program(Scene *s) {
  Ris *r = &s->gpu.ris;
  if (r->gen_obj.id) return 1;
  char defs[96];
  ris_defs(defs, sizeof defs, ris_candidate_count(s), "#define LIT_OBJECTS\n");
  r->gen_obj = load_ris(defs, gen_fs, 1);
  if (!r->gen_obj.id) return 0;
  ris_locs(r->gen_obj, &r->loc_obj);
  ris_bind_static(r->gen_obj, &r->loc_obj);
  return 1;
}

// Drop the accumulated reservoir. Called from every toggle, scene change and resize, like the
// SVGF and TAA histories; a reservoir reprojected through a stale view-projection is garbage.
void ris_reset(Scene *s) {
  Ris *r = &s->gpu.ris;
  r->hist_valid = 0;
  r->hist_index = 0;
  r->frame = 0;
  r->ran = 0;
}

static void ris_unload(Scene *s) {
  Ris *r = &s->gpu.ris;
  if (r->gen_tex.id) UnloadRenderTexture(r->gen_tex);
  if (r->spatial_tex.id) UnloadRenderTexture(r->spatial_tex);
  for (int i = 0; i < 2; i++)
    if (r->hist[i].id) UnloadRenderTexture(r->hist[i]);
  r->gen_tex = (RenderTexture2D){ 0 };
  r->spatial_tex = (RenderTexture2D){ 0 };
  r->hist[0] = (RenderTexture2D){ 0 };
  r->hist[1] = (RenderTexture2D){ 0 };
  r->result = (Texture2D){ 0 };
  ris_reset(s);
}

// Follows the bounce target, because the aux plane the chain reconstructs world positions from
// does. A resize therefore restarts the history.
static void ensure_ris_targets(Scene *s) {
  Ris *r = &s->gpu.ris;
  int w = s->gpu.half.texture.width, h = s->gpu.half.texture.height;
  if (w < 1 || h < 1) return;
  if (r->gen_tex.id && r->gen_tex.texture.width == w && r->gen_tex.texture.height == h) return;
  ris_unload(s);
  r->gen_tex = load_color_target(w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32);
  r->spatial_tex = load_color_target(w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32);
  for (int i = 0; i < 2; i++) r->hist[i] = load_color_target(w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32);
}

// src is only the texture raylib draws with; the stage reads the framebuffer position, not the
// texture coordinate, so its size comes from the source rectangle and must match the target.
static void ris_pass(Shader sh, RenderTexture2D dst, Texture2D src) {
  BeginTextureMode(dst);
  rlActiveDrawBuffers(1);
  // The texels are reservoir values, not coverage: blending would average indices.
  rlDisableColorBlend();
  BeginShaderMode(sh);
  DrawTextureRec(src, (Rectangle){ 0, 0, (float)src.width, (float)src.height }, (Vector2){ 0, 0 }, WHITE);
  EndShaderMode();
  rlEnableColorBlend();
  EndTextureMode();
}

static void ris_uniforms(Scene *s, Shader sh, struct RisLoc *l, Matrix inv_vp, Vector3 eye, int frame) {
  LightGrid *g = &s->gpu.light_grid;
  SetShaderValue(sh, l->count, &g->count, SHADER_UNIFORM_INT);
  SetShaderValueMatrix(sh, l->inv_vp, inv_vp);
  SetShaderValue(sh, l->eye, &eye.x, SHADER_UNIFORM_VEC3);
  SetShaderValue(sh, l->frame, &frame, SHADER_UNIFORM_INT);
  // The proposal grid's cell space, and the walk the candidate stage's shadow rays take. All four
  // are -1 in the reuse stages, which set nothing.
  float origin[2] = { g->origin_x, g->origin_z };
  int dim[2] = { g->w, g->h };
  int mode = (int)s->trace.mode;
  SetShaderValue(sh, l->origin, origin, SHADER_UNIFORM_VEC2);
  SetShaderValue(sh, l->cell, &g->cell, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->dim, dim, SHADER_UNIFORM_IVEC2);
  SetShaderValue(sh, l->trace_mode, &mode, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->tri_count, &s->world.tri_count, SHADER_UNIFORM_INT);
  // The candidate stage's shadow rays meet the player's capsule, so its weights and the screen's
  // own shadow ray agree on what the body occludes.
  float r = s->buildings.player_radius;
  float pa[4] = { s->player.feet.x, s->player.feet.y + r, s->player.feet.z, r };
  float pb[4] = { s->player.feet.x, s->player.feet.y + s->player.eye_h, s->player.feet.z, 0.0f };
  float pc[3] = { 0.72f, 0.78f, 0.86f };
  SetShaderValue(sh, l->pill_a, pa, SHADER_UNIFORM_VEC4);
  SetShaderValue(sh, l->pill_b, pb, SHADER_UNIFORM_VEC4);
  SetShaderValue(sh, l->pill_col, pc, SHADER_UNIFORM_VEC3);
}

// Build this frame's reservoir and hand the stage the mode selects to the screen pass. vp is the
// same jittered view-projection the bounce pass rendered with, so the reconstruction of a texel's
// world position matches the aux plane exactly.
void ris_frame(Scene *s, Matrix vp, Vector3 eye) {
  Ris *r = &s->gpu.ris;
  if (!r->ready || !s->gpu.half.id) return;
  ensure_ris_targets(s);
  if (!r->gen_tex.id) return;
  int mode = s->light.light_sampling;
  int frame = mode == 3 ? r->frame : 0;
  Matrix inv_vp = MatrixInvert(vp);
  LightGrid *g = &s->gpu.light_grid;

  rlActiveTextureSlot(RIS_AUX_UNIT);
  rlEnableTexture(s->gpu.half_aux.id);
  rlActiveTextureSlot(RIS_SRC_UNIT);
  if (g->prop.id) rlEnableTexture(g->prop.id); else rlDisableTexture();
  rlActiveTextureSlot(LIGHT_DATA_UNIT);
  if (g->data.id) rlEnableTexture(g->data.id); else rlDisableTexture();
  rlActiveTextureSlot(0);

  // Work list item 10's follow-up: while the cars are on, the candidate stage walks their trees
  // too, so the reservoir's visibility weights and the screen's own shadow ray agree on what a car
  // occludes. All or nothing with the screen variants: an object-aware chain feeding a static screen
  // would pick lights the screen then zeroes, which reads as extra salt inside a car's shadow.
  int objects = s->light.cars && s->gpu.obj_ready && s->gpu.ris_obj_ready && r->gen_obj.id;
  Shader gen = objects ? r->gen_obj : r->gen;
  struct RisLoc *gl = objects ? &r->loc_obj : &r->loc[0];
  if (objects) {
    // Units 13 and 14 are free here: the filter chain has finished, and the object stages that
    // draw after this frame's chain bind their own copies again before they sample.
    rlActiveTextureSlot(OBJ_GEO_UNIT);
    if (s->cars.geo.id) rlEnableTexture(s->cars.geo.id); else rlDisableTexture();
    rlActiveTextureSlot(RIS_OBJ_DYN_UNIT);
    if (s->cars.dyn.id) rlEnableTexture(s->cars.dyn.id); else rlDisableTexture();
    rlActiveTextureSlot(0);
  }
  ris_uniforms(s, gen, gl, inv_vp, eye, frame);
  if (objects) {
    int oc = s->cars.count, tb = s->cars.tri_base;
    SetShaderValue(gen, gl->obj_count, &oc, SHADER_UNIFORM_INT);
    SetShaderValue(gen, gl->obj_tri_base, &tb, SHADER_UNIFORM_INT);
  }
  ris_pass(gen, r->gen_tex, s->gpu.half_aux);
  Texture2D result = r->gen_tex.texture;

  if (mode >= 2) {
    rlActiveTextureSlot(RIS_SRC_UNIT);
    rlEnableTexture(r->gen_tex.texture.id);
    rlActiveTextureSlot(0);
    ris_uniforms(s, r->spatial, &r->loc[1], inv_vp, eye, frame);
    ris_pass(r->spatial, r->spatial_tex, r->gen_tex.texture);
    result = r->spatial_tex.texture;

    if (mode >= 3) {
      struct RisLoc *l = &r->loc[2];
      int prev = r->hist_index;
      int cur = r->hist_valid ? 1 - prev : 1;   // never write the texture the shader samples
      int has = r->hist_valid;
      float mmax = (float)s->light.light_ris_history;
      SetShaderValueMatrix(r->temporal, l->prev_vp, r->prev_vp);
      SetShaderValue(r->temporal, l->prev_eye, &r->prev_eye.x, SHADER_UNIFORM_VEC3);
      SetShaderValue(r->temporal, l->has_hist, &has, SHADER_UNIFORM_INT);
      SetShaderValue(r->temporal, l->m_max, &mmax, SHADER_UNIFORM_FLOAT);
      rlActiveTextureSlot(RIS_SRC_UNIT);
      rlEnableTexture(r->spatial_tex.texture.id);
      rlActiveTextureSlot(RIS_HIST_UNIT);
      if (r->hist_valid) rlEnableTexture(r->hist[prev].texture.id); else rlDisableTexture();
      rlActiveTextureSlot(0);
      ris_uniforms(s, r->temporal, l, inv_vp, eye, frame);
      ris_pass(r->temporal, r->hist[cur], r->spatial_tex.texture);
      r->hist_index = cur;
      r->hist_valid = 1;
      r->prev_vp = vp;
      r->prev_eye = eye;
      r->frame++;
      result = r->hist[cur].texture;
    } else {
      r->hist_valid = 0;
    }
  } else {
    r->hist_valid = 0;
  }

  r->result = result;
  r->ran = 1;
  rlActiveTextureSlot(RIS_RES_UNIT);
  rlEnableTexture(result.id);
  rlActiveTextureSlot(0);
}
