// scene.h
// the data structures. Read from the output end: the prisoner looks at the wall (Room, View). The
// wall is lit by the fire behind him (Fire) and darkened where the carried letters block it (Page,
// Text). The renderer is raytrace_ps2_test's (Lighting, Gpu, World, Bvh), copied and adapted: the
// letters are traced geometry, so their shadows are the same ray-traced shadows as every other.
#ifndef SCENE_H
#define SCENE_H

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <emscripten/emscripten.h>
#include <math.h>
#include "escape.h"

// World axes: +x right, +y up, +z from the wall toward the viewer. The front wall is near z = 0.
// Order along z: wall (~0) < prisoner's eye (view.eye.z) < letters (page.occ_z) < fire (fire.base.z)
// < the open passage at room.depth. The camera is the prisoner: it faces -z; the letters and the
// fire are behind it, never rasterised, only traced.

// The cave the generator (cave.c) builds: a rock chamber open at the back. Every rock surface
// is a grid displaced by one height function; the triangle budget sets the grid pitch.
typedef struct CaveSpec {
    int triangle_budget;    // [chosen] the 1-4 keys: the polycount is the variable the renderer measures
} CaveSpec;

typedef struct Room {
    float x0, x1;                // m, the letters wall's extent (its displaced panel reaches the overlap past these)
    float depth;                 // m, the prisoners' floor is kept flat (y = 0) this far out from the wall
    float ceil_front;            // m, height of the letters wall's panel; the chamber's rock goes on above it
    float wall_bottom;           // m, the front wall starts this far below the floor (no crack at the seam)
    float rock_scale;            // 1/m, size of the main rock features
    float rock_relief;           // m, height range of the front wall's relief
    float strata;                // 0..1, strength of the horizontal bedding ledges
    float cavity;                // 0..1, how much the low spots and fissures darken
    Vector3 rock_lo, rock_hi;    // linear rgb, the rock's darkest and lightest tone
    Vector3 floor_albedo;        // linear rgb, packed earth
    float floor_relief;          // m
    float floor_detail;          // 0..1, the shader's fine detail on the floor (rock is 1)
    float wet_refl;              // mirror share of a wet seep face (M key)
    float floor_refl;            // mirror share of the trodden floor
    Vector3 stone_albedo;        // linear rgb, the fire pit's ring
    int stones;                  // stones around the fire bed
    float stone_ring;            // m, ring radius
    Vector3 ash_albedo;          // linear rgb, the logs and the ash bed
    // The other prisoners, seen from behind: the tops of their heads at the bottom edge.
    int heads;
    Vector3 head_at[2];          // m, head centres
    Vector3 head_r[2];           // m, ellipsoid radii
    Vector3 head_albedo;         // linear rgb, hair
    // What the walking body cannot enter besides the rock (collision.c builds these columns).
    float pit_half;              // m, half width of the fire's column
    float pit_height;            // m, its height: taller than the cave, so nobody climbs the flames
    Vector2 prisoner_half;       // m, half width (x, z) of each chained prisoner's column
    float prisoner_height;       // m, the same
} Room;

// One laid-out line of the article. Text lives in Page.buf, '\0' terminated, at off.
enum LineKind { LINE_BODY, LINE_TITLE, LINE_SUBTITLE };
typedef struct Line {
    int off;
    float x;                     // em from the column's left edge (titles are centred)
    float y;                     // em from the article top to the top of the line box
    unsigned char kind;
} Line;

#define MAX_LINES 1024
#define LINE_BUF  (1 << 15)

// The occluder: the letters themselves, cut out and carried on one plane at occ_z between the fire
// and the wall, with nothing joining them. The layout is fitted to the screen (text.c), and its
// window on the plane is the part of the article whose shadow can land on the visible wall.
typedef struct Page {
    const char *src;             // the article, UTF-8; "# " title, "## " subtitle, blank line = new paragraph
    int src_len;
    float occ_z;                 // m, plane distance from the wall
    float em_max;                // m, body em on the wall where the screen is wide enough
    float min_col_em;            // em, narrowest column; narrow screens shrink em to keep it
    float line_h;                // em, body line pitch
    float para_gap;              // em, extra space after a paragraph
    float title_em, subtitle_em; // em
    float max_col_em;            // em, widest column (measure)
    float col_fill;              // column width as a fraction of the visible wall width
    float pad_em;                // em, window margin left and right of the column
    float win_margin;            // extra window height beyond the screen, as a fraction of the screen
    float lead_frac;             // at scroll 0 the title starts this far down the window
    float end_frac;              // at the end the last line sits this far down the window
    float letter_depth_em;       // em, thickness of the cut-out letters
    float flatten_tol_em;        // em, chord error allowed when the glyph curves become segments
    Vector3 letter_albedo;       // linear rgb, what a bounce ray sees when it meets a letter
    // layout, from fit_layout
    float em;                    // m, body em on the wall for this screen
    char buf[LINE_BUF];
    Line lines[MAX_LINES];
    int count;
    float total_em;              // em, article height
    float col_em;                // em, column width
    float win_em;                // em, window height
    float lead_em;               // em, scroll 0 puts the article top this far below the window top
    float shadow_scale;          // wall size / plane size = fire.z / (fire.z - occ_z)
    float x0, y0, w, h;          // m, the window's rect on the plane
} Page;

// Scroll position in article em. Input moves target; pos follows; a touch drag moves pos
// directly and a release flings target on by the drag velocity.
typedef struct Scroll {
    float pos, prev;             // em, at the current and previous tick
    float target;                // em
    float vel;                   // em/s, measured while dragging
    float max;                   // em, from fit_layout
    int dragging;
    float follow;                // 1/s
    float fling;                 // s of drag velocity added on release
    float wheel_gain;            // em of scroll per em of wheel travel at the wall
    float key_lines;             // lines per arrow press
    float page_frac;             // screen fraction per PageUp/PageDown/Space
} Scroll;

// One render triangle; the colour is the flat albedo of the face. face is the id of the flat
// polygon it belongs to: both triangles of a quad carry the same id, and a crease gets two.
typedef struct Tri {
    Vector3 a, b, c;
    Color col;
    int face;
} Tri;

#define MAX_TRIANGLES 200000
#define SHELL_WALL_MIN 200    // [chosen] the letters wall keeps at least this many triangles at preset 1
// raylib indices are 16-bit: one Model holds at most 65535 vertices, 21845 triangles.
// 16384 keeps a margin and bounds the upload buffer.
#define MESH_CHUNK_TRIS 16384

typedef struct World {
    Tri *tris;              // heap, MAX_TRIANGLES entries, filled once per preset by cave.c
    int tri_count;
    int face_count;         // flat faces: a quad counts once here, its two triangles in tri_count
    int shell_tris;         // the props and the Chauvet shell (fixed); the letters wall's grid follows
    float *face_refl;       // heap, one per flat face: the share of its shading that is the mirror ray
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

// The letters as traced geometry (text.c). Two levels, both static per layout: one small tree per
// glyph mesh (em units, extruded outline), and one top-level tree over every glyph instance of the
// article in page space. A frame only moves one number, the page's y offset, so the scroll costs
// no rebuild and no upload.
#define TEXT_MAX_GLYPHS 256          // distinct (font, codepoint) meshes
#define TEXT_MAX_GLYPH_TRIS 160000
#define TEXT_MAX_INST 8192           // glyph instances in the article; Jowett's 514a-517c is ~5700
#define TEXT_GLYPH_LEAF 2            // [chosen] triangles per glyph leaf, as the world's BVH_LEAF_TRIS
#define TEXT_GLYPH_DEPTH 16          // trace.fs TEXT_GLYPH_STACK
#define TEXT_TLAS_LEAF 2             // [chosen] instances per top-level leaf
#define TEXT_TLAS_DEPTH 24           // trace.fs TEXT_TLAS_STACK
typedef struct Glyph {
    int font;                    // 0 body, 1 title
    int cp;                      // Unicode codepoint
    int root;                    // root entry in the glyph node texture, -1 = no outline (space)
    float adv;                   // em, advance width
    Vector3 lo, hi;              // em, mesh bounds
} Glyph;
typedef struct Text {
    Glyph glyphs[TEXT_MAX_GLYPHS];
    int glyph_count;
    Tri *tris;                   // heap: every glyph mesh, em units, in leaf order
    int tri_count;
    int entries;                 // glyph node entries (4 texels each)
    int tri_base;                // texel of glyph triangle 0 in geo
    float *inst;                 // heap: 8 floats per instance, (offset xyz, scale) (root, 0, 0, 0)
    Vector3 *inst_lo, *inst_hi;  // heap: instance boxes, page space
    int count;                   // instances
    int tlas_entries;
    int inst_base;               // texel of instance 0 in dyn
    int depth;                   // deepest top-level leaf
    Texture2D geo;               // RGBA32F: glyph node entries, then glyph triangles
    Texture2D dyn;               // RGBA32F: top-level entries, then instance records
    float build_ms;              // CPU time of the last layout's instance tree
    float offset_y;              // m, page to world y this frame (the scroll)
    float band_lo, band_hi;      // m, world y of the window on the plane
} Text;

// The fire is only a light: it is behind the prisoner. Its flicker is all he sees of it.
typedef struct Flame {
    Vector3 pos;                 // m, centroid of the flame's light
    Vector3 flicker;             // linear rgb colour times level, over the reference intensity
    float level;                 // 0..1 flicker value
} Flame;
// [chosen] LIGHT_GRID_K: the shading grid gives a cell its four nearest lights, and every cell of
// the cave holds the whole fire, so four tongues are all seen everywhere and none drops out.
#define FIRE_TONGUES 4
typedef struct Fire {
    Vector3 base;                // m, center of the fire bed on the floor
    float light_y;               // m, light centroid above the base
    float radius;                // m, the flame disc the O key's shadow rays aim at; sets the penumbra
    float intensity;             // reference intensity, linear; lit.fs divides by PI d^2
    float flicker_depth;         // intensity varies by +- depth/2
    Vector3 col_low, col_high;   // linear rgb at level 0 and 1 (colour temperature)
    Vector2 sway;                // m, max centroid shift (x, y); the shadow moves (scale - 1) times this
    float rate;                  // noise time scale
    // The L key: the fire as a cluster. The core keeps this share of the intensity and stays the
    // light every bounce and the per-vertex bake are traced against; the rest is split over
    // FIRE_TONGUES small lights that wander and flicker on their own.
    float core_frac;
    float tongue_spread;         // m, horizontal radius of the tongues around the centroid
    float tongue_rise;           // m, how far a tongue climbs above the centroid
    double t;                    // s, flicker clock
    Flame prev, now;
    Vector3 tongue_pos[FIRE_TONGUES];
    Vector3 tongue_rgb[FIRE_TONGUES];   // linear intensity of each tongue this tick
} Fire;

typedef struct View {
    Vector3 eye;                 // m, rest position: seated, facing the wall
    Vector3 target;              // m, a point on the wall; sets the slight upward look
    float fovy;                  // deg, fixed; the horizontal fov follows the aspect
    Vector2 sway;                // m, eye offset at the canvas edges (x, y)
    float follow;                // 1/s
    float default_fov;           // deg, horizontal at 4:3 once free (Source's default); the seated view keeps fovy
    float fov_free;              // deg, the walking vertical field of view for this window (move.c update_fov)
    // from fit_layout
    float visible_w, visible_h;  // m of wall across and down the screen
    float px_per_m;              // screen px per wall metre
    int fit_w, fit_h;            // screen size the layout was fitted to
    // state
    Vector2 aim;                 // -1..1, mouse over the canvas
    Vector2 off_prev, off;
} View;

// What the renderer draws this frame, interpolated between the last two ticks (main.c).
typedef struct Frame {
    Vector3 eye;                 // m, camera position
    Vector3 fire;                // m, the core's centroid
    Vector3 flicker;             // linear rgb multiplier over the reference intensity
    Vector3 torch, torch_rgb;    // m, the handheld torch; its intensity times colour (0 while unlit)
    float exposure;              // ACES input scale this frame: the cave's, eased toward the daylight's by Day
    float sky;                   // 0..1, how much of the daytime sky the background shows
} Frame;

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

// The prisoner on his feet. While the chains hold only yaw/pitch offsets and the escape state
// move him; once free, everything below is the movement system (raylib_3D_test's, copied).
typedef struct Player {
    Vector3 feet;           // bottom of the body
    float eye_h;            // eye above feet; 1.0 seated and chained, 1.7 standing
    float yaw;              // radians, +right
    float pitch;            // radians, +up
    Vector3 vel;            // m/s
    Vector3 prev_eye;       // eye at the previous tick, for render interpolation
    int upper;              // 1: in the way out (exit.c boxes, no shell); 0: in the cave (shell.c)
} Player;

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


// ---- the Grotte Chauvet (chauvet_plan.h is the traced plan; cave.c and collision.c read this) ----
#include "chauvet_plan.h"

// One chamber of the plan: where it is on the source map and the heights it gives the rock around it.
// A plan vertex takes a Gaussian-weighted blend of every chamber (weight exp(-(d / radius)^2)).
typedef struct Chamber {
    const char *name;
    Vector2 map;                 // m east, m south on the traced plan (anchors.py)
    float floor;                 // m, floor height relative to the Bear Hollows' floor (the prisoners' y = 0)
    float h_edge;                // m, rock height above the floor at the walls
    float h_mid;                 // m, the same once VAULT metres from every wall
    float radius;                // m, reach of this chamber's heights
} Chamber;
#define CHAMBERS 16

// The shell's shape rules (default.h DEFAULT_SHELL).
typedef struct ShellSpec {
    float vault;                 // m from the nearest wall over which the rock rises from h_edge to h_mid
    float min_headroom;          // m, nowhere lower than the walking body plus its head sphere
    float floor_jitter, ceil_jitter;   // m, per-vertex facet noise (none on the prisoners' floor)
    float room_blend;            // m outside the prisoners' floor over which the cave's own floor returns
    Vector2 collapse_map;        // m, the Large Collapse in the Hillaire Chamber, on the map
    float collapse_r, collapse_depth;  // m
    float shaft_height;          // m, the modern entrance shaft above the Brunel floor
    float shaft_r;               // m (the hexagon in the plan; recorded here for the docs)
} ShellSpec;

#define SHELL_GRID_MAX 8192
#define SHELL_ITEMS_MAX 32768
#define SHELL_SEGS (PLAN_LOOP_IDX)

typedef struct Shell {
    float floor_y[PLAN_VERTS], ceil_y[PLAN_VERTS];   // m, per plan vertex
    float wall_d[PLAN_VERTS];    // m, distance to the nearest wall
    float shaft_top;             // m, the cap of the shaft
    Vector2 lo, hi;              // plan bounds
    // wall segments (a, b) with the cave on the left of a -> b, and their unit inward normal
    unsigned short seg[SHELL_SEGS][2];
    Vector2 seg_n[SHELL_SEGS];
    int seg_count;
    // uniform grid over the bounds: per cell, its triangles then its segments
    float cell;
    int gw, gh;
    int tri_start[SHELL_GRID_MAX + 1], seg_start[SHELL_GRID_MAX + 1];
    unsigned short tri_items[SHELL_ITEMS_MAX], seg_items[SHELL_ITEMS_MAX];
    int tri_items_n, seg_items_n;
} Shell;

// The handheld torch (F): a flickering fire-coloured point light carried by the player once free.
// Its parameters are default.h DEFAULT_TORCH.
typedef struct TorchSpec {
    Vector3 offset;              // m, from the eye in the look's frame: x right, y up, z ahead
    float radius;                // m, the flame keeps this far off the rock (the hand comes back toward the eye)
    float intensity;             // the torch's radiance scale, in the fire's units (I / (d + soften)^2)
    float soften;                // m, the falloff is 1 / (d + soften)^2: no blow-out close up
    float range_in, range_out;   // m, a smooth window: full inside range_in, zero from range_out
    float flicker_depth;
    Vector3 col_low, col_high;   // linear sRGB blackbody colours of the flicker
    float rate;
} TorchSpec;

typedef struct Torch {
    int on;                      // the F key (1 by default)
    int lit;                     // on and free this frame
    double t;                    // s, the flicker clock
    Vector3 pos, prev_pos;       // m
    Vector3 rgb, prev_rgb;       // linear intensity times colour, this tick and the last
} Torch;


// Axis-aligned solid. The cave's walls are slabs, so wall jump and the collision code treat them
// like the boxes they were written for.
typedef struct Collider {
    Vector3 center;
    Vector3 size;           // full width (x), height (y), depth (z)
} Collider;

#define MAX_COLLIDERS 32

typedef struct Colliders {
    Collider items[MAX_COLLIDERS];
    int count;
    float player_radius;    // sphere around the eye; keeps the near plane out of the rock
} Colliders;

// ---- the way out: the modern shaft up through Brunel's roof, a short passage, open air ----
// Everything here is axis-aligned boxes (so the movement system's box collision works unchanged)
// built by exit.c from the shell, over the plan's shaft hole. The passage runs along -x.
// Tags as default.h: [doc] sourced, [chosen] picked.
typedef struct ExitSpec {
    float shaft_half;            // m, the tube's inner half-width (the "widened rabbit hole" is as wide)
    float wall;                  // m, slab thickness of the tube and the hut
    float passage_len;           // m, the tube to the open air
    float hut_h;                 // m, the passage's headroom above the plateau
    float roof;                  // m, the roof slab
    float plateau_over;          // m, the plateau lies this far above the cave's highest rock
    float plateau_thick;         // m
    float plain;                 // m, the visible plain's half-size
    float walk_out, walk_side, walk_back;   // m, how far the invisible walls let him walk from the mouth / each side / behind the hut
    float wall_h;                // m, the invisible walls' height
    float rail_x;                // m, the ladder's rails stand this far from the shaft centre toward +x
    float rail_half;             // m, half the rail spacing
    float rail_w;                // m, rail and rung thickness
    float rung_gap;              // m
    Vector3 plain_albedo, hut_albedo, ladder_albedo;   // linear
} ExitSpec;

#define EXIT_BOX_MAX 48
typedef struct ExitBox { Vector3 lo, hi; int kind; } ExitBox;   // kind: 0 plain, 1 hut / tube rock, 2 ladder
typedef struct Exit {
    Vector2 c;                   // m, the shaft's centre (plan)
    float y_floor;               // m, the Brunel floor under the ladder
    float y_top;                 // m, the plateau, the passage floor and the ladder's last rung
    float y_collar;              // m, the tube's slabs start here, just under Brunel's rock
    float x_mouth, x_pit;        // m, the passage's open end and the tube's inner -x face
    float head_clear;            // m, below this feet.y the ladder can be left in the open (head under the rock)
    Vector2 stand;               // m, where the climber's feet are held (plan)
    Vector3 hut_lo, hut_hi;      // m, the box the day's ramp runs in
    Vector3 sun_dir;             // unit, toward the sun
    int nbox;
    ExitBox box[EXIT_BOX_MAX];   // what is drawn
    Colliders solids;            // what stops him in the open (Player.upper)
} Exit;

// The ladder's rules (Source's ladders, simplified). default.h DEFAULT_LADDER.
typedef struct LadderParams {
    float climb_speed;           // m/s
    float reach;                 // m, how far in front of the rails the grab volume starts
    float grab_width;            // m, half-width of the volume along the rails
    float face_dot;              // look . direction to the ladder needed to grab it
    float snap_rate;             // 1/s, how fast the feet settle onto the stand point
    float top_margin;            // m, the last rung is this far under the top
    float topout_time, mount_time;   // s
    float hop;                   // m, the arc over the pit
    float off_speed;             // m/s, away from the ladder when he lets go
    float off_up;                // m/s
} LadderParams;

enum { LAD_NONE, LAD_CLIMB, LAD_TOPOUT, LAD_MOUNT };
typedef struct Ladder {
    int mode;
    float t;                     // s into a top-out or a mount
    int armed;                   // W has been let go since the last mount or top-out: only then does "up" top out or mount
    Vector3 from, to;
} Ladder;

// The sun, outdoors only (Exit.hut_* / y gate in lit.fs), and the eye's adaptation to it.
typedef struct DaySpec {
    float elevation, azimuth;    // deg: the sun's height, and its angle off the passage's axis
    Vector3 sun;                 // linear radiance in the fire's units, times cos
    Vector3 sky;                 // linear fill, times (0.5 + 0.5 n.y)
    float exposure_scale;        // the ACES input scale at full daylight, over the cave's
    float adapt_rate;            // 1/s
    float sky_from, sky_to;      // m under the plateau: the background goes from the cave's dark to the day over these
    Vector3 horizon, zenith;     // display-space sky colours
} DaySpec;


typedef struct FrameInput {
    float dt;                    // s, clamped to 0.1
    int width, height;
    Vector2 mouse;
    int mouse_seen;
    // scroll input, accumulated per frame and consumed by the next tick
    float wheel_px;              // px, + = down the article
    float drag_px;               // px of finger travel, + = finger moved down
    int touching;
    float key_em;                // em from arrow and page keys
    int jump;                    // -1 Home, +1 End
    // the walking input (prairie's): raw look counts from the page's pointer lock, and key states
    float mouse_dx, mouse_dy;    // counts, copied from window.__lookX / __lookY and cleared there
    enum KEYBINDS keys;          // held
    enum KEYBINDS pressed;       // went down since the last tick (kept until a tick consumes it)
    enum KEYBINDS released;      // went up since the last tick
    int pointer_locked;
    // A and D presses in the order they came, for the chains; a tick consumes them
    unsigned char esc_q[8];
    int esc_n;
    int reshackle;               // Enter went down this frame
    int torch;                   // F went down this frame: the handheld torch on / off
} FrameInput;

// The renderer's switches and tunables, raytrace_ps2_test's set with the sun replaced by the fire.
typedef struct Lighting {
    int hud;                // the U key: the readout and the toggle rows on top of the page
    float sky_gain;         // [chosen] share of the passage's dark radiance that reaches a surface
    float exposure;         // [chosen] ACES input scale
    int ray_step;           // index into DEFAULT_BOUNCE_RAYS; the R key cycles it
    int bounce;             // 1 traced bounce, 0 flat ambient; the B key flips it
    int bounce_div;         // bounce target is the framebuffer divided by this: 1 full, 2 half, 4 quarter; the H key cycles it
    int blur_mode;          // bounce filter: 0 off, 1 distance blur, 2 a-trous, 3 SVGF, 4 a-trous with the face stop; the N key cycles it
    int blur_radius_px;     // [chosen] distance blur: screen pixels each side, divided by bounce_div into bounce texels
    int atrous_passes;      // a-trous passes: step sizes 1, 2, 4, ... in bounce texels
    float atrous_sigma_n;   // a-trous normal edge stop, exponent on dot(centre, tap) normal
    float atrous_sigma_z;   // a-trous depth edge stop, in units of the per-step depth gradient
    float atrous_sigma_l;   // a-trous luminance edge stop; 0 disables the weight
    int noise_mode;         // bounce ray noise: 0 IGN, 1 legacy blue map, 2 shifted Hammersley; the G key cycles it
    int bounce_shadow_stride; // [chosen] 1 in this many bounce hits traces its fire shadow ray; 1 = all
    int path_trace;         // 1 replaces the one-bounce estimate with a multi-bounce path trace; the P key flips it
    int path_max_bounces;   // path trace: cosine continuations after the first bounce, NEE at every hit
    // The L key: the fire as a cluster of flame tongues (Fire.core_frac, FIRE_TONGUES), through
    // raytrace_ps2_test's light grid and, with Y, its reservoirs.
    int lights;
    float light_gain;       // [chosen] linear multiplier on the tongues' irradiance
    float light_cell;       // [chosen] light grid cell size, m
    // The O key: point fire or flame disc (Fire.radius).
    int soft_fire;
    // Full-frame TAA, X cycles 0-3 as in raytrace_ps2_test.
    int taa_mode;           // 0 off, 1 full-frame TAA, 2 variance-clip TAA, 3 MSAA + lighting accumulation
    int taa_history_max;    // mode 1: cap on the accumulated frames; also the floor on the new sample's weight
    float taa_depth_tol;    // reprojection is valid while the previous view distance agrees within this fraction
    float taa_blend;        // mode 2: weight of the current frame in the exponential history
    float taa_light_blend;  // mode 3: same, but only the shading is temporal so it can be deeper
    float taa_var_gamma;    // mode 2: variance clip half-width in standard deviations, in YCoCg
    float taa_edge_tol;     // mode 2: relative view-distance step that switches the history fetch to one texel
    float taa_edge_ratio;   // mode 3: second depth difference over the first; a plane ramps, a silhouette steps
    // The C key: bounce ray length cap.
    int ray_cap;
    float bounce_ray_max;   // [chosen] metres a bounce ray or path segment may travel before it counts as a miss
    // The M key: one mirror ray per pixel on the faces cave.c marks wet (Room.wet_refl, floor_refl).
    int reflections;
    // The Y key: importance sampling of the tongues, then ReSTIR spatial and temporal reuse.
    int light_sampling;     // 0 grid 4, 1 RIS over the cell's lights, 2 + spatial reuse, 3 + temporal reuse
    int light_ris_candidates; // [chosen] candidate lights a half-res reservoir draws each frame
    float light_ris_history;  // [chosen] cap on the samples a temporal reservoir may accumulate
    // The V key: per-vertex GI, baked once against the resting fire (the letters move, so they are
    // not in the bake).
    int vgi;
    int vgi_samples;        // rays per mesh vertex, one per pass over the mesh
    int vgi_budget;         // mesh vertices traced per frame, so one frame stays bounded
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
#define VGI_UNIT 11             // per-vertex bounce light, sampled by the world vertex shader
#define VGI_MAP_UNIT 12         // corner-to-vertex map, sampled by the same vertex shader
#define VGI_RAW_UNIT 13         // vertex-to-corner map, sampled by the per-vertex tracer
#define FACE_UNIT 14            // face id plane of the half-resolution bounce, sampled by the face-aware filter
#define FACE_MAP_UNIT 15        // corner-to-face map, sampled by the face pass's vertex shader
// Work list item 8: the per-corner reflection factor, read by the screen pass's vertex shader. That
// pass runs after the half target's filters, and the face-aware filter is the only program that
// samples FACE_UNIT, so the map borrows that slot and is bound just before the screen pass draws.
#define REFL_MAP_UNIT FACE_UNIT
// Work list item 3 reuses the two units the other passes leave alone: WebGL2 guarantees only 16
// texture units, and no single program samples a light grid, an a-trous aux plane and a variance
// texture at once. main.c rebinds the lights after the filter chain for the same reason.
#define LIGHT_GRID_UNIT 8       // light indices, one texel per grid cell
#define LIGHT_DATA_UNIT 9       // light records, two texels per light
// Work list item 9: the reservoir chain runs between the bounce filters and the screen pass, on
// targets it owns, and the screen pass reads its result afterwards. The chain's units are free at
// that point (no filter pass is in flight) and the result borrows the per-vertex vertex-light slot,
// which only a V sweep uses and a V sweep and the reservoir chain never run in the same mode. It
// must NOT borrow OBJ_GEO_UNIT: the letters' glyph trees sit there for every world pass.
#define RIS_AUX_UNIT AUX_UNIT   // this frame's half-res normal + view distance plane
#define RIS_SRC_UNIT VAR_UNIT   // the previous stage of the chain, sampled read-only
#define RIS_HIST_UNIT PRAUX_UNIT // last frame's reservoir, for the temporal merge
#define RIS_RES_UNIT VGI_UNIT   // the reservoir the screen pass reads
// The candidate stage needs the letters' top-level tree on a unit of its own, because it already
// reads the aux plane on RIS_AUX_UNIT. This slot's other user is the filter chain, which has
// finished by then, and the world pass rebinds it (the reflection map) before anything draws.
#define RIS_OBJ_DYN_UNIT FACE_UNIT
// The letters' two textures, bound by every world pass (draw.c draw_world). The per-vertex tracer
// that owns VGI_RAW_UNIT runs before the world pass and does not walk the letters; the aux plane
// on AUX_UNIT is a render target while the half pass draws, so its texture unit is free then.
#define OBJ_GEO_UNIT VGI_RAW_UNIT   // glyph node entries + glyph triangles
#define OBJ_DYN_UNIT AUX_UNIT       // top-level entries + instance records
// raytrace_ps2_test's motion-vector slot. The letters move only by the scroll, behind the camera,
// so nothing on screen moves and the resolves run with u_car_count 0.
#define MV_UNIT VGI_MAP_UNIT
// Work list item 5: the TAA resolve runs after every world pass in the frame and each of these
// units is rebound by the pass that samples it before that pass draws, so it borrows existing
// slots instead of asking WebGL2 for a 17th unit. Unit 0 is left alone: the resolve's own draw
// binds its colour target there through raylib.
#define TAA_CUR_UNIT HALF_UNIT  // this frame's composite
#define TAA_DEPTH_UNIT AUX_UNIT // this frame's depth texture
#define TAA_HIST_UNIT PRAUX_UNIT // previous accumulated colour, a = view distance
#define TAA_LEN_UNIT NOISE_UNIT  // previous accumulated frame count
// Halton camera jitter positions. Eight steps of the (2,3) sequence cover the pixel with a
// low-discrepancy pattern; the history keeps averaging past it with the per-frame noise seeds.
#define TAA_JITTER_STEPS 8

// Lit program per pass, the value of LIT_MODE inside lit.fs.
// LIT_HALF_AUX is LIT_HALF plus a second fragment output: the a-trous filter's normal plane.
// LIT_HALF_AUX_FACE also writes the face id plane (work list item 2) through lit_face.vs.
enum LitPass { LIT_INLINE, LIT_HALF, LIT_HALF_AUX, LIT_COMPOSITE, LIT_HALF_AUX_FACE };

// Uniform locations of one lit program. Out of Gpu so the per-vertex GI state can hold one.
struct Lit {
    Shader sh;
    int view_loc, trace_mode_loc, tri_count_loc, bounce_loc, nrays_loc, stride_loc, full_loc, blue_loc;
    int frame_loc;          // u_frame, nonzero only while SVGF is accumulating
    int path_bounces_loc;   // -1 in the one-bounce programs, which compile the uniform out
    int vgi_loc, vgi_map_loc, vgi_base_loc;   // per-vertex GI light, corner map, chunk base
    int face_base_loc;                        // u_face_base: this chunk's first corner, for the face map
    int vgi_ready_loc;                        // 0 while the light texture is missing
    int light_grid_loc, light_data_loc;       // light grid cell indices and the light records
    int light_origin_loc, light_cell_loc, light_dim_loc;   // the grid's cell space
    int fire_loc, fire_r_loc, flicker_loc;    // u_fire, u_fire_r (0 = point fire), u_flicker
    int exposure_loc;                         // u_exposure, set every frame (the day eases it)
    int day_dir_loc, day_sun_loc, day_sky_loc, hut_lo_loc, hut_hi_loc, day_ramp_loc;   // the sun (lit.fs dayLight)
    int torch_loc, torch_rgb_loc, torch_falloff_loc;   // u_torch, u_torch_rgb, u_torch_falloff (soften, range in, range out)
    int ray_max_loc;                          // u_ray_max: bounce ray distance cap, 0 = uncapped
    // The letters' walk (every world program is compiled with LIT_OBJECTS).
    int obj_geo_loc, obj_dyn_loc, obj_count_loc, obj_tri_base_loc, obj_inst_base_loc, text_loc;
    int vp_loc, inv_vp_loc;                // LIT_LETTERS: u_vp (the depth it writes) and u_inv_vp (the quad's far-plane points)
};

// Per-vertex bounce light (work list item 1). The scene is static and the bounce is view
// independent, so the tracer runs once per scene: every frame traces one budget slice of welded
// mesh vertices until each vertex holds vgi_samples samples, then the sweep stops for good.
typedef struct VgiAccum {
    RenderTexture2D accum;  // RGBA16F, DATA_TEX_W wide: rgb radiance sum, a = samples taken
    Texture2D map;          // R32F, one texel per mesh corner: the welded vertex slot it joins
    Texture2D raw;          // R32F, one texel per welded slot: a mesh corner that owns it
    int slots;              // welded vertex count
    int rows;               // accum height, in DATA_TEX_W texels per row
    int pass;               // samples taken so far, also the elevation stratum of the next one
    int row;                // next row of the current pass
    int ready;              // 1 once every vertex holds every sample
    Shader trace;           // one bounce per slot, additively accumulated (vgi_accum.fs)
    Shader trace_night;     // same source against the dusk sky (work list item 3)
    int pass_loc, row0_loc, rows_loc, count_loc, samples_loc, raw_loc, tri_count_loc, trace_mode_loc;
    int sun_loc, sky_loc, fire_loc;
} VgiAccum;

// Work list item 3: many small lights. One light per emissive face the generator emits, sampled by
// the shading pass as a point: lamp heads and windows are small, and one visibility ray is exact
// for a point, so no light is noisier than the others.
#define LIGHT_GRID_K 4          // lights per grid cell, unrolled in lit.fs
#define LIGHT_PROP_K 8          // work list item 9: lights per cell in the reservoir's proposal grid
#define LIGHT_TEX_W 4096        // texels per row of the light data texture (DATA_TEX_W)

typedef struct Light {
    Vector3 pos;
    Vector3 rgb;        // linear radiance * emitter area * the emitter's colour, so a big window reads brighter
} Light;

typedef struct LightGrid {
    Light *items;       // heap: the fire's tongues (light.c)
    int count;          // lights recorded for this scene
    int cap;
    Texture2D index;    // RGBA32F: one texel per cell, LIGHT_GRID_K indices into data, -1 = none
    Texture2D data;     // RGBA32F: two texels per light, (pos, 0) (intensity rgb, 0)
    // Work list item 9: the reservoir's proposal grid. The same cave cells as the shading grid,
    // but the eight nearest lights to a cell instead of four, so a light past the fourth still has
    // a way into the estimate. Two RGBA32F texels a cell, four lanes each; the shading grid above
    // stays at four and is not touched.
    Texture2D prop;
    int w, h;           // index texture size, one texel per grid cell
    float origin_x;     // world xz of cell (0, 0)
    float origin_z;
    float cell;         // cell size, m
    int uniforms_dirty; // set by light_build so light_bind publishes the grid constants once
} LightGrid;

// An a-trous program and the uniform locations of its variant. face_loc is -1 in the plain one.
typedef struct AtrousFilter {
    Shader sh;
    int aux_loc, var_loc, face_loc, step_loc, sigma_n_loc, sigma_z_loc, sigma_l_loc, use_var_loc, sigma_v_loc;
} AtrousFilter;

// Work list item 9: reservoir-based sampling of the item-3 lights. One RGBA32F texel per bounce
// texel carries (light index, W, samples, view distance): the light the last stage chose, the
// weight that turns its shading into the full sum over the lights, how many candidates it stands
// for, and the surface distance the temporal test compares. Three passes build it at the bounce
// target's resolution: candidates, 3x3 spatial reuse, then temporal reuse through the previous
// frame's view-projection. The screen pass adds the winning light's contribution at full res with
// one shadow ray. Mode 0 draws the grid program, so this whole chain is dead while it is off.
typedef struct Ris {
    Shader gen;         // draw candidate lights per bounce texel (ris_gen.fs)
    Shader spatial;     // merge the 3x3 reservoirs (ris_spatial.fs)
    Shader temporal;    // merge last frame's reprojected reservoir (ris_temporal.fs)
    struct RisLoc {
        int aux, src, hist, data, prop, count, inv_vp, eye, prev_vp, prev_eye, has_hist, frame, m_max;
        int origin, cell, dim;               // the cave cell space of the proposal grid
        int nodes, tris, trace_mode, tri_count;   // the candidate stage's shadow rays
        int obj_geo, obj_dyn, obj_count, obj_tri_base, obj_inst_base, text;   // the letters, -1 in the reuse stages
    } loc[3];                   // one per stage: uniform locations are per-program
    RenderTexture2D gen_tex;
    RenderTexture2D spatial_tex;
    RenderTexture2D hist[2];    // previous frames, ping-pong: the pass never samples its own target
    Texture2D result;           // the stage this frame's screen pass samples
    int hist_index;
    int hist_valid;             // clear after a reset, so temporal reuse starts from this frame
    int frame;                  // per-frame seed; advances only while temporal reuse is on
    int ready;                  // 1 once the RIS screen programs exist
    int ran;                    // 1 while the screen programs must be the RIS variants
    Matrix prev_vp;             // previous frame's jittered view-projection, for the reprojection
    Vector3 prev_eye;
} Ris;

// Uniform locations of the temporal resolves (work list item 5 and its two successors on X).
// alpha/gamma/edge are only present in modes 2 and 3; GetShaderLocation returns -1 for a name a
// program does not declare, and SetShaderValue ignores -1.
typedef struct TaaLoc {
    int cur_loc, depth_loc, hist_loc, len_loc, inv_vp_loc, prev_vp_loc;
    int eye_loc, prev_eye_loc, has_history_loc, history_max_loc, depth_tol_loc;
    int cars_loc, car_count_loc;   // work list item 10: the instance records the resolve reads
    int alpha_loc, gamma_loc, edge_loc, ratio_loc;   // work list item 12: mode 2/3 tunables
} TaaLoc;

typedef struct Gpu {
    // Once the chains are broken the letters are drawn too: a view-covering quad whose fragments
    // trace the primary ray into the letters' trees, shade the hit like any surface, and write its
    // depth. Two programs (the plain and the L set), compiled on the first escape.
    struct Lit lit_letters[4];   // [lights * 2 + path_trace]
    Model letters_quad;
    int letters_failed;
    Model sky;              // cube, 900
    Shader sh_sky;
    int view_loc_sky;
    Shader sh_depth;        // world depth prepass: lit.vs with an empty fragment body
    Shader sh_depth_face;   // same prepass with lit_face.vs, so the face pass's EQUAL depth matches exactly
    int depth_face_base_loc;
    // Work list item 8: the per-vertex GI pass needed its own prepass too. Its vertex shader gained a
    // fetch, and one extra fetch is enough to move gl_Position by an ulp on Metal, which fails the
    // EQUAL depth test in horizontal stripes (work list item 2 found the same trap for the face pass).
    Shader sh_depth_vgi_refl;
    int depth_vgi_refl_base_loc;
    // The world: traced fire shadow, traced bounce, sky. One program per pass (LIT_INLINE,
    // LIT_HALF, LIT_HALF_AUX, LIT_COMPOSITE), each compiled with only its own path so the
    // half-res bounce does not carry the composite's registers and the composite does not
    // carry the trace loop's. LIT_HALF_AUX only exists for the a-trous denoiser's normal plane.
    struct Lit lit[4];
    // One-bounce programs above, multi-bounce path programs below. Keeping both compiled means the
    // P-off shaders are the exact ones from before, so their cost and image do not move.
    struct Lit lit_path[4];
    // Work list item 1: the inline pass with the per-vertex bounce instead of the per-pixel one.
    struct Lit lit_vgi;
    VgiAccum vgi;
    // Work list item 2: the half-res pass that also writes the face id plane, in one-bounce and
    // path forms. Only the face-aware filter selects them, so the other programs never see the
    // extra attribute or the third attachment.
    struct Lit lit_face;
    struct Lit lit_path_face;
    // Work list item 3: every world program above compiled a second time against the dusk sky and
    // the tongues' light grid (shaders/night.fs is a splice point, and u_sun is a constant per
    // program). A second compile keeps every day program byte for byte the one it was.
    struct Lit lit_night[4];
    struct Lit lit_path_night[4];
    struct Lit lit_vgi_night;
    struct Lit lit_face_night;
    struct Lit lit_path_face_night;
    // Work list item 8: the screen passes with the mirror ray, one per pass the screen can be drawn
    // with (composite, inline, per-vertex inline) in day and dusk form. They are compiled on the
    // first M toggle, so a page that never asks for reflections never pays for them, and the
    // programs the off path draws are byte for byte the ones it drew before.
    struct Lit lit_refl;
    struct Lit lit_inline_refl;
    struct Lit lit_vgi_refl;
    struct Lit lit_refl_night;
    struct Lit lit_inline_refl_night;
    struct Lit lit_vgi_refl_night;
    Texture2D refl_map;     // R32F, one texel per mesh corner: its flat face's reflection factor
    int refl_ready;         // 1 once the six programs above exist
    Shader sh_sky_night;
    int view_loc_sky_night;
    LightGrid light_grid;
    // Work list item 9: the RIS reservoir chain and the two dusk screen programs it feeds. The
    // programs compile on the first Y press that asks for a sampling mode, so a page that never
    // does keeps its exact startup compile and its exact grid image.
    Ris ris;
    struct Lit lit_ris;         // composite pass reading the reservoir
    struct Lit lit_refl_ris;    // the same with the work list item 8 mirror ray
    Texture2D face_map;     // R32F, one texel per mesh corner: its flat face id (work list item 2)
    Texture2D blue;         // R8 BLUE_NOISE_SIZE square, built by noise.c
    Texture2D blue2;        // RGBA8: two 16-bit rank maps packed low byte / high byte, for the 2D jitter
    RenderTexture2D half;   // RGBA16F: rgb bounce light, a = view distance for the edge-aware upsample
    Texture2D half_aux;     // RGBA16F second attachment of half: rgb normal, a view distance (0 = no geometry)
    Texture2D half_face;    // R32F third attachment of half: the flat face id, exact below 2^24
    int half_face_attached; // 1 while the face plane is attached to the half framebuffer
    RenderTexture2D half_tmp; // a-trous / blur scratch, never the filter destination back into half
    RenderTexture2D half_alt; // second a-trous scratch, so no pass samples its own target
    Shader sh_blur;
    int blur_dir_loc;
    int blur_radius_loc;
    AtrousFilter atrous;      // plain a-trous: the exact program of the other filter modes
    AtrousFilter atrous_face; // same source with ATROUS_FACE: rejects taps on another flat face
    // SVGF: temporal pass plus the variance-guided a-trous variant. The history and its
    // luminance moments ping-pong, so the pass that writes a frame never samples it.
    Shader sh_temporal;
    struct TemporalLoc {
        int cur_loc, aux_loc, prev_aux_loc, hist_loc, moments_loc;
        int inv_vp_loc, prev_vp_loc, eye_loc, prev_eye_loc;
        int has_history_loc, alpha_loc, hist_max_loc, reject_loc, reset_loc, moment_loc, var_floor_loc, depth_loc, normal_loc;
        int cars_loc, car_count_loc;   // work list item 10: the instance records the resolve reads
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
    // Work list item 5: full-frame TAA. taa_cur is the frame the world pass renders into while the
    // toggle is on; its depth is a texture, so the resolve can unproject each pixel instead of
    // carrying a distance plane through every world program. Two history slots ping-pong: colour
    // with the view distance in alpha, and the accumulated frame count in a second attachment.
    RenderTexture2D taa_cur;   // RGBA16F colour + sampleable depth texture, full res
    RenderTexture2D taa_hist[2];
    Texture2D taa_len[2];      // R32F attachment 1 of each history slot: accumulated frame count
    int taa_index;             // history slot holding the latest resolved frame
    int taa_valid;             // clear after a reset, so the next resolve starts from the current sample
    int taa_frame;             // steps the Halton jitter and, through u_frame, every per-pixel noise seed
    Matrix taa_prev_vp;        // previous frame's jittered view-projection
    Vector3 taa_prev_eye;
    Shader sh_taa;             // resolve: reproject, clamp to the current 3x3, blend
    Shader sh_taa_blit;        // resolved frame to the screen, alpha forced opaque
    // Work list item 12: X mode 2's resolve (variance clip + Catmull-Rom history) and mode 3's
    // (MSAA frame, geometry edges taken from the current frame). Compiled on the first press that
    // selects the mode, so a page that never leaves mode 0 or 1 keeps work list item 5's startup.
    Shader sh_taa2;
    Shader sh_taa_msaa;
    TaaLoc taa2;
    TaaLoc taa_msaa;
    unsigned int msaa_fbo;     // X mode 3: 4x MSAA colour + depth renderbuffers, resolved into taa_cur
    unsigned int msaa_color;
    unsigned int msaa_depth;
    int msaa_w, msaa_h;
    TaaLoc taa;
} Gpu;

typedef struct Trace {
    enum TraceMode mode;    // T cycles BVH, brute force, off
    int preset;             // index into DEFAULT_SCENE_PRESETS
} Trace;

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
    FrameInput input;
    Player player;
    SourceMouse mouse;
    MoveParams params;
    MoveState move;
    Dash dash;
    Air air;
    Slide slide;
    Mantle mantle;
    Colliders solids;
    ShellSpec shell_spec;
    TorchSpec torch_spec;
    Torch torch;
    ExitSpec exit_spec;
    LadderParams lad_p;
    DaySpec day_spec;
    Exit way;
    Ladder lad;
    float day;                   // 0..1, how daylight-adapted the eye is
    Shell shell;
    EscapeParams esc_p;
    Escape esc;
    View view;
    Room room;
    Page page;
    Scroll scroll;
    Fire fire;
    Text text;
    CaveSpec spec;
    World world;
    Bvh bvh;
    Trace trace;
    Lighting light;
    Frame frame;
    Perf perf;
    Gpu gpu;
    float tick_dt;
    float accum;
} Scene;

#endif // SCENE_H
