#version 300 es
// Flat-faced body colour under the world's light: the key light (unshadowed, as the knife's) and the
// sky's diffuse light from the Sky block at binding 0, through the world's exposure, ACES and 1/2.2,
// so the body and the first-person arms darken and warm with the day as the knife in the hand does.
// The face normal comes from screen derivatives of the skinned position, so the mesh carries no
// normals and none are skinned.
precision highp float;
in vec3 v_wp;
uniform vec4 colDiffuse;
uniform float u_exposure;
uniform float u_sky_gain;
layout(location = 0) out vec4 fragColor;
layout(std140) uniform Sky {
    vec3 u_key_dir;  float u_sun_vis;
    vec3 u_key;      float u_moon_vis;
    vec3 u_sun_dir;  float u_warm;
    vec3 u_moon_dir; float u_stars;
    vec3 u_zc;       float u_mist;
    vec3 u_hc;       float u_sun_mid;
    vec3 u_sc;       float u_time;
    vec4 u_sun_disc;
    vec4 u_sun_amp;
    vec4 u_moon_disc;
    vec4 u_moon_amp;
    vec4 u_moon_col;
    vec4 u_band;
    vec4 u_haze;
    vec4 u_star;
    vec4 u_star_shape;
    vec4 u_star_col;
};
vec3 toLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    // Screen x cross screen y points at the viewer, whichever way the triangle winds.
    vec3 n = normalize(cross(dFdx(v_wp), dFdy(v_wp)));
    vec3 alb = toLinear(colDiffuse.rgb);
    float d = 0.5 + 0.5 * dot(n, u_key_dir);   // [chosen] half-Lambert, so the unlit side keeps its shape
    // The sky's diffuse light as knife.fs takes it: zenith-side colour from above, a dim horizon colour from below.
    vec3 up = toLinear(mix(u_hc, u_zc, pow(0.35, u_moon_col.w))) * u_sky_gain;
    vec3 amb = mix(toLinear(u_hc) * u_sky_gain * 0.3, up, 0.5 + 0.5 * n.y);
    vec3 lit = 0.6 * alb * (u_key * (d * d) / 3.14159265 + amb);   // [chosen] 0.6: the mesh has no shadow or occlusion of its own, at 1 it washes out by day
    fragColor = vec4(pow(aces(lit * u_exposure), vec3(1.0 / 2.2)), 1.0);
}
