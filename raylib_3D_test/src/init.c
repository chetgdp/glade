// init.c
// the GameState definition and the one-time startup sequence.
#include "game.h"

Scene g = {
    .player = { .feet = { 0.0f, 0.0f, 0.0f }, .eye_h = 1.7f, .yaw = 0.0f, .pitch = 0.10f },
    .mouse = {
        .m_filter = 0.0f,
        .customaccel = 0,
        .sensitivity = 1.0f,
        .m_yaw = 0.022f,
        .m_pitch = 0.022f,
        .cl_pitchdown = 89.0f,
        .cl_pitchup = 89.0f,
    },
    .view = { .default_fov = 90.0f, .aspect = 1.0f },
    .params = DEFAULT_MOVE_PARAMS,
    .light = DEFAULT_LIGHTING,
    .move = { .mode = MODE_WALK, .grounded = 1, .stamina = 3.0f },
    .air = { .last_crouch_tick = -100000 },
    // A small farmstead ahead in -Z (spawn looks down -Z at yaw 0).
    .buildings = {
        .player_radius = 0.4f,
        .count = 5,
        .items = {
            { { -4.0f, 3.5f, -34.0f }, { 10.0f,  7.0f, 16.0f }, { 150,  40,  30, 255 } },  // red barn
            { { 10.0f, 2.5f, -30.0f }, {  8.0f,  5.0f,  7.0f }, { 222, 214, 190, 255 } },  // pale farmhouse
            { { -15.0f, 1.75f, -24.0f }, { 5.0f, 3.5f,  5.0f }, { 128, 106,  80, 255 } },  // weathered wood shed
            { {  7.0f, 5.0f, -44.0f }, {  4.0f, 10.0f,  4.0f }, { 188, 186, 176, 255 } },  // pale silo block
            { {  4.0f, 2.0f, -17.0f }, {  4.0f,  4.0f,  4.0f }, { 112,  92,  68, 255 } },  // weathered wood hut
        },
    },
    .pads = {
        .count = 2,
        .items = {
            { { -4.0f, 0.0f, -10.0f }, 1.2f, { -4.0f, 7.0f, -34.0f }, 11.0f },   // onto the barn roof
            { { 11.0f, 0.0f, -38.0f }, 1.2f, {  7.0f, 10.0f, -44.0f }, 14.0f },  // onto the silo top
        },
    },
};

// Derived values: gravity from the documented jump, pad launch velocities from their arcs.
void InitGame(void) {
    MoveParams *p = &g.params;
    p->gravity = p->jump_speed * p->jump_speed / (2.0f * p->jump_height);
    g.player.prev_eye = eye_of(&g.player);
    for (int i = 0; i < g.pads.count; i++) {
        JumpPad *jp = &g.pads.items[i];
        float vy = sqrtf(2.0f * p->gravity * jp->apex);
        float T = vy / p->gravity + sqrtf(2.0f * (jp->apex - jp->target.y) / p->gravity);
        float dx = jp->target.x - jp->center.x, dz = jp->target.z - jp->center.z, dist = sqrtf(dx * dx + dz * dz);
        float k = p->air_drag;
        float v0 = dist * k / (1.0f - expf(-k * T));   // horizontal speed that still covers dist under air drag
        jp->launch = (Vector3){ dx / dist * v0, vy, dz / dist * v0 };
    }
}
