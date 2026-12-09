// Work list item 9, stage 3: temporal ReSTIR. The scene is static, so this texel's world point
// projects through the previous frame's jittered view-projection onto the texel that shaded the
// same surface; the reservoir stored there is retargeted to this texel's phat and merged in, exactly
// as the spatial pass does with its neighbours. The view-distance test rejects a reservoir from
// another surface (a disocclusion), the same 2% band the TAA and SVGF reprojections use.
//
// With temporal reuse on, u_frame advances every frame, so each frame draws new candidates and the
// merged sample count grows; the cap in u_history_max keeps the reservoir's influence finite.
uniform highp sampler2D u_src;    // this frame's spatially reused reservoir
uniform highp sampler2D u_hist;   // previous frame's reservoir, same texel space
uniform mat4 u_prev_vp;           // previous frame's jittered view-projection
uniform vec3 u_prev_eye;
uniform int u_has_history;
uniform float u_history_max;      // cap on the merged sample count
layout(location = 0) out vec4 fragColor;

void main() {
    ivec2 q = ivec2(gl_FragCoord.xy);
    ivec2 sz = textureSize(u_aux, 0);
    vec4 a = texelFetch(u_aux, q, 0);
    float dist = a.a;
    if (dist <= 0.0) { fragColor = vec4(-1.0, 0.0, 0.0, 0.0); return; }
    vec3 n = normalize(a.rgb);
    vec3 p = risTexelWorld(gl_FragCoord.xy, sz, dist);

    float wsum = 0.0, samples = 0.0;
    int chosen = -1;
    vec4 r0 = texelFetch(u_src, q, 0);
    if (r0.x >= 0.0 && r0.y > 0.0 && r0.z > 0.0) {
        chosen = int(r0.x + 0.5);
        wsum = r0.z * r0.y * risPhat(chosen, p, n);
        samples = r0.z;
    }

    if (u_has_history != 0) {
        vec4 clip = u_prev_vp * vec4(p, 1.0);
        if (clip.w > 1e-4) {
            vec2 pn = clip.xy / clip.w;
            if (all(greaterThanEqual(pn, vec2(-1.0))) && all(lessThanEqual(pn, vec2(1.0)))) {
                ivec2 pp = clamp(ivec2((pn * 0.5 + 0.5) * vec2(sz)), ivec2(0), sz - 1);
                vec4 rh = texelFetch(u_hist, pp, 0);
                float expected = length(p - u_prev_eye);
                if (rh.x >= 0.0 && rh.y > 0.0 && rh.z > 0.0 && rh.w > 0.0 &&
                    abs(rh.w - expected) <= 0.02 * max(expected, 1.0)) {
                    int idx = int(rh.x + 0.5);
                    float w = rh.z * rh.y * risPhat(idx, p, n);
                    wsum += w;
                    samples += rh.z;
                    if (risRand(q, 31) * wsum < w) chosen = idx;
                }
            }
        }
    }
    if (chosen < 0 || samples <= 0.0) { fragColor = vec4(-1.0, 0.0, 0.0, 0.0); return; }

    // Cap the accumulated count without changing W: the weight sum shrinks with it, so the mean
    // estimate is the one the reservoir already held and only its pull on future frames stops.
    if (samples > u_history_max) { wsum *= u_history_max / samples; samples = u_history_max; }
    float W = wsum / (samples * risPhat(chosen, p, n));
    fragColor = vec4(float(chosen), W, samples, dist);
}
