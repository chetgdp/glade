#version 300 es
// Concatenated ahead of every fragment body. skyCol stays in display space so the
// fog and the unlit sky match; lighting converts it to linear where needed.
precision highp float;
uniform vec3 viewPos;
// Sun radiance and sky share, shared by the per-pixel bounce and the per-vertex tracer.
uniform vec3 u_sun;
uniform float u_sky_gain;
const vec3 SUN = vec3(0.55, 0.16, -0.82);   // fixed, low and warm
const float PI = 3.14159265;
vec3 skyCol(vec3 d) {
    float h = clamp(d.y, 0.0, 1.0);
    vec3 hor = vec3(0.84, 0.89, 0.92), zen = vec3(0.16, 0.40, 0.78);
    vec3 c = mix(hor, zen, pow(h, 0.5));
    float s = max(dot(normalize(d), normalize(SUN)), 0.0);
    c += vec3(1.0, 0.72, 0.40) * (pow(s, 6.0) * 0.12 + pow(s, 48.0) * 0.14) +
         vec3(1.0, 0.95, 0.85) * smoothstep(0.9993, 0.9997, s) * 0.9;
    return c;
}
float hash(vec2 p) { p = fract(p * vec2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x),
               mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
// Interleaved gradient noise: one per-pixel rotation for the bounce directions.
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
vec3 toLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
// Cosine-weighted direction around n; u picks the elevation, phi the azimuth. Shared by the
// per-pixel bounce and the per-vertex tracer so both estimators sample the same hemisphere.
vec3 cosineDir(vec3 n, float u, float phi) {
    float r = sqrt(u);
    vec3 t = normalize(abs(n.y) < 0.9 ? cross(vec3(0.0, 1.0, 0.0), n) : cross(vec3(1.0, 0.0, 0.0), n));
    vec3 b = cross(n, t);
    return normalize(t * (r * cos(phi)) + b * (r * sin(phi)) + n * sqrt(max(0.0, 1.0 - u)));
}
// ACES fitted curve (Narkowicz); a filmic shoulder keeps the low sun from clipping flat.
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
