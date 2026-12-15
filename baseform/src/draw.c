// draw.c
// shaders, world mesh upload, world/HUD rendering.
#include "game.h"
#include <stdlib.h>
#include <string.h>
// Work list item 12: rlgl only declares the OpenGL entry points inside its own implementation
// (RLGL_IMPLEMENTATION), and it has no multisample attachment at all, so mode 3's 4x MSAA target
// is the raw WebGL2 call set. This is the same GLES3 header rlgl compiles against.
#include <GLES3/gl3.h>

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
static const char lit_vgi_vs[] = {
#embed "lit_vgi.vs"
, 0 };
static const char lit_vgi_refl_vs[] = {
#embed "lit_vgi_refl.vs"
, 0 };
static const char lit_face_vs[] = {
#embed "lit_face.vs"
, 0 };
static const char vgi_accum_fs[] = {
#embed "vgi_accum.fs"
, 0 };
static const char taa_fs[] = {
#embed "taa.fs"
, 0 };
static const char taa_blit_fs[] = {
#embed "taa_blit.fs"
, 0 };
static const char taa2_fs[] = {
#embed "taa2.fs"
, 0 };
static const char taa_msaa_fs[] = {
#embed "taa_msaa.fs"
, 0 };

// Profiler readout, crosshair and stamina bars. Blue while the dash-jump window is open; red after a missed dash-jump.
void draw_hud(const Scene *s) {
  int w = s->input.width, h = s->input.height;
  perf_draw(&s->perf);
  Color tc = { 255, 255, 255, 235 };
  DrawText(TextFormat("%d tris  %d faces  %d nodes  depth %d  build %.1f ms  %d draws  %d cars", s->world.tri_count,
                      s->world.face_count, s->bvh.node_count, s->bvh.depth, s->bvh.build_ms,
                      s->world.model_count, s->cars.count), 10, 166, 20, tc);
  static const char *mode_name[] = { "BVH", "brute force", "off" };
  // The cycle rides the scene line so the HUD keeps its five rows: the hour, whether it runs, and
  // the key light's source (the moon takes over where the splash hands it the key).
  int hh = (int)s->sky.hour, mm = (int)((s->sky.hour - (float)hh) * 60.0f);
  int sun_key = s->sky.block.key_dir[0] == s->sky.block.sun_dir[0] && s->sky.block.key_dir[1] == s->sky.block.sun_dir[1];
  DrawText(TextFormat("[1-6] scene %d  [U] tick %d Hz  [T] shadows: %s%s  [J] %02d:%02d %s%s  [,.] scrub  [I] sun x%.2f",
                      s->trace.preset + 1, (int)(1.0f / s->params.tick_dt + 0.5f), mode_name[s->trace.mode],
                      s->world.tri_count > BRUTE_FORCE_MAX_TRIS ? "  (brute force <= 1024 tris)" : "",
                      hh, mm, s->sky.paused ? "paused " : "", sun_key ? "sun" : "moon",
                      DEFAULT_SUN_BRIGHT[s->sky.sun_step]),
           10, 190, 20, tc);
  static const char *blur_name[] = { "off", "distance", "a-trous", "svgf", "a-trous+face" };
  static const char *noise_name[] = { "ign", "blue", "hammersley" };
  DrawText(TextFormat("[R] rays %d  [B] bounce %s  [H] bounce res %s  [N] blur %s  [G] noise %s",
                      DEFAULT_BOUNCE_RAYS[s->light.ray_step], s->light.bounce ? "on" : "off",
                      s->light.bounce_div == 1 ? "full" : s->light.bounce_div == 2 ? "half" : "quarter",
                      blur_name[s->light.blur_mode], noise_name[s->light.noise_mode]),
           10, 214, 20, tc);
  // Work list item 9's mode rides this line. A star means the mode is selected but the reservoir
  // chain could not run (it needs the per-pixel bounce, so V on or no bounce falls back to grid).
  static const char *samp_name[] = { "grid", "ris", "ris+sp", "ris+st" };
  DrawText(TextFormat("[K] shadow 1/%d  [P] path %s%d  [V] vgi %s %dk  [L] lamps %s %dl/%dw  [Y] %s%s",
                      s->light.bounce_shadow_stride, s->light.path_trace ? "on" : "off",
                      s->light.path_max_bounces, s->light.vgi ? "on" : "off", s->gpu.vgi.slots / 1000,
                      s->light.lights ? "on" : "off", s->gpu.light_grid.lamps, s->gpu.light_grid.windows,
                      samp_name[s->light.light_sampling],
                      (s->light.light_sampling > 0 && !s->gpu.ris.ran) ? "*" : ""),
           10, 238, 20, tc);
  // Left of the crosshair: the sun's angular radius only matters while the disk is sampled, and
  // TAA shares the line so the HUD keeps its five rows (the scene RMSE crop starts below it).
  // Work list item 12: a star after the mode means mode 3 could not get its 4x MSAA frame target,
  // so it is drawing from a single-sample frame (no geometry AA).
  DrawText(TextFormat("[O] sun shadow %s %.1f deg  [X] taa %d%s  [C] ray cap %s %.0f m  [M] refl %s",
                      s->light.soft_sun ? "soft" : "hard", s->light.sun_radius_deg,
                      s->light.taa_mode, (s->light.taa_mode == 3 && !s->gpu.msaa_fbo) ? "*" : "",
                      s->light.ray_cap ? "on" : "off",
                      s->light.bounce_ray_max, s->light.reflections ? "on" : "off"),
           10, 262, 20, tc);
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
  // Horizontal only, in hammer units, so it compares with Deadlock's own speed numbers.
  const char *spd = TextFormat("%.0f u/s", sqrtf(s->player.vel.x * s->player.vel.x +
                                                 s->player.vel.z * s->player.vel.z) / HU);
  DrawText(spd, w / 2 - MeasureText(spd, 20) / 2, y + bh + 8, 20, (Color){ 255, 255, 255, 220 });
  if (s->enemy.live) {
    const char *hp = TextFormat("enemy %d hp  -%d", s->enemy.hp, s->enemy.last_dmg);
    DrawText(hp, w / 2 - MeasureText(hp, 20) / 2, y + bh + 32, 20, (Color){ 255, 80, 80, 220 });
  }
}

// Largest fragment source: common + defines + trace + the bigger body; each array carries one NUL.
#define MAX_BODY (sizeof(lit_fs) > sizeof(sky_fs) ? sizeof(lit_fs) : sizeof(sky_fs))
#define MAX_DEFS 128
// The widest splice is common + defines + trace + body.
static char src_buf[sizeof(common_fs) + MAX_DEFS + sizeof(trace_fs) + MAX_BODY];

// The a-trous filter is compiled twice from one source: plain, and with ATROUS_FACE for the face
// stop. A define has to follow #version, so it is spliced in after that line. Compiling the plain
// variant from the same bytes keeps every other filter mode on exactly its old program.
static Shader load_atrous(const char *defs) {
  static char src[sizeof(atrous_fs) + 64];
  const char *body = atrous_fs;
  const char *nl = strchr(body, '\n');
  size_t head = nl ? (size_t)(nl - body) + 1 : 0;
  size_t n = 0;
  for (size_t i = 0; i < head; i++) src[n++] = body[i];
  if (defs) for (const char *p = defs; *p; p++) src[n++] = *p;
  for (const char *p = body + head; *p; p++) src[n++] = *p;
  src[n] = 0;
  return LoadShaderFromMemory(lit_vs, src);
}

// Compile one a-trous variant and cache its uniforms. face_loc is -1 in the plain variant.
static void init_atrous(AtrousFilter *f, const char *defs) {
  f->sh = load_atrous(defs);
  Shader sh = f->sh;
  f->aux_loc = GetShaderLocation(sh, "u_aux");
  f->var_loc = GetShaderLocation(sh, "u_var");
  f->face_loc = GetShaderLocation(sh, "u_face");
  f->step_loc = GetShaderLocation(sh, "u_step");
  f->sigma_n_loc = GetShaderLocation(sh, "u_sigma_n");
  f->sigma_z_loc = GetShaderLocation(sh, "u_sigma_z");
  f->sigma_l_loc = GetShaderLocation(sh, "u_sigma_l");
  f->use_var_loc = GetShaderLocation(sh, "u_use_var");
  f->sigma_v_loc = GetShaderLocation(sh, "u_sigma_v");
  int au = AUX_UNIT, vu = VAR_UNIT, fu = FACE_UNIT;
  SetShaderValue(sh, f->aux_loc, &au, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, f->var_loc, &vu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, f->face_loc, &fu, SHADER_UNIFORM_SAMPLER2D);
}

// defs and the two prefixes (each may be NULL) go, in that order, between common.fs and the body.
// common.fs declares the Sky block, so every program built here reads it from binding 0.
static void mk_vs(const char *vs, const char *defs, const char *prefix, const char *prefix2,
                  const char *body, Shader *out) {
  char *buf = src_buf;
  size_t n = 0;
  for (const char *p = common_fs; *p; p++) buf[n++] = *p;
  if (defs) for (const char *p = defs; *p; p++) buf[n++] = *p;
  if (prefix) for (const char *p = prefix; *p; p++) buf[n++] = *p;
  if (prefix2) for (const char *p = prefix2; *p; p++) buf[n++] = *p;
  for (const char *p = body; *p; p++) buf[n++] = *p;
  buf[n] = 0;
  *out = LoadShaderFromMemory(vs, buf);
  (*out).locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(*out, "matModel");
  GLuint sky = glGetUniformBlockIndex(out->id, "Sky");   // compiled out where nothing reads the sky
  if (sky != GL_INVALID_INDEX) glUniformBlockBinding(out->id, sky, 0);
}

// One upload a frame serves every program: the block sits at binding point 0 for the whole run.
void sky_upload(Scene *s) {
  glBindBuffer(GL_UNIFORM_BUFFER, s->gpu.sky_ubo);
  glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SkyBlock), &s->sky.block);
  glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

static void mk(const char *defs, const char *prefix, const char *body, Shader *out) {
  mk_vs(lit_vs, defs, prefix, NULL, body, out);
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
RenderTexture2D load_color_target(int w, int h, int fmt) {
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
    UnloadTexture(s->gpu.half_face);
    unload_svgf_targets(s);
  }
  s->gpu.half = load_half_target(w, h);
  s->gpu.half_tmp = load_half_target(w, h);
  s->gpu.half_alt = load_half_target(w, h);
  s->gpu.half_aux = load_color_tex(w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
  // Third colour attachment: the flat face id per bounce texel, for the face-aware filter. R32F
  // holds every id exactly; the texel fetches ignore filtering, but a float target must still be
  // complete for sampling, so it stays nearest.
  s->gpu.half_face = load_color_tex(w, h, PIXELFORMAT_UNCOMPRESSED_R32);
  rlTextureParameters(s->gpu.half_face.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.half_face.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  // Second colour attachment: the a-trous edge stop needs a normal per bounce texel. Only the
  // LIT_HALF_AUX and LIT_HALF_AUX_FACE programs write it; every other pass leaves the attachment
  // untouched.
  rlEnableFramebuffer(s->gpu.half.id);
  rlFramebufferAttach(s->gpu.half.id, s->gpu.half_aux.id, RL_ATTACHMENT_COLOR_CHANNEL1, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferComplete(s->gpu.half.id);
  rlDisableFramebuffer();
  s->gpu.half_face_attached = 0;
}

// The face id plane exists only while the face-aware filter can write it. Attaching it to the
// half target permanently cost the other modes ~0.16 ms, because a second R32F target makes the
// pass more expensive even when no draw buffer writes it.
void ensure_half_face(Scene *s, int on) {
  if (!s->gpu.half.id || !s->gpu.half_face.id) return;
  if (s->gpu.half_face_attached == on) return;
  rlEnableFramebuffer(s->gpu.half.id);
  rlFramebufferAttach(s->gpu.half.id, on ? s->gpu.half_face.id : 0, RL_ATTACHMENT_COLOR_CHANNEL2,
                      RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferComplete(s->gpu.half.id);
  rlDisableFramebuffer();
  s->gpu.half_face_attached = on;
}

// Work list item 5: full-frame TAA. Drop the accumulated history so the next resolve starts from
// its own sample: a toggle, a scene change or a resize invalidates every reprojected texel.
void taa_reset(Scene *s) {
  s->gpu.taa_valid = 0;
  s->gpu.taa_index = 0;
  s->gpu.taa_frame = 0;
}

// Work list item 12: X mode 3's frame target. rlgl has no multisample attachment, so this is the
// raw WebGL2 object: a 4x colour renderbuffer (RGBA16F, the format EXT_color_buffer_float makes
// renderable and the one every other target here uses) and a 4x DEPTH_COMPONENT24 renderbuffer.
// The depth format matches taa_cur's depth texture, so one blit resolves colour and depth together
// and the mode 3 resolve can reproject from the same texture mode 1 does.
#define TAA_MSAA_SAMPLES 4

static void release_msaa_target(Scene *s) {
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (s->gpu.msaa_depth) glDeleteRenderbuffers(1, &s->gpu.msaa_depth);
  if (s->gpu.msaa_color) glDeleteRenderbuffers(1, &s->gpu.msaa_color);
  if (s->gpu.msaa_fbo) glDeleteFramebuffers(1, &s->gpu.msaa_fbo);
  s->gpu.msaa_fbo = 0;
  s->gpu.msaa_color = 0;
  s->gpu.msaa_depth = 0;
  s->gpu.msaa_w = 0;
  s->gpu.msaa_h = 0;
}

// 0 means the driver refused the multisampled float target; the frame path then draws mode 3 from
// a single-sample taa_cur (sharp geometry only where the depth edges are, no MSAA).
int ensure_msaa_target(Scene *s) {
  int w = GetRenderWidth(), h = GetRenderHeight();
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (s->gpu.msaa_fbo && s->gpu.msaa_w == w && s->gpu.msaa_h == h) return 1;
  release_msaa_target(s);
  glGenFramebuffers(1, &s->gpu.msaa_fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, s->gpu.msaa_fbo);
  glGenRenderbuffers(1, &s->gpu.msaa_color);
  glBindRenderbuffer(GL_RENDERBUFFER, s->gpu.msaa_color);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, TAA_MSAA_SAMPLES, GL_RGBA16F, w, h);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, s->gpu.msaa_color);
  glGenRenderbuffers(1, &s->gpu.msaa_depth);
  glBindRenderbuffer(GL_RENDERBUFFER, s->gpu.msaa_depth);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, TAA_MSAA_SAMPLES, GL_DEPTH_COMPONENT24, w, h);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s->gpu.msaa_depth);
  int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindRenderbuffer(GL_RENDERBUFFER, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  s->gpu.msaa_w = w;
  s->gpu.msaa_h = h;
  if (!ok) {
    release_msaa_target(s);
    return 0;
  }
  return 1;
}

// The frame target carries a depth texture, not the renderbuffer the other targets use, because
// the resolve unprojects every pixel through it.
static RenderTexture2D load_taa_frame(int w, int h) {
  RenderTexture2D t = { 0 };
  t.id = rlLoadFramebuffer();
  rlEnableFramebuffer(t.id);
  t.texture = (Texture2D){ rlLoadTexture(NULL, w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1), w, h, 1,
                           PIXELFORMAT_UNCOMPRESSED_R16G16B16A16 };
  t.depth = (Texture2D){ rlLoadTextureDepth(w, h, false), w, h, 1, 19 };
  rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferComplete(t.id);
  rlDisableFramebuffer();
  return t;
}

static void unload_taa_targets(Scene *s) {
  release_msaa_target(s);
  if (s->gpu.taa_cur.id) {
    // UnloadRenderTexture frees the framebuffer's attachments but not a depth *texture*.
    if (s->gpu.taa_cur.depth.id) rlUnloadTexture(s->gpu.taa_cur.depth.id);
    UnloadRenderTexture(s->gpu.taa_cur);
    s->gpu.taa_cur = (RenderTexture2D){ 0 };
  }
  for (int i = 0; i < 2; i++) {
    if (s->gpu.taa_hist[i].id) UnloadRenderTexture(s->gpu.taa_hist[i]);
    if (s->gpu.taa_len[i].id) UnloadTexture(s->gpu.taa_len[i]);
    s->gpu.taa_hist[i] = (RenderTexture2D){ 0 };
    s->gpu.taa_len[i] = (Texture2D){ 0 };
  }
  taa_reset(s);
}

// Follows the framebuffer size, like the bounce target.
void ensure_taa_targets(Scene *s) {
  int w = GetRenderWidth(), h = GetRenderHeight();
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (s->gpu.taa_cur.id && s->gpu.taa_cur.texture.width == w && s->gpu.taa_cur.texture.height == h) return;
  unload_taa_targets(s);
  s->gpu.taa_cur = load_taa_frame(w, h);
  for (int i = 0; i < 2; i++) {
    s->gpu.taa_hist[i] = load_color_target(w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16);
    s->gpu.taa_len[i] = load_color_tex(w, h, PIXELFORMAT_UNCOMPRESSED_R32);
    rlEnableFramebuffer(s->gpu.taa_hist[i].id);
    rlFramebufferAttach(s->gpu.taa_hist[i].id, s->gpu.taa_len[i].id, RL_ATTACHMENT_COLOR_CHANNEL1,
                        RL_ATTACHMENT_TEXTURE2D, 0);
    rlFramebufferComplete(s->gpu.taa_hist[i].id);
    rlDisableFramebuffer();
  }
}

// Halton (2,3) sample in [0,1): base 2 on x, base 3 on y, the low-discrepancy pair TAA uses.
static float halton(int index, int base) {
  float f = 1.0f, r = 0.0f;
  for (int i = index; i > 0; i /= base) {
    f /= (float)base;
    r += f * (float)(i % base);
  }
  return r;
}

// Offset the frame's projection by a subpixel Halton sample, so each frame renders a different
// point inside every pixel. The offset is in NDC, so every pass of the frame (the bounce target
// included) shifts by the same amount and the composite still samples the bounce where it was
// traced. The window size sets the pixel scale even while the half target is bound.
void taa_jitter_projection(Scene *s) {
  // Mode 3 keeps the camera where the player put it: its geometry comes from the MSAA frame, and
  // its lighting comes from the temporal pass, so a jitter would only blur the raster.
  if (s->light.taa_mode != 1 && s->light.taa_mode != 2) return;
  int i = s->gpu.taa_frame % TAA_JITTER_STEPS + 1;
  float jx = halton(i, 2) - 0.5f, jy = halton(i, 3) - 0.5f;
  Matrix proj = rlGetMatrixProjection();
  proj.m12 += 2.0f * jx / (float)GetRenderWidth();
  proj.m13 += 2.0f * jy / (float)GetRenderHeight();
  rlSetMatrixProjection(proj);
}

// Reproject and blend one frame into the history, whichever of the three resolves owns it. Caller
// has rendered the frame into taa_cur and left no target bound, so the resolve can sample it and
// its depth. Mode 2 declares u_alpha, u_gamma and u_edge_tol; mode 3 declares u_alpha and
// u_edge_ratio; mode 1 declares none of them, so its locations are -1 and the sets are skipped.
static void taa_resolve_with(Scene *s, Shader sh, TaaLoc *l, Matrix vp, Vector3 eye, int light_blend) {
  int prev = s->gpu.taa_index;
  int cur = s->gpu.taa_valid ? 1 - prev : 1;   // never write the slot the shader samples
  Matrix inv = MatrixInvert(vp);
  SetShaderValueMatrix(sh, l->inv_vp_loc, inv);
  SetShaderValueMatrix(sh, l->prev_vp_loc, s->gpu.taa_prev_vp);
  SetShaderValue(sh, l->eye_loc, &eye.x, SHADER_UNIFORM_VEC3);
  SetShaderValue(sh, l->prev_eye_loc, &s->gpu.taa_prev_eye.x, SHADER_UNIFORM_VEC3);
  int has = s->gpu.taa_valid;
  SetShaderValue(sh, l->has_history_loc, &has, SHADER_UNIFORM_INT);
  float hmax = (float)s->light.taa_history_max;
  SetShaderValue(sh, l->history_max_loc, &hmax, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, l->depth_tol_loc, &s->light.taa_depth_tol, SHADER_UNIFORM_FLOAT);
  if (l->alpha_loc >= 0) {
    float alpha = light_blend ? s->light.taa_light_blend : s->light.taa_blend;
    SetShaderValue(sh, l->alpha_loc, &alpha, SHADER_UNIFORM_FLOAT);
  }
  if (l->gamma_loc >= 0) SetShaderValue(sh, l->gamma_loc, &s->light.taa_var_gamma, SHADER_UNIFORM_FLOAT);
  if (l->edge_loc >= 0) SetShaderValue(sh, l->edge_loc, &s->light.taa_edge_tol, SHADER_UNIFORM_FLOAT);
  if (l->ratio_loc >= 0) SetShaderValue(sh, l->ratio_loc, &s->light.taa_edge_ratio, SHADER_UNIFORM_FLOAT);
  rlActiveTextureSlot(TAA_CUR_UNIT); rlEnableTexture(s->gpu.taa_cur.texture.id);
  rlActiveTextureSlot(TAA_DEPTH_UNIT); rlEnableTexture(s->gpu.taa_cur.depth.id);
  rlActiveTextureSlot(TAA_HIST_UNIT); rlEnableTexture(s->gpu.taa_hist[prev].texture.id);
  rlActiveTextureSlot(TAA_LEN_UNIT); rlEnableTexture(s->gpu.taa_len[prev].id);
  // Work list item 10: the per-pixel motion vector reads the cars' instance records. Count 0
  // keeps the static resolve's loop empty (and is what an off page always sets).
  int car_count = (s->light.cars && s->gpu.obj_ready) ? s->cars.count : 0;
  SetShaderValue(sh, l->car_count_loc, &car_count, SHADER_UNIFORM_INT);
  rlActiveTextureSlot(MV_UNIT);
  if (car_count > 0 && s->cars.dyn.id) rlEnableTexture(s->cars.dyn.id); else rlDisableTexture();
  rlActiveTextureSlot(0);
  float w = (float)s->gpu.taa_cur.texture.width, h = (float)s->gpu.taa_cur.texture.height;
  BeginTextureMode(s->gpu.taa_hist[cur]);
  rlActiveDrawBuffers(2);
  ClearBackground((Color){ 0, 0, 0, 0 });
  // The resolve's alpha is the view distance, not coverage: blending would multiply the colour
  // by it and a NaN distance would poison the whole target.
  rlDisableColorBlend();
  BeginShaderMode(sh);
  DrawTextureRec(s->gpu.taa_cur.texture, (Rectangle){ 0, 0, w, h }, (Vector2){ 0, 0 }, WHITE);
  EndShaderMode();
  rlEnableColorBlend();
  EndTextureMode();

  s->gpu.taa_prev_vp = vp;
  s->gpu.taa_prev_eye = eye;
  s->gpu.taa_index = cur;
  s->gpu.taa_valid = 1;
  s->gpu.taa_frame++;
}

// X mode 1: work list item 5's resolve, byte for byte the program and the uniforms it always had.
void taa_resolve(Scene *s, Matrix vp, Vector3 eye) {
  taa_resolve_with(s, s->gpu.sh_taa, &s->gpu.taa, vp, eye, 0);
}

// X mode 2: variance clipping in YCoCg plus a 5-tap Catmull-Rom history.
void taa_resolve2(Scene *s, Matrix vp, Vector3 eye) {
  taa_resolve_with(s, s->gpu.sh_taa2, &s->gpu.taa2, vp, eye, 0);
}

// X mode 3: the MSAA frame has no jitter, so only the shading is accumulated and the depth-edge
// test keeps every silhouette on the current frame.
void taa_resolve_msaa(Scene *s, Matrix vp, Vector3 eye) {
  taa_resolve_with(s, s->gpu.sh_taa_msaa, &s->gpu.taa_msaa, vp, eye, 1);
}

// Resolve the 4x MSAA target into taa_cur (colour and depth in one blit), leaving no framebuffer
// bound. Format match is what makes the depth half legal: both sides are DEPTH_COMPONENT24.
void taa_msaa_resolve(Scene *s) {
  if (!s->gpu.msaa_fbo || !s->gpu.taa_cur.id) return;
  glBindFramebuffer(GL_READ_FRAMEBUFFER, s->gpu.msaa_fbo);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s->gpu.taa_cur.id);
  glBlitFramebuffer(0, 0, s->gpu.msaa_w, s->gpu.msaa_h, 0, 0, s->gpu.msaa_w, s->gpu.msaa_h,
                    GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
  rlDisableFramebuffer();
}

// The resolved frame to the screen. The target and the window share the GL row order, so the
// copy is an identity; the shader forces alpha opaque because the target's alpha is distance.
void taa_blit(Scene *s) {
  BeginShaderMode(s->gpu.sh_taa_blit);
  Texture2D t = s->gpu.taa_hist[s->gpu.taa_index].texture;
  DrawTextureRec(t, (Rectangle){ 0, 0, (float)t.width, (float)t.height }, (Vector2){ 0, 0 }, WHITE);
  EndShaderMode();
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
  // Work list item 10: same instance records as the TAA resolve, for the moving-car motion vector.
  int car_count = (s->light.cars && s->gpu.obj_ready) ? s->cars.count : 0;
  SetShaderValue(sh, l->car_count_loc, &car_count, SHADER_UNIFORM_INT);
  rlActiveTextureSlot(MV_UNIT);
  if (car_count > 0 && s->cars.dyn.id) rlEnableTexture(s->cars.dyn.id); else rlDisableTexture();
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
  int use_face = s->light.blur_mode == 4;
  int use_var = s->light.blur_mode == 3;
  AtrousFilter *f = use_face ? &s->gpu.atrous_face : &s->gpu.atrous;
  Shader sh = f->sh;
  SetShaderValue(sh, f->sigma_n_loc, &s->light.atrous_sigma_n, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, f->sigma_z_loc, &s->light.atrous_sigma_z, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, f->sigma_l_loc, &s->light.atrous_sigma_l, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, f->use_var_loc, &use_var, SHADER_UNIFORM_INT);
  rlActiveTextureSlot(AUX_UNIT);
  rlEnableTexture(s->gpu.half_aux.id);
  if (use_face) {
    rlActiveTextureSlot(FACE_UNIT);
    rlEnableTexture(s->gpu.half_face.id);
  }
  Texture2D source = s->gpu.half.texture;
  if (use_var) {
    SetShaderValue(sh, f->sigma_v_loc, &s->light.svgf_sigma_l, SHADER_UNIFORM_FLOAT);
    source = s->gpu.hist[s->gpu.hist_index].texture;
    rlActiveTextureSlot(VAR_UNIT);
    rlEnableTexture(s->gpu.moments[s->gpu.hist_index].id);
  }
  rlActiveTextureSlot(0);
  RenderTexture2D dst = s->gpu.half_tmp;
  for (int p = 0; p < s->light.atrous_passes; p++) {
    int step = 1 << p;
    SetShaderValue(sh, f->step_loc, &step, SHADER_UNIFORM_INT);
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

// Work list item 2: one R32F texel per mesh corner holding its flat face id. The face pass's
// vertex shader indexes it with gl_VertexID, so the id costs no vertex stream in any pass.
static void build_face_map(Scene *s) {
  if (s->gpu.face_map.id) {
    UnloadTexture(s->gpu.face_map);
    s->gpu.face_map = (Texture2D){ 0 };
  }
  // Work list item 10: the car models share the maps, appended after the town's corners, so the
  // face pass and the mirror pass draw them through the same vertex shader and the same base.
  int wc = 3 * s->world.tri_count, cc = 3 * s->cars.tri_total;
  int corners = wc + cc;
  if (corners <= 0) return;
  int w = DATA_TEX_W, h = (corners + w - 1) / w;
  float *pad = calloc((size_t)w * (size_t)h, sizeof(float));
  if (!pad) return;
  for (int c = 0; c < wc; c++) pad[c] = (float)s->world.tris[c / 3].face;
  for (int c = 0; c < cc; c++) pad[wc + c] = (float)s->cars.tris[c / 3].face;
  s->gpu.face_map = (Texture2D){ rlLoadTexture(pad, w, h, PIXELFORMAT_UNCOMPRESSED_R32, 1), w, h, 1,
                                 PIXELFORMAT_UNCOMPRESSED_R32 };
  free(pad);
  rlTextureParameters(s->gpu.face_map.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.face_map.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.face_map.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(s->gpu.face_map.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
}

// Work list item 8: one R32F texel per mesh corner holding its flat face's mirror strength. Same
// shape and same lookup as the face map (gl_VertexID plus the chunk's first corner), so the screen
// pass costs one fetch a vertex and no other pass learns about the material factor at all.
static void build_refl_map(Scene *s) {
  if (s->gpu.refl_map.id) {
    UnloadTexture(s->gpu.refl_map);
    s->gpu.refl_map = (Texture2D){ 0 };
  }
  int wc = 3 * s->world.tri_count, cc = 3 * s->cars.tri_total;
  int corners = wc + cc;
  if (corners <= 0 || !s->world.face_refl) return;
  int w = DATA_TEX_W, h = (corners + w - 1) / w;
  float *pad = calloc((size_t)w * (size_t)h, sizeof(float));
  if (!pad) return;
  for (int c = 0; c < wc; c++) pad[c] = s->world.face_refl[s->world.tris[c / 3].face];
  for (int c = 0; c < cc; c++) pad[wc + c] = s->world.face_refl[s->cars.tris[c / 3].face];
  s->gpu.refl_map = (Texture2D){ rlLoadTexture(pad, w, h, PIXELFORMAT_UNCOMPRESSED_R32, 1), w, h, 1,
                                 PIXELFORMAT_UNCOMPRESSED_R32 };
  free(pad);
  rlTextureParameters(s->gpu.refl_map.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.refl_map.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.refl_map.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
  rlTextureParameters(s->gpu.refl_map.id, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
}

// Chunks stay under MESH_CHUNK_TRIS so unsigned short indices never overflow.
// CPU arrays stay owned by the mesh; UnloadMesh frees them.
void init_world_meshes(Scene *s) {
  for (int i = 0; i < s->world.model_count; i++) UnloadModel(s->world.models[i]);
  s->world.model_count = 0;
  build_face_map(s);
  build_refl_map(s);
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

// Same, for the programs that read the face map: chunks are drawn in upload order, so each one
// only has to publish the corner index its first vertex has in the map.
static void draw_world_with_face(Scene *s, Shader sh, int base_loc) {
  for (int i = 0; i < s->world.model_count; i++) {
    int base = i * MESH_CHUNK_TRIS * 3;
    SetShaderValue(sh, base_loc, &base, SHADER_UNIFORM_INT);
    s->world.models[i].materials[0].shader = sh;
    DrawModel(s->world.models[i], (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
  }
}

EM_JS(void, depth_equal, (int on), {
  const gl = GLctx;
  gl.depthFunc(on ? gl.EQUAL : gl.LEQUAL);
  gl.depthMask(!on);
});

// Work list item 10: the object-aware programs are compiled on the first Q press. Until they
// exist, and whenever the toggle is off, every selection below returns the static program it
// always did, byte for byte.
static int objects_on(const Scene *s) { return s->light.cars && s->gpu.obj_ready; }

static struct Lit *obj_lit(Scene *s, enum LitPass pass) {
  if (s->light.lights) return s->light.path_trace ? &s->gpu.lit_path_night_obj[pass] : &s->gpu.lit_night_obj[pass];
  return s->light.path_trace ? &s->gpu.lit_path_obj[pass] : &s->gpu.lit_obj[pass];
}

static struct Lit *obj_face_lit(Scene *s) {
  if (s->light.lights) return s->light.path_trace ? &s->gpu.lit_path_face_night_obj : &s->gpu.lit_face_night_obj;
  return s->light.path_trace ? &s->gpu.lit_path_face_obj : &s->gpu.lit_face_obj;
}

// Work list item 3: the dusk set is a second compile of every world program, selected by the L
// toggle. Each day program stays the byte-for-byte program it was.
static int obj_ris_on(const Scene *s) { return objects_on(s) && s->gpu.ris_obj_ready; }

static struct Lit *lit_prog(Scene *s, enum LitPass pass) {
  // Work list item 9: the reservoir chain not only changed the shading maths but was the only
  // pass in the frame to run it, so the screen program is the RIS variant whenever it did. With
  // the cars on (work list item 10) the winning light's shadow ray takes the object variant.
  if (pass == LIT_COMPOSITE && s->gpu.ris.ran) return obj_ris_on(s) ? &s->gpu.lit_ris_obj : &s->gpu.lit_ris;
  if (objects_on(s)) return obj_lit(s, pass);
  if (s->light.lights) return s->light.path_trace ? &s->gpu.lit_path_night[pass] : &s->gpu.lit_night[pass];
  return s->light.path_trace ? &s->gpu.lit_path[pass] : &s->gpu.lit[pass];
}

static struct Lit *lit_face_prog(Scene *s) {
  if (objects_on(s)) return obj_face_lit(s);
  if (s->light.lights) return s->light.path_trace ? &s->gpu.lit_path_face_night : &s->gpu.lit_face_night;
  return s->light.path_trace ? &s->gpu.lit_path_face : &s->gpu.lit_face;
}

// Work list item 8: the mirror only draws once its programs exist, so a variant that failed to
// compile falls back to the plain screen pass instead of drawing with no shader bound.
int reflections_on(const Scene *s) { return s->light.reflections && s->gpu.refl_ready; }

// Work list item 10's follow-up: the same screen passes with the object walk, so the mirror ray
// (and the reservoir's shadow ray) meets the cars. Only selected while both toggles are on and the
// object variants compiled; otherwise the static mirror pair keeps drawing.
static int obj_refl_on(const Scene *s) { return objects_on(s) && s->gpu.refl_obj_ready; }

// The screen pass the mirror variants replace. LIT_COMPOSITE reads the half target back and
// LIT_INLINE is the same screen pass when there is no half target (bounce off, brute force); the
// per-vertex inline pass is selected in vgi_draw_world because it sets its own chunk base.
static struct Lit *refl_prog(Scene *s, enum LitPass pass) {
  if (pass == LIT_COMPOSITE) {
    if (s->gpu.ris.ran) return obj_ris_on(s) ? &s->gpu.lit_refl_ris_obj : &s->gpu.lit_refl_ris;
    if (obj_refl_on(s)) return s->light.lights ? &s->gpu.lit_refl_night_obj : &s->gpu.lit_refl_obj;
    return s->light.lights ? &s->gpu.lit_refl_night : &s->gpu.lit_refl;
  }
  if (obj_refl_on(s)) return s->light.lights ? &s->gpu.lit_inline_refl_night_obj : &s->gpu.lit_inline_refl_obj;
  return s->light.lights ? &s->gpu.lit_inline_refl_night : &s->gpu.lit_inline_refl;
}


// Work list item 10: the cars are separate models, so they get their own depth prepass and their
// own EQUAL shading pass. Their programs come from the same object-aware set the world uses; with
// V on they take the plain per-pixel inline program instead, because the baked vertex light has no
// car vertices (see the shader notes and the spec).
static void draw_cars(Scene *s, enum LitPass pass) {
  if (!objects_on(s) || s->cars.count <= 0) return;
  int face_pass = pass == LIT_HALF_AUX_FACE;
  struct Lit *l = face_pass ? obj_face_lit(s) : obj_lit(s, pass);
  if (!l->sh.id) return;
  int wc = 3 * s->world.tri_count;
  if (face_pass) {
    // The face pass's vertex shader reads both per-corner maps; the world pass unbound the face
    // map on its way out, so bind them again for the car models.
    rlActiveTextureSlot(FACE_MAP_UNIT);
    rlEnableTexture(s->gpu.face_map.id);
    rlActiveTextureSlot(REFL_MAP_UNIT);
    if (s->gpu.refl_map.id) rlEnableTexture(s->gpu.refl_map.id); else rlDisableTexture();
    rlActiveTextureSlot(0);
  }
  Shader dsh = face_pass ? s->gpu.sh_depth_face : s->gpu.sh_depth;
  rlColorMask(false, false, false, false);
  for (int i = 0; i < s->cars.count; i++) {
    Car *c = &s->cars.items[i];
    if (face_pass) {
      int base = wc + 3 * c->tri_first;
      SetShaderValue(dsh, s->gpu.depth_face_base_loc, &base, SHADER_UNIFORM_INT);
    }
    c->mesh.materials[0].shader = dsh;
    DrawModel(c->mesh, (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
  }
  rlColorMask(true, true, true, true);
  depth_equal(1);
  Shader sh = l->sh;
  for (int i = 0; i < s->cars.count; i++) {
    Car *c = &s->cars.items[i];
    if (face_pass) {
      int base = wc + 3 * c->tri_first;
      SetShaderValue(sh, l->face_base_loc, &base, SHADER_UNIFORM_INT);
    }
    c->mesh.materials[0].shader = sh;
    DrawModel(c->mesh, (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
  }
  depth_equal(0);
  if (face_pass) {
    rlActiveTextureSlot(FACE_MAP_UNIT);
    rlDisableTexture();
    rlActiveTextureSlot(0);
  }
}

// Depth only first, then shading with EQUAL: each pixel runs the tracing shader once, for its
// visible fragment, instead of once per overlapping fragment in draw order. A pass that brings its
// own vertex shader brings its own depth program compiled from that same source, so the depths match
// exactly and the visible fragment is the one LEQUAL would have kept. That is not an optimisation
// detail: one differing instruction in the vertex shader moves gl_Position by an ulp and the EQUAL
// test drops whole scanlines.
void draw_world(Scene *s, [[maybe_unused]] Camera3D cam, enum LitPass pass) {
  // Work list item 10: hand the object textures to the object-aware programs. Units 13 and 5 are
  // free in every pass that can select one of them (see scene.h) and are rebound by their own
  // consumer later in the frame.
  if (objects_on(s)) {
    rlActiveTextureSlot(OBJ_GEO_UNIT);
    if (s->cars.geo.id) rlEnableTexture(s->cars.geo.id); else rlDisableTexture();
    rlActiveTextureSlot(OBJ_DYN_UNIT);
    if (s->cars.dyn.id) rlEnableTexture(s->cars.dyn.id); else rlDisableTexture();
    rlActiveTextureSlot(0);
  }
  int face_pass = pass == LIT_HALF_AUX_FACE;      // writes the face id plane, work list item 2
  int vgi = pass == LIT_INLINE && s->light.vgi;   // per-vertex bounce, work list item 1
  // Work list item 8: the mirror variant of whichever pass reaches the screen. It reads its factor
  // in the vertex shader, so that pass needs the face vertex shader even though it writes no id plane.
  int refl = reflections_on(s) && (pass == LIT_INLINE || pass == LIT_COMPOSITE) && !vgi;
  int refl_vgi = reflections_on(s) && vgi;
  int face_vs = face_pass || refl;
  if (face_vs) {
    rlActiveTextureSlot(FACE_MAP_UNIT);
    rlEnableTexture(s->gpu.face_map.id);
    rlActiveTextureSlot(0);
  }
  rlColorMask(false, false, false, false);
  if (refl_vgi) vgi_draw_depth(s);
  else if (face_vs) draw_world_with_face(s, s->gpu.sh_depth_face, s->gpu.depth_face_base_loc);
  else draw_world_with(s, s->gpu.sh_depth);
  rlColorMask(true, true, true, true);
  depth_equal(1);
  if (vgi) vgi_draw_world(s);
  else if (face_pass) {
    struct Lit *l = lit_face_prog(s);
    draw_world_with_face(s, l->sh, l->face_base_loc);
  } else if (refl) {
    struct Lit *l = refl_prog(s, pass);
    draw_world_with_face(s, l->sh, l->face_base_loc);
  } else draw_world_with(s, lit_prog(s, pass)->sh);
  depth_equal(0);
  draw_cars(s, pass);
  if (face_vs) {
    rlActiveTextureSlot(FACE_MAP_UNIT);
    rlDisableTexture();
    rlActiveTextureSlot(0);
  }
}


// Uniform locations and sampler units of the two reprojection passes. Shared by the plain
// programs and (work list item 10) their motion-vector variants, which are separate programs and
// therefore have their own location table.
static void init_taa_locs(Shader sh, struct TaaLoc *tl) {
  tl->cur_loc = GetShaderLocation(sh, "u_cur");
  tl->depth_loc = GetShaderLocation(sh, "u_depth");
  tl->hist_loc = GetShaderLocation(sh, "u_hist");
  tl->len_loc = GetShaderLocation(sh, "u_hist_len");
  tl->inv_vp_loc = GetShaderLocation(sh, "u_inv_vp");
  tl->prev_vp_loc = GetShaderLocation(sh, "u_prev_vp");
  tl->eye_loc = GetShaderLocation(sh, "u_eye");
  tl->prev_eye_loc = GetShaderLocation(sh, "u_prev_eye");
  tl->has_history_loc = GetShaderLocation(sh, "u_has_history");
  tl->history_max_loc = GetShaderLocation(sh, "u_history_max");
  tl->depth_tol_loc = GetShaderLocation(sh, "u_depth_tol");
  tl->cars_loc = GetShaderLocation(sh, "u_cars");
  tl->car_count_loc = GetShaderLocation(sh, "u_car_count");
  // Work list item 12: mode 1 does not declare these, so the locations come back -1 and the
  // resolve skips them. The new resolves still carry the u_hist_len declaration the FBO shape
  // grew for mode 1; they do not read it and the compiler may or may not give it a location.
  tl->alpha_loc = GetShaderLocation(sh, "u_alpha");
  tl->gamma_loc = GetShaderLocation(sh, "u_gamma");
  tl->edge_loc = GetShaderLocation(sh, "u_edge_tol");
  tl->ratio_loc = GetShaderLocation(sh, "u_edge_ratio");
  int tcu = TAA_CUR_UNIT, tdu = TAA_DEPTH_UNIT, thu = TAA_HIST_UNIT, tlu = TAA_LEN_UNIT, tmu = MV_UNIT;
  SetShaderValue(sh, tl->cur_loc, &tcu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, tl->depth_loc, &tdu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, tl->hist_loc, &thu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, tl->len_loc, &tlu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, tl->cars_loc, &tmu, SHADER_UNIFORM_SAMPLER2D);
}

// Work list item 12: compile a new resolve the first time its mode is selected. Kept off the
// startup path, so a page that stays on mode 0 or 1 compiles exactly the programs it always did.
void init_taa_mode_programs(Scene *s, int mode) {
  if (mode == 2 && !s->gpu.sh_taa2.id) {
    s->gpu.sh_taa2 = LoadShaderFromMemory(lit_vs, taa2_fs);
    init_taa_locs(s->gpu.sh_taa2, &s->gpu.taa2);
  }
  if (mode == 3 && !s->gpu.sh_taa_msaa.id) {
    s->gpu.sh_taa_msaa = LoadShaderFromMemory(lit_vs, taa_msaa_fs);
    init_taa_locs(s->gpu.sh_taa_msaa, &s->gpu.taa_msaa);
  }
}

static void init_temporal_locs(Shader sh, struct TemporalLoc *t) {
  t->cur_loc = GetShaderLocation(sh, "u_cur");
  t->aux_loc = GetShaderLocation(sh, "u_aux");
  t->prev_aux_loc = GetShaderLocation(sh, "u_prev_aux");
  t->hist_loc = GetShaderLocation(sh, "u_hist");
  t->moments_loc = GetShaderLocation(sh, "u_moments");
  t->inv_vp_loc = GetShaderLocation(sh, "u_inv_vp");
  t->prev_vp_loc = GetShaderLocation(sh, "u_prev_vp");
  t->eye_loc = GetShaderLocation(sh, "u_eye");
  t->prev_eye_loc = GetShaderLocation(sh, "u_prev_eye");
  t->has_history_loc = GetShaderLocation(sh, "u_has_history");
  t->alpha_loc = GetShaderLocation(sh, "u_alpha_min");
  t->hist_max_loc = GetShaderLocation(sh, "u_history_max");
  t->reject_loc = GetShaderLocation(sh, "u_reject_k");
  t->reset_loc = GetShaderLocation(sh, "u_reset_k");
  t->moment_loc = GetShaderLocation(sh, "u_moment_alpha");
  t->var_floor_loc = GetShaderLocation(sh, "u_var_floor");
  t->depth_loc = GetShaderLocation(sh, "u_depth_tol");
  t->normal_loc = GetShaderLocation(sh, "u_normal_tol");
  t->cars_loc = GetShaderLocation(sh, "u_cars");
  t->car_count_loc = GetShaderLocation(sh, "u_car_count");
  int cu = HALF_UNIT, tu = AUX_UNIT, pu = PRAUX_UNIT, hu = HIST_UNIT, mu = MOMENT_UNIT, mv = MV_UNIT;
  SetShaderValue(sh, t->cur_loc, &cu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, t->aux_loc, &tu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, t->prev_aux_loc, &pu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, t->hist_loc, &hu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, t->moments_loc, &mu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, t->cars_loc, &mv, SHADER_UNIFORM_SAMPLER2D);
}

// Compile one lit variant and cache its uniforms. A uniform a variant compiles out reads as -1,
// and setting -1 is a no-op, so one setter handles both the one-bounce and the path programs.
// The key light and the sky are the Sky block's, so the light-grid set (LIT_LIGHTS in defs) and
// the plain set differ only in the lamps.
static void init_lit_program(Scene *s, struct Lit *l, const char *vs, const char *defs) {
  mk_vs(vs, defs, trace_fs, NULL, lit_fs, &l->sh);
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
  l->vgi_loc = GetShaderLocation(sh, "u_vgi");
  l->vgi_map_loc = GetShaderLocation(sh, "u_vgi_map");
  l->vgi_base_loc = GetShaderLocation(sh, "u_vgi_base");
  l->vgi_ready_loc = GetShaderLocation(sh, "u_vgi_ready");
  l->face_base_loc = GetShaderLocation(sh, "u_face_base");
  l->light_grid_loc = GetShaderLocation(sh, "u_light_grid");
  l->light_data_loc = GetShaderLocation(sh, "u_light_data");
  l->light_origin_loc = GetShaderLocation(sh, "u_light_origin");
  l->light_cell_loc = GetShaderLocation(sh, "u_light_cell");
  l->light_dim_loc = GetShaderLocation(sh, "u_light_dim");
  l->sun_tan_loc = GetShaderLocation(sh, "u_sun_tan");
  l->ray_max_loc = GetShaderLocation(sh, "u_ray_max");
  // Work list item 10: -1 in every program compiled without LIT_OBJECTS, so these setters are
  // no-ops on the static set and one call site serves both.
  l->obj_geo_loc = GetShaderLocation(sh, "u_obj_geo");
  l->obj_dyn_loc = GetShaderLocation(sh, "u_obj_dyn");
  l->obj_count_loc = GetShaderLocation(sh, "u_obj_count");
  l->obj_tri_base_loc = GetShaderLocation(sh, "u_obj_tri_base");
  // -1 in the depth programs, which do not include trace.fs.
  l->pill_a_loc = GetShaderLocation(sh, "u_pill_a");
  l->pill_b_loc = GetShaderLocation(sh, "u_pill_b");
  l->pill_col_loc = GetShaderLocation(sh, "u_pill_col");
  int ogu = OBJ_GEO_UNIT, odu = OBJ_DYN_UNIT;
  SetShaderValue(sh, l->obj_geo_loc, &ogu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->obj_dyn_loc, &odu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_nodes"), &nu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_tris"), &tu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_sky_gain"), &s->light.sky_gain, SHADER_UNIFORM_FLOAT);
  float light_gain = s->light.light_gain;
  SetShaderValue(sh, GetShaderLocation(sh, "u_light_gain"), &light_gain, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, GetShaderLocation(sh, "u_light_emit"), &s->light.light_emit, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, GetShaderLocation(sh, "u_exposure"), &s->light.exposure, SHADER_UNIFORM_FLOAT);
  SetShaderValue(sh, GetShaderLocation(sh, "u_blue"), &bu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_blue2"), &ou, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_half"), &hu, SHADER_UNIFORM_SAMPLER2D);
  int fmu = FACE_MAP_UNIT;
  SetShaderValue(sh, GetShaderLocation(sh, "u_face_map"), &fmu, SHADER_UNIFORM_SAMPLER2D);
  // Work list item 8: -1 (no u_refl_map in this variant) makes this a no-op.
  int rmu = REFL_MAP_UNIT;
  SetShaderValue(sh, GetShaderLocation(sh, "u_refl_map"), &rmu, SHADER_UNIFORM_SAMPLER2D);
  int vu = VGI_UNIT, vmu = VGI_MAP_UNIT;
  SetShaderValue(sh, l->vgi_loc, &vu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->vgi_map_loc, &vmu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->path_bounces_loc, &s->light.path_max_bounces, SHADER_UNIFORM_INT);
  // The grid's samplers are set here as well as in light_bind, which also publishes the cell
  // space once per scene. A work list item 9 program is compiled after that call and only needs
  // the light records, so it must not start with both samplers on unit 0.
  int lgu = LIGHT_GRID_UNIT, ldu = LIGHT_DATA_UNIT, rsu = RIS_RES_UNIT;
  SetShaderValue(sh, l->light_grid_loc, &lgu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, l->light_data_loc, &ldu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(sh, GetShaderLocation(sh, "u_ris"), &rsu, SHADER_UNIFORM_SAMPLER2D);
}

void init_shaders(Scene *s) {
  // The Sky block's buffer exists before the first program links against it.
  glGenBuffers(1, &s->gpu.sky_ubo);
  glBindBuffer(GL_UNIFORM_BUFFER, s->gpu.sky_ubo);
  glBufferData(GL_UNIFORM_BUFFER, sizeof(SkyBlock), &s->sky.block, GL_DYNAMIC_DRAW);
  glBindBuffer(GL_UNIFORM_BUFFER, 0);
  glBindBufferBase(GL_UNIFORM_BUFFER, 0, s->gpu.sky_ubo);
  mk(NULL, NULL, sky_fs, &s->gpu.sh_sky);
  static const char depth_fs[] = "out vec4 fragColor;\nvoid main() { fragColor = vec4(0.0); }\n";
  mk(NULL, NULL, depth_fs, &s->gpu.sh_depth);
  // The depth prepass and the pass that follows it must transform the vertices identically, or
  // the EQUAL test drops fragments. The face pass uses its own vertex shader, so it needs its own
  // depth program; sharing lit.vs there left one near ground face unshaded.
  mk_vs(lit_face_vs, NULL, NULL, NULL, depth_fs, &s->gpu.sh_depth_face);
  int fmv = FACE_MAP_UNIT, rmv = REFL_MAP_UNIT;
  SetShaderValue(s->gpu.sh_depth_face, GetShaderLocation(s->gpu.sh_depth_face, "u_face_map"), &fmv,
                 SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_depth_face, GetShaderLocation(s->gpu.sh_depth_face, "u_refl_map"), &rmv,
                 SHADER_UNIFORM_SAMPLER2D);
  s->gpu.depth_face_base_loc = GetShaderLocation(s->gpu.sh_depth_face, "u_face_base");
  // The per-vertex GI pass's prepass, from its own vertex shader: the shading pass must transform
  // the vertices with the exact same source or the EQUAL test drops whole scanlines.
  mk_vs(lit_vgi_refl_vs, NULL, NULL, NULL, depth_fs, &s->gpu.sh_depth_vgi_refl);
  int vgiu = VGI_UNIT, vgimu = VGI_MAP_UNIT;
  SetShaderValue(s->gpu.sh_depth_vgi_refl, GetShaderLocation(s->gpu.sh_depth_vgi_refl, "u_vgi"), &vgiu,
                 SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_depth_vgi_refl, GetShaderLocation(s->gpu.sh_depth_vgi_refl, "u_vgi_map"), &vgimu,
                 SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_depth_vgi_refl, GetShaderLocation(s->gpu.sh_depth_vgi_refl, "u_refl_map"), &rmv,
                 SHADER_UNIFORM_SAMPLER2D);
  s->gpu.depth_vgi_refl_base_loc = GetShaderLocation(s->gpu.sh_depth_vgi_refl, "u_vgi_base");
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
    init_lit_program(s, &s->gpu.lit[p], lit_vs, defs[p]);
    init_lit_program(s, &s->gpu.lit_path[p], lit_vs, defs_path[p]);
  }
  // Work list item 2: the half pass that also writes the face id plane. A separate vertex shader
  // carries the attribute, so the programs above keep their exact vertex fetch and image.
  init_lit_program(s, &s->gpu.lit_face, lit_face_vs, "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n");
  init_lit_program(s, &s->gpu.lit_path_face, lit_face_vs,
                   "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n#define LIT_PATH\n");
  // Work list item 1: the inline pass that reads the traced per-vertex light, and the tracer that
  // fills it. The tracer is its own tiny program: one bounce per vertex slot, no per-pixel work.
  init_lit_program(s, &s->gpu.lit_vgi, lit_vgi_vs, "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n");
  // Work list item 3: the same set with the light grid (lamps and windows). The sky and the key
  // light are the cycle's in both sets, so the toggle costs what the second compile costs once.
  static const char *const defs_night[4] = {
    "#define LIT_MODE 0\n#define LIT_LIGHTS\n", "#define LIT_MODE 1\n#define LIT_LIGHTS\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_LIGHTS\n", "#define LIT_MODE 2\n#define LIT_LIGHTS\n"
  };
  static const char *const defs_path_night[4] = {
    "#define LIT_MODE 0\n#define LIT_PATH\n#define LIT_LIGHTS\n",
    "#define LIT_MODE 1\n#define LIT_PATH\n#define LIT_LIGHTS\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_PATH\n#define LIT_LIGHTS\n",
    "#define LIT_MODE 2\n#define LIT_PATH\n#define LIT_LIGHTS\n"
  };
  for (int p = 0; p < 4; p++) {
    init_lit_program(s, &s->gpu.lit_night[p], lit_vs, defs_night[p]);
    init_lit_program(s, &s->gpu.lit_path_night[p], lit_vs, defs_path_night[p]);
  }
  init_lit_program(s, &s->gpu.lit_face_night, lit_face_vs,
                   "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n#define LIT_LIGHTS\n");
  init_lit_program(s, &s->gpu.lit_path_face_night, lit_face_vs,
                   "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n#define LIT_PATH\n#define LIT_LIGHTS\n");
  init_lit_program(s, &s->gpu.lit_vgi_night, lit_vgi_vs,
                   "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n#define LIT_LIGHTS\n");
  VgiAccum *v = &s->gpu.vgi;
  // One tracer for both sets: the lamps never reach the per-vertex bounce, and the key light and
  // the sky come from the Sky block.
  mk(NULL, trace_fs, vgi_accum_fs, &v->trace);
  v->pass_loc = GetShaderLocation(v->trace, "u_vgi_pass");
  v->row0_loc = GetShaderLocation(v->trace, "u_vgi_row0");
  v->rows_loc = GetShaderLocation(v->trace, "u_vgi_rows");
  v->count_loc = GetShaderLocation(v->trace, "u_vgi_count");
  v->samples_loc = GetShaderLocation(v->trace, "u_vgi_samples");
  v->raw_loc = GetShaderLocation(v->trace, "u_vgi_raw");
  v->tri_count_loc = GetShaderLocation(v->trace, "u_tri_count");
  v->trace_mode_loc = GetShaderLocation(v->trace, "u_trace_mode");
  v->sky_loc = GetShaderLocation(v->trace, "u_sky_gain");
  int vru = VGI_RAW_UNIT, vnu = NODE_UNIT, vtu = TRI_UNIT;
  SetShaderValue(v->trace, v->raw_loc, &vru, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(v->trace, GetShaderLocation(v->trace, "u_nodes"), &vnu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(v->trace, GetShaderLocation(v->trace, "u_tris"), &vtu, SHADER_UNIFORM_SAMPLER2D);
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
  init_atrous(&s->gpu.atrous, NULL);
  init_atrous(&s->gpu.atrous_face, "#define ATROUS_FACE\n");

  s->gpu.sh_temporal = LoadShaderFromMemory(lit_vs, temporal_fs);
  s->gpu.sh_copy = LoadShaderFromMemory(lit_vs, copy_fs);
  // Work list item 5: the resolve and the screen blit. Both are 2D passes over full-res targets,
  // so they take the plain lit.vs like the other filter programs and read gl_FragCoord only.
  s->gpu.sh_taa = LoadShaderFromMemory(lit_vs, taa_fs);
  s->gpu.sh_taa_blit = LoadShaderFromMemory(lit_vs, taa_blit_fs);
  init_taa_locs(s->gpu.sh_taa, &s->gpu.taa);
  init_temporal_locs(s->gpu.sh_temporal, &s->gpu.temporal);
  // WebGL2 can sample half floats but only renders into them with this extension.
  enable_float_targets();
}

// Work list item 10's follow-up: the six mirror programs again with LIT_OBJECTS. Compiled only
// while both M and Q are on, from whichever toggle came second, so a page that never combines them
// keeps its earlier compile and the M-only programs stay the byte-for-byte pair they were.
static void init_refl_obj_programs(Scene *s) {
  if (s->gpu.refl_obj_ready || !s->gpu.refl_ready || !objects_on(s)) return;
  init_lit_program(s, &s->gpu.lit_refl_obj, lit_face_vs,
                   "#define LIT_MODE 2\n#define LIT_REFLECT\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_refl_night_obj, lit_face_vs,
                   "#define LIT_MODE 2\n#define LIT_LIGHTS\n#define LIT_REFLECT\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_inline_refl_obj, lit_face_vs,
                   "#define LIT_MODE 0\n#define LIT_REFLECT\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_inline_refl_night_obj, lit_face_vs,
                   "#define LIT_MODE 0\n#define LIT_LIGHTS\n#define LIT_REFLECT\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_vgi_refl_obj, lit_vgi_refl_vs,
                   "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n#define LIT_REFLECT\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_vgi_refl_night_obj, lit_vgi_refl_vs,
                   "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n#define LIT_LIGHTS\n#define LIT_REFLECT\n"
                   "#define LIT_OBJECTS\n");
  s->gpu.refl_obj_ready = s->gpu.lit_refl_obj.sh.id && s->gpu.lit_refl_night_obj.sh.id &&
                          s->gpu.lit_inline_refl_obj.sh.id && s->gpu.lit_inline_refl_night_obj.sh.id &&
                          s->gpu.lit_vgi_refl_obj.sh.id && s->gpu.lit_vgi_refl_night_obj.sh.id;
  s->gpu.light_grid.uniforms_dirty = 1;
}

// Work list item 8: the mirror variants of the three passes the screen can be drawn with, compiled
// on the first M toggle instead of at startup. A page that never asks for reflections keeps its exact
// programs, its startup compile and its cost; the first toggle pays ~100 ms of shader compile once.
// LIT_PATH changes nothing in a mode-2 program (it never traces), so one composite variant serves the
// path toggle as well, and the inline variant serves both because a bounce-off screen never traces.
void init_reflect_programs(Scene *s) {
  if (s->gpu.refl_ready) return;
  init_lit_program(s, &s->gpu.lit_refl, lit_face_vs, "#define LIT_MODE 2\n#define LIT_REFLECT\n");
  init_lit_program(s, &s->gpu.lit_refl_night, lit_face_vs,
                   "#define LIT_MODE 2\n#define LIT_LIGHTS\n#define LIT_REFLECT\n");
  init_lit_program(s, &s->gpu.lit_inline_refl, lit_face_vs, "#define LIT_MODE 0\n#define LIT_REFLECT\n");
  init_lit_program(s, &s->gpu.lit_inline_refl_night, lit_face_vs,
                   "#define LIT_MODE 0\n#define LIT_LIGHTS\n#define LIT_REFLECT\n");
  init_lit_program(s, &s->gpu.lit_vgi_refl, lit_vgi_refl_vs,
                   "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n#define LIT_REFLECT\n");
  init_lit_program(s, &s->gpu.lit_vgi_refl_night, lit_vgi_refl_vs,
                   "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n#define LIT_LIGHTS\n#define LIT_REFLECT\n");
  // A program that failed to compile comes back with id 0 and would draw nothing at all (the light
  // grid taught this: no GL error, just an empty frame), so a failed set leaves the toggle inert
  // and the screen on its plain pass.
  s->gpu.refl_ready = s->gpu.lit_refl.sh.id && s->gpu.lit_refl_night.sh.id && s->gpu.lit_inline_refl.sh.id &&
                      s->gpu.lit_inline_refl_night.sh.id && s->gpu.lit_vgi_refl.sh.id &&
                      s->gpu.lit_vgi_refl_night.sh.id;
  // The dusk variants sample the light grid, whose cell constants are published once per scene.
  s->gpu.light_grid.uniforms_dirty = 1;
  init_refl_obj_programs(s);
}

// Work list item 10's follow-up: both reservoir screen programs and the candidate stage again with
// LIT_OBJECTS, so a car enters the reservoir's visibility and the screen's one shadow ray. Compiled
// once, when Y and Q are both on and the chain already exists; the three plain programs above stay
// exactly the ones a Q-off page draws.
static void init_ris_obj_programs(Scene *s) {
  if (s->gpu.ris_obj_ready || !s->gpu.ris.ready || !objects_on(s)) return;
  if (!ris_init_object_program(s)) return;
  init_lit_program(s, &s->gpu.lit_ris_obj, lit_vs,
                   "#define LIT_MODE 2\n#define LIT_LIGHTS\n#define LIT_RIS\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_refl_ris_obj, lit_face_vs,
                   "#define LIT_MODE 2\n#define LIT_LIGHTS\n#define LIT_RIS\n#define LIT_REFLECT\n"
                   "#define LIT_OBJECTS\n");
  s->gpu.ris_obj_ready = s->gpu.lit_ris_obj.sh.id && s->gpu.lit_refl_ris_obj.sh.id;
  s->gpu.light_grid.uniforms_dirty = 1;
}

// Work list item 9: the two dusk screen programs that read the reservoir, compiled on the first Y
// press that selects a sampling mode. Only the composite pass can see the chain (the bounce target
// has to exist for its aux plane), so that one variant covers bounce on, bounce off, brute force
// and the path toggle; the mirror variant carries work list item 8's vertex fetch and ray. A page
// that never presses Y keeps its exact startup compile and the grid's exact programs.
void init_ris_programs(Scene *s) {
  if (s->gpu.ris.ready) return;
  if (!ris_init_programs(s)) return;
  init_lit_program(s, &s->gpu.lit_ris, lit_vs,
                   "#define LIT_MODE 2\n#define LIT_LIGHTS\n#define LIT_RIS\n");
  init_lit_program(s, &s->gpu.lit_refl_ris, lit_face_vs,
                   "#define LIT_MODE 2\n#define LIT_LIGHTS\n#define LIT_RIS\n#define LIT_REFLECT\n");
  // A program that failed to compile comes back with id 0 and would draw nothing at all, so a
  // failed set leaves the toggle inert and the screen on the grid program.
  s->gpu.ris.ready = s->gpu.lit_ris.sh.id && s->gpu.lit_refl_ris.sh.id;
  init_ris_obj_programs(s);
}


// Work list item 10: every world program that can trace a shadow or bounce ray, compiled a second
// time with LIT_OBJECTS so the cars participate. The static programs are never touched. Compiled
// on the first Q press: a page that never moves an object keeps its exact startup and its exact
// shaders. The two reprojection passes get motion-vector variants for the same reason.
void init_object_programs(Scene *s) {
  if (s->gpu.obj_ready) return;
  static const char *const obj[4] = {
    "#define LIT_MODE 0\n#define LIT_OBJECTS\n", "#define LIT_MODE 1\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_OBJECTS\n", "#define LIT_MODE 2\n#define LIT_OBJECTS\n"
  };
  static const char *const obj_path[4] = {
    "#define LIT_MODE 0\n#define LIT_PATH\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 1\n#define LIT_PATH\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_PATH\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 2\n#define LIT_PATH\n#define LIT_OBJECTS\n"
  };
  static const char *const obj_night[4] = {
    "#define LIT_MODE 0\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 1\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 2\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n"
  };
  static const char *const obj_path_night[4] = {
    "#define LIT_MODE 0\n#define LIT_PATH\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 1\n#define LIT_PATH\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_PATH\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n",
    "#define LIT_MODE 2\n#define LIT_PATH\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n"
  };
  for (int p = 0; p < 4; p++) {
    init_lit_program(s, &s->gpu.lit_obj[p], lit_vs, obj[p]);
    init_lit_program(s, &s->gpu.lit_path_obj[p], lit_vs, obj_path[p]);
    init_lit_program(s, &s->gpu.lit_night_obj[p], lit_vs, obj_night[p]);
    init_lit_program(s, &s->gpu.lit_path_night_obj[p], lit_vs, obj_path_night[p]);
  }
  init_lit_program(s, &s->gpu.lit_face_obj, lit_face_vs,
                   "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_path_face_obj, lit_face_vs,
                   "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n#define LIT_PATH\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_face_night_obj, lit_face_vs,
                   "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_path_face_night_obj, lit_face_vs,
                   "#define LIT_MODE 1\n#define LIT_AUX\n#define LIT_FACE\n#define LIT_PATH\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_vgi_obj, lit_vgi_vs,
                   "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n#define LIT_OBJECTS\n");
  init_lit_program(s, &s->gpu.lit_vgi_night_obj, lit_vgi_vs,
                   "#define LIT_MODE 0\n#define LIT_VERTEX_GI\n#define LIT_LIGHTS\n#define LIT_OBJECTS\n");
  int ok = s->cars.geo_ready;
  for (int p = 0; p < 4 && ok; p++)
    ok = s->gpu.lit_obj[p].sh.id && s->gpu.lit_path_obj[p].sh.id && s->gpu.lit_night_obj[p].sh.id &&
         s->gpu.lit_path_night_obj[p].sh.id;
  if (ok)
    ok = s->gpu.lit_face_obj.sh.id && s->gpu.lit_path_face_obj.sh.id && s->gpu.lit_face_night_obj.sh.id &&
         s->gpu.lit_path_face_night_obj.sh.id && s->gpu.lit_vgi_obj.sh.id && s->gpu.lit_vgi_night_obj.sh.id;
  // A failed compile leaves the toggle inert: the cars are not drawn and no ray walks them, rather
  // than the world vanishing with an empty program (the light-grid item's lesson).
  s->gpu.obj_ready = ok;
  if (s->gpu.obj_ready) {
    s->gpu.light_grid.uniforms_dirty = 1;
    // Work list item 10's follow-up: if the mirror or the reservoir chain was already selected,
    // this press is what completes the pair, so their object-aware programs compile here.
    init_refl_obj_programs(s);
    init_ris_obj_programs(s);
  }
}

static int svgf_active(const Scene *s) {
  return s->light.blur_mode == 3 && s->light.bounce && s->trace.mode == TRACE_BVH;
}

static void bind_lit(const Scene *s, struct Lit *l, int mode, const float *full) {
  Shader sh = l->sh;
  // One per-frame seed advances the noise of both temporal features: SVGF's own accumulator and
  // the TAA history. Off, it stays 0, so every other mode keeps its exact per-pixel noise.
  int frame = 0;
  if (svgf_active(s)) frame = s->gpu.svgf_frame;
  else if (s->light.taa_mode != 0) frame = s->gpu.taa_frame;
  SetShaderValue(sh, l->blue_loc, &s->light.noise_mode, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->frame_loc, &frame, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->trace_mode_loc, &mode, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->tri_count_loc, &s->world.tri_count, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->bounce_loc, &s->light.bounce, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->nrays_loc, &DEFAULT_BOUNCE_RAYS[s->light.ray_step], SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->stride_loc, &s->light.bounce_shadow_stride, SHADER_UNIFORM_INT);
  SetShaderValue(sh, l->full_loc, full, SHADER_UNIFORM_VEC2);
  SetShaderValue(sh, l->path_bounces_loc, &s->light.path_max_bounces, SHADER_UNIFORM_INT);
  // Work list item 4: 0 keeps the shader on its centre ray, so the toggle off is the old program's
  // own arithmetic. The disk follows the key light, so at night the moon casts the same penumbra.
  float sun_tan = s->light.soft_sun ? tanf(s->light.sun_radius_deg * (PI / 180.0f)) : 0.0f;
  SetShaderValue(sh, l->sun_tan_loc, &sun_tan, SHADER_UNIFORM_FLOAT);
  // Work list item 7: 0 is the uncapped walk the off path has always traced, so the closed toggle
  // adds no distance test to the ray.
  float ray_max = s->light.ray_cap ? s->light.bounce_ray_max : 0.0f;
  SetShaderValue(sh, l->ray_max_loc, &ray_max, SHADER_UNIFORM_FLOAT);
  // Work list item 10: an object-aware program walks the top-level tree only while the toggle is
  // on; 0 sends every object walk through its early out, so a stale texture cannot contribute.
  int obj_count = objects_on(s) ? s->cars.count : 0;
  SetShaderValue(sh, l->obj_count_loc, &obj_count, SHADER_UNIFORM_INT);
  int tri_base = s->cars.tri_base;
  SetShaderValue(sh, l->obj_tri_base_loc, &tri_base, SHADER_UNIFORM_INT);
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
  // Only the set the L toggle selects draws this frame; the other set holds its own copies of every
  // per-frame value, and a toggle flips this before the first frame that uses the new set.
  if (s->light.lights) {
    for (int p = 0; p < 4; p++) {
      bind_lit(s, &s->gpu.lit_night[p], mode, full);
      bind_lit(s, &s->gpu.lit_path_night[p], mode, full);
    }
    bind_lit(s, &s->gpu.lit_vgi_night, mode, full);
    bind_lit(s, &s->gpu.lit_face_night, mode, full);
    bind_lit(s, &s->gpu.lit_path_face_night, mode, full);
    // Work list item 8: the mirror variants exist only after the first toggle.
    if (s->gpu.refl_ready) {
      bind_lit(s, &s->gpu.lit_refl_night, mode, full);
      bind_lit(s, &s->gpu.lit_inline_refl_night, mode, full);
      bind_lit(s, &s->gpu.lit_vgi_refl_night, mode, full);
    }
    // Work list item 9: the reservoir screen programs, compiled on the first Y press. They need
    // the same per-frame values as the rest of the night set.
    if (s->gpu.ris.ready) {
      bind_lit(s, &s->gpu.lit_ris, mode, full);
      bind_lit(s, &s->gpu.lit_refl_ris, mode, full);
    }
    if (s->gpu.ris_obj_ready) bind_lit(s, &s->gpu.lit_ris_obj, mode, full);
    // Work list item 10's follow-up: the M and Y screen programs with the object walk. They are
    // lit programs all the same, so missing them here left their u_full zero (item 9's lesson).
    if (s->gpu.refl_obj_ready) {
      bind_lit(s, &s->gpu.lit_refl_night_obj, mode, full);
      bind_lit(s, &s->gpu.lit_inline_refl_night_obj, mode, full);
      bind_lit(s, &s->gpu.lit_vgi_refl_night_obj, mode, full);
    }
    if (s->gpu.ris_obj_ready) bind_lit(s, &s->gpu.lit_refl_ris_obj, mode, full);
    // Work list item 10: the object-aware set, compiled on the first Q press.
    if (s->gpu.obj_ready) {
      for (int p = 0; p < 4; p++) {
        bind_lit(s, &s->gpu.lit_night_obj[p], mode, full);
        bind_lit(s, &s->gpu.lit_path_night_obj[p], mode, full);
      }
      bind_lit(s, &s->gpu.lit_face_night_obj, mode, full);
      bind_lit(s, &s->gpu.lit_path_face_night_obj, mode, full);
      bind_lit(s, &s->gpu.lit_vgi_night_obj, mode, full);
    }
    return;
  }
  for (int p = 0; p < 4; p++) {
    bind_lit(s, &s->gpu.lit[p], mode, full);
    bind_lit(s, &s->gpu.lit_path[p], mode, full);
  }
  bind_lit(s, &s->gpu.lit_vgi, mode, full);
  bind_lit(s, &s->gpu.lit_face, mode, full);
  bind_lit(s, &s->gpu.lit_path_face, mode, full);
  if (s->gpu.refl_ready) {
    bind_lit(s, &s->gpu.lit_refl, mode, full);
    bind_lit(s, &s->gpu.lit_inline_refl, mode, full);
    bind_lit(s, &s->gpu.lit_vgi_refl, mode, full);
  }
  // Work list item 10's follow-up: the day mirror programs with the object walk.
  if (s->gpu.refl_obj_ready) {
    bind_lit(s, &s->gpu.lit_refl_obj, mode, full);
    bind_lit(s, &s->gpu.lit_inline_refl_obj, mode, full);
    bind_lit(s, &s->gpu.lit_vgi_refl_obj, mode, full);
  }
  // Work list item 10: the object-aware set, compiled on the first Q press.
  if (s->gpu.obj_ready) {
    for (int p = 0; p < 4; p++) {
      bind_lit(s, &s->gpu.lit_obj[p], mode, full);
      bind_lit(s, &s->gpu.lit_path_obj[p], mode, full);
    }
    bind_lit(s, &s->gpu.lit_face_obj, mode, full);
    bind_lit(s, &s->gpu.lit_path_face_obj, mode, full);
    bind_lit(s, &s->gpu.lit_vgi_obj, mode, full);
  }
}
