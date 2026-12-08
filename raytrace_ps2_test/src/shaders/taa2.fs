#version 300 es
// Work list item 12: the improved resolve behind X mode 2. The frame is the same Halton jittered
// sample mode 1 renders, but the history is treated differently in the three places the mode 1
// resolve was pinned to its own current sample:
//   * the clip box is a variance box in YCoCg (mean +- gamma * standard deviation of the current
//     3x3) instead of the 3x3 min/max box, and the out-of-box history is moved along the line to
//     the mean instead of being clamped to the box wall, which keeps the hue;
//   * the history is fetched with a 5-tap Catmull-Rom reconstruction, so the reprojected subpixel
//     position is filtered instead of rounded to one texel;
//   * the blend is exponential (a fixed weight for the new frame, ~0.1) instead of 1/n.
// The 3x3 variance is measured from the same 1-sample noise the history carries, so the box moves
// every frame too; it is only wide enough (1 sigma) to hold the noise instead of cutting through
// the converged value, which is what made mode 1 flicker on a still camera.
precision highp float;
uniform sampler2D u_cur;        // this frame's composite, rgb display colour
uniform highp sampler2D u_depth; // this frame's depth, 1 = no geometry (sky)
uniform sampler2D u_hist;       // previous accumulated colour, a = view distance (0 = sky)
uniform sampler2D u_hist_len;   // previous accumulated frame count (unused by this mode)
uniform mat4 u_inv_vp;          // current jittered view-projection, inverted
uniform mat4 u_prev_vp;         // previous frame's jittered view-projection
uniform vec3 u_eye;
uniform vec3 u_prev_eye;
uniform int u_has_history;
uniform float u_depth_tol;
uniform float u_alpha;          // weight of the current frame in the exponential history
uniform float u_gamma;          // clip half-width in standard deviations
uniform float u_edge_tol;       // relative view-distance step that makes the 3x3 not one surface
// Work list item 10: the object instance records, the same texture the tracer walks.
uniform highp sampler2D u_cars;
uniform int u_car_count;
layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 fragLen;

vec4 carRecord(int t) { return texelFetch(u_cars, ivec2(t & 63, t >> 6), 0); }

// Where this world point was under the previous frame's car transforms (work list item 10).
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

// YCoCg keeps the clip box aligned with brightness (Y) and the two chroma axes, so a noisy edge
// of the box cannot shift hue as much as an RGB box does.
vec3 rgb2ycocg(vec3 c) {
    return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)),
                dot(c, vec3(-0.25, 0.5, -0.25)));
}
vec3 ycocg2rgb(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }

// 5-tap Catmull-Rom: the separable 4x4 bicubic collapses into one bilinear tap per axis position,
// so the cross of five bilinear fetches reconstructs the history at the reprojected subpixel
// position. The dropped corner terms are put back by the normalisation (the five weights sum to
// just under one).
vec3 catmullRom5(sampler2D tex, vec2 uv) {
    vec2 sz = vec2(textureSize(tex, 0));
    vec2 pos = uv * sz;
    vec2 base = floor(pos - 0.5) + 0.5;
    vec2 f = pos - base;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    // GLSL ES 3.00 has no component-wise ternary (a bvec2 condition is a compile error, and the
    // failed program draws nothing, so the mode would silently fall back). w12 stays near 1 for
    // f in [0,1], so the max() only has to keep the division defined.
    vec2 o12 = w2 / max(w12, vec2(1e-5));
    vec2 c0 = (base - 1.0) / sz;
    vec2 c3 = (base + 2.0) / sz;
    vec2 c12 = (base + o12) / sz;
    vec3 r = vec3(0.0);
    r += texture(tex, vec2(c12.x, c12.y)).rgb * w12.x * w12.y;
    r += texture(tex, vec2(c0.x,  c12.y)).rgb * w0.x  * w12.y;
    r += texture(tex, vec2(c3.x,  c12.y)).rgb * w3.x  * w12.y;
    r += texture(tex, vec2(c12.x, c0.y)).rgb  * w12.x * w0.y;
    r += texture(tex, vec2(c12.x, c3.y)).rgb  * w12.x * w3.y;
    float ws = w12.x * w12.y + (w0.x + w3.x) * w12.y + w12.x * (w0.y + w3.y);
    return r / max(ws, 1e-5);
}

// Move a colour that is outside the box back along the line to the mean until it touches the box.
// Clamping each channel independently would slide the hue toward the box corner; this keeps it.
vec3 clipTowardMean(vec3 p, vec3 c, vec3 lo, vec3 hi) {
    vec3 d = p - c;
    vec3 dp = max(d, vec3(0.0));
    vec3 dn = min(d, vec3(0.0));
    vec3 tp = (hi - c) / max(dp, vec3(1e-6));
    vec3 tn = (lo - c) / min(dn, vec3(-1e-6));
    float t = min(1.0, min(min(tp.x, tp.y), min(tp.z, min(tn.x, min(tn.y, tn.z)))));
    return c + d * t;
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 sz = textureSize(u_cur, 0);
    vec3 cur = texelFetch(u_cur, p, 0).rgb;
    float d = texelFetch(u_depth, p, 0).r;
    bool geom = d < 1.0;
    vec2 ndc = 2.0 * (gl_FragCoord.xy) / vec2(sz) - 1.0;
    vec4 wc = u_inv_vp * vec4(ndc, d * 2.0 - 1.0, 1.0);
    vec3 wp = wc.xyz / wc.w;
    float dist = geom ? length(wp - u_eye) : 0.0;

    // Mean and variance of the current 3x3 in YCoCg, and, in the same loop, whether those nine
    // pixels lie on one surface. At a silhouette the Catmull-Rom fetch would reach across the edge,
    // so there the history keeps mode 1's single-texel fetch.
    vec3 mean = vec3(0.0), sq = vec3(0.0);
    float dmin = 1e30, dmax = 0.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            ivec2 q = clamp(p + ivec2(x, y), ivec2(0), sz - 1);
            vec3 cy = rgb2ycocg(texelFetch(u_cur, q, 0).rgb);
            mean += cy;
            sq += cy * cy;
            float dn = texelFetch(u_depth, q, 0).r;
            if (dn < 1.0) {
                vec4 wn = u_inv_vp * vec4(2.0 * (vec2(q) + 0.5) / vec2(sz) - 1.0, dn * 2.0 - 1.0, 1.0);
                float dw = length(wn.xyz / wn.w - u_eye);
                dmin = min(dmin, dw);
                dmax = max(dmax, dw);
            }
        }
    }
    mean /= 9.0;
    sq /= 9.0;
    vec3 sig = sqrt(max(sq - mean * mean, vec3(0.0)));
    vec3 lo = mean - u_gamma * sig, hi = mean + u_gamma * sig;
    bool one_surface = geom && (dmax - dmin) <= u_edge_tol * max(dmin, 0.5) + 0.25;

    vec3 col = cur;
    if (u_has_history != 0) {
        vec3 pw = geom ? carPrevPoint(wp) : wp;
        vec4 pc = u_prev_vp * vec4(pw, 1.0);
        if (pc.w > 1e-4) {
            vec2 uv = (pc.xy / pc.w) * 0.5 + 0.5;
            if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)))) {
                ivec2 pp = clamp(ivec2(uv * vec2(sz)), ivec2(0), sz - 1);
                vec4 h = texelFetch(u_hist, pp, 0);
                // The sky stores distance 0: a far-plane point has no distance two frames can agree
                // on, and sky must never lend its history to geometry or the reverse.
                float expected = length(pw - u_prev_eye);
                bool valid = geom ? (h.a > 0.0 && abs(h.a - expected) <= u_depth_tol * max(expected, 1.0))
                                  : (h.a <= 0.0);
                if (valid) {
                    vec3 hist = one_surface ? catmullRom5(u_hist, uv) : h.rgb;
                    vec3 hy = clipTowardMean(rgb2ycocg(hist), mean, lo, hi);
                    col = mix(ycocg2rgb(hy), cur, u_alpha);
                }
            }
        }
    }
    fragColor = vec4(col, dist);
    // Mode 1's history length is not used here; the attachment stays so the history FBO and the
    // resolve program keep the shape they have. One alpha value keeps the two-output contract.
    fragLen = vec4(1.0, 0.0, 0.0, 0.0);
}
