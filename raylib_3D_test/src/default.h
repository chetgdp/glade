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

// Sun radiance is linear and warm; the sky fill only has to keep shadowed faces readable.
static const Lighting DEFAULT_LIGHTING = {
    .sun = { 14.0f, 11.2f, 7.5f },
    .sky_gain = 1.0f,
    .exposure = 1.6f,
    .bounce_rays = 64,
    .bounce = 1,
    .half_res = 1,
    .blur = 1,
    .blur_radius = 4,
};

#endif // DEFAULT_H
