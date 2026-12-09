#version 300 es
// One axis of a separable edge-aware blur over the half-resolution bounce. Taps whose stored
// view distance differs from the centre's count less, so light stays on its own surface and
// silhouettes stay sharp. Same frame only: no history, so no ghosting or lag.
precision highp float;
uniform sampler2D texture0;  // rgb bounce light, a = view distance (0 = no geometry)
uniform vec2 u_dir;          // (1, 0) or (0, 1)
uniform int u_radius;        // taps each side, in half-resolution texels
out vec4 fragColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 sz = textureSize(texture0, 0);
    vec4 c = texelFetch(texture0, p, 0);
    if (c.a <= 0.0) { fragColor = c; return; }
    float d0 = c.a;
    float sigma = float(u_radius) * 0.5 + 0.5;
    // Tolerance grows with distance: depth differences across one face grow with it too.
    float tol = 0.01 * d0 + 0.02;
    vec3 sum = c.rgb;
    float wsum = 1.0;
    for (int i = -16; i <= 16; i++) {
        if (i == 0 || abs(i) > u_radius) continue;
        vec4 t = texelFetch(texture0, clamp(p + ivec2(u_dir) * i, ivec2(0), sz - 1), 0);
        if (t.a <= 0.0) continue;
        float w = exp(-float(i * i) / (2.0 * sigma * sigma)) * exp(-abs(t.a - d0) / tol);
        sum += t.rgb * w;
        wsum += w;
    }
    fragColor = vec4(sum / wsum, d0);
}
