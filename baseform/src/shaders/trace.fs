// Rays against the world triangles: BVH walk (mode 0) or brute force (mode 1).
uniform highp sampler2D u_nodes;
uniform highp sampler2D u_tris;
uniform int u_trace_mode;
uniform int u_tri_count;

const int BVH_STACK = 26;   // BVH_MAX_DEPTH

vec4 fetch(highp sampler2D s, int t) { return texelFetch(s, ivec2(t & 4095, t >> 12), 0); }

// Hit distance along rd, or -1.
float triT(int j, vec3 ro, vec3 rd) {
    vec3 v0 = fetch(u_tris, 3 * j).xyz;
    vec3 e1 = fetch(u_tris, 3 * j + 1).xyz;
    vec3 e2 = fetch(u_tris, 3 * j + 2).xyz;
    vec3 p = cross(rd, e2);
    float det = dot(e1, p);
    if (abs(det) < 1e-9) return -1.0;
    float inv = 1.0 / det;
    vec3 s = ro - v0;
    float u = dot(s, p) * inv;
    if (u < 0.0 || u > 1.0) return -1.0;
    vec3 q = cross(s, e1);
    float v = dot(rd, q) * inv;
    if (v < 0.0 || u + v > 1.0) return -1.0;
    float t = dot(e2, q) * inv;
    return t > 1e-4 ? t : -1.0;
}

bool hitTri(int j, vec3 ro, vec3 rd) { return triT(j, ro, rd) > 0.0; }

// The player's capsule: the collision capsule's axis endpoints and radius, traced as one convex
// primitive so it casts a shadow and shows in a mirror ray. It is never rasterised, so the first
// person view has no model of it; a ray that starts inside it (the eye's own bounce ray) is a miss,
// which keeps the camera from seeing the inside of its own body. One flat albedo, no material.
uniform vec4 u_pill_a;    // bottom sphere centre, w = radius; radius 0 disables the capsule
uniform vec4 u_pill_b;    // top sphere centre
uniform vec3 u_pill_col;  // display-space albedo
bool g_pill_hit = false;
vec3 g_pill_n = vec3(0.0, 1.0, 0.0);

vec3 pillNormal(vec3 p) {
    vec3 ba = u_pill_b.xyz - u_pill_a.xyz;
    float bl = max(dot(ba, ba), 1e-8);
    float u = clamp(dot(p - u_pill_a.xyz, ba) / bl, 0.0, 1.0);
    return normalize(p - (u_pill_a.xyz + ba * u));
}

// Entry distance along rd, or -1. Entry only: a ray already inside the capsule returns -1, and no
// exit is reported, so the camera's rays never start on the capsule's inner wall.
float pillT(vec3 ro, vec3 rd) {
    float r = u_pill_a.w;
    if (r <= 0.0) return -1.0;
    vec3 ba = u_pill_b.xyz - u_pill_a.xyz;
    float bl = dot(ba, ba);
    float u0 = bl > 1e-8 ? clamp(dot(ro - u_pill_a.xyz, ba) / bl, 0.0, 1.0) : 0.0;
    vec3 q = u_pill_a.xyz + ba * u0;
    if (dot(ro - q, ro - q) < r * r) return -1.0;
    // Cylinder body between the cap centres.
    vec3 oc = ro - u_pill_a.xyz;
    float inv = bl > 1e-8 ? 1.0 / bl : 0.0;
    vec3 dp = rd - ba * (dot(rd, ba) * inv);
    vec3 op = oc - ba * (dot(oc, ba) * inv);
    float A = dot(dp, dp), B = 2.0 * dot(op, dp), C = dot(op, op) - r * r;
    float best = 1e30;
    if (A > 1e-12) {
        float disc = B * B - 4.0 * A * C;
        if (disc >= 0.0) {
            float t = (-B - sqrt(disc)) / (2.0 * A);
            float y = dot(oc + rd * t, ba) * inv;
            if (t > 1e-4 && y >= 0.0 && y <= 1.0) best = t;
        }
    }
    // The two cap spheres.
    for (int i = 0; i < 2; i++) {
        vec3 d = ro - (i == 0 ? u_pill_a.xyz : u_pill_b.xyz);
        float b = dot(d, rd);
        float disc = b * b - (dot(d, d) - r * r);
        if (disc >= 0.0) {
            float t = -b - sqrt(disc);
            if (t > 1e-4 && t < best) best = t;
        }
    }
    return best < 1e29 ? best : -1.0;
}


#ifdef LIT_OBJECTS
// Work list item 10: the moving cars. The static object texture holds every car's node entries
// followed by its object-space triangles; the small dynamic texture holds the instance records and
// the per-frame top-level nodes, and is rewritten every frame. A leaf ref inside an object node is
// a global triangle index, so an instance only needs its own root entry.
uniform highp sampler2D u_obj_geo;   // object nodes, then object triangles
uniform highp sampler2D u_obj_dyn;   // instance records at 0, top-level nodes from CAR_TLAS_BASE
uniform int u_obj_count;             // instances; 0 early-outs every object walk
uniform int u_obj_tri_base;          // first triangle texel inside u_obj_geo

int g_obj_inst = -1;   // instance of the last closest_hit's object hit, -1 = a world triangle
int g_obj_tri = -1;    // its global object triangle index

// Vertex k (0 = origin, 1 = b - a, 2 = c - a) of global object triangle j. Three texels a
// triangle, the same layout the world tri texture uses; the base is in texels, not triangles.
vec4 obj_tri(int j, int k) {
    int t = u_obj_tri_base + 3 * j + k;
    return texelFetch(u_obj_geo, ivec2(t & 4095, t >> 12), 0);
}
// The dynamic texture is 64 texels wide: a frame updates only a few hundred bytes.
vec4 obj_dyn(int t) { return texelFetch(u_obj_dyn, ivec2(t & 63, t >> 6), 0); }
vec3 obj_albedo(int j) {
    return vec3(obj_tri(j, 0).w, obj_tri(j, 1).w, obj_tri(j, 2).w);
}
// The stored rows are the inverse transform's; the transform is a yaw plus a translation, so the
// upper 3x3 is orthonormal and its transpose (built here as the matrix whose columns are those
// rows) turns an object-space normal into world space.
vec3 obj_rot_normal(int i, vec3 n) {
    vec3 r0 = obj_dyn(9 * i + 2).xyz, r1 = obj_dyn(9 * i + 3).xyz, r2 = obj_dyn(9 * i + 4).xyz;
    return normalize(mat3(r0, r1, r2) * n);
}
#endif

vec3 tri_albedo(int j) {
    if (g_pill_hit) return u_pill_col;
#ifdef LIT_OBJECTS
    if (g_obj_inst >= 0) return obj_albedo(g_obj_tri);
#endif
    return vec3(fetch(u_tris, 3 * j).w, fetch(u_tris, 3 * j + 1).w, fetch(u_tris, 3 * j + 2).w);
}

vec3 tri_normal(int j) {
    if (g_pill_hit) return g_pill_n;
#ifdef LIT_OBJECTS
    if (g_obj_inst >= 0)
        return obj_rot_normal(g_obj_inst, normalize(cross(obj_tri(g_obj_tri, 1).xyz, obj_tri(g_obj_tri, 2).xyz)));
#endif
    return normalize(cross(fetch(u_tris, 3 * j + 1).xyz, fetch(u_tris, 3 * j + 2).xyz));
}

// Entry distance, or -1 on a miss or an entry at or past tmax.
float slab(vec3 lo, vec3 hi, vec3 ro, vec3 inv, float tmax) {
    vec3 a = (lo - ro) * inv, b = (hi - ro) * inv;
    vec3 mn = min(a, b), mx = max(a, b);
    float t0 = max(max(mn.x, mn.y), max(mn.z, 0.0));
    float t1 = min(min(mx.x, mx.y), mx.z);
    return t1 >= t0 && t0 < tmax ? t0 : -1.0;
}

vec3 safe_inv(vec3 rd) {
    vec3 sg = mix(vec3(-1.0), vec3(1.0), step(0.0, rd));
    return 1.0 / (sg * max(abs(rd), vec3(1e-8)));
}


#ifdef LIT_OBJECTS
// Object-space triangle test. `j` is a global triangle index in u_obj_geo; t is directly
// comparable with the world's because the car transform has no scale.
float objTriT(int j, vec3 ro, vec3 rd) {
    vec3 v0 = obj_tri(j, 0).xyz;
    vec3 e1 = obj_tri(j, 1).xyz;
    vec3 e2 = obj_tri(j, 2).xyz;
    vec3 p = cross(rd, e2);
    float det = dot(e1, p);
    if (abs(det) < 1e-9) return -1.0;
    float inv = 1.0 / det;
    vec3 s = ro - v0;
    float u = dot(s, p) * inv;
    if (u < 0.0 || u > 1.0) return -1.0;
    vec3 q = cross(s, e1);
    float v = dot(rd, q) * inv;
    if (v < 0.0 || u + v > 1.0) return -1.0;
    float t = dot(e2, q) * inv;
    return t > 1e-4 ? t : -1.0;
}

// One instance's object tree, in object space, with the caller's nearest-hit distance as bound.
// Returns the nearest triangle of this instance inside that bound (and lowers it), or false.
bool objInstWalk(int i, vec3 ro, vec3 rd, inout float t_hit, out int tri) {
    tri = -1;
    vec3 r0 = obj_dyn(9 * i + 2).xyz, r1 = obj_dyn(9 * i + 3).xyz, r2 = obj_dyn(9 * i + 4).xyz;
    vec3 roo = vec3(dot(r0, ro) + obj_dyn(9 * i + 2).w, dot(r1, ro) + obj_dyn(9 * i + 3).w,
                    dot(r2, ro) + obj_dyn(9 * i + 4).w);
    vec3 rdo = vec3(dot(r0, rd), dot(r1, rd), dot(r2, rd));
    vec3 inv = safe_inv(rdo);
    int stack[20];
    int sp = 0;
    int e = int(obj_dyn(9 * i).w);
    bool any = false;
    for (;;) {
        vec4 la = fetch(u_obj_geo, 4 * e), lb = fetch(u_obj_geo, 4 * e + 1);
        vec4 ra = fetch(u_obj_geo, 4 * e + 2), rb = fetch(u_obj_geo, 4 * e + 3);
        float tl = slab(la.xyz, lb.xyz, roo, inv, t_hit);
        float tr = slab(ra.xyz, rb.xyz, roo, inv, t_hit);
        int lc = int(lb.w), rc = int(rb.w);
        if (tl >= 0.0 && lc > 0) {
            for (int k = 0; k < lc; k++) {
                int j = int(la.w) + k;
                float t = objTriT(j, roo, rdo);
                if (t > 0.0 && t < t_hit) { t_hit = t; tri = j; any = true; }
            }
            tl = -1.0;
        }
        if (tr >= 0.0 && rc > 0) {
            for (int k = 0; k < rc; k++) {
                int j = int(ra.w) + k;
                float t = objTriT(j, roo, rdo);
                if (t > 0.0 && t < t_hit) { t_hit = t; tri = j; any = true; }
            }
            tr = -1.0;
        }
        if (tl >= t_hit) tl = -1.0;
        if (tr >= t_hit) tr = -1.0;
        if (tl >= 0.0 && tr >= 0.0) {
            bool lnear = tl <= tr;
            if (sp < 20) stack[sp++] = lnear ? int(ra.w) : int(la.w);
            e = lnear ? int(la.w) : int(ra.w);
            continue;
        }
        if (tl >= 0.0) { e = int(la.w); continue; }
        if (tr >= 0.0) { e = int(ra.w); continue; }
        if (sp == 0) return any;
        e = stack[--sp];
    }
}

// Top-level walk over the instance boxes. Any hit: a shadow ray stops at the first car triangle.
bool objInstAny(int i, vec3 ro, vec3 rd) {
    vec3 r0 = obj_dyn(9 * i + 2).xyz, r1 = obj_dyn(9 * i + 3).xyz, r2 = obj_dyn(9 * i + 4).xyz;
    vec3 roo = vec3(dot(r0, ro) + obj_dyn(9 * i + 2).w, dot(r1, ro) + obj_dyn(9 * i + 3).w,
                    dot(r2, ro) + obj_dyn(9 * i + 4).w);
    vec3 rdo = vec3(dot(r0, rd), dot(r1, rd), dot(r2, rd));
    vec3 inv = safe_inv(rdo);
    int stack[20];
    int sp = 0;
    int e = int(obj_dyn(9 * i).w);
    for (;;) {
        vec4 la = fetch(u_obj_geo, 4 * e), lb = fetch(u_obj_geo, 4 * e + 1);
        vec4 ra = fetch(u_obj_geo, 4 * e + 2), rb = fetch(u_obj_geo, 4 * e + 3);
        bool hl = slab(la.xyz, lb.xyz, roo, inv, 1e30) >= 0.0;
        bool hr = slab(ra.xyz, rb.xyz, roo, inv, 1e30) >= 0.0;
        int lc = int(lb.w), rc = int(rb.w);
        if (hl && lc > 0) {
            for (int k = 0; k < lc; k++) if (objTriT(int(la.w) + k, roo, rdo) > 0.0) return true;
            hl = false;
        }
        if (hr && rc > 0) {
            for (int k = 0; k < rc; k++) if (objTriT(int(ra.w) + k, roo, rdo) > 0.0) return true;
            hr = false;
        }
        if (hl && hr) { if (sp < 20) stack[sp++] = int(ra.w); e = int(la.w); }
        else if (hl) e = int(la.w);
        else if (hr) e = int(ra.w);
        else if (sp > 0) e = stack[--sp];
        else return false;
    }
}

// Top-level any-hit: both children's world boxes, then each leaf instance's tree.
bool obj_occluded(vec3 ro, vec3 rd) {
    if (u_obj_count <= 0) return false;
    vec3 inv = safe_inv(rd);
    int stack[8];
    int sp = 0;
    int e = 0;
    for (;;) {
        int b = 64 + 4 * e;   // CAR_TLAS_BASE
        vec4 la = obj_dyn(b), lb = obj_dyn(b + 1), ra = obj_dyn(b + 2), rb = obj_dyn(b + 3);
        bool hl = slab(la.xyz, lb.xyz, ro, inv, 1e30) >= 0.0;
        bool hr = slab(ra.xyz, rb.xyz, ro, inv, 1e30) >= 0.0;
        int lc = int(lb.w), rc = int(rb.w);
        if (hl && lc > 0) {
            for (int k = 0; k < lc; k++) {
                int i = int(la.w) + k;
                if (i < u_obj_count && objInstAny(i, ro, rd)) return true;
            }
            hl = false;
        }
        if (hr && rc > 0) {
            for (int k = 0; k < rc; k++) {
                int i = int(ra.w) + k;
                if (i < u_obj_count && objInstAny(i, ro, rd)) return true;
            }
            hr = false;
        }
        if (hl && hr) { if (sp < 8) stack[sp++] = int(ra.w); e = int(la.w); }
        else if (hl) e = int(la.w);
        else if (hr) e = int(ra.w);
        else if (sp > 0) e = stack[--sp];
        else return false;
    }
}

// Top-level nearest: compare every instance triangle against the static nearest-hit distance,
// and record the winning instance so tri_albedo / tri_normal fetch from the object data.
int closest_hit_objects(int best, inout float t_hit, vec3 ro, vec3 rd) {
    g_obj_inst = -1;
    g_obj_tri = -1;
    if (u_obj_count <= 0) return best;
    vec3 inv = safe_inv(rd);
    int stack[8];
    int sp = 0;
    int e = 0;
    for (;;) {
        int b = 64 + 4 * e;   // CAR_TLAS_BASE
        vec4 la = obj_dyn(b), lb = obj_dyn(b + 1), ra = obj_dyn(b + 2), rb = obj_dyn(b + 3);
        float tl = slab(la.xyz, lb.xyz, ro, inv, t_hit);
        float tr = slab(ra.xyz, rb.xyz, ro, inv, t_hit);
        int lc = int(lb.w), rc = int(rb.w);
        if (tl >= 0.0 && lc > 0) {
            for (int k = 0; k < lc; k++) {
                int i = int(la.w) + k;
                int tri;
                if (i < u_obj_count && objInstWalk(i, ro, rd, t_hit, tri)) {
                    g_obj_inst = i; g_obj_tri = tri;
                    if (best < 0) best = 0;
                }
            }
            tl = -1.0;
        }
        if (tr >= 0.0 && rc > 0) {
            for (int k = 0; k < rc; k++) {
                int i = int(ra.w) + k;
                int tri;
                if (i < u_obj_count && objInstWalk(i, ro, rd, t_hit, tri)) {
                    g_obj_inst = i; g_obj_tri = tri;
                    if (best < 0) best = 0;
                }
            }
            tr = -1.0;
        }
        if (tl >= t_hit) tl = -1.0;
        if (tr >= t_hit) tr = -1.0;
        if (tl >= 0.0 && tr >= 0.0) {
            bool lnear = tl <= tr;
            if (sp < 8) stack[sp++] = lnear ? int(ra.w) : int(la.w);
            e = lnear ? int(la.w) : int(ra.w);
            continue;
        }
        if (tl >= 0.0) { e = int(la.w); continue; }
        if (tr >= 0.0) { e = int(ra.w); continue; }
        if (sp == 0) return best;
        e = stack[--sp];
    }
}
#endif

// Node entry e is texels 4e..4e+3: (L.lo, L.ref), (L.hi, L.count), (R.lo, R.ref), (R.hi, R.count).
// count > 0: leaf, ref = first triangle. count == 0: inner, ref = its entry. Entry 0 is the root.
// Leaves are tested as soon as their box is hit; only inner children go on the stack.
bool occluded(vec3 ro, vec3 rd) {
    if (pillT(ro, rd) > 0.0) return true;
#ifdef LIT_OBJECTS
    // The cars are boxes in the same world; one hidden car is enough to shadow the point.
    if (obj_occluded(ro, rd)) return true;
#endif
    if (u_trace_mode == 1) {
        for (int j = 0; j < u_tri_count; j++)
            if (hitTri(j, ro, rd)) return true;
        return false;
    }
    vec3 inv = safe_inv(rd);
    int stack[BVH_STACK];
    int sp = 0;
    int e = 0;
    for (;;) {
        vec4 la = fetch(u_nodes, 4 * e), lb = fetch(u_nodes, 4 * e + 1);
        vec4 ra = fetch(u_nodes, 4 * e + 2), rb = fetch(u_nodes, 4 * e + 3);
        bool hl = slab(la.xyz, lb.xyz, ro, inv, 1e30) >= 0.0;
        bool hr = slab(ra.xyz, rb.xyz, ro, inv, 1e30) >= 0.0;
        int lc = int(lb.w), rc = int(rb.w);
        if (hl && lc > 0) {
            for (int k = 0; k < lc; k++) if (hitTri(int(la.w) + k, ro, rd)) return true;
            hl = false;
        }
        if (hr && rc > 0) {
            for (int k = 0; k < rc; k++) if (hitTri(int(ra.w) + k, ro, rd)) return true;
            hr = false;
        }
        // Any hit ends the walk, so the visiting order does not matter.
        if (hl && hr) { if (sp < BVH_STACK) stack[sp++] = int(ra.w); e = int(la.w); }
        else if (hl) e = int(la.w);
        else if (hr) e = int(ra.w);
        else if (sp > 0) e = stack[--sp];
        else return false;
    }
    return false;
}

// Nearest world triangle along rd (leaf order index), or -1. t_hit bounds the search: a node
// entry past it is pruned, and a surface past it is not a hit at all (work list item 7's ray cap).
int closest_world(vec3 ro, vec3 rd, inout float t_hit) {
    int best = -1;
    vec3 inv = safe_inv(rd);
    // No entry distances on the stack: a second per-thread array cost ~5 ms of occupancy, more than
    // the pop cull saved; a popped node's children still meet the slab test against t_hit.
    int stack[BVH_STACK];
    int sp = 0;
    int e = 0;
    for (;;) {
        vec4 la = fetch(u_nodes, 4 * e), lb = fetch(u_nodes, 4 * e + 1);
        vec4 ra = fetch(u_nodes, 4 * e + 2), rb = fetch(u_nodes, 4 * e + 3);
        float tl = slab(la.xyz, lb.xyz, ro, inv, t_hit);
        float tr = slab(ra.xyz, rb.xyz, ro, inv, t_hit);
        int lc = int(lb.w), rc = int(rb.w);
        if (tl >= 0.0 && lc > 0) {
            for (int k = 0; k < lc; k++) {
                float t = triT(int(la.w) + k, ro, rd);
                if (t > 0.0 && t < t_hit) { t_hit = t; best = int(la.w) + k; }
            }
            tl = -1.0;
        }
        if (tr >= 0.0 && rc > 0) {
            for (int k = 0; k < rc; k++) {
                float t = triT(int(ra.w) + k, ro, rd);
                if (t > 0.0 && t < t_hit) { t_hit = t; best = int(ra.w) + k; }
            }
            tr = -1.0;
        }
        // A leaf hit may have moved t_hit in front of the other child's entry.
        if (tl >= t_hit) tl = -1.0;
        if (tr >= t_hit) tr = -1.0;
        if (tl >= 0.0 && tr >= 0.0) {
            bool lnear = tl <= tr;
            if (sp < BVH_STACK) stack[sp++] = lnear ? int(ra.w) : int(la.w);
            e = lnear ? int(la.w) : int(ra.w);
            continue;
        }
        if (tl >= 0.0) { e = int(la.w); continue; }
        if (tr >= 0.0) { e = int(ra.w); continue; }
#ifdef LIT_OBJECTS
        if (sp == 0) return closest_hit_objects(best, t_hit, ro, rd);
#else
        if (sp == 0) return best;
#endif
        e = stack[--sp];
    }
#ifdef LIT_OBJECTS
    return closest_hit_objects(best, t_hit, ro, rd);
#else
    return best;
#endif
}

// Nearest surface along rd: the world and its objects, plus the player's capsule. The capsule is
// compared first, and the walk prunes everything past it, so a triangle or an object only wins when
// it is nearer. tmax bounds the search; 0 is uncapped.
int closest_hit(vec3 ro, vec3 rd, out float t_hit, float tmax) {
    t_hit = tmax > 0.0 ? tmax : 1e30;
    g_pill_hit = false;
    float tp = pillT(ro, rd);
    bool pill = tp > 0.0 && tp < t_hit;
    if (pill) t_hit = tp;
    int j = closest_world(ro, rd, t_hit);
    if (j >= 0) return j;
    if (pill) {
        g_pill_hit = true;
        g_pill_n = pillNormal(ro + rd * t_hit);
        return 0;
    }
    return -1;
}
