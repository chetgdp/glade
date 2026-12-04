// raylib 3D test: procedural skybox and ground, drawn by raylib (WebGL1 via rlgl).
// First-person, camera-only Deadlock movement on Deadlock's default keys, pointer-lock look.
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <emscripten/emscripten.h>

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

// Action bits, sampled from raylib keys. BIND_* avoids raylib's KEY_* scancodes.
// Deadlock default keyboard bindings, not adapted (deadlock.wiki/Movement, keymap.io, Deadlock Bible).
enum KEYBINDS {
    BIND_FORWARD   = 1u << 0,  // W
    BIND_BACK      = 1u << 1,  // S
    BIND_LEFT      = 1u << 2,  // A
    BIND_RIGHT     = 1u << 3,  // D
    BIND_JUMP      = 1u << 4,  // Space: jump, air jump, wall jump, hold = mantle
    BIND_DASH      = 1u << 5,  // Left Shift: dash; Shift then Space in the window = dash-jump
    BIND_CROUCH    = 1u << 6   // Left Ctrl: crouch, hold = slide, double tap in air = down dash
};

typedef struct Player {
    Vector3 feet;           // bottom of the body; starts at (0, 0, 0)
    float eye_h;            // eye above feet; 1.7 standing, so the eye starts at (0, 1.7, 0)
    float yaw;              // radians, +right
    float pitch;            // radians, +up, starts at 0.10
    Vector3 vel;            // m/s
    Vector3 prev_eye;       // eye at the previous tick, for render interpolation
} Player;

typedef struct FrameInput {
    float mouse_dx;         // counts, copied from window.__lookX and cleared there
    float mouse_dy;         // counts, copied from window.__lookY and cleared there
    enum KEYBINDS keys;     // held
    enum KEYBINDS pressed;  // went down since the last movement tick (kept until a tick consumes it)
    enum KEYBINDS released; // went up since the last movement tick
    int pointer_locked;
    float dt;               // seconds, clamped to 0.1
    int width, height;
} FrameInput;

typedef struct SourceMouse {
    float m_filter;         // 0
    int   customaccel;      // 0
    float sensitivity;      // 1.0, about 26 cm/360 at 1600 DPI
    float m_yaw;            // 0.022 deg/count
    float m_pitch;          // 0.022 deg/count
    float cl_pitchdown;     // 89
    float cl_pitchup;       // 89
    float prev_x;           // only used when m_filter is on
    float prev_y;
} SourceMouse;

typedef struct View {
    float default_fov;      // 90 horizontal at 4:3
    float fov_h_deg;
    float fov_v_deg;        // raylib's fovy
    float aspect;
} View;

#define HU 0.0254f          // 1 hammer unit ~ 1 inch ~ 0.0254 m (deadlock.wiki/Movement)

// Movement parameters. Tags:
//   [doc]     documented Deadlock value, source named
//   [derived] computed from documented values
//   [chosen]  no Deadlock number found; picked for this demo
//   [Source1] Source SDK 2013 gamemovement default; Deadlock's own value is not public
// Hero-dependent stats are Seven (hero_gigawatt), dash bucket 2. Not blended with other heroes.
typedef struct MoveParams {
    float tick_dt;               // [derived] 1/64 s: wiki 28 ticks = 0.44 s, 9 ticks = 0.14 s
    // walk / air
    float move_speed;            // [doc] 6.7 m/s, Seven (deadlock.wiki/Seven)
    float sprint_speed;          // [doc] 1.8 m/s, Seven. <= 2.5 so added at once (wiki Move Speed); no combat here, so always on
    float crouch_speed;          // [doc] 4.8 m/s, all heroes but Grey Talon/Warden (wiki Move Speed)
    float sv_friction;           // [Source1] 4
    float sv_stopspeed;          // [Source1] 100 u
    float sv_accelerate;         // [Source1] 10
    float sv_airaccelerate;      // [Source1] 10; wiki: Deadlock air strafing is weaker, cvar values unknown
    float air_speed_cap;         // [Source1] 30 u (GetAirSpeedCap)
    float air_drag;              // [doc] 0.2; form v *= 1 - k*dt on horizontal speed is [chosen]
    // jump
    float jump_speed;            // [doc] 295 u/s peak (deadlock.wiki Jumping)
    float jump_height;           // [doc] 45 u max height
    float gravity;               // [derived] jump_speed^2 / (2 * jump_height) = 24.56 m/s^2; not a Valve constant
    // stamina
    float stamina_max;           // [doc] 3 bars, Seven
    float stamina_cooldown;      // [doc] 4.5 s per bar, Seven
    // dash
    float ground_dash_time;      // [doc] 0.68 s, bucket 2 (wiki Dashing, hero_gigawatt)
    float air_dash_time;         // [doc] 0.47 s, bucket 2
    float ground_dash_speed;     // [derived] 10 m / 0.68 s = 14.71 m/s = 579 u/s, equal to the doc bucket-2 peak
    float air_dash_speed;        // [derived] 8 m / 0.47 s = 17.02 m/s (doc air dash distance 8 m, wiki Stamina)
    float air_dash_cap;          // [doc] ~700 u/s directional cap (wiki Strafe Dashing)
    // dash-jump
    float dash_jump_open;        // [doc] 0.30 s after dash start (Valve Minor Update 06-30-2026)
    float dash_jump_close;       // [doc] 0.55 s (window 0.25 s)
    float dash_jump_hspeed;      // [doc] 813 u/s, prior momentum discarded (wiki Dash Jumping)
    float dash_jump_vspeed;      // [doc] 425 (Valve 06-30-2026; units not named, read as u/s)
    float dash_jump_air_control; // [doc] +30% air control (Valve 03-06-2026)
    float dash_jump_air_control_time; // [doc] 0.25 s
    // slide
    float slide_min_speed;       // [doc] 350 u/s = 8.9 m/s on flat ground (wiki Sliding)
    float slide_friction;        // [doc] 0.1875 (wiki Sliding); used as a multiplier on sv_friction [chosen form]
    float slide_late_friction_dash;     // [doc] ~3.1875 late penalty from grounded dash (wiki Sliding, Altimor)
    float slide_late_friction_dashjump; // [doc] ~0.6875 late penalty after a dash jump
    float slide_delay_dash;      // [doc] 1.00 s before the late penalty, from grounded dash
    float slide_delay_land;      // [doc] 0.75 s from landing
    float slide_delay_mantle;    // [doc] 0.75 s from mantling
    float slide_delay_walk;      // [doc] 0.60 s from walk/run
    float stand_eye_h;           // 1.7 m, the spawn eye height
    float crouch_eye_h;          // [chosen] 1.1 m
    float eye_h_rate;            // [chosen] 6 m/s crouch transition
    // down dash
    int   down_dash_ticks;       // [doc] second tap within 28 ticks = 0.44 s (wiki Dashing)
    float down_dash_cost;        // [doc] 0.5 stamina, once per jump
    float down_dash_speed;       // [chosen] = air_dash_speed
    // wall jump (velocity is set, not bounced: no restitution)
    float wall_reach;            // [chosen] 0.3 m gap from the body to a wall
    float wall_jump_cost;        // [doc] 0 for the first per airtime, 0.5 after (wiki Wall Jumping)
    float wall_fatigue_time;     // [doc] 1.25 s
    float wall_fatigue_min;      // [chosen] vertical scale at full fatigue
    float wall_up_toward, wall_push_toward;   // [chosen] input toward wall: high vertical, low horizontal (shape doc)
    float wall_up_neutral, wall_push_neutral; // [chosen]
    float wall_up_away, wall_push_away;       // [chosen] input away: high horizontal, low vertical (shape doc)
    // mantle
    float mantle_max_h;          // [doc] 160 u ledge height (wiki Mantling, EMantle128 bucket)
    float mantle_reach;          // [chosen] 0.6 m from the body to the ledge
    float mantle_glide_speed;    // [doc] ~550 u/s out of a Mantle Glide (wiki Mantle Glide)
} MoveParams;

enum MoveMode { MODE_WALK, MODE_MANTLE };
enum SlideFrom { SLIDE_FROM_WALK, SLIDE_FROM_LAND, SLIDE_FROM_DASH, SLIDE_FROM_MANTLE };

typedef struct MoveState {
    enum MoveMode mode;
    int grounded;
    int crouching;
    int sliding;
    int crouch_stored;      // Ctrl held before going airborne or dashing: no slide until released (wiki Crouch Storage)
    float stamina;          // bars
    int tick;               // 64 Hz movement tick counter
    float accum;            // frame time not yet simulated
} MoveState;

typedef struct Dash {
    int active;
    int ground;             // 1 ground dash, 0 air dash
    int jump_locked;        // Space outside the window locks the dash-jump out for this dash
    float miss_feedback_t;  // seconds left of the missed dash-jump color on the stamina bars
    float t;
    Vector3 dir;
    float along_before;     // air dash: speed along dir before the dash
} Dash;

typedef struct Air {
    int jumps, dashes, down_dashes, wall_jumps;   // used this airtime
    float wall_fatigue;     // seconds left
    int last_crouch_tick;   // first tap of a down dash
    int from_dash_jump;     // this airtime started with a dash jump
    float air_control_t;    // seconds left of dash-jump air control
} Air;

typedef struct Slide {
    float t;
    float delay;            // seconds before the late friction penalty
    float late_friction;
} Slide;

typedef struct Mantle {
    Vector3 start, target, dir;
    float t, duration;
} Mantle;

typedef struct Gpu {
    Model sky;              // cube, 900
    Model ground;           // plane, 1400 x 1400, 1 x 1 subdivisions
    Shader sh_sky;
    Shader sh_ground;
    int view_loc_sky;
    int view_loc_ground;
} Gpu;

// Axis-aligned box standing on the ground: center.y == size.y / 2.
// The center is also the draw position.
typedef struct Building {
    Vector3 center;
    Vector3 size;           // full width (x), height (y), depth (z)
    Color color;
} Building;

#define MAX_BUILDINGS 16

typedef struct Buildings {
    Building items[MAX_BUILDINGS];
    int count;
    float player_radius;    // sphere around the eye; keeps the 0.1 near plane out of walls
} Buildings;

// Test jump pad, flat on the ground, not solid. Deadlock documents no launch speed, so the
// launch velocity is [chosen]: solved at startup so the arc peaks at `apex` and lands on `target`.
typedef struct JumpPad {
    Vector3 center;         // y = 0
    float radius;
    Vector3 target;         // landing point, feet height (a roof top)
    float apex;             // peak feet height
    Vector3 launch;         // m/s, filled by init_movement
} JumpPad;

typedef struct JumpPads {
    JumpPad items[4];
    int count;
    int lock;               // launched; cleared once the feet leave every pad
} JumpPads;

typedef struct Scene {
    Player player;
    FrameInput input;
    SourceMouse mouse;
    View view;
    MoveParams params;
    MoveState move;
    Dash dash;
    Air air;
    Slide slide;
    Mantle mantle;
    Buildings buildings;
    JumpPads pads;
    Gpu gpu;
    int frames;
} Scene;

static Scene scene = {
    .player = { .feet = { 0.0f, 0.0f, 0.0f }, .eye_h = 1.7f, .yaw = 0.0f, .pitch = 0.10f },
    .mouse = {
        .m_filter = 0.0f,
        .customaccel = 0,
        .sensitivity = 1.0f,
        .m_yaw = 0.022f,
        .m_pitch = 0.022f,
        .cl_pitchdown = 89.0f,
        .cl_pitchup = 89.0f,
    },
    .view = { .default_fov = 90.0f, .aspect = 1.0f },
    .params = {
        .tick_dt = 1.0f / 64.0f,
        .move_speed = 6.7f, .sprint_speed = 1.8f, .crouch_speed = 4.8f,
        .sv_friction = 4.0f, .sv_stopspeed = 100.0f * HU, .sv_accelerate = 10.0f, .sv_airaccelerate = 10.0f,
        .air_speed_cap = 30.0f * HU, .air_drag = 0.2f,
        .jump_speed = 295.0f * HU, .jump_height = 45.0f * HU, .gravity = 0.0f,   // gravity set in init_movement
        .stamina_max = 3.0f, .stamina_cooldown = 4.5f,
        .ground_dash_time = 0.68f, .air_dash_time = 0.47f,
        .ground_dash_speed = 10.0f / 0.68f, .air_dash_speed = 8.0f / 0.47f, .air_dash_cap = 700.0f * HU,
        .dash_jump_open = 0.30f, .dash_jump_close = 0.55f,
        .dash_jump_hspeed = 813.0f * HU, .dash_jump_vspeed = 425.0f * HU,
        .dash_jump_air_control = 1.3f, .dash_jump_air_control_time = 0.25f,
        .slide_min_speed = 350.0f * HU, .slide_friction = 0.1875f,
        .slide_late_friction_dash = 3.1875f, .slide_late_friction_dashjump = 0.6875f,
        .slide_delay_dash = 1.0f, .slide_delay_land = 0.75f, .slide_delay_mantle = 0.75f, .slide_delay_walk = 0.6f,
        .stand_eye_h = 1.7f, .crouch_eye_h = 1.1f, .eye_h_rate = 6.0f,
        .down_dash_ticks = 28, .down_dash_cost = 0.5f, .down_dash_speed = 8.0f / 0.47f,
        .wall_reach = 0.3f, .wall_jump_cost = 0.5f, .wall_fatigue_time = 1.25f, .wall_fatigue_min = 0.5f,
        .wall_up_toward = 295.0f * HU, .wall_push_toward = 1.5f,
        .wall_up_neutral = 6.0f, .wall_push_neutral = 4.5f,
        .wall_up_away = 4.0f, .wall_push_away = 7.0f,
        .mantle_max_h = 160.0f * HU, .mantle_reach = 0.6f, .mantle_glide_speed = 550.0f * HU,
    },
    .move = { .mode = MODE_WALK, .grounded = 1, .stamina = 3.0f },
    .air = { .last_crouch_tick = -100000 },
    // A small farmstead ahead in -Z (spawn looks down -Z at yaw 0).
    .buildings = {
        .player_radius = 0.4f,
        .count = 5,
        .items = {
            { { -4.0f, 3.5f, -34.0f }, { 10.0f,  7.0f, 16.0f }, { 150,  40,  30, 255 } },  // red barn
            { { 10.0f, 2.5f, -30.0f }, {  8.0f,  5.0f,  7.0f }, { 222, 214, 190, 255 } },  // pale farmhouse
            { { -15.0f, 1.75f, -24.0f }, { 5.0f, 3.5f,  5.0f }, { 128, 106,  80, 255 } },  // weathered wood shed
            { {  7.0f, 5.0f, -44.0f }, {  4.0f, 10.0f,  4.0f }, { 188, 186, 176, 255 } },  // pale silo block
            { {  4.0f, 2.0f, -17.0f }, {  4.0f,  4.0f,  4.0f }, { 112,  92,  68, 255 } },  // weathered wood hut
        },
    },
    .pads = {
        .count = 2,
        .items = {
            { { -4.0f, 0.0f, -10.0f }, 1.2f, { -4.0f, 7.0f, -34.0f }, 11.0f },   // onto the barn roof
            { { 11.0f, 0.0f, -38.0f }, 1.2f, {  7.0f, 10.0f, -44.0f }, 14.0f },  // onto the silo top
        },
    },
};

static int ptr_locked(void) {
  return EM_ASM_INT({ return (document.pointerLockElement === Module.canvas) ? 1 : 0; });
}

static Vector3 eye_of(const Player *p) { return (Vector3){ p->feet.x, p->feet.y + p->eye_h, p->feet.z }; }

EMSCRIPTEN_KEEPALIVE int rl_frames(void) { return scene.frames; }
EMSCRIPTEN_KEEPALIVE int rl_locked(void) { return ptr_locked(); }
EMSCRIPTEN_KEEPALIVE float rl_pitch(void) { return scene.player.pitch; }
EMSCRIPTEN_KEEPALIVE float rl_yaw(void) { return scene.player.yaw; }
EMSCRIPTEN_KEEPALIVE float rl_x(void) { return scene.player.feet.x; }
EMSCRIPTEN_KEEPALIVE float rl_y(void) { return scene.player.feet.y + scene.player.eye_h; }   // eye
EMSCRIPTEN_KEEPALIVE float rl_z(void) { return scene.player.feet.z; }
EMSCRIPTEN_KEEPALIVE float rl_fovx(void) { return scene.view.fov_h_deg; }
EMSCRIPTEN_KEEPALIVE float rl_fovy(void) { return scene.view.fov_v_deg; }
EMSCRIPTEN_KEEPALIVE float rl_aspect(void) { return scene.view.aspect; }
EMSCRIPTEN_KEEPALIVE float rl_feet_y(void) { return scene.player.feet.y; }
EMSCRIPTEN_KEEPALIVE float rl_hspeed(void) { Vector3 v = scene.player.vel; return sqrtf(v.x * v.x + v.z * v.z); }
EMSCRIPTEN_KEEPALIVE float rl_vy(void) { return scene.player.vel.y; }
EMSCRIPTEN_KEEPALIVE float rl_stamina(void) { return scene.move.stamina; }
// bit 0 grounded, 1 crouching, 2 sliding, 3 dashing, 4 ground dash; bits 8+ mode
EMSCRIPTEN_KEEPALIVE int rl_state(void) {
  const MoveState *m = &scene.move;
  return m->grounded | (m->crouching << 1) | (m->sliding << 2) | (scene.dash.active << 3) |
         (scene.dash.ground << 4) | ((int)m->mode << 8);
}

static Vector3 look_dir(float yaw, float pitch) {
  float cp = cosf(pitch);
  return (Vector3){ cp * sinf(yaw), sinf(pitch), -cp * cosf(yaw) };
}

// CInput::GetMouseDelta — src/game/client/in_mouse.cpp
static void Source_GetMouseDelta(SourceMouse *m, float inmousex, float inmousey, float *pOutMouseX, float *pOutMouseY) {
  if (m->m_filter) {
    *pOutMouseX = (inmousex + m->prev_x) * 0.5f;
    *pOutMouseY = (inmousey + m->prev_y) * 0.5f;
  } else {
    *pOutMouseX = inmousex;
    *pOutMouseY = inmousey;
  }
  m->prev_x = inmousex;
  m->prev_y = inmousey;
}

// CInput::ScaleMouse — src/game/client/in_mouse.cpp (m_customaccel 0 path)
static void Source_ScaleMouse(SourceMouse *m, float *x, float *y) {
  float mouse_sensitivity = m->sensitivity;
  if (m->customaccel == 1 || m->customaccel == 2) {
    float mx = *x, my = *y;
    float raw_mouse_movement_distance = sqrtf(mx * mx + my * my);
    float accelerated_sensitivity = (float)pow(raw_mouse_movement_distance, 1.0f) * 0.04f + mouse_sensitivity;
    *x *= accelerated_sensitivity;
    *y *= accelerated_sensitivity;
    if (m->customaccel == 2) {
      *x *= m->m_yaw;
      *y *= m->m_pitch;
    }
  } else if (m->customaccel == 3) {
    float mx = *x, my = *y;
    float raw_mouse_movement_distance_squared = mx * mx + my * my;
    float fExp = 0.0f;
    float accelerated_sensitivity = powf(raw_mouse_movement_distance_squared, fExp) * mouse_sensitivity;
    *x *= accelerated_sensitivity;
    *y *= accelerated_sensitivity;
  } else {
    *x *= mouse_sensitivity;
    *y *= mouse_sensitivity;
  }
}

// CInput::ApplyMouse first-person path — src/game/client/in_mouse.cpp
// Source stores +yaw as left and +pitch as down. Our camera stores +yaw as right
// and +pitch as up, so the on-screen direction stays mouse-right = look right,
// mouse-up = look up. Magnitude is copied; stored-angle signs are mapped.
static void Source_ApplyMouse(SourceMouse *m, float *yaw_deg, float *pitch_deg, float mouse_x, float mouse_y) {
  *yaw_deg   += m->m_yaw   * mouse_x;  // Source: viewangles[YAW]   -= m_yaw   * mouse_x
  *pitch_deg -= m->m_pitch * mouse_y;  // Source: viewangles[PITCH] += m_pitch * mouse_y
  if (*pitch_deg >  m->cl_pitchdown) *pitch_deg =  m->cl_pitchdown;
  if (*pitch_deg < -m->cl_pitchup)   *pitch_deg = -m->cl_pitchup;
}

// ScaleFOVByWidthRatio — src/game/client/view.cpp
static float ScaleFOVByWidthRatio(float fovDegrees, float ratio) {
  float halfAngleRadians = fovDegrees * (0.5f * PI / 180.0f);
  float t = tanf(halfAngleRadians);
  t *= ratio;
  float retDegrees = (180.0f / PI) * atanf(t);
  return retDegrees * 2.0f;
}

static void update_fov(Scene *s) {
  int w = s->input.width, h = s->input.height;
  if (h < 1) h = 1;
  s->view.aspect = (float)w / (float)h;
  // view.cpp: viewSetup.fov = ScaleFOVByWidthRatio(fov, (width/height) / (4/3))
  s->view.fov_h_deg = ScaleFOVByWidthRatio(s->view.default_fov, s->view.aspect / (4.0f / 3.0f));
  float hfov_rad = s->view.fov_h_deg * (PI / 180.0f);
  float vfov_rad = 2.0f * atanf(tanf(hfov_rad * 0.5f) / s->view.aspect);
  s->view.fov_v_deg = vfov_rad * (180.0f / PI);
}

static void sample_input(Scene *s) {
  float dt = GetFrameTime();
  if (dt > 0.1f) dt = 0.1f;
  s->input.dt = dt;
  s->input.width = GetScreenWidth();
  s->input.height = GetScreenHeight();
  s->input.pointer_locked = ptr_locked();
  s->input.mouse_dx = (float)EM_ASM_DOUBLE({ var x = window["__lookX"]||0; window["__lookX"]=0; return x; });
  s->input.mouse_dy = (float)EM_ASM_DOUBLE({ var y = window["__lookY"]||0; window["__lookY"]=0; return y; });
  static const struct { int key; enum KEYBINDS bind; } map[] = {
    { KEY_W, BIND_FORWARD }, { KEY_S, BIND_BACK }, { KEY_A, BIND_LEFT }, { KEY_D, BIND_RIGHT },
    { KEY_SPACE, BIND_JUMP }, { KEY_LEFT_SHIFT, BIND_DASH }, { KEY_LEFT_CONTROL, BIND_CROUCH },
  };
  enum KEYBINDS keys = 0;
  for (int i = 0; i < (int)(sizeof map / sizeof map[0]); i++) {
    if (IsKeyDown(map[i].key)) keys |= map[i].bind;
    if (IsKeyPressed(map[i].key)) s->input.pressed |= map[i].bind;    // cleared by the first movement tick
    if (IsKeyReleased(map[i].key)) s->input.released |= map[i].bind;
  }
  s->input.keys = keys;
}

// ---- Collision: vertical capsule vs axis-aligned boxes, ground plane y = 0 ----
// Capsule axis runs from feet + r to the eye, radius r = 0.4. The top sphere keeps the
// 0.1 near plane out of walls; the bottom sphere rests on the ground or a roof, so the
// standing eye is eye_h = 1.7 above that surface.

// Gap between the capsule surface and box b (negative = overlap). *n points from the box to the capsule.
static float capsule_box(Vector3 feet, float eye_h, float r, const Building *b, Vector3 *n) {
  Vector3 lo = { b->center.x - b->size.x * 0.5f, b->center.y - b->size.y * 0.5f, b->center.z - b->size.z * 0.5f };
  Vector3 hi = { b->center.x + b->size.x * 0.5f, b->center.y + b->size.y * 0.5f, b->center.z + b->size.z * 0.5f };
  float y0 = feet.y + r, y1 = feet.y + eye_h;
  if (y1 < y0) y1 = y0;
  float cx = Clamp(feet.x, lo.x, hi.x), cz = Clamp(feet.z, lo.z, hi.z);
  float sy = 0.0f, by = 0.0f;                        // closest heights on the axis and the box
  if (y1 < lo.y) { sy = y1; by = lo.y; } else if (y0 > hi.y) { sy = y0; by = hi.y; }
  Vector3 d = { feet.x - cx, sy - by, feet.z - cz };
  float dist = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
  if (dist > 1e-6f) { *n = (Vector3){ d.x / dist, d.y / dist, d.z / dist }; return dist - r; }
  // Axis inside the box: leave by the shallowest way out.
  float ex[6] = { feet.x - lo.x, hi.x - feet.x, hi.y - y0, y1 - lo.y, feet.z - lo.z, hi.z - feet.z };
  static const Vector3 ns[6] = { {-1,0,0}, {1,0,0}, {0,1,0}, {0,-1,0}, {0,0,-1}, {0,0,1} };
  int m = 0; for (int i = 1; i < 6; i++) if (ex[i] < ex[m]) m = i;
  *n = ns[m];
  return -(ex[m] + r);
}

// Push the body out of every box and the ground. Removes the velocity component into each
// contact (so walls slide). *ground is set when a contact faces up (n.y > 0.7).
static void resolve_body(Vector3 *feet, float eye_h, const Buildings *bs, Vector3 *vel, int *ground) {
  for (int pass = 0; pass < 4; pass++) {           // corners / two walls at once
    int hit = 0;
    for (int i = 0; i < bs->count; i++) {
      Vector3 n;
      float gap = capsule_box(*feet, eye_h, bs->player_radius, &bs->items[i], &n);
      if (gap >= 0.0f) continue;
      feet->x -= n.x * gap; feet->y -= n.y * gap; feet->z -= n.z * gap;
      if (vel) {
        float vn = vel->x * n.x + vel->y * n.y + vel->z * n.z;
        if (vn < 0.0f) { vel->x -= n.x * vn; vel->y -= n.y * vn; vel->z -= n.z * vn; }
      }
      if (n.y > 0.7f) *ground = 1;
      hit = 1;
    }
    if (!hit) break;
  }
  if (feet->y < 0.0f) {
    feet->y = 0.0f;
    if (vel && vel->y < 0.0f) vel->y = 0.0f;
    *ground = 1;
  }
}

static int body_free(const Scene *s, Vector3 feet, float eye_h) {
  for (int i = 0; i < s->buildings.count; i++) {
    Vector3 n;
    if (capsule_box(feet, eye_h, s->buildings.player_radius, &s->buildings.items[i], &n) < -1e-3f) return 0;
  }
  return feet.y >= -1e-3f;
}

// Move by delta in sub-steps no longer than half the radius, resolving after each.
// A step shorter than the radius cannot carry the body across a wall.
static int move_body(Scene *s, Vector3 delta) {
  Player *pl = &s->player;
  float len = sqrtf(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
  float max_step = s->buildings.player_radius * 0.5f;
  int n = (int)ceilf(len / max_step);
  if (n < 1) n = 1;
  Vector3 step = { delta.x / n, delta.y / n, delta.z / n };
  int ground = 0;
  for (int i = 0; i < n; i++) {
    pl->feet.x += step.x; pl->feet.y += step.y; pl->feet.z += step.z;
    resolve_body(&pl->feet, pl->eye_h, &s->buildings, &pl->vel, &ground);
  }
  return ground;
}

// Still standing? Probe 5 cm down; snap there if it lands on something facing up.
static int ground_probe(Scene *s) {
  Vector3 f = s->player.feet;
  f.y -= 0.05f;
  int ground = 0;
  resolve_body(&f, s->player.eye_h, &s->buildings, NULL, &ground);
  if (ground) s->player.feet = f;
  return ground;
}

// ---- Source 1 ground/air acceleration (gamemovement.cpp), horizontal only ----
static void source_friction(Vector3 *v, float friction, float stopspeed, float dt) {
  float speed = sqrtf(v->x * v->x + v->z * v->z);
  if (speed < 0.1f * HU) { v->x = v->z = 0.0f; return; }
  float control = speed < stopspeed ? stopspeed : speed;
  float newspeed = speed - control * friction * dt;
  if (newspeed < 0.0f) newspeed = 0.0f;
  newspeed /= speed;
  v->x *= newspeed; v->z *= newspeed;
}

static void source_accelerate(Vector3 *v, Vector3 wishdir, float wishspeed, float accel, float dt) {
  float add = wishspeed - (v->x * wishdir.x + v->z * wishdir.z);
  if (add <= 0.0f) return;
  float a = accel * dt * wishspeed;
  if (a > add) a = add;
  v->x += a * wishdir.x; v->z += a * wishdir.z;
}

static void source_air_accelerate(Vector3 *v, Vector3 wishdir, float wishspeed, float accel, float cap, float dt) {
  float wishspd = wishspeed > cap ? cap : wishspeed;
  float add = wishspd - (v->x * wishdir.x + v->z * wishdir.z);
  if (add <= 0.0f) return;
  float a = accel * wishspeed * dt;
  if (a > add) a = add;
  v->x += a * wishdir.x; v->z += a * wishdir.z;
}

static float hspeed(Vector3 v) { return sqrtf(v.x * v.x + v.z * v.z); }

static void clamp_hspeed(Vector3 *v, float max) {
  float sp = hspeed(*v);
  if (sp > max && sp > 0.0f) { v->x *= max / sp; v->z *= max / sp; }
}

// ---- Movement ----
static void refresh_air(Scene *s) {
  s->air.jumps = s->air.dashes = s->air.down_dashes = s->air.wall_jumps = 0;
}

static void on_land(Scene *s) {
  refresh_air(s);
  s->air.wall_fatigue = 0.0f;               // doc: fatigue resets on landing
  s->air.last_crouch_tick = -100000;
  s->air.air_control_t = 0.0f;
}

static void start_slide(Scene *s, enum SlideFrom from) {
  const MoveParams *p = &s->params;
  s->slide.t = 0.0f;
  switch (from) {
    case SLIDE_FROM_DASH:   s->slide.delay = p->slide_delay_dash; break;
    case SLIDE_FROM_LAND:   s->slide.delay = p->slide_delay_land; break;
    case SLIDE_FROM_MANTLE: s->slide.delay = p->slide_delay_mantle; break;
    default:                s->slide.delay = p->slide_delay_walk; break;
  }
  // Late penalty is documented only for grounded dash and dash jump; other sources use the dash value [chosen].
  s->slide.late_friction = (from == SLIDE_FROM_LAND && s->air.from_dash_jump)
                         ? p->slide_late_friction_dashjump : p->slide_late_friction_dash;
  s->move.sliding = 1;
  s->move.crouching = 0;
}

// Hold forward + Space near a ledge (wiki Mantling). Ledge must be at most 160 u above the feet.
static int mantle_try(Scene *s, Vector3 fwd) {
  const MoveParams *p = &s->params;
  Player *pl = &s->player;
  float r = s->buildings.player_radius;
  for (int i = 0; i < s->buildings.count; i++) {
    const Building *b = &s->buildings.items[i];
    Vector3 lo = { b->center.x - b->size.x * 0.5f, 0, b->center.z - b->size.z * 0.5f };
    Vector3 hi = { b->center.x + b->size.x * 0.5f, b->center.y + b->size.y * 0.5f, b->center.z + b->size.z * 0.5f };
    float h = hi.y - pl->feet.y;
    if (h <= 0.05f || h > p->mantle_max_h) continue;
    float cx = Clamp(pl->feet.x, lo.x, hi.x), cz = Clamp(pl->feet.z, lo.z, hi.z);
    float dx = cx - pl->feet.x, dz = cz - pl->feet.z, d = sqrtf(dx * dx + dz * dz);
    if (d < 1e-4f || d > r + p->mantle_reach) continue;
    if ((dx * fwd.x + dz * fwd.z) / d < 0.5f) continue;          // ledge must be in front
    Vector3 t = { cx + dx / d * (r + 0.1f), hi.y, cz + dz / d * (r + 0.1f) };
    t.x = Clamp(t.x, lo.x, hi.x); t.z = Clamp(t.z, lo.z, hi.z);
    if (!body_free(s, t, p->stand_eye_h)) continue;
    float hu = h / HU;   // wiki Mantling: climb time by ledge height bucket
    s->mantle.duration = hu <= 64.0f ? 0.2f : hu <= 96.0f ? 0.3f : hu <= 128.0f ? 0.4f : 0.5f;
    s->mantle.start = pl->feet;
    s->mantle.target = t;
    s->mantle.dir = (Vector3){ dx / d, 0.0f, dz / d };
    s->mantle.t = 0.0f;
    s->move.mode = MODE_MANTLE;
    s->move.sliding = s->move.crouching = 0;
    s->dash.active = 0;
    pl->vel = (Vector3){ 0, 0, 0 };
    return 1;
  }
  return 0;
}

// Air Space next to a wall. Velocity is set from the closest-point normal of the body
// (wiki Corner Boosting), so at a box edge the normal tilts up and the jump goes steeper.
static int wall_jump(Scene *s, Vector3 wish, int has_wish) {
  const MoveParams *p = &s->params;
  Player *pl = &s->player;
  float best = 1e9f; Vector3 n = { 0, 0, 0 };
  for (int i = 0; i < s->buildings.count; i++) {
    Vector3 ni;
    float gap = capsule_box(pl->feet, pl->eye_h, s->buildings.player_radius, &s->buildings.items[i], &ni);
    if (gap <= p->wall_reach && fabsf(ni.y) < 0.7f && gap < best) { best = gap; n = ni; }
  }
  if (best > p->wall_reach) return 0;
  if (s->air.wall_jumps >= 1) {
    if (s->move.stamina < p->wall_jump_cost) return 0;
    s->move.stamina -= p->wall_jump_cost;
  }
  float nl = sqrtf(n.x * n.x + n.z * n.z);
  Vector3 nh = { n.x / nl, 0.0f, n.z / nl };
  float wd = has_wish ? wish.x * nh.x + wish.z * nh.z : 0.0f;
  float up = p->wall_up_neutral, push = p->wall_push_neutral;
  if (wd < -0.3f)     { up = p->wall_up_toward; push = p->wall_push_toward; }
  else if (wd > 0.3f) { up = p->wall_up_away;   push = p->wall_push_away; }
  if (s->air.wall_fatigue > 0.0f)
    up *= 1.0f - (1.0f - p->wall_fatigue_min) * (s->air.wall_fatigue / p->wall_fatigue_time);
  Vector3 v = pl->vel;
  float vn = v.x * nh.x + v.z * nh.z;
  // Keep speed along the wall (edge boosts stack with it); replace the rest.
  pl->vel = (Vector3){ v.x - vn * nh.x + n.x * push, up + n.y * push, v.z - vn * nh.z + n.z * push };
  s->air.wall_jumps++;
  s->air.wall_fatigue = p->wall_fatigue_time;
  s->dash.active = 0;
  return 1;
}

static void mantle_tick(Scene *s, enum KEYBINDS down) {
  const MoveParams *p = &s->params;
  Player *pl = &s->player;
  Mantle *mt = &s->mantle;
  mt->t += p->tick_dt;
  float f = mt->t / mt->duration;
  if (f > 1.0f) f = 1.0f;
  const float rise = 0.7f;   // [chosen] path: straight up beside the wall, then over the edge
  if (f < rise) {
    pl->feet = (Vector3){ mt->start.x, mt->start.y + (mt->target.y - mt->start.y) * (f / rise), mt->start.z };
  } else {
    float g = (f - rise) / (1.0f - rise);
    pl->feet = (Vector3){ mt->start.x + (mt->target.x - mt->start.x) * g, mt->target.y,
                          mt->start.z + (mt->target.z - mt->start.z) * g };
  }
  pl->vel = (Vector3){ 0, 0, 0 };
  if (f < 1.0f) return;
  s->move.mode = MODE_WALK;
  s->move.grounded = 1;
  on_land(s);
  s->air.from_dash_jump = 0;
  if (down & BIND_CROUCH) {                                // Mantle Glide
    pl->vel = Vector3Scale(mt->dir, p->mantle_glide_speed);
    start_slide(s, SLIDE_FROM_MANTLE);
  }
}

static int pad_under(const Scene *s) {
  const Player *pl = &s->player;
  if (pl->feet.y > 0.1f) return -1;
  for (int i = 0; i < s->pads.count; i++) {
    const JumpPad *jp = &s->pads.items[i];
    float dx = pl->feet.x - jp->center.x, dz = pl->feet.z - jp->center.z;
    if (dx * dx + dz * dz <= jp->radius * jp->radius) return i;
  }
  return -1;
}

static void walk_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed, Vector3 wish, int has_wish, Vector3 fwd) {
  const MoveParams *p = &s->params;
  MoveState *m = &s->move;
  Player *pl = &s->player;
  float dt = p->tick_dt;
  int jump_press = (pressed & BIND_JUMP) != 0;
  int crouch_down = (down & BIND_CROUCH) != 0;
  int jumped = 0;

  // Hold forward + Space at a ledge: mantle. Holding Space buffers it (wiki Mantling, Fast Climb).
  if ((down & BIND_JUMP) && (down & BIND_FORWARD) && !(s->dash.active && s->dash.ground) && mantle_try(s, fwd)) return;

  // Dash: 1 stamina. Ground dash sets velocity; air dash is an impulse, once per airtime.
  if ((pressed & BIND_DASH) && !s->dash.active && m->stamina >= 1.0f) {
    Vector3 dir = has_wish ? wish : fwd;
    if (m->grounded) {
      if (crouch_down && !m->sliding) m->crouch_stored = 1;     // crouch storage: no dash slide
      s->dash = (Dash){ .active = 1, .ground = 1, .dir = dir };
      m->stamina -= 1.0f;
      m->sliding = m->crouching = 0;
    } else if (s->air.dashes < 1) {
      float along = pl->vel.x * dir.x + pl->vel.z * dir.z;
      float target = fminf(fmaxf(along, 0.0f) + p->air_dash_speed, p->air_dash_cap);
      if (target > along) { pl->vel.x += dir.x * (target - along); pl->vel.z += dir.z * (target - along); }
      pl->vel.y = 0.0f;                                         // [chosen] air dash holds height
      s->dash = (Dash){ .active = 1, .ground = 0, .dir = dir, .along_before = along };
      s->air.dashes++;
      m->stamina -= 1.0f;
    }
  }

  if (s->dash.active && s->dash.ground) {
    s->dash.t += dt;
    if (jump_press) {
      jump_press = 0;                                           // Space during a ground dash is only a dash-jump attempt
      if (!s->dash.jump_locked && s->dash.t >= p->dash_jump_open && s->dash.t <= p->dash_jump_close && m->stamina >= 1.0f) {
        m->stamina -= 1.0f;                                     // 2 bars total with the dash
        pl->vel = (Vector3){ s->dash.dir.x * p->dash_jump_hspeed, p->dash_jump_vspeed, s->dash.dir.z * p->dash_jump_hspeed };
        s->dash.active = 0;
        m->grounded = 0;
        m->sliding = 0;
        s->air.from_dash_jump = 1;                              // coyote dash jump also uses no air action
        s->air.air_control_t = p->dash_jump_air_control_time;
        jumped = 1;
      } else {
        s->dash.jump_locked = 1;
        s->dash.miss_feedback_t = 0.75f;                        // bars show the miss, including a late press near the end of the dash
      }
    }
    // Ctrl during a ground dash: dash slide; a short tap is a short dash crouch cancel.
    if (s->dash.active && m->grounded && !m->crouch_stored && (crouch_down || (pressed & BIND_CROUCH))) {
      s->dash.active = 0;
      pl->vel.x = s->dash.dir.x * p->ground_dash_speed;
      pl->vel.z = s->dash.dir.z * p->ground_dash_speed;
      start_slide(s, SLIDE_FROM_DASH);
    }
    if (s->dash.active) {
      pl->vel.x = s->dash.dir.x * p->ground_dash_speed;
      pl->vel.z = s->dash.dir.z * p->ground_dash_speed;
      if (s->dash.t >= p->ground_dash_time) {
        s->dash.active = 0;
        clamp_hspeed(&pl->vel, p->move_speed + p->sprint_speed);  // wiki: a regular dash ends at walking speed
      }
    }
  } else if (s->dash.active) {
    s->dash.t += dt;
    if (jump_press) {
      s->dash.active = 0;                                       // jump ends the air dash
    } else if (s->dash.t >= p->air_dash_time) {
      s->dash.active = 0;
      float along = pl->vel.x * s->dash.dir.x + pl->vel.z * s->dash.dir.z;
      float keep = fmaxf(s->dash.along_before, p->move_speed + p->sprint_speed);
      if (along > keep) { pl->vel.x -= s->dash.dir.x * (along - keep); pl->vel.z -= s->dash.dir.z * (along - keep); }
    }
  }

  if (m->grounded && !jumped) {
    if (jump_press) {
      pl->vel.y = p->jump_speed;                                // no stamina; keeps slide speed (Valve 03-06-2026)
      m->grounded = 0;
      jumped = 1;
      jump_press = 0;
      s->air.from_dash_jump = 0;
      if (crouch_down && m->crouching) m->crouch_stored = 1;
      m->sliding = 0;
    } else {
      if (crouch_down) {
        if (!m->sliding && !m->crouch_stored && !s->dash.active && hspeed(pl->vel) > p->slide_min_speed)
          start_slide(s, SLIDE_FROM_WALK);
        if (!m->sliding) m->crouching = 1;
      } else {
        m->sliding = m->crouching = m->crouch_stored = 0;
      }
      if (!s->dash.active) {
        if (m->sliding) {
          s->slide.t += dt;
          float mu = s->slide.t < s->slide.delay ? p->slide_friction : s->slide.late_friction;
          source_friction(&pl->vel, mu * p->sv_friction, p->sv_stopspeed, dt);
          if (hspeed(pl->vel) < p->crouch_speed) { m->sliding = 0; m->crouching = 1; }
        } else {
          float wishspeed = has_wish ? (m->crouching ? p->crouch_speed : p->move_speed + p->sprint_speed) : 0.0f;
          source_friction(&pl->vel, p->sv_friction, p->sv_stopspeed, dt);
          source_accelerate(&pl->vel, wish, wishspeed, p->sv_accelerate, dt);
        }
      }
      pl->vel.y = 0.0f;
    }
  }

  float vy_avg = pl->vel.y;
  if (!m->grounded) {
    if (jump_press && !jumped) {
      if (wall_jump(s, wish, has_wish)) {
        jumped = 1;
      } else if (s->air.jumps < 1 && m->stamina >= 1.0f) {
        pl->vel.y = p->jump_speed;                              // air jump: 1 stamina, once per airtime
        s->air.jumps++;
        m->stamina -= 1.0f;
        s->dash.active = 0;
        jumped = 1;
      }
    }
    if (pressed & BIND_CROUCH) {
      if (m->tick - s->air.last_crouch_tick <= p->down_dash_ticks && s->air.down_dashes < 1 &&
          m->stamina >= p->down_dash_cost) {
        pl->vel = (Vector3){ 0.0f, -p->down_dash_speed, 0.0f };
        s->air.down_dashes++;
        m->stamina -= p->down_dash_cost;
        s->dash.active = 0;
        s->air.last_crouch_tick = -100000;
      } else {
        s->air.last_crouch_tick = m->tick;
      }
    }
    m->sliding = 0;
    m->crouching = crouch_down;
    int air_dashing = s->dash.active && !s->dash.ground;
    if (!air_dashing) {
      float vy0 = pl->vel.y;
      pl->vel.y -= p->gravity * dt;
      vy_avg = 0.5f * (vy0 + pl->vel.y);                        // exact for constant gravity: apex = v^2 / 2g
    } else {
      vy_avg = pl->vel.y;
    }
    if (!s->dash.active) {
      float accel = p->sv_airaccelerate * (s->air.air_control_t > 0.0f ? p->dash_jump_air_control : 1.0f);
      source_air_accelerate(&pl->vel, wish, has_wish ? p->move_speed + p->sprint_speed : 0.0f, accel, p->air_speed_cap, dt);
      float keep = 1.0f - p->air_drag * dt;
      pl->vel.x *= keep; pl->vel.z *= keep;
    }
  }

  int was = m->grounded;
  int hit_ground = move_body(s, (Vector3){ pl->vel.x * dt, vy_avg * dt, pl->vel.z * dt });
  if (jumped || pl->vel.y > 0.01f) m->grounded = 0;
  else if (hit_ground) m->grounded = 1;
  else if (was) m->grounded = ground_probe(s);
  else m->grounded = 0;

  if (!was && m->grounded) {
    pl->vel.y = 0.0f;
    on_land(s);
    if (s->dash.active && !s->dash.ground) s->dash.active = 0;
    // Slide storage: Ctrl held in the air slides on landing when fast enough.
    if (crouch_down && !m->crouch_stored && hspeed(pl->vel) > p->slide_min_speed) start_slide(s, SLIDE_FROM_LAND);
    s->air.from_dash_jump = 0;
  }

  // Jump pad: standing on it launches along the pad's arrow.
  int pad = pad_under(s);
  if (pad < 0) s->pads.lock = 0;
  else if (m->grounded && !s->pads.lock) {
    pl->vel = s->pads.items[pad].launch;
    m->grounded = m->sliding = 0;
    s->dash.active = 0;
    s->air.from_dash_jump = 0;
    s->pads.lock = 1;
  }
}

static void move_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed) {
  const MoveParams *p = &s->params;
  MoveState *m = &s->move;
  Player *pl = &s->player;
  float dt = p->tick_dt;
  m->tick++;
  pl->prev_eye = eye_of(pl);

  m->stamina = p->stamina_max;                                 // infinite stamina for this test scene
  if (s->dash.miss_feedback_t > 0.0f) s->dash.miss_feedback_t -= dt;
  if (s->air.wall_fatigue > 0.0f) s->air.wall_fatigue -= dt;
  if (s->air.air_control_t > 0.0f) s->air.air_control_t -= dt;

  // Eye height: crouch and slide lower the eye; the capsule shrinks from the top.
  float target = (m->mode == MODE_WALK && (m->crouching || m->sliding)) ? p->crouch_eye_h : p->stand_eye_h;
  float step = p->eye_h_rate * dt;
  if (pl->eye_h < target) pl->eye_h = fminf(pl->eye_h + step, target);
  else pl->eye_h = fmaxf(pl->eye_h - step, target);

  Vector3 fwd = { sinf(pl->yaw), 0.0f, -cosf(pl->yaw) };      // ground-relative to yaw, not pitch
  Vector3 right = { cosf(pl->yaw), 0.0f, sinf(pl->yaw) };
  Vector3 wish = { 0, 0, 0 };
  if (down & BIND_FORWARD) { wish.x += fwd.x; wish.z += fwd.z; }
  if (down & BIND_BACK)    { wish.x -= fwd.x; wish.z -= fwd.z; }
  if (down & BIND_RIGHT)   { wish.x += right.x; wish.z += right.z; }
  if (down & BIND_LEFT)    { wish.x -= right.x; wish.z -= right.z; }
  float wl = sqrtf(wish.x * wish.x + wish.z * wish.z);
  int has_wish = wl > 1e-4f;
  if (has_wish) { wish.x /= wl; wish.z /= wl; }

  switch (m->mode) {
    case MODE_MANTLE: mantle_tick(s, down); break;
    default:          walk_tick(s, down, pressed, wish, has_wish, fwd); break;
  }
  m->stamina = p->stamina_max;
}

// Derived values: gravity from the documented jump, pad launch velocities from their arcs.
static void init_movement(Scene *s) {
  MoveParams *p = &s->params;
  p->gravity = p->jump_speed * p->jump_speed / (2.0f * p->jump_height);
  s->player.prev_eye = eye_of(&s->player);
  for (int i = 0; i < s->pads.count; i++) {
    JumpPad *jp = &s->pads.items[i];
    float vy = sqrtf(2.0f * p->gravity * jp->apex);
    float T = vy / p->gravity + sqrtf(2.0f * (jp->apex - jp->target.y) / p->gravity);
    float dx = jp->target.x - jp->center.x, dz = jp->target.z - jp->center.z, dist = sqrtf(dx * dx + dz * dz);
    float k = p->air_drag;
    float v0 = dist * k / (1.0f - expf(-k * T));   // horizontal speed that still covers dist under air drag
    jp->launch = (Vector3){ dx / dist * v0, vy, dz / dist * v0 };
  }
}

// Flat-shaded box, one brightness per face (sun is +x, low, toward -z). Winding from DrawCube.
static void quad_tri(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color col, float k) {
  rlColor4ub((unsigned char)(col.r * k), (unsigned char)(col.g * k), (unsigned char)(col.b * k), 255);
  rlVertex3f(a.x, a.y, a.z); rlVertex3f(b.x, b.y, b.z); rlVertex3f(c.x, c.y, c.z);
  rlVertex3f(d.x, d.y, d.z); rlVertex3f(c.x, c.y, c.z); rlVertex3f(b.x, b.y, b.z);
}

static void draw_building(const Building *b) {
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

static void draw_pads(const JumpPads *ps) {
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
static void draw_hud(const Scene *s) {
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

static void frame(void) {
  Scene *s = &scene;
  sample_input(s);
  update_fov(s);

  // Click captures the pointer (browsers require a gesture). After that, movement
  // alone looks around. Escape releases the lock. No button hold required.
  if (!s->input.pointer_locked) {
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) DisableCursor();
  } else {
    // Accumulate movementX/Y in JS: raylib's locked GetMouseDelta only keeps the
    // last mousemove of the frame, so it drops motion when several events arrive.
    float mouse_x, mouse_y;
    Source_GetMouseDelta(&s->mouse, s->input.mouse_dx, s->input.mouse_dy, &mouse_x, &mouse_y);
    Source_ScaleMouse(&s->mouse, &mouse_x, &mouse_y);
    float yaw_deg = s->player.yaw * (180.0f / PI);
    float pitch_deg = s->player.pitch * (180.0f / PI);
    Source_ApplyMouse(&s->mouse, &yaw_deg, &pitch_deg, mouse_x, mouse_y);
    s->player.yaw = yaw_deg * (PI / 180.0f);
    s->player.pitch = pitch_deg * (PI / 180.0f);
  }

  // Fixed 64 Hz movement ticks. Key edges wait for the next tick, so none are lost
  // on frames that run zero ticks.
  float tick = s->params.tick_dt;
  s->move.accum += s->input.dt;
  int n = 0;
  while (s->move.accum >= tick && n < 8) {
    move_tick(s, s->input.keys, s->input.pressed);
    s->input.pressed = 0;
    s->input.released = 0;
    s->move.accum -= tick;
    n++;
  }
  if (n == 8) s->move.accum = 0.0f;

  Vector3 eye = Vector3Lerp(s->player.prev_eye, eye_of(&s->player), s->move.accum / tick);
  Vector3 fwd = look_dir(s->player.yaw, s->player.pitch);
  Camera3D cam = {
    .position = eye,
    .target = { eye.x + fwd.x, eye.y + fwd.y, eye.z + fwd.z },
    .up = { 0, 1, 0 },
    .fovy = s->view.fov_v_deg,
    .projection = CAMERA_PERSPECTIVE
  };

  float vp[3] = { eye.x, eye.y, eye.z };
  SetShaderValue(s->gpu.sh_ground, s->gpu.view_loc_ground, vp, SHADER_UNIFORM_VEC3);
  SetShaderValue(s->gpu.sh_sky, s->gpu.view_loc_sky, vp, SHADER_UNIFORM_VEC3);

  BeginDrawing();
  ClearBackground((Color){ 214, 227, 235, 255 });
  BeginMode3D(cam);
    rlDisableDepthMask(); rlDisableBackfaceCulling();
    DrawModel(s->gpu.sky, cam.position, 1.0f, WHITE);
    rlEnableBackfaceCulling(); rlEnableDepthMask();
    DrawModel(s->gpu.ground, (Vector3){ cam.position.x, 0, cam.position.z }, 1.0f, WHITE);
    for (int i = 0; i < s->buildings.count; i++) draw_building(&s->buildings.items[i]);
    draw_pads(&s->pads);
  EndMode3D();
  draw_hud(s);
  EndDrawing();
  s->frames++;
}

static Shader mk(const char *fsBody) {
  char buf[4096]; int n = 0;
  for (const char *p = COMMON; *p; p++) buf[n++] = *p;
  for (const char *p = fsBody; *p; p++) buf[n++] = *p;
  buf[n] = 0;
  Shader sh = LoadShaderFromMemory(VS, buf);
  sh.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(sh, "matModel");
  return sh;
}

int main(void) {
  SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
  InitWindow(960, 540, "raylib_3D_test");
  rlSetClipPlanes(0.1, 1500.0);
  scene.input.width = GetScreenWidth();
  scene.input.height = GetScreenHeight();
  update_fov(&scene);
  init_movement(&scene);

  scene.gpu.sh_sky = mk(FS_SKY);
  scene.gpu.sh_ground = mk(FS_GROUND);
  scene.gpu.view_loc_ground = GetShaderLocation(scene.gpu.sh_ground, "viewPos");
  scene.gpu.view_loc_sky = GetShaderLocation(scene.gpu.sh_sky, "viewPos");

  scene.gpu.sky = LoadModelFromMesh(GenMeshCube(900, 900, 900));
  scene.gpu.sky.materials[0].shader = scene.gpu.sh_sky;
  scene.gpu.ground = LoadModelFromMesh(GenMeshPlane(1400, 1400, 1, 1));
  scene.gpu.ground.materials[0].shader = scene.gpu.sh_ground;

  DisableCursor(); // deferred until the next user click (browser requirement)
  emscripten_set_main_loop(frame, 0, 1);
  return 0;
}
