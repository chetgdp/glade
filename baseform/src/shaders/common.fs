#version 300 es
// Concatenated ahead of every fragment body.
precision highp float;
uniform vec3 viewPos;
// Share of the sky radiance that reaches a surface, shared by the per-pixel bounce and the tracer.
uniform float u_sky_gain;
const float PI = 3.14159265;
// The day-night cycle: sky.c fills this block once a frame from DEFAULT_SKY (default.h documents
// every term and where it comes from); one buffer at binding 0 serves every program. Each vec3
// shares its 16-byte std140 slot with one float.
layout(std140) uniform Sky {
    vec3 u_key_dir;  float u_sun_vis;   // key light direction (sun by day, moon by night); sun disc visibility
    vec3 u_key;      float u_moon_vis;  // key linear radiance; moon light
    vec3 u_sun_dir;  float u_warm;      // sun direction; twilight warmth
    vec3 u_moon_dir; float u_stars;     // moon direction (the sun's opposite); star amount
    vec3 u_zc;       float u_mist;      // zenith colour; morning mist / dusk air 0..1
    vec3 u_hc;       float u_sun_mid;   // horizon colour; 1 while the sun is mid-height
    vec3 u_sc;       float u_time;      // sun colour; seconds, for the twinkle
    vec4 u_sun_disc;    // disc inner and outer radius (rad), near and far halo falloff (1/rad)
    vec4 u_sun_amp;     // disc, near halo, far halo, halo dim at mid sun
    vec4 u_moon_disc;   // as u_sun_disc
    vec4 u_moon_amp;    // disc, near halo, far halo, overall gain
    vec4 u_moon_col;    // moon colour; w = horizon -> zenith exponent
    vec4 u_band;        // dusk band: amp, falloff on d.y, falloff on azimuth (rad)
    vec4 u_haze;        // horizon haze: d.y scale clear and misty, mix clear and misty
    vec4 u_star;        // threshold, twinkle rate min and max, steady fraction
    vec4 u_star_shape;  // cell (rad), outer and inner radius (px); w = fade-in top on d.y
    vec4 u_star_col;    // star colour; w = fade-in bottom on d.y
};
// The splash's sky() per view direction: height is d.y, the dusk band's horizontal offset is the
// azimuth difference to the sun, the discs and halos are angular distances. Display space, so the
// fog and the unlit sky match; lighting converts it to linear where needed. extra is added before
// the horizon haze, where the splash adds its stars; disc scales the two discs, glow their halos.
vec3 skyColAdd(vec3 d, vec3 extra, float disc, float glow) {
    d = normalize(d);
    float ys = clamp(d.y, 0.0, 1.0);
    vec3 c = mix(u_hc, u_zc, pow(ys, u_moon_col.w));
    vec2 hd = d.xz, hs = u_sun_dir.xz;
    float daz = (dot(hd, hd) > 1e-8 && dot(hs, hs) > 1e-8) ? acos(clamp(dot(normalize(hd), normalize(hs)), -1.0, 1.0)) : 0.0;
    c += u_sc * u_warm * exp(-ys * u_band.y) * exp(-daz * u_band.z) * u_band.x;
    float sd = acos(clamp(dot(d, u_sun_dir), -1.0, 1.0));
    c += u_sc * u_sun_vis * (smoothstep(u_sun_disc.y, u_sun_disc.x, sd) * u_sun_amp.x * disc +
                             (exp(-sd * u_sun_disc.z) * u_sun_amp.y + exp(-sd * u_sun_disc.w) * u_sun_amp.z) *
                             (1.0 - u_sun_amp.w * u_sun_mid) * glow);
    c += extra;
    float md = acos(clamp(dot(d, u_moon_dir), -1.0, 1.0));
    c += u_moon_col.rgb * u_moon_vis * u_moon_amp.w *
         (smoothstep(u_moon_disc.y, u_moon_disc.x, md) * u_moon_amp.x * disc +
          (exp(-md * u_moon_disc.z) * u_moon_amp.y + exp(-md * u_moon_disc.w) * u_moon_amp.z) * glow);
    float hz = exp(-ys / mix(u_haze.x, u_haze.y, u_mist));
    return mix(c, u_hc, hz * (u_haze.z + u_haze.w * u_mist));
}
vec3 skyCol(vec3 d) { return skyColAdd(d, vec3(0.0), 1.0, 1.0); }
// The fog colour along the horizon: the halos scatter into it, but a disc must not show through a
// fogged building when the sun or the moon sits on the horizon.
vec3 skyFog(vec3 d) { return skyColAdd(d, vec3(0.0), 0.0, 1.0); }
// The sky as a light source: gradient, dusk band and horizon haze only. The sun and the moon light
// surfaces as the key light, so their discs and halos must not also arrive through sky samples: a
// small bright disc hit by a few stochastic rays leaves fireflies (sparkle on the ground while the
// moon is high, 23:15-01:45, or the sun at noon) and counts the same light twice. Stars are drawn
// only by sky.fs, so no lighting path ever samples them.
vec3 skyLight(vec3 d) { return skyColAdd(d, vec3(0.0), 0.0, 0.0); }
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
