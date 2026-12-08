// default.h
// all tunable parameters, with provenance tags on each entry.
// Hero-dependent stats are Seven (hero_gigawatt), dash bucket 2. Not blended with other heroes.
#ifndef DEFAULT_H
#define DEFAULT_H

#include "scene.h"

static const MoveParams DEFAULT_MOVE_PARAMS = {
    .tick_dt = 1.0f / 64.0f,
    .move_speed = 6.7f, .sprint_speed = 1.8f, .crouch_speed = 4.8f,
    .sv_friction = 4.0f, .sv_stopspeed = 100.0f * HU, .sv_accelerate = 10.0f, .sv_airaccelerate = 10.0f,
    .air_speed_cap = 30.0f * HU, .air_drag = 0.2f,
    .jump_speed = 295.0f * HU, .jump_height = 60.0f * HU, .gravity = 0.0f,   // gravity set in init_movement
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
    .wall_launch_speed = 295.0f * HU,
    .mantle_max_h = 160.0f * HU, .mantle_reach = 0.6f, .mantle_glide_speed = 550.0f * HU,
};

// Town layouts for the 1-4 keys. The generator walks the blocks in a fixed order and stops when
// the next object would pass the budget, so each preset is one fixed triangle count.
// Preset 1 stays under BRUTE_FORCE_MAX_TRIS so brute force can run against the BVH on the same scene.
static const SceneSpec DEFAULT_SCENE_PRESETS[SCENE_PRESETS] = {
    { .triangle_budget = 1000,   .seed = 1, .blocks_x = 1, .blocks_z = 1, .block_size = 18.0f, .street_width = 8.0f, .ground_cell = 16.0f },  // [chosen]
    { .triangle_budget = 15000,  .seed = 1, .blocks_x = 2, .blocks_z = 2, .block_size = 18.0f, .street_width = 8.0f, .ground_cell = 8.0f },   // [chosen]
    { .triangle_budget = 60000,  .seed = 1, .blocks_x = 4, .blocks_z = 4, .block_size = 18.0f, .street_width = 8.0f, .ground_cell = 4.0f },   // [chosen]
    { .triangle_budget = 120000, .seed = 1, .blocks_x = 6, .blocks_z = 6, .block_size = 18.0f, .street_width = 8.0f, .ground_cell = 4.0f },   // [chosen] the PS2-scale target
};
#define DEFAULT_SCENE_PRESET 3   // [chosen]

// Flat albedo palette: few, saturated hues, so colour bounce reads once the tracer lands.
static const Color DEFAULT_PALETTE[] = {
    { 196,  92,  38, 255 },   // rust
    {  38, 110, 128, 255 },   // teal
    { 214, 176,  74, 255 },   // ochre
    {  96, 140,  72, 255 },   // moss
    { 206, 198, 176, 255 },   // bone
    {  58,  60,  72, 255 },   // charcoal
    { 148,  54,  60, 255 },   // brick
    {  62,  78, 150, 255 },   // cobalt
};

// Sun radiance is linear and warm; the sky fill only has to keep shadowed faces readable.
static const Lighting DEFAULT_LIGHTING = {
    .sun = { 14.0f, 11.2f, 7.5f },
    .sky_gain = 1.0f,
    .exposure = 1.6f,
    .ray_step = 4,
    .bounce = 1,
    .bounce_div = 2,
    .blur = 1,
    .blur_radius_px = 8,        // [chosen] hid the grain at 64 rays in raylib_3D_test (4 half-res texels)
    .blue_noise = 0,
    .bounce_shadow_stride = 1,  // [chosen] 1 = every bounce hit traces its shadow ray (exact); K key cycles 1/2/4/8/16/32
};

// Bounce rays per pixel the R key steps through: the counts step 4 of the spec measures.
static const int DEFAULT_BOUNCE_RAYS[] = { 1, 2, 4, 8, 16, 32, 64 };   // [chosen]
#define BOUNCE_RAY_STEPS ((int)(sizeof(DEFAULT_BOUNCE_RAYS) / sizeof(DEFAULT_BOUNCE_RAYS[0])))

#endif // DEFAULT_H
