// scene.h
// the data structures. Read from the output end: the viewer reads the wall (Room), lit by one
// light (Fire) and darkened where the page held before the fire (Page) blocks it.
#ifndef SCENE_H
#define SCENE_H

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <emscripten/emscripten.h>
#include <math.h>

// World axes: +x right, +y up, +z from the wall toward the viewer. The wall is the plane z = 0.
// Order along z: wall (0) < page plane (occ_z) < fire (fire.base.z) < camera.

typedef struct Room {
    float wall_w, wall_h;        // m, the wall quad, centered on x = 0, from y = 0 up
    float floor_d;               // m, floor depth from the wall toward the viewer
    Vector3 wall_albedo;         // linear rgb
    Vector3 floor_albedo;
    float wall_rock, floor_rock; // bump strength of the procedural rock
    Vector3 ambient;             // linear rgb, the only light besides the fire
    float exposure;              // tone map: 1 - exp(-x * exposure)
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

// The occluder: a framed sheet of cut-out text on two poles, carried in front of the fire.
// Sizes are given as the shadow on the wall; the sheet is that, divided by the shadow scale.
// The mask (one RenderTexture, redrawn each frame) is the totality of what blocks the fire.
typedef struct Page {
    const char *src;             // the article, UTF-8; "# " title, "## " subtitle, blank line = new paragraph
    int src_len;
    float em_max;                // m, body em of the shadow on the wall where the screen is wide enough
    float min_col_em;            // em, narrowest column; narrow screens shrink em to keep it
    float line_h;                // em, body line pitch
    float para_gap;              // em, extra space after a paragraph
    float title_em, subtitle_em; // em
    float max_col_em;            // em, widest column (measure)
    float col_fill;              // column width as a fraction of the visible wall width
    float pad_em;                // em, space between the column and the frame
    float win_y0, win_h;         // m on the wall: bottom and height of the text window
    float frame_em;              // em, frame border
    float pole_w;                // m on the wall
    float shadow_scale;          // wall size / sheet size; sets occ_z
    int mask_em_px;              // mask texels per body em
    Vector3 albedo;              // linear rgb of the sheet
    Font body, title;
    // layout, from fit_layout
    float em;                    // m, body em on the wall for this screen
    char buf[LINE_BUF];
    Line lines[MAX_LINES];
    int count;
    float total_em;              // em, article height
    float col_em;                // em, column width
    float win_em;                // em, window height
    // sheet geometry, from fit_layout
    float occ_z;                 // m, sheet plane distance from the wall
    float x0, w, h;              // m, sheet plane rect: x0..x0 + w, y 0..h (the poles reach the floor)
    float ppm;                   // mask texels per sheet metre
    float px_em;                 // mask texels per body em
    Rectangle win_px, frame_px;  // in mask texels, y down from the top
    float pole_x_px[2], pole_w_px;
    RenderTexture2D mask;        // r = solid; v = 1 at the top of the sheet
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
    float page_frac;             // window fraction per PageUp/PageDown/Space
} Scroll;

typedef struct Light {
    Vector3 pos;                 // m, centroid of the flame's light
    Vector3 color;               // linear rgb times intensity
    float level;                 // 0..1 flicker value, also drives the flame visual
} Light;

typedef struct Fire {
    Vector3 base;                // m, center of the fire bed on the floor
    float light_y;               // m, light centroid above the base
    Vector2 flame_half;          // m, half extents (x, y) of the light-emitting ellipse; sets the penumbra
    Vector2 flame_size;          // m, width and height of the drawn flame quad
    float intensity;
    float flicker_depth;         // intensity varies by +- depth/2
    Vector3 col_low, col_high;   // linear rgb at level 0 and 1 (colour temperature)
    Vector2 sway;                // m, max centroid shift (x, y); the shadow moves (scale - 1) times this
    float rate;                  // noise time scale
    double t;                    // s, flicker clock
    Light prev, now;
} Fire;

#define MAX_EMBERS 96

typedef struct Embers {
    Vector3 pos[MAX_EMBERS];
    Vector3 vel[MAX_EMBERS];
    float life[MAX_EMBERS];      // s left; <= 0 is a free slot
    float rate, spawn_accum, lifetime, rise, drag, size;
    unsigned int rng;            // xorshift state, deterministic
} Embers;

// A long lens from far back stacks wall, sheet and fire on screen, so the sheet never covers its shadow.
typedef struct View {
    Vector3 eye;                 // m, rest position
    Vector3 target;
    float fovy;                  // deg, fixed; the horizontal fov follows the aspect
    Vector2 sway;                // m, eye offset at the canvas edges (x, y)
    float follow;                // 1/s
    // from fit_layout
    float visible_w;             // m of wall across the screen
    float px_per_m;              // screen px per wall metre
    int fit_w, fit_h;            // screen size the layout was fitted to
    // state
    Vector2 aim;                 // -1..1, mouse over the canvas
    Vector2 off_prev, off;
} View;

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
} FrameInput;

typedef struct Gpu {
    Shader lit;                  // wall, floor and sheet: firelight with the soft shadow of the sheet
    Shader flame;
    Model wall, floor, sheet;    // sheet: unit quad, scaled to the plane rect
    Texture2D spark, vignette;
    int loc_albedo, loc_light, loc_flame_half, loc_light_col, loc_occ, loc_occ_z, loc_self, loc_ambient, loc_exposure, loc_rock;
    int loc_f_time, loc_f_level;
} Gpu;

typedef struct Scene {
    FrameInput input;
    View view;
    Room room;
    Page page;
    Scroll scroll;
    Fire fire;
    Embers embers;
    Gpu gpu;
    float tick_dt;
    float accum;
    int ticks;
    int frames;
} Scene;

#endif // SCENE_H
