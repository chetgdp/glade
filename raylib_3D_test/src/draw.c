// draw.c
// shaders, building/pad/HUD rendering, and the frame loop.
#include "game.h"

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
static const char blur_fs[] = {
#embed "blur.fs"
, 0 };

// Face winding is fixed; shade comes from the shader's sun and bounce trace.
static void quad_tri(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color col) {
  rlColor4ub(col.r, col.g, col.b, 255);
  rlVertex3f(a.x, a.y, a.z); rlVertex3f(b.x, b.y, b.z); rlVertex3f(c.x, c.y, c.z);
  rlVertex3f(d.x, d.y, d.z); rlVertex3f(c.x, c.y, c.z); rlVertex3f(b.x, b.y, b.z);
}

void draw_building(const Building *b) {
  float x0 = b->center.x - b->size.x * 0.5f, x1 = b->center.x + b->size.x * 0.5f;
  float y0 = b->center.y - b->size.y * 0.5f, y1 = b->center.y + b->size.y * 0.5f;
  float z0 = b->center.z - b->size.z * 0.5f, z1 = b->center.z + b->size.z * 0.5f;
  Color c = b->color;
  rlBegin(RL_TRIANGLES);
    quad_tri((Vector3){x0,y0,z1}, (Vector3){x1,y0,z1}, (Vector3){x0,y1,z1}, (Vector3){x1,y1,z1}, c); // +z
    quad_tri((Vector3){x0,y0,z0}, (Vector3){x0,y1,z0}, (Vector3){x1,y0,z0}, (Vector3){x1,y1,z0}, c); // -z
    quad_tri((Vector3){x0,y1,z0}, (Vector3){x0,y1,z1}, (Vector3){x1,y1,z0}, (Vector3){x1,y1,z1}, c); // top
    quad_tri((Vector3){x1,y0,z0}, (Vector3){x1,y1,z0}, (Vector3){x1,y0,z1}, (Vector3){x1,y1,z1}, c); // +x
    quad_tri((Vector3){x0,y0,z0}, (Vector3){x0,y0,z1}, (Vector3){x0,y1,z0}, (Vector3){x0,y1,z1}, c); // -x
  rlEnd();
}

void draw_pads(const JumpPads *ps) {
  for (int i = 0; i < ps->count; i++) {
    const JumpPad *jp = &ps->items[i];
    DrawCylinder(jp->center, jp->radius, jp->radius, 0.08f, 16, (Color){ 60, 140, 170, 255 });
    // Wind arrow along the launch direction; white marker on the landing spot.
    Vector3 d = Vector3Normalize(jp->launch);
    Vector3 base = { jp->center.x, 0.1f, jp->center.z };
    DrawCylinderEx(base, Vector3Add(base, Vector3Scale(d, 3.0f)), 0.10f, 0.02f, 6, (Color){ 235, 245, 250, 255 });
    DrawCube((Vector3){ jp->target.x, jp->target.y + 0.02f, jp->target.z }, 1.6f, 0.02f, 1.6f, (Color){ 240, 240, 236, 255 });
  }
}

// Profiler readout, crosshair and stamina bars. Blue while the dash-jump window is open; red after a missed dash-jump.
void draw_hud(const Scene *s) {
  int w = s->input.width, h = s->input.height;
  perf_draw(&s->perf);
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

static void mk(const char *body, Shader *out) {
  static char buf[12288];
  size_t n = 0;
  for (const char *p = common_fs; *p && n < sizeof(buf) - 1; p++) buf[n++] = *p;
  for (const char *p = body; *p && n < sizeof(buf) - 1; p++) buf[n++] = *p;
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
  int w = GetRenderWidth() / 2, h = GetRenderHeight() / 2;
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
  SetShaderValue(s->gpu.sh_blur, s->gpu.blur_radius_loc, &s->light.blur_radius, SHADER_UNIFORM_INT);
  blur_pass(s, s->gpu.half, s->gpu.half_tmp, 1.0f, 0.0f);
  blur_pass(s, s->gpu.half_tmp, s->gpu.half, 0.0f, 1.0f);
}

// Ground, buildings and pads with the lit shader in the given mode.
void draw_world(Scene *s, Camera3D cam, int mode) {
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_mode_loc, &mode, SHADER_UNIFORM_INT);
  int is_ground = 1;
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_ground_loc, &is_ground, SHADER_UNIFORM_INT);
  DrawModel(s->gpu.ground, (Vector3){ cam.position.x, 0, cam.position.z }, 1.0f, WHITE);
  is_ground = 0;
  SetShaderValue(s->gpu.sh_lit, s->gpu.lit_ground_loc, &is_ground, SHADER_UNIFORM_INT);
  BeginShaderMode(s->gpu.sh_lit);
  for (int i = 0; i < s->buildings.count; i++) draw_building(&s->buildings.items[i]);
  draw_pads(&s->pads);
  EndShaderMode();
}

void init_shaders(Scene *s) {
  // Fragment-only pass; lit.vs supplies the position, its outputs are unused here.
  s->gpu.sh_blur = LoadShaderFromMemory(lit_vs, blur_fs);
  s->gpu.blur_dir_loc = GetShaderLocation(s->gpu.sh_blur, "u_dir");
  s->gpu.blur_radius_loc = GetShaderLocation(s->gpu.sh_blur, "u_radius");
  mk(sky_fs, &s->gpu.sh_sky);
  mk(lit_fs, &s->gpu.sh_lit);
  s->gpu.view_loc_sky = GetShaderLocation(s->gpu.sh_sky, "viewPos");
  s->gpu.lit_view_loc = GetShaderLocation(s->gpu.sh_lit, "viewPos");
  s->gpu.lit_ground_loc = GetShaderLocation(s->gpu.sh_lit, "u_ground");
  s->gpu.lit_bounce_loc = GetShaderLocation(s->gpu.sh_lit, "u_bounce");
  s->gpu.lit_mode_loc = GetShaderLocation(s->gpu.sh_lit, "u_mode");
  s->gpu.lit_full_loc = GetShaderLocation(s->gpu.sh_lit, "u_full");
  int unit = HALF_UNIT;
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_half"), &unit, SHADER_UNIFORM_SAMPLER2D);
  // WebGL2 can sample half floats but only renders into them with this extension.
  enable_float_targets();

  // Boxes for the shadow and bounce trace, uploaded once: they never move after InitGame.
  float bmin[MAX_BUILDINGS * 3], bmax[MAX_BUILDINGS * 3], balb[MAX_BUILDINGS * 3];
  for (int i = 0; i < s->buildings.count; i++) {
    const Building *b = &s->buildings.items[i];
    Vector3 lo = Vector3Subtract(b->center, Vector3Scale(b->size, 0.5f));
    Vector3 hi = Vector3Add(b->center, Vector3Scale(b->size, 0.5f));
    bmin[i * 3 + 0] = lo.x; bmin[i * 3 + 1] = lo.y; bmin[i * 3 + 2] = lo.z;
    bmax[i * 3 + 0] = hi.x; bmax[i * 3 + 1] = hi.y; bmax[i * 3 + 2] = hi.z;
    balb[i * 3 + 0] = b->color.r / 255.0f;
    balb[i * 3 + 1] = b->color.g / 255.0f;
    balb[i * 3 + 2] = b->color.b / 255.0f;
  }
  int nb = s->buildings.count;
  SetShaderValueV(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_bmin"), bmin, SHADER_UNIFORM_VEC3, nb);
  SetShaderValueV(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_bmax"), bmax, SHADER_UNIFORM_VEC3, nb);
  SetShaderValueV(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_balb"), balb, SHADER_UNIFORM_VEC3, nb);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_nb"), &nb, SHADER_UNIFORM_INT);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_sun"), &s->light.sun.x, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_sky_gain"), &s->light.sky_gain, SHADER_UNIFORM_FLOAT);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_exposure"), &s->light.exposure, SHADER_UNIFORM_FLOAT);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_nrays"), &s->light.bounce_rays, SHADER_UNIFORM_INT);
  SetShaderValue(s->gpu.sh_lit, GetShaderLocation(s->gpu.sh_lit, "u_bounce"), &s->light.bounce, SHADER_UNIFORM_INT);
}
