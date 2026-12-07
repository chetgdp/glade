// scene.h
// the data structures
#ifndef SCENE_H
#define SCENE_H

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <emscripten/emscripten.h>
#include <math.h>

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
    float wall_launch_speed;     // [chosen] vertical speed; horizontal = input (into-wall part removed) * this, so away input is 45 deg up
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

// Real-time sun and one-bounce lighting. The sun stays fixed and low so the long
// shadows carry the shape of these low-poly boxes without any extra geometry.
typedef struct Lighting {
    Vector3 sun;            // [chosen] linear radiance; warm, and bright enough that the low sun still reads
    float sky_gain;         // [chosen] share of the sky radiance that reaches a surface; the rest is the sun's
    float exposure;         // [chosen] ACES input scale, kept under the white shoulder so faces keep their colour
    int bounce_rays;        // [chosen] 64: grain falls as 1/sqrt(rays); 5 boxes keep each ray cheap
    int bounce;             // 1 ray-traced bounce, 0 flat sky ambient; the B key flips it
    int half_res;           // [chosen] 1 traces the bounce at half resolution, a quarter of the pixels; the H key flips it
    int blur;               // 1 runs the edge-aware blur on the half-resolution bounce; the N key flips it
    int blur_radius;        // [chosen] 4 half-res texels each side (~8 screen px): hides grain, keeps contact shading
} Lighting;

typedef struct Gpu {
    Model sky;              // cube, 900
    Model ground;           // plane, 1400 x 1400, 1 x 1 subdivisions
    Shader sh_sky;
    Shader sh_lit;          // ground, buildings and pads
    int view_loc_sky;
    int lit_view_loc;
    int lit_ground_loc;
    int lit_bounce_loc;
    int lit_mode_loc;
    int lit_full_loc;
    RenderTexture2D half;   // RGBA16F: rgb bounce light, a = view distance for the edge-aware upsample
    RenderTexture2D half_tmp; // ping-pong partner of half for the separable blur
    Shader sh_blur;
    int blur_dir_loc;
    int blur_radius_loc;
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

// Profiler state. The ring holds ~4 s at 120 fps: enough frames for a stable 1% low.
#define PERF_FRAMES 512
typedef struct Perf {
    float ms[PERF_FRAMES];  // wall-clock interval between frames
    float gpu[PERF_FRAMES]; // GPU time of a recent frame, -1 if none resolved that frame
    int next;               // slot the next frame writes
    int count;              // filled slots
    int gpu_ok;             // timer query extension present
    double shown_at;        // s, last readout update
    float fps, avg_ms, worst_ms, low1_fps, gpu_avg_ms;   // readout, over the last second
} Perf;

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
    Lighting light;
    Perf perf;
    Gpu gpu;
} Scene;

#endif // SCENE_H
