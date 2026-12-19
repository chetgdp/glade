// collision.c
// The player capsule against the world's convex solids.
// The capsule axis runs from feet + r to the eye, radius r = 0.4: the top sphere keeps the 0.1 m
// near plane out of walls and the bottom sphere rests on the floor, so the standing eye is eye_h
// above that surface. A solid is one closed convex hull with polygon faces, so a ramp face is a single
// plane and a face split into render triangles cannot catch the capsule on its diagonal. The closest
// feature of the whole solid gives the contact normal: a plane normal inside a face, a rounded radial
// normal on an edge or a corner. A contact facing up by more than 0.7 in y is ground, a 50 degree ramp
// is not and slides.
//
// The map can hold 120k triangles and one solid per shape, so a uniform XZ grid buckets the solids;
// one query touches only the cells the body overlaps. Sub-steps stay under half the radius, shorter than
// the band in which the capsule can feel a face, so nothing can pass through a solid between tests.
#include "game.h"
#include <stdlib.h>
#include <string.h>

#define COLL_CELL 4.0f        // [chosen] m; the 3x3 cells a body touches still hold only tens of solids
#define COLL_PROBE 0.2f       // [chosen] m a grounded body may step down: 40 deg at 8.5 m/s drops 0.11 m per tick
#define COLL_GROUND 0.7f      // contact normal y above this is walkable (30 deg ramp = 0.87, 50 deg = 0.64)
#define COLL_PASSES 4         // corners and two walls at once
#define COLL_MAX_CELLS 4000000

// ---- uniform grid over the solids ----

static int grid_ready(const Scene *s) {
    return s->coll.cell && s->coll.items && s->coll.ncells > 0;
}

// Cells a solid's XZ bounds touch, clamped into the grid.
static void solid_span(const CollGrid *g, const Convex *c, int *ix0, int *ix1, int *iz0, int *iz1) {
    int a = (int)floorf((c->lo.x - g->x0) / g->cell_size), b = (int)floorf((c->hi.x - g->x0) / g->cell_size);
    int e = (int)floorf((c->lo.z - g->z0) / g->cell_size), d = (int)floorf((c->hi.z - g->z0) / g->cell_size);
    if (a < 0) a = 0;
    if (e < 0) e = 0;
    if (b >= g->ncx) b = g->ncx - 1;
    if (d >= g->ncz) d = g->ncz - 1;
    *ix0 = a; *ix1 = b; *iz0 = e; *iz1 = d;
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
    int n = w->solid_count;
    if (n <= 0 || !w->solids) return;

    float lox = 1e30f, hix = -1e30f, loz = 1e30f, hiz = -1e30f;
    for (int i = 0; i < n; i++) {
        const Convex *c = &w->solids[i];
        lox = fminf(lox, c->lo.x);
        hix = fmaxf(hix, c->hi.x);
        loz = fminf(loz, c->lo.z);
        hiz = fmaxf(hiz, c->hi.z);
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
        solid_span(g, &w->solids[i], &a, &b, &c, &d);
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
        solid_span(g, &w->solids[i], &a, &b, &c, &d);
        for (int z = c; z <= d; z++)
            for (int x = a; x <= b; x++) g->items[cur[z * g->ncx + x]++] = i;
    }
    free(cur);
    g->ncells = cells;
}

// ---- heightfield terrain (scene 5) ----
// The generator draws each cell as two triangles split along the anti-diagonal (x1, z0)-(x0, z1)
// and stores the corner heights. Sampling the same two planes here means the body stands exactly on
// the surface that is rendered; there is no second copy of the ground to keep in step.
static int terrain_sample(const Terrain *t, float x, float z, float *h, Vector3 *n) {
  if (!t->h || t->n <= 0) return 0;
  float fx = (x - t->x0) / t->cell, fz = (z - t->z0) / t->cell;
  if (fx < 0.0f || fz < 0.0f || fx >= (float)t->n || fz >= (float)t->n) return 0;
  int ix = (int)fx, iz = (int)fz;
  float u = fx - (float)ix, v = fz - (float)iz;
  const float *row = t->h + iz * (t->n + 1) + ix;
  float h00 = row[0], h10 = row[1], h01 = row[t->n + 1], h11 = row[t->n + 2];
  float hu, hv;
  if (u + v <= 1.0f) {
    *h = h00 + u * (h10 - h00) + v * (h01 - h00);
    hu = h10 - h00;
    hv = h01 - h00;
  } else {
    *h = h11 + (1.0f - u) * (h01 - h11) + (1.0f - v) * (h10 - h11);
    hu = h11 - h01;
    hv = h11 - h10;
  }
  Vector3 nn = { -hu / t->cell, 1.0f, -hv / t->cell };
  *n = Vector3Normalize(nn);
  return 1;
}

// ---- capsule vs convex solid ----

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

// Closest points between the axis segment p..q and triangle abc. The endpoints and the three edges
// cover every closest pair; a segment crossing the face itself is a deep contact and is resolved by the
// solids' own half-spaces, so the disjoint case below never needs a crossing test.
static float seg_tri(Vector3 p, Vector3 q, Vector3 a, Vector3 b, Vector3 c, Vector3 *ps, Vector3 *pt) {
    Vector3 s = p, t = closest_on_tri(p, a, b, c);
    float best = dist2(s, t);
    Vector3 tq = closest_on_tri(q, a, b, c);
    float d = dist2(q, tq);
    if (d < best) { best = d; s = q; t = tq; }
    Vector3 e[3][2] = { { a, b }, { b, c }, { c, a } };
    for (int i = 0; i < 3; i++) {
        Vector3 c1, c2;
        d = seg_seg_closest(p, q, e[i][0], e[i][1], &c1, &c2);
        if (d < best) { best = d; s = c1; t = c2; }
    }
    *ps = s;
    *pt = t;
    return best;
}

// Gap between the capsule surface and one convex solid (negative = overlap). *n points from the solid
// to the capsule. A segment inside the solid leaves along the face plane it is closest to exiting; a
// segment outside takes the nearest point of the boundary, whose plane normal is automatic when the point
// lies inside a face and whose radial normal is automatic on an edge or a corner.
static float capsule_convex(Vector3 feet, float eye_h, float r, const Convex *c, Vector3 *n) {
    float y0 = feet.y + r, y1 = feet.y + eye_h;
    if (y1 < y0) y1 = y0;
    Vector3 A = { feet.x, y0, feet.z }, B = { feet.x, y1, feet.z };

    // Clip the axis against the half-spaces (inside = dot(p, n) <= d). Both endpoints outside one
    // plane put the whole segment outside the solid; otherwise the clipped range is the part inside.
    float t0 = 0.0f, t1 = 1.0f;
    int inside = 1;
    for (int i = 0; i < c->nf; i++) {
        float da = Vector3DotProduct(A, c->n[i]) - c->d[i];
        float db = Vector3DotProduct(B, c->n[i]) - c->d[i];
        if (da > 0.0f && db > 0.0f) { inside = 0; break; }
        if (da <= 0.0f && db <= 0.0f) continue;
        float t = da / (da - db);
        if (da > 0.0f) { if (t > t0) t0 = t; }
        else { if (t < t1) t1 = t; }
    }
    if (inside && t0 <= t1) {
        // The axis crosses the solid. Depth to a plane is its offset minus the deepest clipped point,
        // so the smallest depth is the shallowest exit and one push clears the capsule there.
        float best = 1e30f;
        Vector3 bn = { 0.0f, 1.0f, 0.0f };
        Vector3 pa = Vector3Add(A, Vector3Scale(Vector3Subtract(B, A), t0));
        Vector3 pb = Vector3Add(A, Vector3Scale(Vector3Subtract(B, A), t1));
        for (int i = 0; i < c->nf; i++) {
            float da = Vector3DotProduct(pa, c->n[i]) - c->d[i];
            float db = Vector3DotProduct(pb, c->n[i]) - c->d[i];
            float depth = -(da > db ? da : db);
            if (depth < best) { best = depth; bn = c->n[i]; }
        }
        *n = bn;
        return -(best + r);
    }

    // Outside: the nearest point on any face polygon. Its fan triangles cover the same area, so the
    // nearest of them is the nearest point of the face.
    float best = 1e30f;
    Vector3 bn = { 0.0f, 1.0f, 0.0f };
    for (int f = 0; f < c->nf; f++) {
        const ConvFace *cf = &c->face[f];
        int i0 = c->idx[cf->first];
        for (int k = 1; k + 1 < cf->count; k++) {
            int i1 = c->idx[cf->first + k], i2 = c->idx[cf->first + k + 1];
            Vector3 ps, pt;
            float d = seg_tri(A, B, c->v[i0], c->v[i1], c->v[i2], &ps, &pt);
            if (d < best) {
                best = d;
                if (d > 1e-12f) {
                    Vector3 g = Vector3Subtract(ps, pt);
                    bn = Vector3Scale(g, 1.0f / sqrtf(d));
                } else {
                    bn = c->n[f];
                }
            }
        }
    }
    *n = bn;
    return sqrtf(best) - r;
}

// Cheap AABB reject before the narrow phase: the grid bounds the cells, not the solids inside them.
static int solid_near(const Convex *c, float x, float z, float r, float ylo, float yhi) {
    return c->hi.y >= ylo && c->lo.y <= yhi &&
           c->lo.x <= x + r && c->hi.x >= x - r &&
           c->lo.z <= z + r && c->hi.z >= z - r;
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
        if (n.y > 0.2f && n.y <= COLL_GROUND && nh2 > 0.09f) {
            // A steep face acts as a wall: remove only the horizontal push into it and keep vel.y, so
            // gravity drags the body down the face and a held forward key cannot pin it in place.
            float nh = sqrtf(nh2), hx = n.x / nh, hz = n.z / nh, vn = vel->x * hx + vel->z * hz;
            if (vn < 0.0f) { vel->x -= hx * vn; vel->z -= hz * vn; }
        } else {
            clip_vel(vel, n);
        }
    }
}

// The heightfield's surface at (x, z), for callers outside this file: the scene loader puts the
// spawn on it. Returns 0 when the scene has no terrain.
int terrain_height(const Scene *s, float x, float z, float *h, Vector3 *n) {
  return terrain_sample(&s->world.terrain, x, z, h, n);
}

// Push the body out of the heightfield. A walkable facet carries it up and reports ground; a steeper
// one pushes it downhill in the plan only, never upward, so a held forward key cannot climb it and
// gravity slides the body off it. A body that two such pushes leave under the surface is wedged
// between steep facets (a notch): it is lifted onto the surface and stands there, so nothing can
// sink through the ground.
static void terrain_resolve(const Terrain *t, Vector3 *feet, Vector3 *vel, int *ground) {
  float th;
  Vector3 n;
  for (int pass = 0; pass < 2; pass++) {
    if (!terrain_sample(t, feet->x, feet->z, &th, &n) || feet->y >= th) return;
    if (n.y > COLL_GROUND) {
      feet->y = th;
      if (vel) clip_vel(vel, n);
      *ground = 1;
      return;
    }
    // Depth under the facet's plane is (th - y) * n.y; a plan move of depth / |n_h| along n_h leaves it.
    float nh = sqrtf(n.x * n.x + n.z * n.z), out = (th - feet->y) * n.y / nh;
    feet->x += n.x / nh * out;
    feet->z += n.z / nh * out;
    if (vel) {
      float vn = (vel->x * n.x + vel->z * n.z) / nh;
      if (vn < 0.0f) { vel->x -= n.x / nh * vn; vel->z -= n.z / nh * vn; }
    }
  }
  if (!terrain_sample(t, feet->x, feet->z, &th, &n) || feet->y >= th) return;
  feet->y = th;
  if (vel && vel->y < 0.0f) vel->y = 0.0f;
  *ground = 1;
}

// Push the body out of the solids it overlaps. Removes the velocity component into each contact
// (so walls and slopes slide) and sets *ground when a contact faces up.
#define COLL_MAX_CONTACTS 256

void resolve_body(const Scene *s, Vector3 *feet, float eye_h, Vector3 *vel, int *ground) {
    float r = s->buildings.player_radius;
    for (int pass = 0; pass < COLL_PASSES; pass++) {
        const Convex *cs[COLL_MAX_CONTACTS];
        int nc = 0;
        if (grid_ready(s)) {
            int ix0, ix1, iz0, iz1;
            grid_span(&s->coll, feet->x - r, feet->x + r, feet->z - r, feet->z + r,
                      &ix0, &ix1, &iz0, &iz1);
            for (int iz = iz0; iz <= iz1; iz++) {
                for (int ix = ix0; ix <= ix1; ix++) {
                    int ci = iz * s->coll.ncx + ix;
                    for (int k = s->coll.cell[ci]; k < s->coll.cell[ci + 1]; k++) {
                        const Convex *c = &s->world.solids[s->coll.items[k]];
                        if (!solid_near(c, feet->x, feet->z, r, feet->y - r, feet->y + eye_h + r)) continue;
                        Vector3 n;
                        if (capsule_convex(*feet, eye_h, r, c, &n) < 0.0f && nc < COLL_MAX_CONTACTS) {
                            cs[nc++] = c;
                        }
                    }
                }
            }
        } else {
            // No grid (allocation failure): brute force is still correct, just slow.
            for (int i = 0; i < s->world.solid_count && nc < COLL_MAX_CONTACTS; i++) {
                const Convex *c = &s->world.solids[i];
                if (!solid_near(c, feet->x, feet->z, r, feet->y - r, feet->y + eye_h + r)) continue;
                Vector3 n;
                if (capsule_convex(*feet, eye_h, r, c, &n) < 0.0f) cs[nc++] = c;
            }
        }
        if (nc == 0) break;
        int hit = 0;
        for (int i = 0; i < nc; i++) {
            // Re-query at the current position so earlier pushes are accounted for.
            Vector3 n;
            float gap = capsule_convex(*feet, eye_h, r, cs[i], &n);
            if (gap >= 0.0f) continue;
            push_out(feet, n, gap, vel, ground);
            hit = 1;
        }
        if (!hit) break;
    }
    terrain_resolve(&s->world.terrain, feet, vel, ground);
    if (feet->y < 0.0f) {   // the ground plane is the floor of every scene
        feet->y = 0.0f;
        if (vel && vel->y < 0.0f) vel->y = 0.0f;
        *ground = 1;
    }
}

// Is a standing body at feet clear of every solid? Used to validate a mantle target.
int body_free(const Scene *s, Vector3 feet, float eye_h) {
    if (feet.y < -1e-3f) return 0;
    float th;
    Vector3 tn;
    if (terrain_sample(&s->world.terrain, feet.x, feet.z, &th, &tn) && feet.y < th - 1e-3f) return 0;
    float r = s->buildings.player_radius;
    if (!grid_ready(s)) return 1;
    int ix0, ix1, iz0, iz1;
    grid_span(&s->coll, feet.x - r, feet.x + r, feet.z - r, feet.z + r, &ix0, &ix1, &iz0, &iz1);
    for (int iz = iz0; iz <= iz1; iz++) {
        for (int ix = ix0; ix <= ix1; ix++) {
            int ci = iz * s->coll.ncx + ix;
            for (int k = s->coll.cell[ci]; k < s->coll.cell[ci + 1]; k++) {
                const Convex *c = &s->world.solids[s->coll.items[k]];
                if (!solid_near(c, feet.x, feet.z, r, feet.y - r, feet.y + eye_h + r)) continue;
                Vector3 n;
                if (capsule_convex(feet, eye_h, r, c, &n) < -1e-3f) return 0;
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

// Still standing? Probe COLL_PROBE down; the near solids are correctable with a vertical move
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
                        const Convex *c = &s->world.solids[s->coll.items[k]];
                        if (!solid_near(c, f.x, f.z, r, f.y - r, f.y + s->player.eye_h + r)) continue;
                        Vector3 n;
                        float gap = capsule_convex(f, s->player.eye_h, r, c, &n);
                        if (n.y <= COLL_GROUND || gap >= 0.0f) continue;
                        f.y -= gap / n.y;
                        if (gn) *gn = n;
                        ground = 1;
                        hit = 1;
                    }
                }
            }
        } else {
            for (int i = 0; i < s->world.solid_count; i++) {
                const Convex *c = &s->world.solids[i];
                if (!solid_near(c, f.x, f.z, r, f.y - r, f.y + s->player.eye_h + r)) continue;
                Vector3 n;
                float gap = capsule_convex(f, s->player.eye_h, r, c, &n);
                if (n.y <= COLL_GROUND || gap >= 0.0f) continue;
                f.y -= gap / n.y;
                if (gn) *gn = n;
                ground = 1;
                hit = 1;
            }
        }
        if (!hit) break;
    }
    // Terrain: the probe starts one step down, so a walkable facet above it is the ground the feet
    // settle onto. A facet too steep to walk is not ground; resolve_body then slides the body off it.
    // Where the terrain stands over y = 0 the floor plane is buried, so it is not ground there either:
    // snapping to it would pull the feet under a steep shore.
    float th = 0.0f;
    Vector3 tn;
    int land = terrain_sample(&s->world.terrain, f.x, f.z, &th, &tn);
    if (land && tn.y > COLL_GROUND && f.y <= th) {
        f.y = th;
        if (gn) *gn = tn;
        ground = 1;
    }
    if (f.y < 0.0f && !(land && th > 0.0f)) { f.y = 0.0f; ground = 1; }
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

// Nearest steep face (|n.y| < 0.7) within reach of the capsule, over every convex solid, so ramp
// sides and other non-box shapes take wall jumps too. Returns the gap, or reach+1 when none.
float wall_probe(const Scene *s, float reach, Vector3 *n) {
    float r = s->buildings.player_radius, best = reach + 1.0f;
    Vector3 f = s->player.feet;
    float e = r + reach;
    int ix0 = 0, ix1 = -1, iz0 = 0, iz1 = -1;
    int grid = grid_ready(s);
    if (grid) grid_span(&s->coll, f.x - e, f.x + e, f.z - e, f.z + e, &ix0, &ix1, &iz0, &iz1);
    int count = grid ? 0 : s->world.solid_count;
    for (int iz = iz0; iz <= iz1; iz++)
        for (int ix = ix0; ix <= ix1; ix++) {
            int ci = iz * s->coll.ncx + ix;
            for (int k = s->coll.cell[ci]; k < s->coll.cell[ci + 1]; k++) {
                Vector3 ni;
                float gap = capsule_convex(f, s->player.eye_h, r, &s->world.solids[s->coll.items[k]], &ni);
                if (gap <= reach && fabsf(ni.y) < 0.7f && gap < best) { best = gap; *n = ni; }
            }
        }
    for (int i = 0; i < count; i++) {
        Vector3 ni;
        float gap = capsule_convex(f, s->player.eye_h, r, &s->world.solids[i], &ni);
        if (gap <= reach && fabsf(ni.y) < 0.7f && gap < best) { best = gap; *n = ni; }
    }
    return best;
}

// Fraction along a->b where the segment first enters a solid, clipped against each face plane;
// above 1 when it hits nothing.
static float seg_convex(Vector3 a, Vector3 d, const Convex *c) {
    float t0 = 0.0f, t1 = 1.0f;
    for (int i = 0; i < c->nf; i++) {
        float dist = Vector3DotProduct(c->n[i], a) - c->d[i];
        float den = Vector3DotProduct(c->n[i], d);
        if (den == 0.0f) { if (dist > 0.0f) return 2.0f; continue; }
        float t = -dist / den;
        if (den < 0.0f) { if (t > t0) t0 = t; } else if (t < t1) t1 = t;
        if (t0 > t1) return 2.0f;
    }
    return t0;
}

float segment_hit(const Scene *s, Vector3 a, Vector3 b) {
    Vector3 d = Vector3Subtract(b, a);
    float best = 2.0f;
    int ix0 = 0, ix1 = -1, iz0 = 0, iz1 = -1;
    int grid = grid_ready(s);
    if (grid) grid_span(&s->coll, fminf(a.x, b.x), fmaxf(a.x, b.x), fminf(a.z, b.z), fmaxf(a.z, b.z), &ix0, &ix1, &iz0, &iz1);
    int count = grid ? 0 : s->world.solid_count;
    for (int iz = iz0; iz <= iz1; iz++)
        for (int ix = ix0; ix <= ix1; ix++) {
            int ci = iz * s->coll.ncx + ix;
            for (int k = s->coll.cell[ci]; k < s->coll.cell[ci + 1]; k++) {
                float f = seg_convex(a, d, &s->world.solids[s->coll.items[k]]);
                if (f < best) best = f;
            }
        }
    for (int i = 0; i < count; i++) {
        float f = seg_convex(a, d, &s->world.solids[i]);
        if (f < best) best = f;
    }
    return best;
}
