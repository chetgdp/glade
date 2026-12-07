// Rays against the world triangles: BVH walk (mode 0) or brute force (mode 1).
uniform highp sampler2D u_nodes;
uniform highp sampler2D u_tris;
uniform int u_trace_mode;
uniform int u_tri_count;

const int BVH_STACK = 32;   // BVH_MAX_DEPTH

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

vec3 tri_albedo(int j) {
    return vec3(fetch(u_tris, 3 * j).w, fetch(u_tris, 3 * j + 1).w, fetch(u_tris, 3 * j + 2).w);
}

vec3 tri_normal(int j) {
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
// count > 0: leaf, ref = first triangle. count == 0: inner, ref = its entry. Entry 0 is the root.
// Leaves are tested as soon as their box is hit; only inner children go on the stack.
bool occluded(vec3 ro, vec3 rd) {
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

// Nearest triangle along rd (leaf order index), or -1 with t_hit = 1e30. BVH only.
int closest_hit(vec3 ro, vec3 rd, out float t_hit) {
    t_hit = 1e30;
    int best = -1;
    vec3 inv = safe_inv(rd);
    int stack[BVH_STACK];
    float tstack[BVH_STACK];  // entry distance of each pushed node, for the cull on pop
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
            if (sp < BVH_STACK) { stack[sp] = lnear ? int(ra.w) : int(la.w); tstack[sp] = lnear ? tr : tl; sp++; }
            e = lnear ? int(la.w) : int(ra.w);
            continue;
        }
        if (tl >= 0.0) { e = int(la.w); continue; }
        if (tr >= 0.0) { e = int(ra.w); continue; }
        bool found = false;
        while (sp > 0) {
            --sp;
            if (tstack[sp] < t_hit) { e = stack[sp]; found = true; break; }
        }
        if (!found) return best;
    }
    return best;
}
