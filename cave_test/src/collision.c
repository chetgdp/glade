// collision.c
// Vertical capsule vs axis-aligned boxes, floor y = 0, copied from raylib_3D_test. The capsule axis
// runs from feet + r to the eye, radius r = 0.4: the top sphere keeps the near plane out of the
// rock, the bottom sphere rests on the floor, so the standing eye is eye_h above it.
// The cave is made of the same boxes: four wall slabs, a ceiling slab, the fire's column and the
// two prisoners' columns (colliders_build).
#include "game.h"

// Gap between the capsule surface and box b (negative = overlap). *n points from the box to the capsule.
float capsule_box(Vector3 feet, float eye_h, float r, const Collider *b, Vector3 *n) {
    Vector3 lo = { b->center.x - b->size.x * 0.5f, b->center.y - b->size.y * 0.5f, b->center.z - b->size.z * 0.5f };
    Vector3 hi = { b->center.x + b->size.x * 0.5f, b->center.y + b->size.y * 0.5f, b->center.z + b->size.z * 0.5f };
    float y0 = feet.y + r, y1 = feet.y + eye_h;
    if (y1 < y0) y1 = y0;
    float cx = Clamp(feet.x, lo.x, hi.x), cz = Clamp(feet.z, lo.z, hi.z);
    float sy = 0.0f, by = 0.0f;                        // closest heights on the axis and the box
    if (y1 < lo.y) { sy = y1; by = lo.y; } else if (y0 > hi.y) { sy = y0; by = hi.y; }
    Vector3 d = { feet.x - cx, sy - by, feet.z - cz };
    float dist = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    if (dist > 1e-6f) { *n = (Vector3){ d.x / dist, d.y / dist, d.z / dist }; return dist - r; }
    // Axis inside the box: leave by the shallowest way out.
    float ex[6] = { feet.x - lo.x, hi.x - feet.x, hi.y - y0, y1 - lo.y, feet.z - lo.z, hi.z - feet.z };
    static const Vector3 ns[6] = { {-1,0,0}, {1,0,0}, {0,1,0}, {0,-1,0}, {0,0,-1}, {0,0,1} };
    int m = 0; for (int i = 1; i < 6; i++) if (ex[i] < ex[m]) m = i;
    *n = ns[m];
    return -(ex[m] + r);
}

// Push the body out of every box and the floor. Removes the velocity component into each
// contact (so walls slide). *ground is set when a contact faces up (n.y > 0.7).
void resolve_body(Vector3 *feet, float eye_h, const Colliders *bs, Vector3 *vel, int *ground) {
    for (int pass = 0; pass < 4; pass++) {           // corners / two walls at once
        int hit = 0;
        for (int i = 0; i < bs->count; i++) {
            Vector3 n;
            float gap = capsule_box(*feet, eye_h, bs->player_radius, &bs->items[i], &n);
            if (gap >= 0.0f) continue;
            feet->x -= n.x * gap; feet->y -= n.y * gap; feet->z -= n.z * gap;
            if (vel) {
                float vn = vel->x * n.x + vel->y * n.y + vel->z * n.z;
                if (vn < 0.0f) { vel->x -= n.x * vn; vel->y -= n.y * vn; vel->z -= n.z * vn; }
            }
            if (n.y > 0.7f) *ground = 1;
            hit = 1;
        }
        if (!hit) break;
    }
    if (feet->y < 0.0f) {
        feet->y = 0.0f;
        if (vel && vel->y < 0.0f) vel->y = 0.0f;
        *ground = 1;
    }
}

int body_free(const Scene *s, Vector3 feet, float eye_h) {
    for (int i = 0; i < s->solids.count; i++) {
        Vector3 n;
        if (capsule_box(feet, eye_h, s->solids.player_radius, &s->solids.items[i], &n) < -1e-3f) return 0;
    }
    return feet.y >= -1e-3f;
}

// Move by delta in sub-steps no longer than half the radius, resolving after each.
// A step shorter than the radius cannot carry the body across a wall.
int move_body(Scene *s, Vector3 delta) {
    Player *pl = &s->player;
    float len = sqrtf(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    float max_step = s->solids.player_radius * 0.5f;
    int n = (int)ceilf(len / max_step);
    if (n < 1) n = 1;
    Vector3 step = { delta.x / n, delta.y / n, delta.z / n };
    int ground = 0;
    for (int i = 0; i < n; i++) {
        pl->feet.x += step.x; pl->feet.y += step.y; pl->feet.z += step.z;
        resolve_body(&pl->feet, pl->eye_h, &s->solids, &pl->vel, &ground);
    }
    return ground;
}

// Still standing? Probe 5 cm down; snap there if it lands on something facing up.
int ground_probe(Scene *s) {
    Vector3 f = s->player.feet;
    f.y -= 0.05f;
    int ground = 0;
    resolve_body(&f, s->player.eye_h, &s->solids, NULL, &ground);
    if (ground) s->player.feet = f;
    return ground;
}

static void slab(Colliders *c, Vector3 lo, Vector3 hi) {
    if (c->count >= MAX_COLLIDERS) return;
    c->items[c->count++] = (Collider){
        { 0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z) },
        { hi.x - lo.x, hi.y - lo.y, hi.z - lo.z } };
}

// The chamber the body may be in. The rock is displaced by half its relief either side of the
// ideal plane, so each slab starts at the mean plane inward of the bumps and the radius does the
// rest. The floor is y = 0 in resolve_body (its 3 cm relief is walked through). Beyond depth the
// cave opens into the passage; the back slab keeps him in.
void colliders_build(Scene *s) {
    const Room *R = &s->room;
    Colliders *c = &s->solids;
    c->count = 0;
    c->player_radius = 0.4f;                    // [chosen] prairie's
    const float big = 100.0f;
    float ceil_lo = fminf(R->ceil_front, R->ceil_back) - 0.5f * R->side_relief;
    slab(c, (Vector3){ -big, -big, -big }, (Vector3){ big, big, 0.5f * R->rock_relief });          // the front wall, the one with the letters
    slab(c, (Vector3){ -big, -big, -big }, (Vector3){ R->x0 + 0.5f * R->side_relief, big, big });   // left
    slab(c, (Vector3){ R->x1 - 0.5f * R->side_relief, -big, -big }, (Vector3){ big, big, big });    // right
    slab(c, (Vector3){ -big, ceil_lo, -big }, (Vector3){ big, big, big });                           // ceiling
    slab(c, (Vector3){ -big, -big, R->depth - R->back_margin }, (Vector3){ big, big, big });        // back
    Vector3 b = s->fire.base;
    slab(c, (Vector3){ b.x - R->pit_half, 0.0f, b.z - R->pit_half }, (Vector3){ b.x + R->pit_half, R->pit_height, b.z + R->pit_half });
    for (int i = 0; i < R->heads && i < 2; i++) {
        Vector3 h = R->head_at[i];
        slab(c, (Vector3){ h.x - R->prisoner_half.x, 0.0f, h.z + 0.03f - R->prisoner_half.y },
                (Vector3){ h.x + R->prisoner_half.x, R->prisoner_height, h.z + 0.03f + R->prisoner_half.y });
    }
}
