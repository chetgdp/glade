// collision.c
// Vertical capsule vs axis-aligned boxes, copied from raylib_3D_test, and vs the Grotte Chauvet's
// shell (shell.c). The capsule axis runs from feet + r to the eye, radius r = 0.4: the top sphere
// keeps the near plane out of the rock, the bottom sphere rests on the floor, so the standing eye
// is eye_h above it.
// The shell is a 2.5D cave: the walls are vertical, so the body is a circle against the plan's wall
// segments; the floor and the rock overhead are heightfields over the plan's triangles, sampled
// under the axis. The boxes are the letters wall's panel, the fire's column and the two prisoners'
// columns (colliders_build).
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

static void push(Vector3 *feet, Vector3 *vel, Vector3 n, float depth) {
    feet->x += n.x * depth; feet->y += n.y * depth; feet->z += n.z * depth;
    if (vel) {
        float vn = vel->x * n.x + vel->y * n.y + vel->z * n.z;
        if (vn < 0.0f) { vel->x -= n.x * vn; vel->y -= n.y * vn; vel->z -= n.z * vn; }
    }
}

// The rock overhead, then the floor, under the axis.
static void settle_y(Vector3 *feet, float eye_h, const Scene *s, Vector3 *vel, int *ground) {
    float fl, ce, r = s->solids.player_radius;
    if (s->player.upper) {                            // the open: no rock; the plain's boxes are the floor (resolve_body)
        if (feet->y < s->way.y_top - 1.0f) { feet->y = s->way.y_top; if (vel && vel->y < 0.0f) vel->y = 0.0f; *ground = 1; }
        return;
    }
    if (shell_heights(&s->shell, feet->x, feet->z, &fl, &ce) < 0) return;   // only if the wall pass failed; the tests count it
    float top = feet->y + eye_h + r;
    if (top > ce) { feet->y = ce - eye_h - r; if (vel && vel->y > 0.0f) vel->y = 0.0f; }
    if (feet->y < fl) {                               // the floor wins over the rock overhead
        feet->y = fl;
        if (vel && vel->y < 0.0f) vel->y = 0.0f;
        *ground = 1;
    }
}

// Clear of the boxes and the walls (the heights are settle_y's).
static int xz_free(const Scene *s, Vector3 feet, float eye_h) {
    const Colliders *bs = solids_of(s);
    float r = bs->player_radius;
    for (int i = 0; i < bs->count; i++) {
        Vector3 n;
        if (capsule_box(feet, eye_h, r, &bs->items[i], &n) < -1e-3f) return 0;
    }
    if (s->player.upper) return 1;
    Vector2 n2;
    return shell_inside(&s->shell, (Vector2){ feet.x, feet.z }) && shell_wall(&s->shell, feet.x, feet.z, r, &n2) >= r - 1e-3f;
}

// Push the body out of every box, the cave's walls, its rock overhead and its floor. Removes the
// velocity component into each contact (so walls slide). *ground is set when a contact faces up
// (n.y > 0.7) or the floor holds him.
void resolve_body(Vector3 *feet, float eye_h, const Scene *s, Vector3 *vel, int *ground) {
    const Colliders *bs = solids_of(s);
    int upper = s->player.upper;
    const Shell *sh = &s->shell;
    float r = bs->player_radius;
    for (int pass = 0; pass < 10; pass++) {          // corners / two walls at once
        int hit = 0;
        for (int i = 0; i < bs->count; i++) {
            Vector3 n;
            float gap = capsule_box(*feet, eye_h, r, &bs->items[i], &n);
            if (gap >= 0.0f) continue;
            push(feet, vel, n, -gap);
            if (n.y > 0.7f) *ground = 1;
            hit = 1;
        }
        if (!upper) {
            Vector2 n2;
            float d = shell_wall(sh, feet->x, feet->z, r, &n2);
            if (d < r - 1e-5f) { push(feet, vel, (Vector3){ n2.x, 0.0f, n2.y }, r + 1e-4f - d); hit = 1; }
        }
        if (!hit) break;
    }
    settle_y(feet, eye_h, s, vel, ground);
}

int body_free(const Scene *s, Vector3 feet, float eye_h) {
    const Colliders *bs = solids_of(s);
    float r = bs->player_radius;
    for (int i = 0; i < bs->count; i++) {
        Vector3 n;
        if (capsule_box(feet, eye_h, r, &bs->items[i], &n) < -1e-3f) return 0;
    }
    if (s->player.upper) return feet.y >= s->way.y_top - 1.0f;
    const Shell *sh = &s->shell;
    if (!shell_inside(sh, (Vector2){ feet.x, feet.z })) return 0;
    Vector2 n2;
    if (shell_wall(sh, feet.x, feet.z, r, &n2) < r - 1e-3f) return 0;
    float fl, ce;
    if (shell_heights(sh, feet.x, feet.z, &fl, &ce) < 0) return 0;
    return feet.y >= fl - 1e-3f && feet.y + eye_h + r <= ce + 1e-3f;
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
        Vector3 was = pl->feet;
        pl->feet.x += step.x; pl->feet.y += step.y; pl->feet.z += step.z;
        resolve_body(&pl->feet, pl->eye_h, s, &pl->vel, &ground);
        // A wedge of rock the pushes could not settle: stay where he was, his sideways speed spent.
        if (!xz_free(s, pl->feet, pl->eye_h) && xz_free(s, was, pl->eye_h)) {
            pl->feet = was;
            pl->vel.x = pl->vel.z = 0.0f;
            settle_y(&pl->feet, pl->eye_h, s, &pl->vel, &ground);
        }
    }
    return ground;
}

// Still standing? Probe 5 cm down; snap there if it lands on something facing up.
const Colliders *solids_of(const Scene *s) { return s->player.upper ? &s->way.solids : &s->solids; }

int ground_probe(Scene *s) {
    Vector3 f = s->player.feet;
    f.y -= 0.05f;
    int ground = 0;
    resolve_body(&f, s->player.eye_h, s, NULL, &ground);
    if (ground && body_free(s, f, s->player.eye_h)) s->player.feet = f;
    return ground;
}

static void slab(Colliders *c, Vector3 lo, Vector3 hi) {
    if (c->count >= MAX_COLLIDERS) return;
    c->items[c->count++] = (Collider){
        { 0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z) },
        { hi.x - lo.x, hi.y - lo.y, hi.z - lo.z } };
}

// The rock is the shell (resolve_body). The letters wall's displaced panel stands 0.3 m in front of
// the shell's wall behind it: its slab starts at the panel's mean plane plus half its relief, the
// radius does the rest.
void colliders_build(Scene *s) {
    const Room *R = &s->room;
    Colliders *c = &s->solids;
    c->count = 0;
    c->player_radius = 0.4f;                    // [chosen] prairie's
    const float big = 100.0f;
    slab(c, (Vector3){ R->x0 - 2.0f, -big, -big }, (Vector3){ R->x1 + 2.0f, big, 0.5f * R->rock_relief });   // the letters wall
    Vector3 b = s->fire.base;
    slab(c, (Vector3){ b.x - R->pit_half, 0.0f, b.z - R->pit_half }, (Vector3){ b.x + R->pit_half, R->pit_height, b.z + R->pit_half });
    for (int i = 0; i < R->heads && i < 2; i++) {
        Vector3 h = R->head_at[i];
        slab(c, (Vector3){ h.x - R->prisoner_half.x, 0.0f, h.z + 0.03f - R->prisoner_half.y },
                (Vector3){ h.x + R->prisoner_half.x, R->prisoner_height, h.z + 0.03f + R->prisoner_half.y });
    }
}

// The torch's flame: clear of the rock (walls, floor, overhead) and the boxes, radius around it.
int torch_clear(const Scene *s, Vector3 q) {
    float r = s->torch_spec.radius;
    const Shell *sh = &s->shell;
    if (s->player.upper) {
        const Colliders *bs = &s->way.solids;
        for (int i = 0; i < bs->count; i++) {
            Vector3 n;
            if (capsule_box((Vector3){ q.x, q.y - r, q.z }, 0.0f, r, &bs->items[i], &n) < 0.0f) return 0;
        }
        return q.y > s->way.y_top;
    }
    if (!shell_inside(sh, (Vector2){ q.x, q.z })) return 0;
    Vector2 n2;
    if (shell_wall(sh, q.x, q.z, r, &n2) < r) return 0;
    float fl, ce;
    if (shell_heights(sh, q.x, q.z, &fl, &ce) < 0) return 0;
    if (q.y < fl + r || q.y > ce - r) return 0;
    for (int i = 0; i < s->solids.count; i++) {
        Vector3 n;
        if (capsule_box((Vector3){ q.x, q.y - r, q.z }, 0.0f, r, &s->solids.items[i], &n) < 0.0f) return 0;
    }
    return 1;
}
