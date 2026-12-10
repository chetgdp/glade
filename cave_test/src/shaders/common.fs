#version 300 es
// Concatenated ahead of every fragment body. skyCol stays in display space, like the vertex
// albedos; lighting converts it to linear where needed.
precision highp float;
uniform vec3 viewPos;
// The fire: its reference intensity (linear rgb, the flicker is applied at the screen, lit.fs)
// and its centroid this frame. Shared by the per-pixel bounce and the per-vertex tracer.
uniform vec3 u_sun;
uniform vec3 u_fire;
uniform float u_sky_gain;
// The handheld torch (F, once free): its place this frame and its intensity times its flicker
// colour (0 while unlit: shackled, or F off). Its falloff: I / (d + soften)^2 inside a window that
// is full within range_in and zero from range_out.
uniform vec3 u_torch;
uniform vec3 u_torch_rgb;
uniform vec3 u_torch_falloff;   // soften, range_in, range_out (m)
// The day, once out (lit.fs dayLight): the sun's direction toward it and its radiance, the sky fill,
// the hut's box with the ramp along x that darkens the fill toward the pit (x_in, x_out, y of the plain).
uniform vec3 u_day_dir;
uniform vec3 u_day_sun;
uniform vec3 u_day_sky;
uniform vec3 u_hut_lo;
uniform vec3 u_hut_hi;
uniform vec3 u_day_ramp;
const float PI = 3.14159265;
// What a ray that leaves the cave meets: the passage behind the prisoners, dark and a little
// cold. Display space, like every albedo; toLinear(this) is ~0.012, the old cave's cold fill.
vec3 skyCol(vec3 d) { return vec3(0.134, 0.139, 0.165); }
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
// ACES fitted curve (Narkowicz); a filmic shoulder keeps the rock beside the fire from clipping flat.
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
