// Work list item 9, stage 2: spatial ReSTIR. Merge this texel's reservoir with the 3x3 block
// around it, retargeting each neighbour's weight from its own texel to this one:
//   w = phat_here(light) * samples * W
// because the neighbour's stored W is its weight sum over samples * its own phat. Nothing is
// traced, so the whole reuse pass is texture work; the single shadow ray is still the screen
// pass's. The distance band is the same rejection the temporal pass uses, so a reservoir never
// crosses a silhouette.
uniform highp sampler2D u_src;   // this frame's per-texel reservoir: (index, W, samples, distance)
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
    int salt = 0;
    for (int j = -1; j <= 1; j++) {
        for (int i = -1; i <= 1; i++, salt++) {
            ivec2 c = clamp(q + ivec2(i, j), ivec2(0), sz - 1);
            vec4 r = texelFetch(u_src, c, 0);
            if (r.x < 0.0 || r.y <= 0.0 || r.z <= 0.0) continue;
            float nd = texelFetch(u_aux, c, 0).a;
            if (nd <= 0.0 || abs(nd - dist) > 0.1 * max(dist, 1.0)) continue;
            int idx = int(r.x + 0.5);
            float w = r.z * r.y * risPhat(idx, p, n);
            wsum += w;
            samples += r.z;
            if (risRand(q, salt) * wsum < w) chosen = idx;
        }
    }
    if (chosen < 0 || samples <= 0.0) { fragColor = vec4(-1.0, 0.0, 0.0, 0.0); return; }
    float W = wsum / (samples * risPhat(chosen, p, n));
    fragColor = vec4(float(chosen), W, samples, dist);
}
