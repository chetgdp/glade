// default.h
// every tunable, with a provenance tag on each entry.
//   [doc]     a documented number, source named
//   [derived] computed from other values
//   [chosen]  no source; picked by eye for this scene
#ifndef DEFAULT_H
#define DEFAULT_H

#include "scene.h"

#define CAVE_TEXT "NOUSBASE"                     // [chosen] the words on the wall; any ASCII

#define TICK_DT (1.0f / 64.0f)                   // [chosen] same 64 Hz sim tick as raylib_3D_test

static const Room DEFAULT_ROOM = {
    .wall_w = 22.0f, .wall_h = 8.0f,             // [chosen] wider than the falloff, so its edges stay dark
    .floor_d = 14.0f,                            // [chosen]
    .wall_albedo  = { 0.45f, 0.37f, 0.30f },     // [chosen] pale limestone
    .floor_albedo = { 0.22f, 0.18f, 0.15f },     // [chosen] packed earth
    .ambient = { 0.010f, 0.011f, 0.016f },       // [chosen] faint cold fill, so the dark has some depth
    .exposure = 1.0f,                            // [chosen]
};

static const Letters DEFAULT_LETTERS = {
    .text = CAVE_TEXT,
    .occ_z = 1.9f,                               // [chosen] shadow scale and penumbra both grow as the plane nears the fire
    .em_m = 0.45f,                               // [chosen]
    .lift = 1.0f,                                // [chosen] carried high, like the figures shown above the low wall (Republic 514b)
    .stick_w = 0.025f,                           // [chosen]
    .side_margin = 0.05f,                        // [chosen]
    .spacing_em = 0.04f,                         // [chosen]
    .font_px = 192,                              // [chosen] mask resolution: 0.32 cm per texel at em 0.62 m
    .albedo = { 0.05f, 0.032f, 0.022f },          // [chosen] dark cut wood
};

static const Fire DEFAULT_FIRE = {
    .base = { 0.0f, 0.0f, 3.4f },                // [chosen] shadow scale = base.z / (base.z - occ_z) = 2.27x [derived]
    .light_y = 0.40f,                            // [chosen]
    .flame_half = { 0.045f, 0.07f },              // [chosen] area light; penumbra on the wall ~ flame_half * occ_z / (base.z - occ_z)
    .flame_size = { 1.0f, 1.5f },               // [chosen] drawn flame quad
    .intensity = 8.0f,                           // [chosen] tuned by eye with exposure 1
    .flicker_depth = 0.55f,                      // [chosen]
    .col_low  = { 1.00f, 0.20f, 0.030f },        // [doc] ~1700 K blackbody in linear sRGB (firelight 1700-1900 K)
    .col_high = { 1.00f, 0.36f, 0.085f },        // [doc] ~2100 K blackbody in linear sRGB
    .sway = { 0.05f, 0.05f },                    // [chosen] centroid wander; the shadows sway with it
    .rate = 1.0f,                                // [chosen] noise octaves below are 0.9, 2.6 and 10 Hz;
                                                 //   10 Hz is the puffing of a ~0.2 m pool fire, f = 1.5 / sqrt(D) (Cetegen & Ahmed 1993)
};

static const Embers DEFAULT_EMBERS = {
    .rate = 9.0f,                                // [chosen]
    .lifetime = 2.2f,                            // [chosen]
    .rise = 1.1f,                                // [chosen]
    .drag = 1.4f,                                // [chosen]
    .size = 0.018f,                              // [chosen]
    .rng = 0x9E3779B9u,                          // [chosen] seed
};

static const View DEFAULT_VIEW = {
    .eye = { -1.6f, 2.2f, 8.2f },                // [chosen] behind and above the fire, a little to the left
    .target = { 0.3f, 1.35f, 0.0f },             // [chosen] the middle of the shadow text
    .min_fov_h = 52.0f,                          // [chosen] the whole shadow line fits on narrow screens
    .min_fov_v = 38.0f,                          // [chosen]
    .sway = { 0.9f, 0.4f },                      // [chosen] gentle; mouse at the canvas edge
    .follow = 2.5f,                              // [chosen]
};

#endif // DEFAULT_H
