// escape.h
// The chains: plain data and two pure functions, no raylib, so the counter can be tested alone.
// Alternating A and D builds progress; the same key twice counts once; progress drains when you stop.
#ifndef ESCAPE_H
#define ESCAPE_H

enum EscapeKey { ESC_KEY_NONE = 0, ESC_KEY_A = 1, ESC_KEY_D = 2 };

typedef struct EscapeParams {
    float presses_needed;        // alternating presses that break the chains
    float decay_delay;           // s after the last counted press before progress drains
    float decay_rate;            // progress (0..1) drained per second once it starts
    float shake_min, shake_max;  // m, tremor amplitude of the strain at progress 0 and 1
    float shake_hz;              // tremor frequency
    float kick_m;                // m, lateral jerk of the eye per counted press at full progress
    float kick_min_frac;         // share of kick_m a press gives at progress 0
    float kick_yaw_deg;          // deg, the same jerk as a turn of the head
    float kick_decay;            // 1/s, how fast the jerk springs back
    float roll_deg;              // deg, camera roll at full progress tremor
    float break_kick_m;          // m, the lurch when the chains give
    float break_shake_time;      // s, the shake that follows the break dies out over this
    float stand_rate;            // m/s the eye rises from seated to standing
    float fov_blend_time;        // s, the field of view opens from the seated 50 deg to the walking one
} EscapeParams;

typedef struct Escape {
    int free;                    // 1 once the chains are broken
    float progress;              // 0..1
    int last;                    // EscapeKey of the last counted press
    float since;                 // s since the last counted press
    float kick;                  // m, current lateral jerk (signed: A pulls left, D right)
    float yaw_kick;              // deg, same jerk as a head turn
    float t;                     // s of strain, drives the tremor
    float free_t;                // s since the chains broke
    float shake_t;               // s of break shake left
    int standing;                // 1 while the eye is still rising to full height
    int presses;                 // counted presses, for the HUD
} Escape;

// A press of A or D. Returns 1 if it counted. A same-key repeat counts for nothing and costs nothing.
static inline int escape_press(Escape *e, const EscapeParams *p, int key) {
    if (e->free || (key != ESC_KEY_A && key != ESC_KEY_D)) return 0;
    if (key == e->last) return 0;
    e->last = key;
    e->since = 0.0f;
    e->presses++;
    e->progress += 1.0f / p->presses_needed;
    float k = p->kick_min_frac + (1.0f - p->kick_min_frac) * (e->progress > 1.0f ? 1.0f : e->progress);
    float dir = key == ESC_KEY_A ? -1.0f : 1.0f;
    e->kick = dir * p->kick_m * k;
    e->yaw_kick = dir * p->kick_yaw_deg * k;
    if (e->progress >= 1.0f) {
        e->progress = 1.0f;
        e->free = 1;
        e->standing = 1;
        e->free_t = 0.0f;
        e->shake_t = p->break_shake_time;
        e->kick = dir * p->break_kick_m;
        e->yaw_kick = dir * p->kick_yaw_deg * 2.0f;
    }
    return 1;
}

// One tick: drain, spring the jerk back, advance the clocks.
static inline void escape_tick(Escape *e, const EscapeParams *p, float dt) {
    float spring = 1.0f / (1.0f + p->kick_decay * dt);   // implicit: stable at any dt
    e->kick *= spring;
    e->yaw_kick *= spring;
    if (e->free) {
        e->free_t += dt;
        if (e->shake_t > 0.0f) e->shake_t -= dt;
        return;
    }
    e->since += dt;
    e->t += dt;
    if (e->progress > 0.0f && e->since > p->decay_delay) {
        e->progress -= p->decay_rate * dt;
        if (e->progress <= 0.0f) { e->progress = 0.0f; e->last = ESC_KEY_NONE; }   // idle: either key starts again
    }
}

#endif // ESCAPE_H
