// draw.c
// shaders, world mesh upload, world/HUD rendering.
#include "game.h"
#include <stdlib.h>

// GLSL ES 3.00 sources, compiled in with #embed (build.sh: --embed-dir=src/shaders).
static const char lit_vs[] = {
#embed "lit.vs"
, 0 };
static const char common_fs[] = {
#embed "common.fs"
, 0 };
static const char sky_fs[] = {
#embed "sky.fs"
, 0 };
static const char lit_fs[] = {
#embed "lit.fs"
, 0 };
static const char trace_fs[] = {
#embed "trace.fs"
, 0 };
static const char blur_fs[] = {
#embed "blur.fs"
, 0 };
static const char atrous_fs[] = {
#embed "atrous.fs"
, 0 };
static const char temporal_fs[] = {
#embed "temporal.fs"
, 0 };
static const char copy_fs[] = {
#embed "copy.fs"
, 0 };

// Profiler readout, crosshair and stamina bars. Blue while the dash-jump window is open; red after a missed dash-jump.
void draw_hud(const Scene *s) {
  int w = s->input.width, h = s->input.height;
  perf_draw(&s->perf);
  Color tc = { 255, 255, 255, 235 };
  DrawText(TextFormat("%d tris  %d nodes  depth %d  build %.1f ms  %d draws", s->world.tri_count,
                      s->bvh.node_count, s->bvh.depth, s->bvh.build_ms, s->world.model_count), 10, 166, 20, tc);
  static const char *mode_name[] = { "BVH", "brute force", "off" };
  DrawText(TextFormat("[1-4] scene %d  [T] shadows: %s%s", s->trace.preset + 1, mode_name[s->trace.mode],
                      s->world.tri_count > BRUTE_FORCE_MAX_TRIS ? "  (brute force <= 1024 tris)" : ""),
           10, 190, 20, tc);
  static const char *blur_name[] = { "off", "distance", "a-trous", "svgf" };
  static const char *noise_name[] = { "ign", "blue", "hammersley" };
  DrawText(TextFormat("[R] rays %d  [B] bounce %s  [H] bounce res %s  [N] blur %s  [G] noise %s",
                      DEFAULT_BOUNCE_RAYS[s->light.ray_step], s->light.bounce ? "on" : "off",
                      s->light.bounce_div == 1 ? "full" : s->light.bounce_div == 2 ? "half" : "quarter",
                      blur_name[s->light.blur_mode], noise_name[s->light.noise_mode]),
           10, 214, 20, tc);
  DrawText(TextFormat("[K] bounce shadow 1 in %d hits  [P] path %s, %d bounces", s->light.bounce_shadow_stride,
                      s->light.path_trace ? "on" : "off", s->light.path_max_bounces),
           10, 238, 20, tc);
  DrawRectangle(w / 2 - 2, h / 2 - 2, 4, 4, (Color){ 255, 255, 255, 200 });
  const Dash *d = &s->dash;
  int window = d->active && d->ground && !d->jump_locked &&
               d->t >= s->params.dash_jump_open && d->t <= s->params.dash_jump_close;
  Color fill = (Color){ 255, 255, 255, 220 };
  if (d->miss_feedback_t > 0.0f) fill = (Color){ 230, 70, 64, 235 };   // missed dash-jump
  else if (window) fill = (Color){ 90, 190, 255, 235 };               // dash-jump window
  int bars = (int)s->params.stamina_max, bw = 36, bh = 6, gap = 6;
  int x = w / 2 - (bars * bw + (bars - 1) * gap) / 2, y = h / 2 + 40;
  for (int i = 0; i < bars; i++, x += bw + gap) {
    DrawRectangle(x, y, bw, bh, (Color){ 0, 0, 0, 90 });
    float f = Clamp(s->move.stamina - (float)i, 0.0f, 1.0f);
    DrawRectangle(x, y, (int)(bw * f), bh, fill);
  }
}

// Largest fragment source: common + defines + trace + the bigger body; each array carries one NUL.
#define MAX_BODY (sizeof(lit_fs) > sizeof(sky_fs) ? sizeof(lit_fs) : sizeof(sky_fs))
#define MAX_DEFS 64
static char src_buf[sizeof(common_fs) + MAX_DEFS + sizeof(trace_fs) + MAX_BODY];

// defs and prefix (either may be NULL) go, in that order, between common.fs and the body.
static void mk(const char *defs, const char *prefix, const char *body, Shader *out) {
  char *buf = src_buf;
  size_t n = 0;
  for (const char *p = common_fs; *p; p++) buf[n++] = *p;
  if (defs) for (const char *p = defs; *p; p++) buf[n++] = *p;
  if (prefix) for (const char *p = prefix; *p; p++) buf[n++] = *p;
  for (const char *p = body; *p; p++) buf[n++] = *p;
  buf[n] = 0;
  *out = LoadShaderFromMemory(lit_vs, buf);
  (*out).locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(*out, "matModel");
}

// Float render targets need EXT_color_buffer_float; emscripten does not enable it by default.
EM_JS(void, enable_float_targets, (void), { GLctx.getExtension("EXT_color_buffer_float"); });

// Half-float colour plus a depth renderbuffer. raylib's LoadRenderTexture is RGBA8 only, and
// bounce light above 1.0 would clip there.
static RenderTexture2D load_half_target(int w, int h) {
  RenderTexture2D t = { 0 };
  t.id = rlLoadFramebuffer();
  rlEnableFramebuffer(t.id);
  t.texture = (Texture2D){ rlLoadTexture(NULL, w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1), w, h, 1,
                           PIXELFORMAT_UNCOMPRESSED_R16G16B16A16 };
  t.depth = (Texture2D){ rlLoadTextureDepth(w, h, true), w, h, 1, 19 };
  rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_RENDERBUFFER, 0);
  rlFramebufferComplete(t.id);
  rlDisableFramebuffer();
  return t;
}

// Colour-only attachment, used for the a-trous normal plane and the history moments.
static Texture2D load_color_tex(int w, int h, int fmt) {
  return (Texture2D){ rlLoadTexture(NULL, w, h, fmt, 1), w, h, 1, fmt };
}

// Colour-only render target: its own framebuffer, one attachment, no depth.
static RenderTexture2D load_color_target(int w, int h, int fmt) {
  RenderTexture2D t = { 0 };
  t.id = rlLoadFramebuffer();
  t.texture = load_color_tex(w, h, fmt);
  rlEnableFramebuffer(t.id);
  rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferComplete(t.id);
  rlDisableFramebuffer();
  return t;
}

// Drop all temporal state: the next accumulated frame starts from its own sample.
void svgf_reset(Scene *s) {
  s->gpu.hist_valid = 0;
  s->gpu.hist_index = 0;
  s->gpu.svgf_frame = 0;
}

static void unload_svgf_targets(Scene *s) {
  for (int i = 0; i < 2; i++) {
    if (s->gpu.hist[i].id) UnloadRenderTexture(s->gpu.hist[i]);
    if (s->gpu.moments[i].id) UnloadTexture(s->gpu.moments[i]);
    s->gpu.hist[i] = (RenderTexture2D){ 0 };
    s->gpu.moments[i] = (Texture2D){ 0 };
  }
  if (s->gpu.aux_prev.id) UnloadRenderTexture(s->gpu.aux_prev);
  s->gpu.aux_prev = (RenderTexture2D){ 0 };
  svgf_reset(s);
}

// Follows the framebuffer size, so a window resize or zoom never stretches the bounce.
void ensure_half_target(Scene *s) {
  int w = GetRenderWidth() / s->light.bounce_div, h = GetRenderHeight() / s->light.bounce_div;
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (s->gpu.half.id && s->gpu.half.texture.width == w && s->gpu.half.texture.height == h) return;
  if (s->gpu.half.id) {
    UnloadRenderTexture(s->gpu.half);
    UnloadRenderTexture(s->gpu.half_tmp);
    UnloadRenderTexture(s->gpu.half_alt);
    UnloadTexture(s->gpu.half_aux);
    unload_svgf_targets(s);
  }
  s->gpu.half = load_half_target(w, h);
  s->gpu.half_tmp = load_half_target(w, h);
  s->gpu.half_alt = load_half_target(w, h);
  s->gpu.half_aux = load_color_tex(w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
  // Second colour attachment: the a-trous edge stop needs a normal per bounce texel. Only the
  // LIT_HALF_AUX program writes it; every other pass leaves the attachment untouched.
  rlEnableFramebuffer(s->gpu.half.id);
  rlFramebufferAttach(s->gpu.half.id, s->gpu.half_aux.id, RL_ATTACHMENT_COLOR_CHANNEL1, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferComplete(s->gpu.half.id);
  rlDisableFramebuffer();
}

static void blur_pass(Scene *s, RenderTexture2D src, RenderTexture2D dst, float dx, float dy) {
  float dir[2] = { dx, dy };
  SetShaderValue(s->gpu.sh_blur, s->gpu.blur_dir_loc, dir, SHADER_UNIFORM_VEC2);
  BeginTextureMode(dst);
  BeginShaderMode(s->gpu.sh_blur);
  DrawTextureRec(src.texture, (Rectangle){ 0, 0, (float)src.texture.width, (float)src.texture.height }, (Vector2){ 0, 0 }, WHITE);
  EndShaderMode();
  EndTextureMode();
}

// Horizontal then vertical, ending back in half. Caller has blending off: alpha is distance.
void blur_half_target(Scene *s) {
  int radius = s->light.blur_radius_px / s->light.bounce_div;
  if (radius < 1) radius = 1;
  SetShaderValue(s->gpu.sh_blur, s->gpu.blur_radius_loc, &radius, SHADER_UNIFORM_INT);
  blur_pass(s, s->gpu.half, s->gpu.half_tmp, 1.0f, 0.0f);
  blur_pass(s, s->gpu.half_tmp, s->gpu.half, 0.0f, 1.0f);
}

// Two history slots: colour at half resolution plus an RGBA32F moments attachment, so the
// accumulator never samples the image it is writing. The moments texture needs its own
// attachment because the colour target is only 16F.
static void ensure_svgf_targets(Scene *s) {
  int w = s->gpu.half.texture.width, h = s->gpu.half.texture.height;
  if (s->gpu.hist[0].id && s->gpu.hist[0].texture.width == w && s->gpu.hist[0].texture.height == h) return;
  unload_svgf_targets(s);
  for (int i = 0; i < 2; i++) {
    s->gpu.hist[i] = load_color_target(w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
    s->gpu.moments[i] = load_color_tex(w, h, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32);
    rlEnableFramebuffer(s->gpu.hist[i].id);
    rlFramebufferAttach(s->gpu.hist[i].id, s->gpu.moments[i].id, RL_ATTACHMENT_COLOR_CHANNEL1, RL_ATTACHMENT_TEXTURE2D, 0);
    rlFramebufferComplete(s->gpu.hist[i].id);
    rlDisableFramebuffer();
  }
  s->gpu.aux_prev = load_color_target(w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
  svgf_reset(s);
}

// Reproject the current half-resolution bounce through the previous frame's view-projection,
// blend it into the matching history texel, and write the new history plus its luma moments.
// Caller has blending off and the half target unbound, so the pass can read it.
void temporal_accumulate(Scene *s, Matrix vp, Vector3 eye) {
  ensure_svgf_targets(s);
  Shader sh = s->gpu.sh_temporal;
  struct TemporalLoc *l = &s->gpu.temporal;
  int prev = s->gpu.hist_index;
  int cur = s->gpu.hist_valid ? 1 - prev : 1;   // never write the slot the shader may sample
  Matrix inv = MatrixInvert(vp);
  SetShaderValueMatrix(sh, l->inv_vp_loc, inv);
  SetShaderValueMatrix(sh, l->prev_vp_loc, s->gpu.prev_vp);
  SetShaderValue(sh, l->eye_loc, &eye.x, SHADER_UNIFORM_VEC3);
  SetShaderValue(sh, l->prev_eye_loc, &s->gpu.prev_eye.x, SHADER_UNIFORM_VEC3);
  int has = s->gpu.hist_valid;
  SetShaderValue(sh, l->has_history_loc, &has, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->alpha_loc, &s->light.svgf_alpha_min, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->hist_max_loc, &s->light.svgf_history_max, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->reject_loc, &s->light.svgf_reject_k, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->reset_loc, &s->light.svgf_reset_k, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->moment_loc, &s->light.svgf_moment_alpha, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->var_floor_loc, &s->light.svgf_var_floor, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->depth_loc, &s->light.svgf_depth_tol, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->normal_loc, &s->light.svgf_normal_tol, SHADER_UNIFORM_FLOAT);
  rlActiveTextureSlot(HALF_UNIT); rlEnableTexture(s->gpu.half.texture.id);
  rlActiveTextureSlot(AUX_UNIT); rlEnableTexture(s->gpu.half_aux.id);
  rlActiveTextureSlot(HIST_UNIT); rlEnableTexture(s->gpu.hist[prev].texture.id);
  rlActiveTextureSlot(MOMENT_UNIT); rlEnableTexture(s->gpu.moments[prev].id);
  rlActiveTextureSlot(PRAUX_UNIT); rlEnableTexture(s->gpu.aux_prev.texture.id);
  rlActiveTextureSlot(0);
  float fw = (float)s->gpu.half.texture.width, fh = (float)s->gpu.half.texture.height;
  BeginTextureMode(s->gpu.hist[cur]);
  rlActiveDrawBuffers(2);
  ClearBackground((Color){ 0, 0, 0, 0 });
  BeginShaderMode(sh);
  DrawTextureRec(s->gpu.half.texture, (Rectangle){ 0, 0, fw, fh }, (Vector2){ 0, 0 }, WHITE);
  EndShaderMode();
  EndTextureMode();

  // Keep this frame's normal plane for the next frame's reprojection test. The half target is
  // rewritten every frame, so it cannot serve as its own history.
  rlActiveTextureSlot(AUX_UNIT); rlEnableTexture(s->gpu.half_aux.id);
  rlActiveTextureSlot(0);
  BeginTextureMode(s->gpu.aux_prev);
  rlActiveDrawBuffers(1);
  ClearBackground((Color){ 0, 0, 0, 0 });
  BeginShaderMode(s->gpu.sh_copy);
  DrawTextureRec(s->gpu.half_aux, (Rectangle){ 0, 0, fw, fh }, (Vector2){ 0, 0 }, WHITE);
  EndShaderMode();
  EndTextureMode();

  s->gpu.prev_vp = vp;
  s->gpu.prev_eye = eye;
  s->gpu.hist_index = cur;
  s->gpu.hist_valid = 1;
  s->gpu.svgf_frame++;
}

// A-trous chain: one pass per step size, ping-ponging between the scratch targets. The input is
// never a destination, because WebGL forbids sampling a texture attached to the bound
// framebuffer. SVGF feeds the accumulated history and its variance; the plain a-trous mode
// feeds the current half target and leaves the variance stop off.
Texture2D denoise_half_target(Scene *s) {
  Shader sh = s->gpu.sh_atrous;
  int use_var = s->light.blur_mode == 3;
  SetShaderValue(sh, s->gpu.atrous_sigma_n_loc, &s->light.atrous_sigma_n, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, s->gpu.atrous_sigma_z_loc, &s->light.atrous_sigma_z, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, s->gpu.atrous_sigma_l_loc, &s->light.atrous_sigma_l, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, s->gpu.atrous_use_var_loc, &use_var, SHADER_UNIFORM_INT);
  rlActiveTextureSlot(AUX_UNIT);
  rlEnableTexture(s->gpu.half_aux.id);
  Texture2D source = s->gpu.half.texture;
  if (use_var) {
    SetShaderValue(sh, s->gpu.atrous_sigma_v_loc, &s->light.svgf_sigma_l, SHADER_UNIFORM_FLOAT);
    source = s->gpu.hist[s->gpu.hist_index].texture;
    rlActiveTextureSlot(VAR_UNIT);
    rlEnableTexture(s->gpu.moments[s->gpu.hist_index].id);
  }
  rlActiveTextureSlot(0);
  RenderTexture2D dst = s->gpu.half_tmp;
  for (int p = 0; p < s->light.atrous_passes; p++) {
    int step = 1 << p;
    SetShaderValue(sh, s->gpu.atrous_step_loc, &step, SHADER_UNIFORM_INT);
    BeginTextureMode(dst);
    rlActiveDrawBuffers(1);
    BeginShaderMode(sh);
    DrawTextureRec(source, (Rectangle){ 0, 0, (float)source.width, (float)source.height }, (Vector2){ 0, 0 }, WHITE);
    EndShaderMode();
    EndTextureMode();
    source = dst.texture;
    dst = dst.id == s->gpu.half_tmp.id ? s->gpu.half_alt : s->gpu.half_tmp;
  }
  return source;
}

// Chunks stay under MESH_CHUNK_TRIS so unsigned short indices never overflow.
// CPU arrays stay owned by the mesh; UnloadMesh frees them.
void init_world_meshes(Scene *s) {
  for (int i = 0; i < s->world.model_count; i++) UnloadModel(s->world.models[i]);
  s->world.model_count = 0;
  for (int base = 0; base < s->world.tri_count; base += MESH_CHUNK_TRIS) {
    int n = s->world.tri_count - base;
    if (n > MESH_CHUNK_TRIS) n = MESH_CHUNK_TRIS;
    Mesh m = { 0 };
    m.vertexCount = 3 * n;
    m.triangleCount = n;
    m.vertices = malloc(sizeof(Vector3) * 3 * n);
    m.colors = malloc(sizeof(Color) * 3 * n);
    m.indices = malloc(sizeof(unsigned short) * 3 * n);
    Vector3 *v = (Vector3 *)m.vertices;
    Color *c = (Color *)m.colors;
    for (int k = 0; k < n; k++) {
      const Tri *t = &s->world.tris[base + k];
      v[3 * k + 0] = t->a; v[3 * k + 1] = t->b; v[3 * k + 2] = t->c;
      c[3 * k + 0] = t->col; c[3 * k + 1] = t->col; c[3 * k + 2] = t->col;
      m.indices[3 * k + 0] = (unsigned short)(3 * k + 0);
      m.indices[3 * k + 1] = (unsigned short)(3 * k + 1);
      m.indices[3 * k + 2] = (unsigned short)(3 * k + 2);
    }
    UploadMesh(&m, false);
    Model model = LoadModelFromMesh(m);
    model.materials[0].shader = s->gpu.lit[LIT_INLINE].sh;
    s->world.models[s->world.model_count++] = model;
  }
}

static void draw_world_with(Scene *s, Shader sh) {
  for (int i = 0; i < s->world.model_count; i++) {
    s->world.models[i].materials[0].shader = sh;
    DrawModel(s->world.models[i], (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
  }
}

EM_JS(void, depth_equal, (int on), {
  const gl = GLctx;
  gl.depthFunc(on ? gl.EQUAL : gl.LEQUAL);
  gl.depthMask(!on);
});

// Depth only first, then shading with EQUAL: each pixel runs the tracing shader once, for its
// visible fragment, instead of once per overlapping fragment in draw order. Both passes share
// lit.vs, so the depths match exactly and the visible fragment is the one LEQUAL would have kept.
void draw_world(Scene *s, [[maybe_unused]] Camera3D cam, enum LitPass pass) {
  rlColorMask(false, false, false, false);
  draw_world_with(s, s->gpu.sh_depth);
  rlColorMask(true, true, true, true);
  depth_equal(1);
  draw_world_with(s, s->light.path_trace ? s->gpu.lit_path[pass].sh : s->gpu.lit[pass].sh);
  depth_equal(0);
}

// Compile one lit variant and cache its uniforms. A uniform a variant compiles out reads as -1,
// and setting -1 is a no-op, so one setter handles both the one-bounce and the path programs.
static void init_lit_program(Scene *s, struct Lit *l, const char *defs) {
  mk(defs, trace_fs, lit_fs, &l->sh);
  Shader sh = l->sh;
  int nu = NODE_UNIT, tu = TRI_UNIT, bu = BLUE_UNIT, hu = HALF_UNIT, ou = NOISE_UNIT;
  l->view_loc = GetShaderLocation(sh, "viewPos");
  l->trace_mode_loc = GetShaderLocation(sh, "u_trace_mode");
  l->tri_count_loc = GetShaderLocation(sh, "u_tri_count");
  l->stride_loc = GetShaderLocation(sh, "u_bounce_shadow_stride");
  l->bounce_loc = GetShaderLocation(sh, "u_bounce");
  l->nrays_loc = GetShaderLocation(sh, "u_nrays");
  l->full_loc = GetShaderLocation(sh, "u_full");
  l->blue_loc = GetShaderLocation(sh, "u_noise_mode");
  l->frame_loc = GetShaderLocation(sh, "u_frame");
  l->path_bounces_loc = GetShaderLocation(sh, "u_path_bounces");
  SetShaderValue(sh, GetShaderLocation(sh, "u_nodes"), &nu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_tris"), &tu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_sun"), &s->light.sun.x, SHADER_UNIFORM_VEC3);
  SetShaderValue(sh, GetShaderLocation(sh, "u_sky_gain"), &s->light.sky_gain, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, GetShaderLocation(sh, "u_exposure"), &s->light.exposure, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, GetShaderLocation(sh, "u_blue"), &bu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_blue2"), &ou, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_half"), &hu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->path_bounces_loc, &s->light.path_max_bounces, SHADER_UNIFORM_INT);
}

void init_shaders(Scene *s) {
  mk(NULL, NULL, sky_fs, &s->gpu.sh_sky);
  mk(NULL, NULL, "out vec4 fragColor;\nvoid main() { fragColor = vec4(0.0); }\n", &s->gpu.sh_depth);
  s->gpu.view_loc_sky = GetShaderLocation(s->gpu.sh_sky, "viewPos");
  static const char *const defs[4] = {
    "#define LIT_MODE 0\n", "#define LIT_MODE 1\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n", "#define LIT_MODE 2\n"
  };
  static const char *const defs_path[4] = {
    "#define LIT_MODE 0\n#define LIT_PATH\n", "#define LIT_MODE 1\n#define LIT_PATH\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_PATH\n", "#define LIT_MODE 2\n#define LIT_PATH\n"
  };
  for (int p = 0; p < 4; p++) {
    init_lit_program(s, &s->gpu.lit[p], defs[p]);
    init_lit_program(s, &s->gpu.lit_path[p], defs_path[p]);
  }
  static unsigned char blue[BLUE_NOISE_SIZE * BLUE_NOISE_SIZE];
  static unsigned char blue2[BLUE_NOISE_SIZE * BLUE_NOISE_SIZE * 4];
  blue_noise_build(blue, blue2);
  s->gpu.blue = (Texture2D){ rlLoadTexture(blue, BLUE_NOISE_SIZE, BLUE_NOISE_SIZE, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE, 1),
                             BLUE_NOISE_SIZE, BLUE_NOISE_SIZE, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE };
  rlTextureParameters(s->gpu.blue.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.blue.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  s->gpu.blue2 = (Texture2D){ rlLoadTexture(blue2, BLUE_NOISE_SIZE, BLUE_NOISE_SIZE, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1),
                              BLUE_NOISE_SIZE, BLUE_NOISE_SIZE, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
  rlTextureParameters(s->gpu.blue2.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.blue2.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  s->gpu.sh_blur = LoadShaderFromMemory(lit_vs, blur_fs);
  s->gpu.blur_dir_loc = GetShaderLocation(s->gpu.sh_blur, "u_dir");
  s->gpu.blur_radius_loc = GetShaderLocation(s->gpu.sh_blur, "u_radius");
  s->gpu.sh_atrous = LoadShaderFromMemory(lit_vs, atrous_fs);
  s->gpu.atrous_aux_loc = GetShaderLocation(s->gpu.sh_atrous, "u_aux");
  s->gpu.atrous_var_loc = GetShaderLocation(s->gpu.sh_atrous, "u_var");
  s->gpu.atrous_step_loc = GetShaderLocation(s->gpu.sh_atrous, "u_step");
  s->gpu.atrous_sigma_n_loc = GetShaderLocation(s->gpu.sh_atrous, "u_sigma_n");
  s->gpu.atrous_sigma_z_loc = GetShaderLocation(s->gpu.sh_atrous, "u_sigma_z");
  s->gpu.atrous_sigma_l_loc = GetShaderLocation(s->gpu.sh_atrous, "u_sigma_l");
  s->gpu.atrous_use_var_loc = GetShaderLocation(s->gpu.sh_atrous, "u_use_var");
  s->gpu.atrous_sigma_v_loc = GetShaderLocation(s->gpu.sh_atrous, "u_sigma_v");
  int au = AUX_UNIT, vu = VAR_UNIT;
  SetShaderValue(s->gpu.sh_atrous, s->gpu.atrous_aux_loc, &au, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_atrous, s->gpu.atrous_var_loc, &vu, SHADER_UNIFORM_SAMPLER2D);

  s->gpu.sh_temporal = LoadShaderFromMemory(lit_vs, temporal_fs);
  s->gpu.sh_copy = LoadShaderFromMemory(lit_vs, copy_fs);
  struct TemporalLoc *t = &s->gpu.temporal;
  t->cur_loc = GetShaderLocation(s->gpu.sh_temporal, "u_cur");
  t->aux_loc = GetShaderLocation(s->gpu.sh_temporal, "u_aux");
  t->prev_aux_loc = GetShaderLocation(s->gpu.sh_temporal, "u_prev_aux");
  t->hist_loc = GetShaderLocation(s->gpu.sh_temporal, "u_hist");
  t->moments_loc = GetShaderLocation(s->gpu.sh_temporal, "u_moments");
  t->inv_vp_loc = GetShaderLocation(s->gpu.sh_temporal, "u_inv_vp");
  t->prev_vp_loc = GetShaderLocation(s->gpu.sh_temporal, "u_prev_vp");
  t->eye_loc = GetShaderLocation(s->gpu.sh_temporal, "u_eye");
  t->prev_eye_loc = GetShaderLocation(s->gpu.sh_temporal, "u_prev_eye");
  t->has_history_loc = GetShaderLocation(s->gpu.sh_temporal, "u_has_history");
  t->alpha_loc = GetShaderLocation(s->gpu.sh_temporal, "u_alpha_min");
  t->hist_max_loc = GetShaderLocation(s->gpu.sh_temporal, "u_history_max");
  t->reject_loc = GetShaderLocation(s->gpu.sh_temporal, "u_reject_k");
  t->reset_loc = GetShaderLocation(s->gpu.sh_temporal, "u_reset_k");
  t->moment_loc = GetShaderLocation(s->gpu.sh_temporal, "u_moment_alpha");
  t->var_floor_loc = GetShaderLocation(s->gpu.sh_temporal, "u_var_floor");
  t->depth_loc = GetShaderLocation(s->gpu.sh_temporal, "u_depth_tol");
  t->normal_loc = GetShaderLocation(s->gpu.sh_temporal, "u_normal_tol");
  int cu = HALF_UNIT, tu = AUX_UNIT, pu = PRAUX_UNIT, hu = HIST_UNIT, mu = MOMENT_UNIT;
  SetShaderValue(s->gpu.sh_temporal, t->cur_loc, &cu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_temporal, t->aux_loc, &tu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_temporal, t->prev_aux_loc, &pu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_temporal, t->hist_loc, &hu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_temporal, t->moments_loc, &mu, SHADER_UNIFORM_SAMPLER2D);
  // WebGL2 can sample half floats but only renders into them with this extension.
  enable_float_targets();
}

static int svgf_active(const Scene *s) {
  return s->light.blur_mode == 3 && s->light.bounce && s->trace.mode == TRACE_BVH;
}

static void bind_lit(const Scene *s, struct Lit *l, int mode, const float *full) {
  Shader sh = l->sh;
  int frame = svgf_active(s) ? s->gpu.svgf_frame : 0;
  SetShaderValue(sh, l->blue_loc, &s->light.noise_mode, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->frame_loc, &frame, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->trace_mode_loc, &mode, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->tri_count_loc, &s->world.tri_count, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->bounce_loc, &s->light.bounce, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->nrays_loc, &DEFAULT_BOUNCE_RAYS[s->light.ray_step], SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->stride_loc, &s->light.bounce_shadow_stride, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->full_loc, full, SHADER_UNIFORM_VEC2);
  SetShaderValue(sh, l->path_bounces_loc, &s->light.path_max_bounces, SHADER_UNIFORM_INT);
}

void bind_trace_data(Scene *s) {
  rlActiveTextureSlot(NODE_UNIT);
  rlEnableTexture(s->bvh.node_tex.id);
  rlActiveTextureSlot(TRI_UNIT);
  rlEnableTexture(s->bvh.tri_tex.id);
  rlActiveTextureSlot(BLUE_UNIT);
  rlEnableTexture(s->gpu.blue.id);
  rlActiveTextureSlot(NOISE_UNIT);
  rlEnableTexture(s->gpu.blue2.id);
  rlActiveTextureSlot(0);
  int mode = (int)s->trace.mode;
  float full[2] = { (float)GetRenderWidth(), (float)GetRenderHeight() };
  for (int p = 0; p < 4; p++) {
    bind_lit(s, &s->gpu.lit[p], mode, full);
    bind_lit(s, &s->gpu.lit_path[p], mode, full);
  }
}
