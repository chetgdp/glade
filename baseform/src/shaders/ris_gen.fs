// Work list item 9, stage 1: draw RIS_CANDIDATES lights per bounce texel from the proposal grid,
// trace one shadow ray for each, and keep one weighted reservoir. The proposal is the cell's
// RIS_LANES nearest lights (item 3's grid widened from four), sampled in proportion to the target,
// so the candidates are the lights that can actually contribute and a light past the shading
// grid's fourth still has a way in.
//
// The visibility belongs in the weight: a target without it lets one light's shadow gate a whole
// pixel, and one sample a pixel then reads as all-or-nothing. With it, the weight sum counts how
// many candidates see the point, which spatial and temporal reuse average, and the screen pass
// still re-traces the winner's ray so the lamp shadows stay at full resolution.
layout(location = 0) out vec4 fragColor;

void main() {
    ivec2 q = ivec2(gl_FragCoord.xy);
    ivec2 sz = textureSize(u_aux, 0);
    vec4 a = texelFetch(u_aux, q, 0);
    float dist = a.a;
    if (u_light_count <= 0 || dist <= 0.0) { fragColor = vec4(-1.0, 0.0, 0.0, 0.0); return; }
    vec3 n = normalize(a.rgb);
    vec3 p = risTexelWorld(gl_FragCoord.xy, sz, dist);
    float eps = 1e-3 + 1e-4 * dist;

    // The point's cell and its LIGHT_PROP_K nearest lights with their targets, so a draw after
    // this costs no fetches.
    ivec2 cell = clamp(ivec2(floor((p.xz - u_light_origin) / u_light_cell)), ivec2(0), u_light_dim - 1);
    int li[RIS_LANES];
    float lph[RIS_LANES];
    int lanes = 0;
    float S = 0.0;   // the proposal's normaliser: the cell's summed target
    for (int s = 0; s < RIS_LANES / 4; s++) {
        vec4 lane = texelFetch(u_light_prop, ivec2(2 * cell.x + s, cell.y), 0);
        for (int k = 0; k < 4; k++) {
            int i = int(lane[k] + 0.5);
            if (i < 0) continue;
            li[lanes] = i;
            lph[lanes] = risPhat(i, p, n);
            S += lph[lanes];
            lanes++;
        }
    }
    if (S <= 0.0) { fragColor = vec4(-1.0, 0.0, 0.0, 0.0); return; }

    float wsum = 0.0;
    int chosen = -1;
    float chosen_ph = 0.0;
    for (int m = 0; m < RIS_CANDIDATES; m++) {
        float t = risRand(q, m * 4) * S;
        int pick = 0;
        float acc = 0.0;
        for (int k = 0; k < lanes; k++) {
            acc += lph[k];
            if (t <= acc) { pick = k; break; }
        }
        int y = li[pick];
        // One shadow ray a candidate, the item's shadow-ray budget: RIS_CANDIDATES rays at bounce
        // resolution is about one a pixel. Brute force and shadows-off keep the grid's convention
        // and treat the candidate as visible.
        float vis = 1.0;
        if (u_trace_mode == 0) {
            vec3 d = risLightPos(y).xyz - p;
            vis = occludedT(p + n * eps, d * inversesqrt(dot(d, d)), length(d)) ? 0.0 : 1.0;   // ends at the light
        }
        // The proposal is phat / S, so phat / p is S and the weight is just the visibility times
        // it: every visible candidate of the cell carries the same weight.
        float w = vis * S;
        wsum += w;
        if (risRand(q, m * 4 + 1) * wsum < w) { chosen = y; chosen_ph = lph[pick]; }
    }
    float W = chosen < 0 ? 0.0 : wsum / (float(RIS_CANDIDATES) * chosen_ph);
    fragColor = vec4(float(chosen), W, float(RIS_CANDIDATES), dist);
}
