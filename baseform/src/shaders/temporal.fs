#version 300 es
// SVGF temporal accumulation of the half-resolution bounce. The scene is static, so a texel's
// world position, reconstructed from its stored view distance, projects into the last frame's
// view-projection exactly. History is rejected where the previous depth or normal disagree (a
// disocclusion) and where the new luma is far outside the accumulated variance (a lighting
// change). Output: accumulated colour with the current view distance, and luma moments.
//
// Work list item 10: a moving car's point is first taken back through its previous transform, so a
// car texel samples the history where the car was. The motion vector is current versus previous
// object transform, per pixel, from the instance records the object pass uploaded.
precision highp float;
uniform sampler2D u_cur;       // current bounce rgb, a = view distance
uniform sampler2D u_aux;       // current shading normal, a = view distance
uniform sampler2D u_prev_aux;  // previous frame normal, a = view distance
uniform sampler2D u_hist;      // previous accumulated colour rgb
uniform sampler2D u_moments;   // r mean luma, g mean luma squared, b variance, a history length
uniform mat4 u_inv_vp;         // current frame inverse view-projection, to unproject the texel
uniform mat4 u_prev_vp;        // previous frame view-projection, to reproject into its grid
uniform vec3 u_eye;
uniform vec3 u_prev_eye;
uniform int u_has_history;
uniform float u_alpha_min;
uniform float u_history_max;
uniform float u_reject_k;
uniform float u_reset_k;
uniform float u_moment_alpha;
uniform float u_var_floor;
uniform float u_depth_tol;
uniform float u_normal_tol;
// Work list item 10: the object instance records, the same texture the tracer walks.
uniform highp sampler2D u_cars;
uniform int u_car_count;
layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec4 fragMoments;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

vec4 carRecord(int t) { return texelFetch(u_cars, ivec2(t & 63, t >> 6), 0); }

// Same record layout and same box rule as taa.fs: outside every instance box the point is static.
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
    ivec2 sz = textureSize(u_aux, 0);
    vec4 a = texelFetch(u_aux, p, 0);
    vec4 cur = texelFetch(u_cur, p, 0);
    if (a.a <= 0.0) { fragColor = vec4(0.0); fragMoments = vec4(0.0); return; }

    // The half target stores distance along the camera ray, not a depth buffer, so unproject
    // this pixel's ray and walk it to recover the world position that produced the texel.
    float dist = a.a;
    vec3 n = normalize(a.rgb);
    float l = luma(cur.rgb);
    vec2 ndc = 2.0 * gl_FragCoord.xy / vec2(sz) - 1.0;
    vec4 nv = u_inv_vp * vec4(ndc, -1.0, 1.0);
    vec4 fv = u_inv_vp * vec4(ndc, 1.0, 1.0);
    vec3 dir = normalize(fv.xyz / fv.w - nv.xyz / nv.w);
    vec3 wp = u_eye + dir * dist;
    vec3 pw = carPrevPoint(wp);

    bool valid = false;
    ivec2 pp = p;
    if (u_has_history != 0) {
        vec4 clip = u_prev_vp * vec4(pw, 1.0);
        if (clip.w > 1e-4) {
            vec2 pndc = clip.xy / clip.w;
            if (all(greaterThanEqual(pndc, vec2(-1.0))) && all(lessThanEqual(pndc, vec2(1.0)))) {
                pp = clamp(ivec2((pndc * 0.5 + 0.5) * vec2(sz)), ivec2(0), sz - 1);
                vec4 pa = texelFetch(u_prev_aux, pp, 0);
                if (pa.a > 0.0) {
                    float expected = length(pw - u_prev_eye);
                    float tol = u_depth_tol * max(expected, 1.0);
                    if (abs(pa.a - expected) <= tol && dot(normalize(pa.rgb), n) >= u_normal_tol) valid = true;
                }
            }
        }
    }

    vec4 h = vec4(0.0);
    vec4 hm = vec4(0.0);
    vec3 sample_col = cur.rgb;
    float ls = l;
    float alpha = 1.0;
    bool rejected = false;
    if (valid) {
        h = texelFetch(u_hist, pp, 0);
        hm = texelFetch(u_moments, pp, 0);
        float sigma = sqrt(max(hm.b, u_var_floor));
        // An isolated firefly is noise, not a lighting change: clamp it into the history's own
        // variance band instead of letting one sample punch a bright dot into the frame.
        float lo = max(hm.r - u_reject_k * sigma, 0.0);
        float hi = hm.r + u_reject_k * sigma;
        ls = clamp(l, lo, hi);
        sample_col = l > 1e-6 ? cur.rgb * (ls / l) : cur.rgb;
        alpha = max(1.0 / (hm.a + 1.0), u_alpha_min);
        // Beyond a lighting change's size the sample is no firefly; drop the history so the new
        // level shows at once instead of being clamped down for a dozen frames.
        if (abs(l - hm.r) > u_reset_k * sigma) { alpha = 1.0; sample_col = cur.rgb; ls = l; rejected = true; }
    }

    // The moment estimate runs at its own fixed rate: if it followed the colour history's reset,
    // the first noisy frame would leave it at the floor and every following frame would reject.
    float m1 = valid ? mix(hm.r, ls, u_moment_alpha) : l;
    float m2 = valid ? mix(hm.g, ls * ls, u_moment_alpha) : l * l;
    float hist_len = valid && !rejected ? min(hm.a + 1.0, u_history_max) : 1.0;
    vec3 col = valid ? mix(h.rgb, sample_col, alpha) : cur.rgb;
    // The exponential moments underestimate the sample variance by alpha/(2-alpha); undo that so
    // the rejection band and the a-trous stop are in real standard deviations of the input.
    float var = max((m2 - m1 * m1) * (2.0 - u_moment_alpha) / u_moment_alpha, u_var_floor);

    fragColor = vec4(col, dist);
    fragMoments = vec4(m1, m2, var, hist_len);
}
