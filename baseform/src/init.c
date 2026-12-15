// init.c
// the GameState definition and the one-time startup sequence.
#include "game.h"
#include "coremath/cm_math.h"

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
    .trace = { .mode = TRACE_BVH, .preset = DEFAULT_SCENE_PRESET },
    // No jump pads: the town is the level, and their arrows would point at nothing.
    .pads = { .count = 0 },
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
        float v0 = dist * k / (1.0f - cr_expf(-k * T));   // horizontal speed that still covers dist under air drag
        jp->launch = (Vector3){ dx / dist * v0, vy, dz / dist * v0 };
    }
    g.buildings.player_radius = 0.4f;
    g.sky.hour = DEFAULT_SKY.start_hour;
    g.sky.sun_step = DEFAULT_SUN_STEP;
}
