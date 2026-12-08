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

// Sun, sky and one-bounce lighting. The sun stays fixed and low so the long shadows carry
// the shape of the low-poly town without any extra geometry.
typedef struct Lighting {
    Vector3 sun;            // [chosen] linear radiance; warm, and bright enough that the low sun still reads
    float sky_gain;         // [chosen] share of the sky radiance that reaches a surface; the rest is the sun's
    float exposure;         // [chosen] ACES input scale, kept under the white shoulder so faces keep their colour
    int ray_step;           // index into DEFAULT_BOUNCE_RAYS; the R key cycles it
    int bounce;             // 1 traced bounce, 0 flat sky ambient; the B key flips it
    int bounce_div;         // bounce target is the framebuffer divided by this: 1 full, 2 half, 4 quarter; the H key cycles it
    int blur_mode;          // bounce filter: 0 off, 1 distance blur, 2 a-trous denoise; the N key cycles it
    int blur_radius_px;     // [chosen] distance blur: screen pixels each side, divided by bounce_div into bounce texels
    int atrous_passes;      // a-trous passes: step sizes 1, 2, 4, ... in bounce texels
    float atrous_sigma_n;   // a-trous normal edge stop, exponent on dot(centre, tap) normal
    float atrous_sigma_z;   // a-trous depth edge stop, in units of the per-step depth gradient
    float atrous_sigma_l;   // a-trous luminance edge stop; 0 disables the weight
    int noise_mode;         // bounce ray noise: 0 IGN, 1 legacy blue map, 2 shifted Hammersley; the G key cycles it
    int bounce_shadow_stride; // [chosen] 1 in this many bounce hits traces its sun shadow ray; 1 = all
    int path_trace;         // 1 replaces the one-bounce estimate with a multi-bounce path trace; the P key flips it
    int path_max_bounces;   // path trace: cosine continuations after the first bounce, NEE at every hit
    // SVGF temporal accumulation: per-pixel exponential history weight and its rejection rules.
    float svgf_alpha_min;   // [chosen] floor on the new sample's weight, so the history forgets in ~1/alpha frames
    float svgf_history_max; // [chosen] cap on the accumulated sample count, in frames
    float svgf_reject_k;    // [chosen] history is dropped when the new luma leaves this many standard deviations
    float svgf_reset_k;     // [chosen] a sample this many standard deviations out is a lighting change, not a firefly
    float svgf_moment_alpha; // [chosen] fixed blend rate of the variance estimate, independent of the colour history
    float svgf_var_floor;   // [chosen] variance floor, keeps the rejection test meaningful on a flat region
    float svgf_depth_tol;   // [chosen] previous view-distance tolerance, relative to distance, for valid reprojection
    float svgf_normal_tol;  // [chosen] minimum dot between current and previous normal for valid reprojection
    float svgf_sigma_l;     // [chosen] a-trous luminance edge stop, in accumulated-luma standard deviations
} Lighting;

// Side of the blue noise map; the pattern repeats every this many pixels.
#define BLUE_NOISE_SIZE 64

// Shape of the generated town. The generator fills in this order and stops at the budget.
typedef struct SceneSpec {
    int triangle_budget;    // [chosen] PS2 range is 50-150k total; the budget stops the generator
    int seed;               // [chosen] fixed, so every run and every machine builds the same town
    int blocks_x;           // [chosen] city blocks across
    int blocks_z;           // [chosen] city blocks along the street the player spawns in
    float block_size;       // [chosen] m, building footprint allowance
    float street_width;     // [chosen] m, street between blocks
    float ground_cell;      // [chosen] m, ground grid cell; the ground is the first thing the budget pays for
} SceneSpec;

// Scene sizes the 1-4 keys switch between, smallest first, for GPU time against triangle count.
#define SCENE_PRESETS 4

// Brute force tests every triangle per ray; above this count one frame could stall the GPU
// long enough for the browser to drop the context.
#define BRUTE_FORCE_MAX_TRIS 1024

// Brute force is for the shadow comparison only: bounce rays through it would multiply that
// cost by the ray count, so brute force and off both fall back to the flat sky ambient.
enum TraceMode { TRACE_BVH, TRACE_BRUTE, TRACE_OFF };

// Texture units for the half-resolution bounce and the blue noise map, after NODE_UNIT and TRI_UNIT.
#define HALF_UNIT 3
#define BLUE_UNIT 4
#define AUX_UNIT 5              // normal + distance plane of the half-resolution bounce
#define NOISE_UNIT 6            // second blue noise map for the 2D per-pixel jitter
#define VAR_UNIT 7              // SVGF variance, sampled by the a-trous variant
#define HIST_UNIT 8             // previous accumulated bounce colour, sampled by the temporal pass
#define MOMENT_UNIT 9           // previous luminance moments, sampled by the temporal pass
#define PRAUX_UNIT 10           // previous normal + view distance, for reprojection rejection

// Lit program per pass, the value of LIT_MODE inside lit.fs.
// LIT_HALF_AUX is LIT_HALF plus a second fragment output: the a-trous filter's normal plane.
enum LitPass { LIT_INLINE, LIT_HALF, LIT_HALF_AUX, LIT_COMPOSITE };

typedef struct Gpu {
    Model sky;              // cube, 900
    Shader sh_sky;
    int view_loc_sky;
    Shader sh_depth;        // world depth prepass: lit.vs with an empty fragment body
    // The world: traced sun shadow, traced bounce, sky. One program per pass (LIT_INLINE,
    // LIT_HALF, LIT_HALF_AUX, LIT_COMPOSITE), each compiled with only its own path so the
    // half-res bounce does not carry the composite's registers and the composite does not
    // carry the trace loop's. LIT_HALF_AUX only exists for the a-trous denoiser's normal plane.
    struct Lit {
        Shader sh;
        int view_loc, trace_mode_loc, tri_count_loc, bounce_loc, nrays_loc, stride_loc, full_loc, blue_loc;
        int frame_loc;          // u_frame, nonzero only while SVGF is accumulating
        int path_bounces_loc;   // -1 in the one-bounce programs, which compile the uniform out
    } lit[4];
    // One-bounce programs above, multi-bounce path programs below. Keeping both compiled means the
    // P-off shaders are the exact ones from before, so their cost and image do not move.
    struct Lit lit_path[4];
    Texture2D blue;         // R8 BLUE_NOISE_SIZE square, built by noise.c
    Texture2D blue2;        // RGBA8: two 16-bit rank maps packed low byte / high byte, for the 2D jitter
    RenderTexture2D half;   // RGBA16F: rgb bounce light, a = view distance for the edge-aware upsample
    Texture2D half_aux;     // RGBA16F second attachment of half: rgb normal, a view distance (0 = no geometry)
    RenderTexture2D half_tmp; // a-trous / blur scratch, never the filter destination back into half
    RenderTexture2D half_alt; // second a-trous scratch, so no pass samples its own target
    Shader sh_blur;
    int blur_dir_loc;
    int blur_radius_loc;
    Shader sh_atrous;
    int atrous_aux_loc;
    int atrous_var_loc;
    int atrous_step_loc;
    int atrous_sigma_n_loc;
    int atrous_sigma_z_loc;
    int atrous_sigma_l_loc;
    int atrous_use_var_loc;
    int atrous_sigma_v_loc;
    // SVGF: temporal pass plus the variance-guided a-trous variant. The history and its
    // luminance moments ping-pong, so the pass that writes a frame never samples it.
    Shader sh_temporal;
    struct TemporalLoc {
        int cur_loc, aux_loc, prev_aux_loc, hist_loc, moments_loc;
        int inv_vp_loc, prev_vp_loc, eye_loc, prev_eye_loc;
        int has_history_loc, alpha_loc, hist_max_loc, reject_loc, reset_loc, moment_loc, var_floor_loc, depth_loc, normal_loc;
    } temporal;
    RenderTexture2D hist[2];   // rgb accumulated bounce, a = view distance; attachment 1 = moments
    Texture2D moments[2];      // RGBA32F: mean luma, mean square, variance, history length
    RenderTexture2D aux_prev;  // previous frame normal plane, copied after each temporal pass
    int hist_index;            // slot holding the latest accumulated frame
    int hist_valid;            // clear after a reset, so the next pass starts from the current sample
    int svgf_frame;            // frame counter added to the sample seed only while svgf is active
    Matrix prev_vp;            // previous frame view-projection, for reprojection
    Vector3 prev_eye;
    Shader sh_copy;
} Gpu;

// Axis-aligned box standing on the ground: center.y == size.y / 2.
// The center is also the draw position.
typedef struct Building {
    Vector3 center;
    Vector3 size;           // full width (x), height (y), depth (z)
    Color color;
} Building;

// Collision solids, separate from the render triangles. The capsule test is cheap and
// runs a few times a tick, so a few hundred boxes cost nothing next to the raster.
#define MAX_COLLIDERS 512

typedef struct Buildings {
    Building items[MAX_COLLIDERS];
    int count;
    float player_radius;    // sphere around the eye; keeps the 0.1 near plane out of walls
} Buildings;

// One render triangle; the colour is the flat albedo of the face.
typedef struct Tri {
    Vector3 a, b, c;
    Color col;
} Tri;

#define MAX_TRIANGLES 200000
// raylib indices are 16-bit: one Model holds at most 65535 vertices, 21845 triangles.
// 16384 keeps a margin and bounds the upload buffer.
#define MESH_CHUNK_TRIS 16384

typedef struct World {
    Tri *tris;              // heap, MAX_TRIANGLES entries, filled once by generate.c
    int tri_count;
    Model models[(MAX_TRIANGLES + MESH_CHUNK_TRIS - 1) / MESH_CHUNK_TRIS];
    int model_count;
} World;

// One node is exactly two RGBA32F texels, so the array uploads as is.
// Leaf: count > 0, left_or_first = first entry of Bvh.order. Inner: count == 0, children at
// left_or_first and left_or_first + 1. Indices stay below 2^24, so float holds them exactly.
typedef struct BvhNode {
    Vector3 lo;
    float left_or_first;
    Vector3 hi;
    float count;
} BvhNode;

// Traversal stack depth in trace.fs; the builder makes a leaf at this depth whatever its size.
// [chosen] The per-thread stack size sets GPU occupancy: 26 holds scene 4's depth-25 tree and beat 32 by 1.2 ms; 20 gave nothing more.
#define BVH_MAX_DEPTH 26
// [chosen] A/B on scene 4: 2-tri leaves beat 4 by 3.3 ms; 1 gained under 1 ms and pushed the build to 128 ms.
#define BVH_LEAF_TRIS 2
// [chosen] 32 bins beat 12 by 1.6 ms; 64 was slower and cost 40 ms more build.
#define BVH_BINS 32
// [chosen] SAH cost of one node visit in units of one triangle test; 1.0 measured as noise, 0 splits whenever area-weighted counts drop.
#define BVH_SAH_TRAVERSE 0.0f
// Texels per row of the node and triangle textures; WebGL2 guarantees at least 2048, Apple GPUs 16384.
#define DATA_TEX_W 4096
// Texture units; raylib's model draw binds only unit 0.
#define NODE_UNIT 1
#define TRI_UNIT 2

typedef struct Bvh {
    BvhNode *nodes;         // heap, allocated once for 2 * MAX_TRIANGLES nodes
    int node_count;
    int *order;             // heap, allocated once for MAX_TRIANGLES: triangle indices in leaf order
    int depth;              // deepest leaf
    float build_ms;         // CPU time of bvh_build
    Texture2D node_tex;     // RGBA32F, 4 texels per inner node: both child boxes (bvh_upload)
    Texture2D tri_tex;      // RGBA32F, 3 texels per triangle in leaf order: v0, v1 - v0, v2 - v0
} Bvh;

typedef struct Trace {
    enum TraceMode mode;    // T cycles BVH, brute force, off
    int preset;             // index into DEFAULT_SCENE_PRESETS
} Trace;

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
    int vsync_off;          // page opened with ?novsync: main loop on setTimeout(0), frame time ~ cost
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
    SceneSpec spec;
    World world;
    Bvh bvh;
    Trace trace;
    Lighting light;
    Perf perf;
    Gpu gpu;
} Scene;

#endif // SCENE_H
