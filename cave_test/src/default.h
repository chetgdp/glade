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
    .wall_w = 30.0f, .wall_h = 10.0f,            // [chosen] far wider than the view: the edges are never seen
    .floor_d = 16.0f,                            // [chosen]
    .rock_lo = { 0.16f, 0.125f, 0.10f },         // [chosen] shadowed rock
    .rock_hi = { 0.62f, 0.51f, 0.40f },          // [chosen] pale limestone
    .floor_albedo = { 0.20f, 0.16f, 0.13f },     // [chosen] packed earth
    .rock_scale = 2.6f,                          // [chosen] blocks ~0.7 m, layers ~0.45 m
    .rock_relief = 0.16f,                        // [chosen] 16 cm of relief: faces read under the raking light; the shadow ray uses half
    .rock_rect = { -5.0f, -0.5f, 10.0f, 5.0f },  // [chosen] past the widest view (desktop + sway) and the top of the text
    .rock_res_x = 2048, .rock_res_y = 1024,      // [derived] ~5 mm texels, finer than a screen pixel's ~3 mm only by 2x; 8 MB
    .rock_cavity = 0.35f,                        // [chosen]
    .strata = 0.35f,                             // [chosen] sedimentary bands, as in a limestone cave
    .floor_rock = 0.05f,                         // [chosen]
    .ambient = { 0.012f, 0.013f, 0.019f },       // [chosen] faint cold fill
    .exposure = 1.0f,                            // [chosen]
};

// Legibility sets most of these. Body em on the wall is up to 0.085 m; at 50 deg vertical fov from 2.6 m
// that is ~28 px per em at 1280x800, to make up for ET Book's smaller x-height. The penumbra on the wall is 2 * flame_half * occ_z / (fire.z - occ_z),
// kept under a stroke width (~0.1 em).
static const Page DEFAULT_PAGE = {
    .occ_z = 4.0f,                               // [chosen] between the prisoner (z 2.6) and the fire (z 6.5); scale 6.5 / 2.5 = 2.6 [derived]
    .em_max = 0.085f,                            // [chosen] a step up from 0.075: ET Book's x-height is smaller than Baskerville Bold
    .min_col_em = 17.0f,                         // [chosen] ~34 characters a line on a phone
    .line_h = 1.45f,                             // [chosen]
    .para_gap = 0.55f,                           // [chosen]
    .title_em = 1.9f, .subtitle_em = 0.85f,      // [chosen]
    .max_col_em = 30.0f,                         // [chosen] ~60 characters a line, a comfortable measure
    .col_fill = 0.84f,                           // [chosen] narrow screens get a narrower column first, then smaller text
    .pad_em = 1.0f,                              // [chosen]
    .win_margin = 0.3f,                          // [chosen] covers the tilt of the wall to the view
    .lead_frac = 0.30f,                          // [chosen] the title starts in the upper third
    .end_frac = 0.55f,                           // [chosen] the last line comes to rest near the middle
    .mask_em_px = 40,                            // [chosen] shrinks to fit 2048 texels
};

static const Scroll DEFAULT_SCROLL = {
    .follow = 12.0f,                             // [chosen] glide time ~0.1 s
    .fling = 0.35f,                              // [chosen]
    .wheel_gain = 1.0f,                          // [chosen] wheel px map 1:1 onto wall px
    .key_lines = 2.0f,                           // [chosen]
    .page_frac = 0.75f,                          // [chosen] a page keeps a quarter screen of context
};

static const Fire DEFAULT_FIRE = {
    .base = { -2.2f, 0.0f, 6.5f },               // [chosen] behind and to the left: raking light across the rock
    .light_y = 0.40f,                            // [chosen] below the letters, so the shadow rises up the wall
    .flame_half = { 0.0012f, 0.0018f },          // [chosen] wall penumbra ~4 x 6 mm: a fraction of a stroke, still soft; wider fades phone text
    .intensity = 42.0f,                          // [chosen] tuned by eye with exposure 1
    .flicker_depth = 0.55f,                      // [chosen]
    .col_low  = { 1.00f, 0.20f, 0.030f },        // [doc] ~1700 K blackbody in linear sRGB (firelight 1700-1900 K)
    .col_high = { 1.00f, 0.36f, 0.085f },        // [doc] ~2100 K blackbody in linear sRGB
    .sway = { 0.004f, 0.004f },                  // [chosen] the text waves ~0.6 cm on the wall: alive, still readable
    .rate = 1.0f,                                // [chosen] noise octaves are 0.9, 2.6 and 10 Hz;
                                                 //   10 Hz is the puffing of a ~0.2 m pool fire, f = 1.5 / sqrt(D) (Cetegen & Ahmed 1993)
};

static const View DEFAULT_VIEW = {
    .eye = { 0.0f, 1.0f, 2.6f },                 // [chosen] seated low, 2.6 m from the wall
    .target = { 0.0f, 1.30f, 0.0f },             // [chosen] a slight low angle: looks up ~6 deg, little keystone on the text
    .fovy = 50.0f,                               // [chosen]
    .sway = { 0.10f, 0.04f },                    // [chosen] chained: the head barely moves
    .follow = 2.0f,                              // [chosen]
};

// Two other prisoners, below the eye, seen from behind: just the tops of their heads at the bottom edge.
static const Heads DEFAULT_HEADS = {
    .count = 2,
    .at   = { { 0.10f, 1.09f }, { 0.93f, 1.10f } },   // [chosen] only the tops show, clear of the text
    .size = { { 0.15f, 0.13f }, { 0.13f, 0.12f } },   // [chosen]
    .alpha = 0.92f,                              // [chosen]
};

#endif // DEFAULT_H
