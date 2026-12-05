// draw.c
// shaders, building/pad/HUD rendering, and the frame loop.
#include "game.h"

static const char *VS =
  "#version 100\n"
  "attribute vec3 vertexPosition;\n"
  "uniform mat4 mvp; uniform mat4 matModel;\n"
  "varying vec3 wp; varying vec3 lp;\n"
  "void main(){ lp=vertexPosition; wp=vec3(matModel*vec4(vertexPosition,1.0)); gl_Position=mvp*vec4(vertexPosition,1.0); }\n";

static const char *COMMON =
  "#version 100\n"
  "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
  "varying vec3 wp; varying vec3 lp;\n"
  "uniform vec3 viewPos;\n"
  "const vec3 SUN = vec3(0.55,0.16,-0.82);\n"   // fixed, low and warm
  "vec3 skyCol(vec3 d){\n"
  "  float h=clamp(d.y,0.0,1.0);\n"
  "  vec3 hor=vec3(0.84,0.89,0.92), zen=vec3(0.16,0.40,0.78);\n"
  "  vec3 c=mix(hor,zen,pow(h,0.5));\n"
  "  float s=max(dot(normalize(d),normalize(SUN)),0.0);\n"
  "  c+=vec3(1.0,0.72,0.40)*(pow(s,6.0)*0.12+pow(s,48.0)*0.14)+vec3(1.0,0.95,0.85)*smoothstep(0.9993,0.9997,s)*0.9;\n"
  "  return c; }\n";

static const char *FS_SKY =
  "void main(){ gl_FragColor=vec4(skyCol(normalize(lp)),1.0); }\n";

static const char *FS_GROUND =
  "float hash(vec2 p){ p=fract(p*vec2(0.1031,0.1030)); p+=dot(p,p.yx+33.33); return fract((p.x+p.y)*p.x); }\n"
  "float vnoise(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.0-2.0*f);\n"
  "  return mix(mix(hash(i),hash(i+vec2(1,0)),f.x), mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x), f.y); }\n"
  "void main(){\n"
  "  vec2 p=wp.xz; float d=length(wp-viewPos);\n"
  "  float lod=1.0-smoothstep(6.0,70.0,d);\n"
  "  float broad=vnoise(p*0.035)*0.6+vnoise(p*0.11+7.0)*0.4;\n"           // big drifting patches
  "  float mid=vnoise(p*0.7);\n"
  "  float blade=vnoise(vec2(p.x*9.0,p.y*2.2))*0.6+vnoise(vec2(p.x*23.0,p.y*5.0))*0.4;\n"  // fine streaks
  "  vec3 straw=vec3(0.78,0.66,0.34), gold=vec3(0.66,0.52,0.22), green=vec3(0.40,0.50,0.20), dark=vec3(0.30,0.34,0.14);\n"
  "  vec3 c=mix(green,straw,smoothstep(0.25,0.75,broad));\n"
  "  c=mix(c,gold,smoothstep(0.55,0.9,vnoise(p*0.3+3.0))*0.5);\n"
  "  c=mix(c,c*0.78+dark*0.22,(mid-0.5)*0.9*lod);\n"
  "  c*=1.0+(blade-0.5)*0.55*lod;\n"
  "  vec3 sunTint=vec3(1.0,0.94,0.82); c*=sunTint*0.96;\n"
  "  float fog=0.82*(1.0-exp(-d*0.0085));\n"
  "  vec3 hz=skyCol(normalize(vec3(wp.x-viewPos.x,0.0,wp.z-viewPos.z)));\n"
  "  gl_FragColor=vec4(mix(c,hz,fog),1.0); }\n";

static void quad_tri(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color col, float k) {
  rlColor4ub((unsigned char)(col.r * k), (unsigned char)(col.g * k), (unsigned char)(col.b * k), 255);
  rlVertex3f(a.x, a.y, a.z); rlVertex3f(b.x, b.y, b.z); rlVertex3f(c.x, c.y, c.z);
  rlVertex3f(d.x, d.y, d.z); rlVertex3f(c.x, c.y, c.z); rlVertex3f(b.x, b.y, b.z);
}

void draw_building(const Building *b) {
  float x0 = b->center.x - b->size.x * 0.5f, x1 = b->center.x + b->size.x * 0.5f;
  float y0 = b->center.y - b->size.y * 0.5f, y1 = b->center.y + b->size.y * 0.5f;
  float z0 = b->center.z - b->size.z * 0.5f, z1 = b->center.z + b->size.z * 0.5f;
  Color c = b->color;
  rlBegin(RL_TRIANGLES);
    quad_tri((Vector3){x0,y0,z1}, (Vector3){x1,y0,z1}, (Vector3){x0,y1,z1}, (Vector3){x1,y1,z1}, c, 0.72f); // +z
    quad_tri((Vector3){x0,y0,z0}, (Vector3){x0,y1,z0}, (Vector3){x1,y0,z0}, (Vector3){x1,y1,z0}, c, 0.88f); // -z
    quad_tri((Vector3){x0,y1,z0}, (Vector3){x0,y1,z1}, (Vector3){x1,y1,z0}, (Vector3){x1,y1,z1}, c, 1.00f); // top
    quad_tri((Vector3){x1,y0,z0}, (Vector3){x1,y1,z0}, (Vector3){x1,y0,z1}, (Vector3){x1,y1,z1}, c, 0.96f); // +x
    quad_tri((Vector3){x0,y0,z0}, (Vector3){x0,y0,z1}, (Vector3){x0,y1,z0}, (Vector3){x0,y1,z1}, c, 0.60f); // -x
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

// Crosshair and stamina bars. Blue while the dash-jump window is open; red after a missed dash-jump.
void draw_hud(const Scene *s) {
  int w = s->input.width, h = s->input.height;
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

static void mk(const char *fsBody, Shader *out) {
  char buf[4096]; int n = 0;
  for (const char *p = COMMON; *p; p++) buf[n++] = *p;
  for (const char *p = fsBody; *p; p++) buf[n++] = *p;
  buf[n] = 0;
  *out = LoadShaderFromMemory(VS, buf);
  (*out).locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(*out, "matModel");
}

void init_shaders(Scene *s) {
  mk(FS_SKY, &s->gpu.sh_sky);
  mk(FS_GROUND, &s->gpu.sh_ground);
  s->gpu.view_loc_ground = GetShaderLocation(s->gpu.sh_ground, "viewPos");
  s->gpu.view_loc_sky = GetShaderLocation(s->gpu.sh_sky, "viewPos");
}
