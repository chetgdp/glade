#version 300 es
// Work list item 12: X mode 3. The camera is not jittered, so the frame is rasterised exactly like
// the default image and the 4x MSAA frame target supplies the geometry's anti-aliasing; nothing
// geometric is accumulated. What IS accumulated is the shading: the 1-sample sun disk (O), the
// light grid's per-pixel shadow rays (L) and the one-bounce grain are different every frame because
// u_frame keeps advancing, so a short exponential history averages them into a smooth term.
//
// Geometry edges must stay current-frame: a pixel whose 3x3 depth neighbourhood is not one surface
// is a silhouette (or a disocclusion), and there the history is dropped outright. Those pixels are
// exactly the ones MSAA resolved, so their edges keep the 4x depth-sampled coverage and never get
// a temporal smear from either side of the edge.
precision highp float;
uniform sampler2D u_cur;        // this frame's MSAA-resolved composite, rgb display colour
uniform highp sampler2D u_depth; // this frame's resolved depth, 1 = no geometry (sky)
uniform sampler2D u_hist;       // previous accumulated colour, a = view distance (0 = sky)
uniform sampler2D u_hist_len;   // previous accumulated frame count (unused by this mode)
uniform mat4 u_inv_vp;          // current view-projection, inverted (no jitter in this mode)
uniform mat4 u_prev_vp;         // previous frame's view-projection
uniform vec3 u_eye;
uniform vec3 u_prev_eye;
uniform int u_has_history;
uniform float u_depth_tol;
uniform float u_alpha;          // weight of the current frame
uniform float u_edge_ratio;     // second depth difference over the first that marks a silhouette
// Work list item 10: the object instance records, the same texture the tracer walks.
uniform highp sampler2D u_cars;
uniform int u_car_count;
layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 fragLen;

vec4 carRecord(int t) { return texelFetch(u_cars, ivec2(t & 63, t >> 6), 0); }

vec3 carPrevPoint(vec3 wp) {
    for (int i = 0; i < u_car_count; i++) {
        int b = 9 * i;
        vec4 lo = carRecord(b);
        vec4 r0 = carRecord(b + 2), r1 = carRecord(b + 3), r2 = carRecord(b + 4);
        vec3 op = vec3(dot(r0.xyz, wp) + r0.w, dot(r1.xyz, wp) + r1.w, dot(r2.xyz, wp) + r2.w);
        vec4 hi = carRecord(b + 1);
        vec3 lo3 = lo.xyz + vec3(0.0, 0.15, 0.0);
        if (all(greaterThanEqual(op, lo3)) && all(lessThanEqual(op, hi.xyz))) {
            vec4 p0 = carRecord(b + 6), p1 = carRecord(b + 7), p2 = carRecord(b + 8);
            return vec3(dot(p0.xyz, op) + p0.w, dot(p1.xyz, op) + p1.w, dot(p2.xyz, op) + p2.w);
        }
    }
    return wp;
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 sz = textureSize(u_cur, 0);
    vec3 cur = texelFetch(u_cur, p, 0).rgb;
    float d = texelFetch(u_depth, p, 0).r;
    bool geom = d < 1.0;
    vec2 ndc = 2.0 * gl_FragCoord.xy / vec2(sz) - 1.0;
    vec4 wc = u_inv_vp * vec4(ndc, d * 2.0 - 1.0, 1.0);
    vec3 wp = wc.xyz / wc.w;
    float dist = geom ? length(wp - u_eye) : 0.0;

    // One surface? A grazing plane (the street running to the horizon) has a large view-distance
    // *gradient* between adjacent pixels - up to 10% a pixel far out - so a first-difference test
    // flags the whole horizon band and leaves it unaccumulated, which put mode 3's largest flicker
    // there. What separates a plane from a silhouette is the second difference: the plane's depth
    // ramp is linear, a silhouette is a step. Both are measured in view distance, and a geometry
    // pixel touching sky is a silhouette too.
    float dl = -1.0, dr = -1.0, du = -1.0, dd = -1.0;
    if (geom) {
        ivec2 ql = clamp(p + ivec2(-1, 0), ivec2(0), sz - 1);
        ivec2 qr = clamp(p + ivec2( 1, 0), ivec2(0), sz - 1);
        ivec2 qu = clamp(p + ivec2(0, -1), ivec2(0), sz - 1);
        ivec2 qd = clamp(p + ivec2(0,  1), ivec2(0), sz - 1);
        float nl = texelFetch(u_depth, ql, 0).r, nr = texelFetch(u_depth, qr, 0).r;
        float nu = texelFetch(u_depth, qu, 0).r, nd = texelFetch(u_depth, qd, 0).r;
        if (nl < 1.0) { vec4 w = u_inv_vp * vec4(2.0 * (vec2(ql) + 0.5) / vec2(sz) - 1.0, nl * 2.0 - 1.0, 1.0); dl = length(w.xyz / w.w - u_eye); }
        if (nr < 1.0) { vec4 w = u_inv_vp * vec4(2.0 * (vec2(qr) + 0.5) / vec2(sz) - 1.0, nr * 2.0 - 1.0, 1.0); dr = length(w.xyz / w.w - u_eye); }
        if (nu < 1.0) { vec4 w = u_inv_vp * vec4(2.0 * (vec2(qu) + 0.5) / vec2(sz) - 1.0, nu * 2.0 - 1.0, 1.0); du = length(w.xyz / w.w - u_eye); }
        if (nd < 1.0) { vec4 w = u_inv_vp * vec4(2.0 * (vec2(qd) + 0.5) / vec2(sz) - 1.0, nd * 2.0 - 1.0, 1.0); dd = length(w.xyz / w.w - u_eye); }
    }
    // Compare the second difference against the first: a plane ramps (ratio ~0.02-0.2 even at the
    // horizon, where both grow as 1/sin^3 and 1/sin^2), a silhouette steps (ratio ~1). The absolute
    // floor catches an edge whose two neighbours both lie on the far side of it.
    float sx = abs(dl + dr - 2.0 * dist), fx = abs(dr - dl);
    float sy = abs(du + dd - 2.0 * dist), fy = abs(dd - du);
    bool sky_next = dl < 0.0 || dr < 0.0 || du < 0.0 || dd < 0.0;
    bool edge = geom && (sky_next ||
        (dl > 0.0 && dr > 0.0 && sx > u_edge_ratio * fx + 0.1) ||
        (du > 0.0 && dd > 0.0 && sy > u_edge_ratio * fy + 0.1));

    vec3 col = cur;
    if (u_has_history != 0 && !edge) {
        vec3 pw = geom ? carPrevPoint(wp) : wp;
        vec4 pc = u_prev_vp * vec4(pw, 1.0);
        if (pc.w > 1e-4) {
            vec2 uv = (pc.xy / pc.w) * 0.5 + 0.5;
            if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)))) {
                ivec2 pp = clamp(ivec2(uv * vec2(sz)), ivec2(0), sz - 1);
                vec4 h = texelFetch(u_hist, pp, 0);
                float expected = length(pw - u_prev_eye);
                bool valid = geom ? (h.a > 0.0 && abs(h.a - expected) <= u_depth_tol * max(expected, 1.0))
                                  : (h.a <= 0.0);
                // Bilinear, because a moving camera reprojects to a subpixel position and this mode
                // has no jittered history to hide the rounding.
                if (valid) col = mix(texture(u_hist, uv).rgb, cur, u_alpha);
            }
        }
    }
    fragColor = vec4(col, dist);
    fragLen = vec4(1.0, 0.0, 0.0, 0.0);
}
