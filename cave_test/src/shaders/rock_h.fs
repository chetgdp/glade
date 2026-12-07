#version 300 es
// Startup bake, pass 1: rock height and tone over the visible wall, computed once instead of per frame.
// Form: limestone in bedding layers with rounded ledges, fractured faces from warped ridged noise,
// a few long thin fissures, and faint water stains.
// Out: rg = height 0..1 in 16 bits (decoded with texelFetch, never filtered), b = tone, a = fissure.
precision highp float;
uniform vec4 u_rect;     // wall area baked: x0, y0, w, h (m)
uniform vec2 u_size;     // target size, texels
uniform vec3 u_rock_p;   // x scale 1/m, y strata 0..1, z cavity 0..1
out vec4 fragColor;

float hash12(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), u.x), mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), u.x), u.y);
}
float fbm(vec2 p, int oct) {
    float s = 0.0, a = 0.5, n = 0.0;
    for (int i = 0; i < 6; i++) {
        if (i >= oct) break;
        s += a * vnoise(p); n += a;
        p = mat2(1.6, 1.2, -1.2, 1.6) * p + vec2(3.1, 7.7); a *= 0.5;
    }
    return s / n;
}
float ridged(vec2 p) {
    float s = 0.0, a = 0.5, n = 0.0;
    for (int i = 0; i < 4; i++) {
        float v = 1.0 - abs(2.0 * vnoise(p) - 1.0);
        s += a * v * v; n += a;
        p = mat2(1.6, 1.2, -1.2, 1.6) * p + vec2(5.3, 1.9); a *= 0.5;
    }
    return s / n;
}

void main() {
    vec2 c = u_rect.xy + gl_FragCoord.xy / u_size * u_rect.zw;   // wall metres
    vec2 p = c * u_rock_p.x;
    vec2 warp = vec2(fbm(p * 0.35 + 2.0, 4), fbm(p * 0.35 + 8.0, 4)) - 0.5;

    // Bedding: layers ~0.45 m thick, undulating; each parting is a small rounded ledge.
    float ly = c.y * 2.2 + warp.y * 1.6 + 0.25 * sin(c.x * 0.7);
    float layer = floor(ly), lf = fract(ly);
    float ledge = smoothstep(0.0, 0.25, lf) * (1.0 - 0.4 * lf);

    // Broken faces: a heavily warped ridged field gives sharp arêtes and scooped hollows, the way
    // limestone fractures and dissolves, without a regular cell network.
    vec2 q = p * 0.7 + warp * 2.5;
    float facet = ridged(q);
    float rough = ridged(p * 2.6 + warp * 3.0 + 4.0);
    float grain = fbm(p * 14.0, 3);
    float swell = fbm(p * 0.25 + 13.0, 3);                              // the wall's large bulges

    // A few long fissures, thin and mostly closed, kept rare so they seldom cross a line of text.
    float fl = abs(fbm(p * 0.22 + warp * 0.8 + 31.0, 4) - 0.5);
    float open = smoothstep(0.55, 0.75, fbm(p * 0.5 + 21.0, 3));
    float fissure = (1.0 - smoothstep(0.0, 0.006, fl)) * open;

    float h = 0.22 * swell + 0.38 * facet + u_rock_p.y * 0.20 * ledge + 0.16 * rough + 0.04 * grain;
    h -= 0.10 * fissure;
    h = clamp(h * 0.95 + 0.05, 0.0, 1.0);

    // Tone: layers differ in shade, ridges weather pale, hollows hold soot, faint water stains.
    float stain = fbm(vec2(c.x * 5.0, c.y * 1.3) + warp * 2.0, 4);
    float tone = 0.58 + 0.14 * (hash12(vec2(layer, 5.0)) - 0.5) + 0.22 * (facet - 0.5)
               + 0.15 * (rough - 0.5) + 0.10 * (grain - 0.5) + 0.12 * (fbm(p * 0.6 + 40.0, 3) - 0.5);
    tone -= 0.08 * smoothstep(0.55, 0.8, stain);
    tone *= 1.0 - 0.5 * u_rock_p.z * fissure;
    tone = clamp(tone, 0.0, 1.0);

    float hi = floor(h * 255.0) / 255.0;
    fragColor = vec4(hi, fract(h * 255.0), tone, fissure);
}
