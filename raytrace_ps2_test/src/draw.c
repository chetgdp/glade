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
  DrawText(TextFormat("[R] rays %d  [B] bounce %s  [H] bounce res %s  [N] blur %s  [G] blue noise %s",
                      DEFAULT_BOUNCE_RAYS[s->light.ray_step], s->light.bounce ? "on" : "off",
                      s->light.bounce_div == 1 ? "full" : s->light.bounce_div == 2 ? "half" : "quarter", s->light.blur ? "on" : "off",
                      s->light.blue_noise ? "on" : "off"),
           10, 214, 20, tc);
  DrawText(TextFormat("[K] bounce shadow 1 in %d hits", s->light.bounce_shadow_stride), 10, 238, 20, tc);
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

// Largest fragment source: common + trace + the bigger body; each array carries one NUL.
#define MAX_BODY (sizeof(lit_fs) > sizeof(sky_fs) ? sizeof(lit_fs) : sizeof(sky_fs))
static char src_buf[sizeof(common_fs) + sizeof(trace_fs) + MAX_BODY];

// prefix (may be NULL) goes between common.fs and the body.
static void mk(const char *prefix, const char *body, Shader *out) {
  char *buf = src_buf;
  size_t n = 0;
  for (const char *p = common_fs; *p; p++) buf[n++] = *p;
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

// Follows the framebuffer size, so a window resize or zoom never stretches the bounce.
void ensure_half_target(Scene *s) {
  int w = GetRenderWidth() / s->light.bounce_div, h = GetRenderHeight() / s->light.bounce_div;
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (s->gpu.half.id && s->gpu.half.texture.width == w && s->gpu.half.texture.height == h) return;
  if (s->gpu.half.id) { UnloadRenderTexture(s->gpu.half); UnloadRenderTexture(s->gpu.half_tmp); }
  s->gpu.half = load_half_target(w, h);
  s->gpu.half_tmp = load_half_target(w, h);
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
    model.materials[0].shader = s->gpu.sh_lit;
    s->world.models[s->world.model_count++] = model;
  }
}

void draw_world(Scene *s, [[maybe_unused]] Camera3D cam) {
  for (int i = 0; i < s->world.model_count; i++)
    DrawModel(s->world.models[i], (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
}

void init_shaders(Scene *s) {
  mk(NULL, sky_fs, &s->gpu.sh_sky);
  mk(trace_fs, lit_fs, &s->gpu.sh_lit);
  s->gpu.view_loc_sky = GetShaderLocation(s->gpu.sh_sky, "viewPos");
  s->gpu.lit_view_loc = GetShaderLocation(s->gpu.sh_lit, "viewPos");
  s->gpu.lit_trace_mode_loc = GetShaderLocation(s->gpu.sh_lit, "u_trace_mode");
  s->gpu.lit_tri_count_loc = GetShaderLocation(s->gpu.sh_lit, "u_tri_count");
  int nu = NODE_UNIT, tu = TRI_UNIT;
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_nodes"), &nu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_tris"), &tu, SHADER_UNIFORM_SAMPLER2D);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_sun"), &s->light.sun.x, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_sky_gain"), &s->light.sky_gain, SHADER_UNIFORM_FLOAT);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_exposure"), &s->light.exposure, SHADER_UNIFORM_FLOAT);
  s->gpu.lit_stride_loc = GetShaderLocation(s->gpu.sh_lit, "u_bounce_shadow_stride");
  s->gpu.lit_bounce_loc = GetShaderLocation(s->gpu.sh_lit, "u_bounce");
  s->gpu.lit_nrays_loc = GetShaderLocation(s->gpu.sh_lit, "u_nrays");
  s->gpu.lit_mode_loc = GetShaderLocation(s->gpu.sh_lit, "u_mode");
  s->gpu.lit_full_loc = GetShaderLocation(s->gpu.sh_lit, "u_full");
  s->gpu.lit_blue_loc = GetShaderLocation(s->gpu.sh_lit, "u_blue_on");
  int bu = BLUE_UNIT;
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_blue"), &bu, SHADER_UNIFORM_SAMPLER2D);
  static unsigned char blue[BLUE_NOISE_SIZE * BLUE_NOISE_SIZE];
  blue_noise_build(blue);
  s->gpu.blue = (Texture2D){ rlLoadTexture(blue, BLUE_NOISE_SIZE, BLUE_NOISE_SIZE, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE, 1),
                             BLUE_NOISE_SIZE, BLUE_NOISE_SIZE, 1, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE };
  rlTextureParameters(s->gpu.blue.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
  rlTextureParameters(s->gpu.blue.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
  int hu = HALF_UNIT;
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_half"), &hu, SHADER_UNIFORM_SAMPLER2D);
  s->gpu.sh_blur = LoadShaderFromMemory(lit_vs, blur_fs);
  s->gpu.blur_dir_loc = GetShaderLocation(s->gpu.sh_blur, "u_dir");
  s->gpu.blur_radius_loc = GetShaderLocation(s->gpu.sh_blur, "u_radius");
  // WebGL2 can sample half floats but only renders into them with this extension.
  enable_float_targets();
}

void bind_trace_data(Scene *s) {
  rlActiveTextureSlot(NODE_UNIT);
  rlEnableTexture(s->bvh.node_tex.id);
  rlActiveTextureSlot(TRI_UNIT);
  rlEnableTexture(s->bvh.tri_tex.id);
  rlActiveTextureSlot(BLUE_UNIT);
  rlEnableTexture(s->gpu.blue.id);
  rlActiveTextureSlot(0);
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_blue_loc, &s->light.blue_noise, SHADER_UNIFORM_INT);
  int mode = (int)s->trace.mode;
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_trace_mode_loc, &mode, SHADER_UNIFORM_INT);
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_tri_count_loc, &s->world.tri_count, SHADER_UNIFORM_INT);
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_bounce_loc, &s->light.bounce, SHADER_UNIFORM_INT);
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_nrays_loc, &DEFAULT_BOUNCE_RAYS[s->light.ray_step], SHADER_UNIFORM_INT);
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_stride_loc, &s->light.bounce_shadow_stride, SHADER_UNIFORM_INT);
  float full[2] = { (float)GetRenderWidth(), (float)GetRenderHeight() };
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_full_loc, full, SHADER_UNIFORM_VEC2);
}
