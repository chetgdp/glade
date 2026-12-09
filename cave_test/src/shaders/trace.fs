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



#ifdef LIT_OBJECTS
// The letters: every glyph the article uses is one extruded mesh in em units with its own small
// tree (u_obj_geo: node entries, then triangles from u_obj_tri_base). Every glyph of the laid-out
// article is one instance: (offset xyz, uniform scale) and (root entry), at u_obj_inst_base in
// u_obj_dyn, under a top-level tree from texel 0 built once per layout in page space. Scrolling is
// one number: page space is world space shifted by u_text.x in y. The letters only exist inside the
// window the visible wall can see (world y from u_text.y to u_text.z), so the ray is clipped to that
// slab before the walk, the same cut the old mask made.
uniform highp sampler2D u_obj_geo;
uniform highp sampler2D u_obj_dyn;
uniform int u_obj_count;             // instances; 0 early-outs every text walk
uniform int u_obj_tri_base;          // first triangle texel inside u_obj_geo
uniform int u_obj_inst_base;         // first instance texel inside u_obj_dyn
uniform vec3 u_text;                 // page-to-world y offset, band low y, band high y (m)

const int TEXT_TLAS_STACK = 24;      // TEXT_TLAS_DEPTH
const int TEXT_GLYPH_STACK = 16;     // TEXT_GLYPH_DEPTH

int g_obj_inst = -1;   // instance of the last closest_hit's letter hit, -1 = a world triangle
int g_obj_tri = -1;    // its global glyph triangle index

vec4 obj_tri(int j, int k) { return fetch(u_obj_geo, u_obj_tri_base + 3 * j + k); }
vec3 obj_albedo(int j) { return vec3(obj_tri(j, 0).w, obj_tri(j, 1).w, obj_tri(j, 2).w); }
// Uniform scale and a translation: the object normal is the world normal.
vec3 obj_rot_normal(int i, vec3 n) { return n; }
#endif

vec3 tri_albedo(int j) {
#ifdef LIT_OBJECTS
    if (g_obj_inst >= 0) return obj_albedo(g_obj_tri);
#endif
    return vec3(fetch(u_tris, 3 * j).w, fetch(u_tris, 3 * j + 1).w, fetch(u_tris, 3 * j + 2).w);
}

vec3 tri_normal(int j) {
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
float slabR(vec3 lo, vec3 hi, vec3 ro, vec3 inv, float tmin, float tmax) {
    vec3 a = (lo - ro) * inv, b = (hi - ro) * inv;
    vec3 mn = min(a, b), mx = max(a, b);
    float t0 = max(max(mn.x, mn.y), max(mn.z, tmin));
    float t1 = min(min(mx.x, mx.y), mx.z);
    return t1 >= t0 && t0 < tmax ? t0 : -1.0;
}

// The ray's stretch inside the window band, intersected with [0, tmax). False if empty.
bool textBand(vec3 ro, vec3 rd, inout float t0, inout float t1) {
    if (u_obj_count <= 0) return false;
    if (abs(rd.y) < 1e-8) {
        if (ro.y < u_text.y || ro.y > u_text.z) return false;
    } else {
        float a = (u_text.y - ro.y) / rd.y, b = (u_text.z - ro.y) / rd.y;
        t0 = max(t0, min(a, b));
        t1 = min(t1, max(a, b));
    }
    return t1 > t0;
}

// Glyph triangle j in object space; t is the world t because rdo = rd / scale.
float objTriT(int j, vec3 ro, vec3 rd) {
    vec3 v0 = obj_tri(j, 0).xyz;
    vec3 e1 = obj_tri(j, 1).xyz;
    vec3 e2 = obj_tri(j, 2).xyz;
    vec3 p = cross(rd, e2);
    float det = dot(e1, p);
    if (abs(det) < 1e-12) return -1.0;
    float inv = 1.0 / det;
    vec3 s = ro - v0;
    float u = dot(s, p) * inv;
    if (u < 0.0 || u > 1.0) return -1.0;
    vec3 q = cross(s, e1);
    float v = dot(rd, q) * inv;
    if (v < 0.0 || u + v > 1.0) return -1.0;
    return dot(e2, q) * inv;
}

// One glyph instance. any: stop at the first triangle in [tmin, tmax). Otherwise lower tmax to the
// nearest one and return its index.
int glyphWalk(int i, vec3 rp, vec3 rd, float tmin, inout float tmax, bool any) {
    vec4 a = fetch(u_obj_dyn, u_obj_inst_base + 2 * i);
    int e = int(fetch(u_obj_dyn, u_obj_inst_base + 2 * i + 1).x + 0.5);
    vec3 roo = (rp - a.xyz) / a.w, rdo = rd / a.w;
    vec3 inv = safe_inv(rdo);
    int stack[TEXT_GLYPH_STACK];
    int sp = 0;
    int tri = -1;
    for (;;) {
        vec4 la = fetch(u_obj_geo, 4 * e), lb = fetch(u_obj_geo, 4 * e + 1);
        vec4 ra = fetch(u_obj_geo, 4 * e + 2), rb = fetch(u_obj_geo, 4 * e + 3);
        float tl = slabR(la.xyz, lb.xyz, roo, inv, tmin, tmax);
        float tr = slabR(ra.xyz, rb.xyz, roo, inv, tmin, tmax);
        int lc = int(lb.w), rc = int(rb.w);
        if (tl >= 0.0 && lc > 0) {
            for (int k = 0; k < lc; k++) {
                float t = objTriT(int(la.w) + k, roo, rdo);
                if (t >= tmin && t < tmax) { tmax = t; tri = int(la.w) + k; if (any) return tri; }
            }
            tl = -1.0;
        }
        if (tr >= 0.0 && rc > 0) {
            for (int k = 0; k < rc; k++) {
                float t = objTriT(int(ra.w) + k, roo, rdo);
                if (t >= tmin && t < tmax) { tmax = t; tri = int(ra.w) + k; if (any) return tri; }
            }
            tr = -1.0;
        }
        if (tl >= tmax) tl = -1.0;
        if (tr >= tmax) tr = -1.0;
        if (tl >= 0.0 && tr >= 0.0) {
            bool lnear = tl <= tr;
            if (sp < TEXT_GLYPH_STACK) stack[sp++] = lnear ? int(ra.w) : int(la.w);
            e = lnear ? int(la.w) : int(ra.w);
            continue;
        }
        if (tl >= 0.0) { e = int(la.w); continue; }
        if (tr >= 0.0) { e = int(ra.w); continue; }
        if (sp == 0) return tri;
        e = stack[--sp];
    }
}

// Top-level walk over the article's glyph boxes in page space, clipped to the window band.
// Returns the hit instance (and its triangle in tri) or -1; tmax is lowered to the hit.
int textWalk(vec3 ro, vec3 rd, inout float tmax, out int tri, bool any) {
    tri = -1;
    float t0 = 1e-4, t1 = tmax;
    if (!textBand(ro, rd, t0, t1)) return -1;
    vec3 rp = ro - vec3(0.0, u_text.x, 0.0);
    vec3 inv = safe_inv(rd);
    int stack[TEXT_TLAS_STACK];
    int sp = 0;
    int e = 0;
    int inst = -1;
    for (;;) {
        vec4 la = fetch(u_obj_dyn, 4 * e), lb = fetch(u_obj_dyn, 4 * e + 1);
        vec4 ra = fetch(u_obj_dyn, 4 * e + 2), rb = fetch(u_obj_dyn, 4 * e + 3);
        float tl = slabR(la.xyz, lb.xyz, rp, inv, t0, t1);
        float tr = slabR(ra.xyz, rb.xyz, rp, inv, t0, t1);
        int lc = int(lb.w), rc = int(rb.w);
        if (tl >= 0.0 && lc > 0) {
            for (int k = 0; k < lc; k++) {
                int i = int(la.w) + k;
                int j = glyphWalk(i, rp, rd, t0, t1, any);
                if (j >= 0) { inst = i; tri = j; if (any) { tmax = t1; return inst; } }
            }
            tl = -1.0;
        }
        if (tr >= 0.0 && rc > 0) {
            for (int k = 0; k < rc; k++) {
                int i = int(ra.w) + k;
                int j = glyphWalk(i, rp, rd, t0, t1, any);
                if (j >= 0) { inst = i; tri = j; if (any) { tmax = t1; return inst; } }
            }
            tr = -1.0;
        }
        if (tl >= t1) tl = -1.0;
        if (tr >= t1) tr = -1.0;
        if (tl >= 0.0 && tr >= 0.0) {
            bool lnear = tl <= tr;
            if (sp < TEXT_TLAS_STACK) stack[sp++] = lnear ? int(ra.w) : int(la.w);
            e = lnear ? int(la.w) : int(ra.w);
            continue;
        }
        if (tl >= 0.0) { e = int(la.w); continue; }
        if (tr >= 0.0) { e = int(ra.w); continue; }
        if (sp == 0) break;
        e = stack[--sp];
    }
    if (inst >= 0) tmax = t1;
    return inst;
}

bool obj_occluded(vec3 ro, vec3 rd, float tmax) {
    int tri;
    float t = tmax;
    return textWalk(ro, rd, t, tri, true) >= 0;
}

// Nearest: the letters against the world's nearest-hit distance; a letter hit is recorded so
// tri_albedo / tri_normal fetch the glyph's triangle instead.
int closest_hit_objects(int best, inout float t_hit, vec3 ro, vec3 rd) {
    g_obj_inst = -1;
    g_obj_tri = -1;
    int tri;
    int i = textWalk(ro, rd, t_hit, tri, false);
    if (i >= 0) {
        g_obj_inst = i;
        g_obj_tri = tri;
        if (best < 0) best = 0;
    }
    return best;
}
#endif

// Node entry e is texels 4e..4e+3: (L.lo, L.ref), (L.hi, L.count), (R.lo, R.ref), (R.hi, R.count).
// count > 0: leaf, ref = first triangle. count == 0: inner, ref = its entry. Entry 0 is the root.
// Leaves are tested as soon as their box is hit; only inner children go on the stack.
// tmax bounds the ray: a point light has surfaces behind it that must not shadow it.
bool occluded(vec3 ro, vec3 rd, float tmax) {
#ifdef LIT_OBJECTS
    // The letters are the shadow this whole scene is for.
    if (obj_occluded(ro, rd, tmax)) return true;
#endif
    if (u_trace_mode == 1) {
        for (int j = 0; j < u_tri_count; j++) {
            float t = triT(j, ro, rd);
            if (t > 0.0 && t < tmax) return true;
        }
        return false;
    }
    vec3 inv = safe_inv(rd);
    int stack[BVH_STACK];
    int sp = 0;
    int e = 0;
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

// Nearest triangle along rd (leaf order index), or -1 with t_hit = 1e30. BVH only.
// tmax bounds the search: the walk starts with it as its nearest-hit distance, so a node entry
// past it is pruned, and a surface past it is not a hit at all (work list item 7's ray cap).
// 0 means uncapped, the expression every caller traced before the cap existed.
int closest_hit(vec3 ro, vec3 rd, out float t_hit, float tmax) {
    t_hit = tmax > 0.0 ? tmax : 1e30;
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
