// collision.c
// The player capsule against the world's triangles.
// The capsule axis runs from feet + r to the eye, radius r = 0.4: the top sphere keeps the 0.1 m
// near plane out of walls and the bottom sphere rests on the floor, so the standing eye is eye_h
// above that surface. A ramp triangle gives a tilted contact normal, so the body follows the slope;
// a contact facing up by more than 0.7 in y is ground, a 50 degree ramp is not and slides.
//
// The map can hold 120k triangles, so a uniform XZ grid buckets them; one query touches only the
// cells the body overlaps. Sub-steps stay under half the radius, shorter than the band in which
// the capsule can feel a face, so nothing can pass through a triangle between tests.
#include "game.h"
#include <stdlib.h>
#include <string.h>

#define COLL_CELL 4.0f        // [chosen] m; the 3x3 cells a body touches still hold only tens of triangles
#define COLL_PROBE 0.2f       // [chosen] m a grounded body may step down: 40 deg at 8.5 m/s drops 0.11 m per tick
#define COLL_GROUND 0.7f      // contact normal y above this is walkable (30 deg ramp = 0.87, 50 deg = 0.64)
#define COLL_PASSES 4         // corners and two walls at once
#define COLL_MAX_CELLS 4000000

// ---- uniform grid over the triangles ----

static int grid_ready(const Scene *s) {
    return s->coll.cell && s->coll.items && s->coll.ncells > 0;
}

// Cells a triangle's XZ bounds touch, clamped into the grid.
static void tri_span(const CollGrid *g, const Tri *t, int *ix0, int *ix1, int *iz0, int *iz1) {
    float lox = fminf(t->a.x, fminf(t->b.x, t->c.x)), hix = fmaxf(t->a.x, fmaxf(t->b.x, t->c.x));
    float loz = fminf(t->a.z, fminf(t->b.z, t->c.z)), hiz = fmaxf(t->a.z, fmaxf(t->b.z, t->c.z));
    int a = (int)floorf((lox - g->x0) / g->cell_size), b = (int)floorf((hix - g->x0) / g->cell_size);
    int c = (int)floorf((loz - g->z0) / g->cell_size), d = (int)floorf((hiz - g->z0) / g->cell_size);
    if (a < 0) a = 0;
    if (c < 0) c = 0;
    if (b >= g->ncx) b = g->ncx - 1;
    if (d >= g->ncz) d = g->ncz - 1;
    *ix0 = a; *ix1 = b; *iz0 = c; *iz1 = d;
}

// Cells overlapping an XZ box; ix1 < ix0 means the box misses the grid.
static void grid_span(const CollGrid *g, float x0, float x1, float z0, float z1,
                      int *ix0, int *ix1, int *iz0, int *iz1) {
    *ix0 = 0; *ix1 = -1; *iz0 = 0; *iz1 = -1;
    if (x1 < g->x0 || z1 < g->z0) return;
    int a = (int)floorf((x0 - g->x0) / g->cell_size), b = (int)floorf((x1 - g->x0) / g->cell_size);
    int c = (int)floorf((z0 - g->z0) / g->cell_size), d = (int)floorf((z1 - g->z0) / g->cell_size);
    if (a < 0) a = 0;
    if (c < 0) c = 0;
    if (b >= g->ncx) b = g->ncx - 1;
    if (d >= g->ncz) d = g->ncz - 1;
    if (b < a || d < c) return;
    *ix0 = a; *ix1 = b; *iz0 = c; *iz1 = d;
}

// Two-pass bucket fill: count the entries per cell, turn the counts into offsets, fill.
// The arrays survive a scene change and grow only when a bigger map needs them.
void collide_build(Scene *s) {
    CollGrid *g = &s->coll;
    const World *w = &s->world;
    g->ncells = 0;
    g->ncx = g->ncz = 0;
    int n = w->tri_count;
    if (n <= 0 || !w->tris) return;

    float lox = 1e30f, hix = -1e30f, loz = 1e30f, hiz = -1e30f;
    for (int i = 0; i < n; i++) {
        const Tri *t = &w->tris[i];
        lox = fminf(lox, fminf(t->a.x, fminf(t->b.x, t->c.x)));
        hix = fmaxf(hix, fmaxf(t->a.x, fmaxf(t->b.x, t->c.x)));
        loz = fminf(loz, fminf(t->a.z, fminf(t->b.z, t->c.z)));
        hiz = fmaxf(hiz, fmaxf(t->a.z, fmaxf(t->b.z, t->c.z)));
    }
    if (!(hix >= lox) || !(hiz >= loz)) return;

    g->cell_size = COLL_CELL;
    g->x0 = lox - COLL_CELL;
    g->z0 = loz - COLL_CELL;
    g->ncx = (int)ceilf((hix + COLL_CELL - g->x0) / COLL_CELL);
    g->ncz = (int)ceilf((hiz + COLL_CELL - g->z0) / COLL_CELL);
    if (g->ncx < 1) g->ncx = 1;
    if (g->ncz < 1) g->ncz = 1;
    while ((double)g->ncx * (double)g->ncz > COLL_MAX_CELLS) {
        g->cell_size *= 2.0f;
        g->ncx = (int)ceilf((hix + COLL_CELL - g->x0) / g->cell_size);
        g->ncz = (int)ceilf((hiz + COLL_CELL - g->z0) / g->cell_size);
    }
    int cells = g->ncx * g->ncz;

    int *cell = realloc(g->cell, sizeof(int) * (size_t)(cells + 1));
    if (!cell) return;
    g->cell = cell;
    memset(cell, 0, sizeof(int) * (size_t)(cells + 1));

    for (int i = 0; i < n; i++) {
        int a, b, c, d;
        tri_span(g, &w->tris[i], &a, &b, &c, &d);
        for (int z = c; z <= d; z++)
            for (int x = a; x <= b; x++) cell[z * g->ncx + x]++;
    }
    int total = 0;
    for (int i = 0; i < cells; i++) { int c = cell[i]; cell[i] = total; total += c; }
    cell[cells] = total;

    if (total > g->cap) {
        int *items = realloc(g->items, sizeof(int) * (size_t)total);
        if (!items) return;
        g->items = items;
        g->cap = total;
    }
    int *cur = malloc(sizeof(int) * (size_t)cells);
    if (!cur) return;
    memcpy(cur, cell, sizeof(int) * (size_t)cells);
    for (int i = 0; i < n; i++) {
        int a, b, c, d;
        tri_span(g, &w->tris[i], &a, &b, &c, &d);
        for (int z = c; z <= d; z++)
            for (int x = a; x <= b; x++) g->items[cur[z * g->ncx + x]++] = i;
    }
    free(cur);
    g->ncells = cells;
}

// ---- capsule vs triangle ----

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5).
static Vector3 closest_on_tri(Vector3 p, Vector3 a, Vector3 b, Vector3 c) {
    Vector3 ab = Vector3Subtract(b, a), ac = Vector3Subtract(c, a), ap = Vector3Subtract(p, a);
    float d1 = Vector3DotProduct(ab, ap), d2 = Vector3DotProduct(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    Vector3 bp = Vector3Subtract(p, b);
    float d3 = Vector3DotProduct(ab, bp), d4 = Vector3DotProduct(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        return Vector3Add(a, Vector3Scale(ab, d1 / (d1 - d3)));
    }
    Vector3 cp = Vector3Subtract(p, c);
    float d5 = Vector3DotProduct(ab, cp), d6 = Vector3DotProduct(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        return Vector3Add(a, Vector3Scale(ac, d2 / (d2 - d6)));
    }
    float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        return Vector3Add(b, Vector3Scale(Vector3Subtract(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    }
    float denom = 1.0f / (va + vb + vc);
    return Vector3Add(a, Vector3Add(Vector3Scale(ab, vb * denom), Vector3Scale(ac, vc * denom)));
}

// Closest points between segments p1q1 and p2q2, squared distance (Ericson 5.1.9).
static float seg_seg_closest(Vector3 p1, Vector3 q1, Vector3 p2, Vector3 q2, Vector3 *c1, Vector3 *c2) {
    Vector3 d1 = Vector3Subtract(q1, p1), d2 = Vector3Subtract(q2, p2), r = Vector3Subtract(p1, p2);
    float a = Vector3DotProduct(d1, d1), e = Vector3DotProduct(d2, d2);
    float f = Vector3DotProduct(d2, r);
    const float eps = 1e-9f;
    float s, t;
    if (a <= eps && e <= eps) {
        s = t = 0.0f;
    } else if (a <= eps) {
        s = 0.0f;
        t = Clamp(f / e, 0.0f, 1.0f);
    } else {
        float c = Vector3DotProduct(d1, r);
        if (e <= eps) {
            t = 0.0f;
            s = Clamp(-c / a, 0.0f, 1.0f);
        } else {
            float b = Vector3DotProduct(d1, d2);
            float denom = a * e - b * b;
            s = denom != 0.0f ? Clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = Clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = Clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    *c1 = Vector3Add(p1, Vector3Scale(d1, s));
    *c2 = Vector3Add(p2, Vector3Scale(d2, t));
    Vector3 d = Vector3Subtract(*c1, *c2);
    return Vector3DotProduct(d, d);
}

static float dist2(Vector3 a, Vector3 b) {
    Vector3 d = Vector3Subtract(a, b);
    return Vector3DotProduct(d, d);
}

// Gap between the capsule surface and one triangle (negative = overlap). *n points from the
// triangle to the capsule; *pn is the face normal, oriented toward the body. For a vertical axis
// outside the triangle the closest feature is an endpoint or an edge, so no contact is missed.
static void capsule_tri(Vector3 feet, float eye_h, float r, const Tri *t, Vector3 *n, float *gap,
                        Vector3 *pn) {
    // The face normal, oriented toward the body: an internal mesh edge must use this instead of
    // the feature normal, or two coplanar triangles shove the body along their shared diagonal.
    Vector3 face = Vector3CrossProduct(Vector3Subtract(t->b, t->a), Vector3Subtract(t->c, t->a));
    float flen = Vector3Length(face);
    if (flen > 1e-9f) face = Vector3Scale(face, 1.0f / flen);
    float y0 = feet.y + r, y1 = feet.y + eye_h;
    if (y1 < y0) y1 = y0;
    Vector3 A = { feet.x, y0, feet.z }, B = { feet.x, y1, feet.z };

    // Axis endpoints against the triangle.
    Vector3 best_s = A, best_t = closest_on_tri(A, t->a, t->b, t->c);
    float best = dist2(A, best_t);
    Vector3 q = closest_on_tri(B, t->a, t->b, t->c);
    float d = dist2(B, q);
    if (d < best) { best = d; best_s = B; best_t = q; }

    // Each triangle edge against the axis.
    Vector3 e0, e1;
    d = seg_seg_closest(A, B, t->a, t->b, &e0, &e1);
    if (d < best) { best = d; best_s = e0; best_t = e1; }
    d = seg_seg_closest(A, B, t->b, t->c, &e0, &e1);
    if (d < best) { best = d; best_s = e0; best_t = e1; }
    d = seg_seg_closest(A, B, t->c, t->a, &e0, &e1);
    if (d < best) { best = d; best_s = e0; best_t = e1; }

    Vector3 mid = Vector3Scale(Vector3Add(A, B), 0.5f);
    if (Vector3DotProduct(Vector3Subtract(mid, t->a), face) < 0.0f) face = Vector3Scale(face, -1.0f);
    if (pn) *pn = face;

    if (best > 1e-12f) {
        float dist = sqrtf(best);
        *n = Vector3Scale(Vector3Subtract(best_s, best_t), 1.0f / dist);
        *gap = dist - r;
    } else {
        // The axis lies on the triangle: leave along the face normal, toward the body.
        *n = face;
        *gap = -r;
    }
}

// Cheap vertical reject before the narrow phase.
static int tri_near_y(const Tri *t, float ylo, float yhi) {
    float a = fminf(t->a.y, fminf(t->b.y, t->c.y));
    float b = fmaxf(t->a.y, fmaxf(t->b.y, t->c.y));
    return b >= ylo && a <= yhi;
}

// ---- body resolution ----

static void clip_vel(Vector3 *vel, Vector3 n) {
    float vn = vel->x * n.x + vel->y * n.y + vel->z * n.z;
    if (vn < 0.0f) {   // remove only the part going into the surface, so walls and ramps slide
        vel->x -= n.x * vn;
        vel->y -= n.y * vn;
        vel->z -= n.z * vn;
    }
}

// Push the body out of one contact along its chosen normal. A steep face is left sideways, never
// upward, so holding forward cannot climb it.
static void push_out(Vector3 *feet, Vector3 n, float gap, Vector3 *vel, int *ground) {
    float nh2 = n.x * n.x + n.z * n.z;
    if (n.y <= COLL_GROUND && nh2 > 0.09f) {
        // Too steep to walk and not a ceiling: leave sideways, never upward. Pushing out along the
        // full normal would turn a held forward key into a slow climb up a 50 degree wall.
        float nh = sqrtf(nh2), k = -gap / nh;
        feet->x += n.x / nh * k;
        feet->z += n.z / nh * k;
    } else {
        feet->x -= n.x * gap;
        feet->y -= n.y * gap;
        feet->z -= n.z * gap;
        if (n.y > COLL_GROUND) *ground = 1;
    }
    if (vel) {
        clip_vel(vel, n);
        // A steep face may stop the body but must not launch it: otherwise holding forward turns
        // the tangential clip into a steady climb up a 50 degree ramp.
        if (n.y > 0.2f && n.y <= COLL_GROUND && vel->y > 0.0f) vel->y = 0.0f;
    }
}

// Push the body out of the triangles it overlaps. Removes the velocity component into each contact
// (so walls and slopes slide) and sets *ground when a contact faces up.
#define COLL_MAX_CONTACTS 256

typedef struct Contact {
    const Tri *t;
    Vector3 pn;             // face normal, toward the body
    int internal;           // another contact shares this plane: an internal mesh seam
} Contact;

void resolve_body(const Scene *s, Vector3 *feet, float eye_h, Vector3 *vel, int *ground) {
    float r = s->buildings.player_radius;
    for (int pass = 0; pass < COLL_PASSES; pass++) {
        Contact cs[COLL_MAX_CONTACTS];
        int nc = 0;
        if (grid_ready(s)) {
            int ix0, ix1, iz0, iz1;
            grid_span(&s->coll, feet->x - r, feet->x + r, feet->z - r, feet->z + r,
                      &ix0, &ix1, &iz0, &iz1);
            for (int iz = iz0; iz <= iz1; iz++) {
                for (int ix = ix0; ix <= ix1; ix++) {
                    int ci = iz * s->coll.ncx + ix;
                    for (int k = s->coll.cell[ci]; k < s->coll.cell[ci + 1]; k++) {
                        const Tri *t = &s->world.tris[s->coll.items[k]];
                        if (!tri_near_y(t, feet->y - r, feet->y + eye_h + r)) continue;
                        Vector3 n, pn;
                        float gap;
                        capsule_tri(*feet, eye_h, r, t, &n, &gap, &pn);
                        if (gap < 0.0f && nc < COLL_MAX_CONTACTS)
                            cs[nc++] = (Contact){ t, pn, 0 };
                    }
                }
            }
        } else {
            // No grid (allocation failure): brute force is still correct, just slow.
            for (int i = 0; i < s->world.tri_count && nc < COLL_MAX_CONTACTS; i++) {
                const Tri *t = &s->world.tris[i];
                if (!tri_near_y(t, feet->y - r, feet->y + eye_h + r)) continue;
                Vector3 n, pn;
                float gap;
                capsule_tri(*feet, eye_h, r, t, &n, &gap, &pn);
                if (gap < 0.0f) cs[nc++] = (Contact){ t, pn, 0 };
            }
        }
        if (nc == 0) break;
        for (int i = 0; i < nc; i++) {
            for (int j = 0; j < nc; j++) {
                if (i == j) continue;
                if (Vector3DotProduct(cs[i].pn, cs[j].pn) > 0.9995f) { cs[i].internal = 1; break; }
            }
        }
        int hit = 0;
        for (int i = 0; i < nc; i++) {
            // Re-query at the current position so earlier pushes are accounted for, then use the
            // face normal when the contact is an internal seam.
            Vector3 n, pn;
            float gap;
            capsule_tri(*feet, eye_h, r, cs[i].t, &n, &gap, &pn);
            if (gap >= 0.0f) continue;
            if (cs[i].internal) n = pn;
            push_out(feet, n, gap, vel, ground);
            hit = 1;
        }
        if (!hit) break;
    }
    if (feet->y < 0.0f) {   // the ground plane is the floor of every scene
        feet->y = 0.0f;
        if (vel && vel->y < 0.0f) vel->y = 0.0f;
        *ground = 1;
    }
}

// Is a standing body at feet clear of every triangle? Used to validate a mantle target.
int body_free(const Scene *s, Vector3 feet, float eye_h) {
    if (feet.y < -1e-3f) return 0;
    float r = s->buildings.player_radius;
    if (!grid_ready(s)) return 1;
    int ix0, ix1, iz0, iz1;
    grid_span(&s->coll, feet.x - r, feet.x + r, feet.z - r, feet.z + r, &ix0, &ix1, &iz0, &iz1);
    for (int iz = iz0; iz <= iz1; iz++) {
        for (int ix = ix0; ix <= ix1; ix++) {
            int ci = iz * s->coll.ncx + ix;
            for (int k = s->coll.cell[ci]; k < s->coll.cell[ci + 1]; k++) {
                const Tri *t = &s->world.tris[s->coll.items[k]];
                if (!tri_near_y(t, feet.y - r, feet.y + eye_h + r)) continue;
                Vector3 n;
                float gap;
                capsule_tri(feet, eye_h, r, t, &n, &gap, NULL);
                if (gap < -1e-3f) return 0;
            }
        }
    }
    return 1;
}

// Move by delta in sub-steps no longer than half the radius, resolving after each.
// A step shorter than the radius cannot carry the body across a wall.
int move_body(Scene *s, Vector3 delta) {
    Player *pl = &s->player;
    float len = sqrtf(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    float max_step = s->buildings.player_radius * 0.5f;
    int n = (int)ceilf(len / max_step);
    if (n < 1) n = 1;
    Vector3 step = { delta.x / n, delta.y / n, delta.z / n };
    int ground = 0;
    for (int i = 0; i < n; i++) {
        pl->feet.x += step.x; pl->feet.y += step.y; pl->feet.z += step.z;
        resolve_body(s, &pl->feet, pl->eye_h, &pl->vel, &ground);
    }
    return ground;
}

// Still standing? Probe COLL_PROBE down; the near triangles are correctable with a vertical move
// only, `dy = -gap / n.y`, so a slope cannot shove the body sideways or make it creep.
// With gn set, report the walkable normal under the body and leave the body where it is.
int ground_probe(Scene *s, Vector3 *gn) {
    float r = s->buildings.player_radius;
    Vector3 f = s->player.feet;
    f.y -= COLL_PROBE;
    int ground = 0;
    for (int pass = 0; pass < COLL_PASSES; pass++) {
        int hit = 0;
        int ix0, ix1, iz0, iz1;
        if (grid_ready(s)) {
            grid_span(&s->coll, f.x - r, f.x + r, f.z - r, f.z + r, &ix0, &ix1, &iz0, &iz1);
            for (int iz = iz0; iz <= iz1; iz++) {
                for (int ix = ix0; ix <= ix1; ix++) {
                    int ci = iz * s->coll.ncx + ix;
                    for (int k = s->coll.cell[ci]; k < s->coll.cell[ci + 1]; k++) {
                        const Tri *t = &s->world.tris[s->coll.items[k]];
                        if (!tri_near_y(t, f.y - r, f.y + s->player.eye_h + r)) continue;
                        Vector3 n;
                        float gap;
                        capsule_tri(f, s->player.eye_h, r, t, &n, &gap, NULL);
                        if (n.y <= COLL_GROUND || gap >= 0.0f) continue;
                        f.y -= gap / n.y;
                        if (gn) *gn = n;
                        ground = 1;
                        hit = 1;
                    }
                }
            }
        } else {
            for (int i = 0; i < s->world.tri_count; i++) {
                const Tri *t = &s->world.tris[i];
                if (!tri_near_y(t, f.y - r, f.y + s->player.eye_h + r)) continue;
                Vector3 n;
                float gap;
                capsule_tri(f, s->player.eye_h, r, t, &n, &gap, NULL);
                if (n.y <= COLL_GROUND || gap >= 0.0f) continue;
                f.y -= gap / n.y;
                if (gn) *gn = n;
                ground = 1;
                hit = 1;
            }
        }
        if (!hit) break;
    }
    if (f.y < 0.0f) { f.y = 0.0f; ground = 1; }
    if (ground && !gn) s->player.feet.y = f.y;   // only the height changes
    return ground;
}

// ---- axis-aligned box test, still used for wall jump and mantle ledge detection ----
// Gap between the capsule surface and box b (negative = overlap). *n points from the box to the capsule.
float capsule_box(Vector3 feet, float eye_h, float r, const Building *b, Vector3 *n) {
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
