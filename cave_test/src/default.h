// default.h
// every tunable, with a provenance tag on each entry.
//   [doc]     a documented number, source named
//   [derived] computed from other values
//   [chosen]  no source; picked by eye for this scene
#ifndef DEFAULT_H
#define DEFAULT_H

#include "scene.h"

// The article is a data file: cave_test/article.txt, compiled in with #embed (see init.c).
// Swap the file to put other words on the wall.

#define TICK_DT (1.0f / 64.0f)                   // [chosen] same 64 Hz sim tick as raylib_3D_test

static const Room DEFAULT_ROOM = {
    .wall_w = 22.0f, .wall_h = 8.0f,             // [chosen] wider than the falloff, so its edges stay dark
    .floor_d = 16.0f,                            // [chosen]
    .wall_albedo  = { 0.45f, 0.37f, 0.30f },     // [chosen] pale limestone
    .floor_albedo = { 0.22f, 0.18f, 0.15f },     // [chosen] packed earth
    .wall_rock = 0.012f, .floor_rock = 0.05f,    // [chosen] the wall stays smooth enough to read on
    .ambient = { 0.010f, 0.011f, 0.016f },       // [chosen] faint cold fill
    .exposure = 1.0f,                            // [chosen]
};

// Legibility sets most of these. Body em on the wall is up to 0.115 m; the camera fit puts ~17-20 px
// per em on screen at any aspect. Penumbra on the wall = flame_half * (shadow_scale - 1), kept under a stroke width.
static const Page DEFAULT_PAGE = {
    .em_max = 0.115f,                            // [chosen] ~20 screen px per em after the camera fit
    .min_col_em = 17.0f,                         // [chosen] ~34 characters a line on a phone, ~17 px per em
    .line_h = 1.45f,                             // [chosen]
    .para_gap = 0.55f,                           // [chosen]
    .title_em = 1.9f, .subtitle_em = 0.85f,      // [chosen]
    .max_col_em = 30.0f,                         // [chosen] ~60 characters a line, a comfortable measure
    .col_fill = 0.84f,                           // [chosen] narrow screens get a narrower column first, then smaller text
    .pad_em = 0.7f,                              // [chosen]
    .win_y0 = 1.0f, .win_h = 2.0f,               // [chosen] window ~12 body lines tall
    .frame_em = 0.55f,                           // [chosen]
    .pole_w = 0.07f,                             // [chosen]
    .shadow_scale = 3.0f,                        // [chosen] occ_z = base.z * (scale - 1) / scale [derived]
    .mask_em_px = 40,                            // [chosen] ~2.3 mask texels per screen px at the wall
    .albedo = { 0.06f, 0.04f, 0.028f },          // [chosen] dark wood
};

static const Scroll DEFAULT_SCROLL = {
    .follow = 12.0f,                             // [chosen] glide time ~0.1 s
    .fling = 0.35f,                              // [chosen]
    .wheel_gain = 1.0f,                          // [chosen] wheel px map 1:1 onto wall px
    .key_lines = 2.0f,                           // [chosen]
    .page_frac = 0.85f,                          // [chosen] a page keeps one or two lines of context
};

static const Fire DEFAULT_FIRE = {
    .base = { 0.0f, 0.0f, 3.4f },                // [chosen]
    .light_y = 0.30f,                            // [chosen] below the sheet, so the shadow rises up the wall
    .flame_half = { 0.003f, 0.0045f },           // [chosen] wall penumbra ~0.6 x 0.9 cm, under the ~1.2 cm body stroke
    .flame_size = { 0.75f, 1.05f },              // [chosen] drawn flame quad
    .intensity = 8.0f,                           // [chosen] tuned by eye with exposure 1
    .flicker_depth = 0.55f,                      // [chosen]
    .col_low  = { 1.00f, 0.20f, 0.030f },        // [doc] ~1700 K blackbody in linear sRGB (firelight 1700-1900 K)
    .col_high = { 1.00f, 0.36f, 0.085f },        // [doc] ~2100 K blackbody in linear sRGB
    .sway = { 0.005f, 0.005f },                  // [chosen] the text waves ~1 cm on the wall: alive, still readable
    .rate = 1.0f,                                // [chosen] noise octaves are 0.9, 2.6 and 10 Hz;
                                                 //   10 Hz is the puffing of a ~0.2 m pool fire, f = 1.5 / sqrt(D) (Cetegen & Ahmed 1993)
};

static const Embers DEFAULT_EMBERS = {
    .rate = 9.0f, .lifetime = 2.2f, .rise = 1.1f, .drag = 1.4f, .size = 0.022f,   // [chosen]
    .rng = 0x9E3779B9u,                          // [chosen] seed
};

static const View DEFAULT_VIEW = {
    .eye = { -1.0f, 2.6f, 14.0f },               // [chosen] far back: the long lens stacks wall, sheet, fire
    .target = { 0.0f, 1.05f, 0.0f },             // [chosen]
    .fovy = 19.0f,                               // [chosen] wall window on top, sheet below, fire at the bottom
    .sway = { 0.35f, 0.15f },                    // [chosen] gentle, so reading is not disturbed
    .follow = 2.0f,                              // [chosen]
};

#endif // DEFAULT_H
