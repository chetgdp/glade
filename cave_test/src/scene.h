// scene.h
// the data structures. Read from the output end: the viewer sees the wall (Room),
// lit by one light (Fire) and darkened where the occluder plane (Letters) blocks it.
#ifndef SCENE_H
#define SCENE_H

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <emscripten/emscripten.h>
#include <math.h>

// World axes: +x right, +y up, +z from the wall toward the viewer. The wall is the plane z = 0.
// Order along z: wall (0) < letters (occ_z) < fire (fire.base.z) < camera.

typedef struct Room {
    float wall_w, wall_h;        // m, the wall quad, centered on x = 0, from y = 0 up
    float floor_d;               // m, floor depth from the wall toward the viewer
    Vector3 wall_albedo;         // linear rgb
    Vector3 floor_albedo;
    Vector3 ambient;             // linear rgb, the only light besides the fire
    float exposure;              // tone map: 1 - exp(-x * exposure)
} Room;

// The occluder: one plane at z = occ_z holding the letters, each raised on a stick.
// The mask is the totality of what blocks the fire. Its texels are 1 where solid.
typedef struct Letters {
    const char *text;
    float occ_z;                 // m, plane distance from the wall
    float em_m;                  // m, font size (one em) on the plane
    float lift;                  // m, letter baseline above the floor
    float stick_w;               // m, width of the stick under each letter
    float side_margin;           // m, empty plane past the first and last letter
    float spacing_em;            // letter spacing in em
    int font_px;                 // px per em in the mask
    Vector3 albedo;              // linear rgb of the cut-outs
    // filled by init
    Texture2D mask;              // alpha = solid; row 0 is the top of the plane
    float x0, w, h;              // m, plane rect: x from x0 to x0 + w, y from 0 to h
} Letters;

// One light, an area light: the flame's glowing volume, approximated as an ellipse facing the wall.
typedef struct Light {
    Vector3 pos;                 // m, centroid of the flame's light
    Vector3 color;               // linear rgb times intensity (W-ish units, tuned by eye)
    float level;                 // 0..1 flicker value, also drives the flame visual
} Light;

typedef struct Fire {
    Vector3 base;                // m, center of the fire bed on the floor
    float light_y;               // m, light centroid above the base
    Vector2 flame_half;          // m, half extents (x, y) of the light-emitting ellipse; sets the penumbra
    Vector2 flame_size;          // m, width and height of the drawn flame quad
    float intensity;             // mean light intensity
    float flicker_depth;         // intensity varies by +- depth/2
    Vector3 col_low, col_high;   // linear rgb at level 0 and 1 (color temperature)
    Vector2 sway;                // m, max centroid shift (x, y)
    float rate;                  // noise time scale
    // state, written by the 64 Hz tick
    double t;                    // s, flicker clock
    Light prev, now;             // light at the previous and current tick, for interpolation
} Fire;

#define MAX_EMBERS 96

// Sparks rising off the fire. Struct of arrays: the tick walks each column.
typedef struct Embers {
    Vector3 pos[MAX_EMBERS];
    Vector3 vel[MAX_EMBERS];
    float life[MAX_EMBERS];      // s left; <= 0 is a free slot
    float rate;                  // spawned per second
    float spawn_accum;
    float lifetime;              // s
    float rise;                  // m/s^2 buoyancy
    float drag;                  // 1/s
    float size;                  // m
    unsigned int rng;            // xorshift state, deterministic
} Embers;

// Fixed framing with a gentle mouse sway around the target. No pointer lock.
typedef struct View {
    Vector3 eye;                 // m, rest position
    Vector3 target;
    float min_fov_h;             // deg, horizontal fov kept at least this wide
    float min_fov_v;             // deg
    Vector2 sway;                // m, eye offset at the canvas edges (x, y)
    float follow;                // 1/s, how fast the sway follows the mouse
    // state
    Vector2 aim;                 // -1..1, mouse over the canvas, (0,0) until the mouse moves
    Vector2 off_prev, off;       // sway offset at the previous and current tick
    float fovy;                  // deg, set from the aspect each frame
} View;

typedef struct FrameInput {
    float dt;                    // s, clamped to 0.1
    int width, height;
    Vector2 mouse;               // px
    int mouse_seen;
} FrameInput;

typedef struct Gpu {
    Shader lit;                  // wall, floor and letters: firelight with the soft letter shadow
    Shader flame;                // additive flame billboard
    Model wall, floor, letters;
    Texture2D spark;             // radial dot for embers
    Texture2D vignette;          // radial black, drawn over the frame
    int loc_albedo, loc_light, loc_flame_half, loc_light_col, loc_occ, loc_occ_z, loc_self, loc_ambient, loc_exposure, loc_rock;
    int loc_f_time, loc_f_level;
} Gpu;

typedef struct Scene {
    FrameInput input;
    View view;
    Room room;
    Letters letters;
    Fire fire;
    Embers embers;
    Gpu gpu;
    float tick_dt;               // s
    float accum;                 // s of sim time not yet ticked
    int ticks;
    int frames;
} Scene;

#endif // SCENE_H
