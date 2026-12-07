// scene.h
// the data structures. Read from the output end: the prisoner looks at the wall (Room). The wall
// is lit by one light (Fire) behind him, and darkened where the carried letters (Page) block it.
#ifndef SCENE_H
#define SCENE_H

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <emscripten/emscripten.h>
#include <math.h>

// World axes: +x right, +y up, +z from the wall toward the viewer. The wall is the plane z = 0.
// Order along z: wall (0) < prisoner's eye (view.eye.z) < letters (occ_z) < fire (fire.base.z).
// The camera is the prisoner: it faces -z, and the letters and the fire are behind it, never drawn.

typedef struct Room {
    float wall_w, wall_h;        // m, the wall quad, centered on x = 0, from y = 0 up
    float floor_d;               // m, floor depth from the wall toward the viewer
    Vector3 rock_lo, rock_hi;    // linear rgb, the rock's darkest and lightest tone
    Vector3 floor_albedo;
    float rock_scale;            // 1/m, size of the main rock features
    float rock_relief;           // m, height range of the rock; the raking firelight turns it into relief
    Vector4 rock_rect;           // m, x0, y0, w, h: the wall area baked at startup (covers every view)
    int rock_res_x, rock_res_y;  // texels of the bake
    float rock_cavity;           // 0..1, how much the low spots darken
    float strata;                // 0..1, strength of the horizontal bedding bands
    float floor_rock;            // bump strength of the floor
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

// The occluder: the letters themselves, cut out and carried on one plane at occ_z between the fire
// and the wall, with nothing joining them. The mask (one RenderTexture, redrawn each frame) holds only
// glyphs: it is the totality of what blocks the fire. Its rect on the plane is the part of the article
// whose shadow can land on the visible wall.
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
    float pad_em;                // em, mask margin left and right of the column
    float win_margin;            // extra window height beyond the screen, as a fraction of the screen
    float lead_frac;             // at scroll 0 the title starts this far down the window
    float end_frac;              // at the end the last line sits this far down the window
    int mask_em_px;              // mask texels per body em
    Font body, title;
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
    float ppm;                   // mask texels per plane metre
    float px_em;                 // mask texels per body em
    RenderTexture2D mask;        // r = solid; v = 1 at the top of the window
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

typedef struct Light {
    Vector3 pos;                 // m, centroid of the flame's light
    Vector3 color;               // linear rgb times intensity
    float level;                 // 0..1 flicker value
} Light;

// The fire is only a light: it is behind the prisoner. Its flicker is all he sees of it.
typedef struct Fire {
    Vector3 base;                // m, center of the fire bed on the floor
    float light_y;               // m, light centroid above the base
    Vector2 flame_half;          // m, half extents (x, y) of the light-emitting ellipse; sets the penumbra
    float intensity;
    float flicker_depth;         // intensity varies by +- depth/2
    Vector3 col_low, col_high;   // linear rgb at level 0 and 1 (colour temperature)
    Vector2 sway;                // m, max centroid shift (x, y); the shadow moves (scale - 1) times this
    float rate;                  // noise time scale
    double t;                    // s, flicker clock
    Light prev, now;
} Fire;

typedef struct View {
    Vector3 eye;                 // m, rest position: seated, facing the wall
    Vector3 target;              // m, a point on the wall; sets the slight upward look
    float fovy;                  // deg, fixed; the horizontal fov follows the aspect
    Vector2 sway;                // m, eye offset at the canvas edges (x, y)
    float follow;                // 1/s
    // from fit_layout
    float visible_w, visible_h;  // m of wall across and down the screen
    float px_per_m;              // screen px per wall metre
    int fit_w, fit_h;            // screen size the layout was fitted to
    // state
    Vector2 aim;                 // -1..1, mouse over the canvas
    Vector2 off_prev, off;
} View;

// Other prisoners seen from behind at the bottom edge, as soft dark shapes. Screen fractions.
#define MAX_HEADS 4
typedef struct Heads {
    int count;
    Vector2 at[MAX_HEADS];       // centre, x and y as fractions of the screen width and height
    Vector2 size[MAX_HEADS];     // half extents as fractions of the screen height
    float alpha;                 // opacity of the shapes
} Heads;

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
    Shader lit;                  // wall and floor: firelight with the soft shadow of the letters
    Model wall, floor;
    Texture2D head;
    RenderTexture2D rock;        // baked once: normal, tone, height
    int loc_light, loc_flame_half, loc_light_col, loc_occ, loc_occ_z, loc_ambient, loc_exposure;
    int loc_rock_lo, loc_rock_hi, loc_rock_p, loc_floor_albedo, loc_rock_rect, loc_relief, loc_eye, loc_res;
} Gpu;

typedef struct Scene {
    FrameInput input;
    View view;
    Room room;
    Page page;
    Scroll scroll;
    Fire fire;
    Heads heads;
    Gpu gpu;
    float tick_dt;
    float accum;
    int ticks;
    int frames;
} Scene;

#endif // SCENE_H
