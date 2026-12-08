#version 300 es
// Work list item 5: full-frame TAA. The world pass rendered with a Halton jittered camera, so
// this frame is one subpixel sample per pixel. Unproject the pixel's depth to its world position,
// reproject that through the previous frame's jittered view-projection (the scene is static, so
// the world point is the same one the previous frame stored), clamp the history to the current
// 3x3 neighbourhood, and blend it in as a running average. The depth test rejects a history texel
// that belonged to another surface (a disocclusion), and the clamp rejects stale colour even
// where the depth agrees, so a moving camera cannot leave a trail behind an edge.
//
// Work list item 10: a moving car's world point is first taken back through its own previous
// transform, so the reprojection lands where the car was. That per-pixel motion vector is current
// versus previous object transform, computed from the instance records the object pass uploaded.
precision highp float;
uniform sampler2D u_cur;        // this frame's composite, rgb display colour
uniform highp sampler2D u_depth; // this frame's depth, 1 = no geometry (sky)
uniform sampler2D u_hist;       // previous accumulated colour, a = view distance (0 = sky)
uniform sampler2D u_hist_len;   // previous accumulated frame count
uniform mat4 u_inv_vp;          // current jittered view-projection, inverted
uniform mat4 u_prev_vp;         // previous frame's jittered view-projection
uniform vec3 u_eye;
uniform vec3 u_prev_eye;
uniform int u_has_history;
uniform float u_history_max;
uniform float u_depth_tol;
// Work list item 10: the object instance records, the same texture the tracer walks.
uniform highp sampler2D u_cars;
uniform int u_car_count;
layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 fragLen;

vec4 carRecord(int t) { return texelFetch(u_cars, ivec2(t & 63, t >> 6), 0); }

// Where this world point was under the previous frame's car transforms. A point outside every
// instance box is static and returns itself. The box test starts 0.15 m above the car's own floor,
// so the ground visible under a car between its wheels stays static instead of inheriting the
// car's motion; the wheel contact band is a texel or two and moves with the car, which is the
// lesser error. Record layout: (lo, root) (hi, -) inverse rows 2..5, previous model rows 6..8.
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
    // The 3x3 neighbourhood of the current sample is the box the history has to stay inside.
    vec3 lo = cur, hi = cur;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            vec3 c = texelFetch(u_cur, clamp(p + ivec2(x, y), ivec2(0), sz - 1), 0).rgb;
            lo = min(lo, c);
            hi = max(hi, c);
        }
    }

    float d = texelFetch(u_depth, p, 0).r;
    bool geom = d < 1.0;
    vec2 ndc = 2.0 * gl_FragCoord.xy / vec2(sz) - 1.0;
    vec4 wc = u_inv_vp * vec4(ndc, d * 2.0 - 1.0, 1.0);
    vec3 wp = wc.xyz / wc.w;
    float dist = geom ? length(wp - u_eye) : 0.0;
    // A car's current point goes back to where that same surface point was last frame.
    vec3 pw = geom ? carPrevPoint(wp) : wp;

    vec3 col = cur;
    float n = 1.0;
    if (u_has_history != 0) {
        vec4 pc = u_prev_vp * vec4(pw, 1.0);
        if (pc.w > 1e-4) {
            vec2 pn = pc.xy / pc.w;
            if (all(greaterThanEqual(pn, vec2(-1.0))) && all(lessThanEqual(pn, vec2(1.0)))) {
                ivec2 pp = clamp(ivec2((pn * 0.5 + 0.5) * vec2(sz)), ivec2(0), sz - 1);
                vec4 h = texelFetch(u_hist, pp, 0);
                // The sky stores distance 0: a far-plane point has no distance two frames can
                // agree on, and sky must never lend its history to geometry or the reverse.
                float expected = length(pw - u_prev_eye);
                bool valid = geom ? (h.a > 0.0 && abs(h.a - expected) <= u_depth_tol * max(expected, 1.0))
                                  : (h.a <= 0.0);
                if (valid) {
                    float hl = texelFetch(u_hist_len, pp, 0).r;
                    n = max(min(hl + 1.0, u_history_max), 1.0);
                    col = mix(clamp(h.rgb, lo, hi), cur, 1.0 / n);
                }
            }
        }
    }
    fragColor = vec4(col, dist);
    fragLen = vec4(n, 0.0, 0.0, 0.0);
}
