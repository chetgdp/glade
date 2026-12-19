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
vec3 g_pill_col = vec3(0.0);

vec3 capNormal(vec3 a, vec3 b, vec3 p) {
    vec3 ba = b - a;
    float bl = max(dot(ba, ba), 1e-8);
    float u = clamp(dot(p - a, ba) / bl, 0.0, 1.0);
    return normalize(p - (a + ba * u));
}

// Entry distance along rd, or -1. Entry only: a ray already inside the capsule returns -1, and no
// exit is reported, so the camera's rays never start on the capsule's inner wall.
float capT(vec3 pa, vec3 pb, float r, vec3 ro, vec3 rd) {
    if (r <= 0.0) return -1.0;
    vec3 ba = pb - pa;
    float bl = dot(ba, ba);
    float u0 = bl > 1e-8 ? clamp(dot(ro - pa, ba) / bl, 0.0, 1.0) : 0.0;
    vec3 q = pa + ba * u0;
    if (dot(ro - q, ro - q) < r * r) return -1.0;
    // Cylinder body between the cap centres.
    vec3 oc = ro - pa;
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
        vec3 d = ro - (i == 0 ? pa : pb);
        float b = dot(d, rd);
        float disc = b * b - (dot(d, d) - r * r);
        if (disc >= 0.0) {
            float t = -b - sqrt(disc);
            if (t > 1e-4 && t < best) best = t;
        }
    }
    return best < 1e29 ? best : -1.0;
}

float pillT(vec3 ro, vec3 rd) { return capT(u_pill_a.xyz, u_pill_b.xyz, u_pill_a.w, ro, rd); }

// The enemy's skeleton: one capsule per bone, w of u_bone_a = radius. A bounding sphere around the
// whole skeleton is tested first, so a ray that misses him pays one sphere test, not 28 capsules.
#define MAX_BONES 28
uniform vec4 u_bone_a[MAX_BONES];
uniform vec4 u_bone_b[MAX_BONES];
uniform int u_bone_n;        // 0 disables the skeleton
uniform vec4 u_bone_bound;   // xyz centre, w radius
uniform vec3 u_bone_col;     // display-space albedo

// Nearest bone entry closer than tmax, or -1; k is the bone index.
float bonesT(vec3 ro, vec3 rd, float tmax, out int k) {
    k = -1;
    if (u_bone_n == 0) return -1.0;
    vec3 d = ro - u_bone_bound.xyz;
    float b = dot(d, rd), c = dot(d, d) - u_bone_bound.w * u_bone_bound.w;
    if (c > 0.0 && (b > 0.0 || b * b < c)) return -1.0;
    float best = tmax;
    for (int i = 0; i < MAX_BONES; i++) {
        if (i >= u_bone_n) break;
        float t = capT(u_bone_a[i].xyz, u_bone_b[i].xyz, u_bone_a[i].w, ro, rd);
        if (t > 0.0 && t < best) { best = t; k = i; }
    }
    return k >= 0 ? best : -1.0;
}



vec3 tri_albedo(int j) {
    if (g_pill_hit) return g_pill_col;
    return vec3(fetch(u_tris, 3 * j).w, fetch(u_tris, 3 * j + 1).w, fetch(u_tris, 3 * j + 2).w);
}

vec3 tri_normal(int j) {
    if (g_pill_hit) return g_pill_n;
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



// Node entry e is texels 4e..4e+3: (L.lo, L.ref), (L.hi, L.count), (R.lo, R.ref), (R.hi, R.count).
// count > 0: leaf, ref = first triangle. count == 0: inner, ref = its entry. Entry 0 is the world's root.
// Leaves are tested as soon as their box is hit; only inner children go on the stack.
// Any hit closer than tmax in the tree under entry e. A point light's shadow ray must stop at the light: a hit past it is
// behind the light, and counting it lit a wall only where the line through the lamp happened to
// escape the arena, thin straight bands in an X (the vertical court's pillar lamps). The sun and
// the moon pass 1e30.
bool walkAny(int e, vec3 ro, vec3 rd, vec3 inv, float tmax) {
    int stack[BVH_STACK];
    int sp = 0;
    for (;;) {
        vec4 la = fetch(u_nodes, 4 * e), lb = fetch(u_nodes, 4 * e + 1);
        vec4 ra = fetch(u_nodes, 4 * e + 2), rb = fetch(u_nodes, 4 * e + 3);
        bool hl = slab(la.xyz, lb.xyz, ro, inv, tmax) >= 0.0;
        bool hr = slab(ra.xyz, rb.xyz, ro, inv, tmax) >= 0.0;
        int lc = int(lb.w), rc = int(rb.w);
        if (hl && lc > 0) {
            for (int k = 0; k < lc; k++) { float t = triT(int(la.w) + k, ro, rd); if (t > 0.0 && t < tmax) return true; }
            hl = false;
        }
        if (hr && rc > 0) {
            for (int k = 0; k < rc; k++) { float t = triT(int(ra.w) + k, ro, rd); if (t > 0.0 && t < tmax) return true; }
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

// The player's body (player_rig.c) is a second tree in the same two textures: its skinned
// triangles and refitted boxes are rewritten each frame into the rows bvh_upload reserves at the
// end. The first reserved node texel holds the body's box and, in w, its root entry; w = 0 means
// no body is posed, and the capsule casts the shadow instead. Shadow rays only: closest_hit still
// sees the capsule.
const int BODY_NODE_ROWS = 2;   // scene.h

bool occludedT(vec3 ro, vec3 rd, float tmax) {
    vec3 inv = safe_inv(rd);
    int hb = (textureSize(u_nodes, 0).y - BODY_NODE_ROWS) << 12;
    vec4 b0 = fetch(u_nodes, hb);
    if (b0.w > 0.0) {
        if (slab(b0.xyz, fetch(u_nodes, hb + 1).xyz, ro, inv, tmax) >= 0.0 && walkAny(int(b0.w), ro, rd, inv, tmax)) return true;
    } else {
        float tp = pillT(ro, rd);
        if (tp > 0.0 && tp < tmax) return true;
    }
    int bk;
    if (bonesT(ro, rd, tmax, bk) > 0.0) return true;
    if (u_trace_mode == 1) {
        for (int j = 0; j < u_tri_count; j++) {
            float t = triT(j, ro, rd);
            if (t > 0.0 && t < tmax) return true;
        }
        return false;
    }
    return walkAny(0, ro, rd, inv, tmax);
}

bool occluded(vec3 ro, vec3 rd) { return occludedT(ro, rd, 1e30); }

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
        if (sp == 0) return best;
        e = stack[--sp];
    }
    return best;
}

// Nearest surface along rd: the world plus the player's capsule and the enemy bones. The capsules
// are compared first, and the walk prunes everything past them, so a triangle only wins when it
// is nearer. tmax bounds the search; 0 is uncapped.
int closest_hit(vec3 ro, vec3 rd, out float t_hit, float tmax) {
    t_hit = tmax > 0.0 ? tmax : 1e30;
    g_pill_hit = false;
    float tp = pillT(ro, rd);
    bool pill = tp > 0.0 && tp < t_hit;
    if (pill) t_hit = tp;
    int bk;
    float tb = bonesT(ro, rd, t_hit, bk);
    bool bone = tb > 0.0;
    if (bone) { t_hit = tb; pill = false; }
    int j = closest_world(ro, rd, t_hit);
    if (j >= 0) return j;
    if (pill || bone) {
        g_pill_hit = true;
        vec3 p = ro + rd * t_hit;
        g_pill_n = pill ? capNormal(u_pill_a.xyz, u_pill_b.xyz, p) : capNormal(u_bone_a[bk].xyz, u_bone_b[bk].xyz, p);
        g_pill_col = pill ? u_pill_col : u_bone_col;
        return 0;
    }
    return -1;
}
