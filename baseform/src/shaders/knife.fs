#version 300 es
// The kunai under lit.fs's PBR rules: the same GGX lobe, Smith visibility, Schlick Fresnel and
// split-sum environment BRDF, the same key light and sky (the Sky block at binding 0), and the
// same ACES + 1/2.2 output, so it sits in the world's exposure. The knife is not in the traced
// scene, so its environment is the sky above and a dim ground below instead of the traced bounce,
// and its key light is unshadowed.
precision highp float;
in vec3 v_wp;
in vec3 v_lp;
in vec3 v_alb;
in vec3 v_mat;
layout(location = 0) out vec4 fragColor;
uniform float u_exposure;
uniform float u_sky_gain;
uniform vec3 viewPos;

const float PI = 3.14159265;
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

// common.fs skyLight: gradient, dusk band and horizon haze, without the discs and halos.
vec3 skyLight(vec3 d) {
    d = normalize(d);
    float ys = clamp(d.y, 0.0, 1.0);
    vec3 c = mix(u_hc, u_zc, pow(ys, u_moon_col.w));
    vec2 hd = d.xz, hs = u_sun_dir.xz;
    float daz = (dot(hd, hd) > 1e-8 && dot(hs, hs) > 1e-8) ? acos(clamp(dot(normalize(hd), normalize(hs)), -1.0, 1.0)) : 0.0;
    c += u_sc * u_warm * exp(-ys * u_band.y) * exp(-daz * u_band.z) * u_band.x;
    float hz = exp(-ys / mix(u_haze.x, u_haze.y, u_mist));
    return mix(c, u_hc, hz * (u_haze.z + u_haze.w * u_mist));
}
float hash(vec2 p) { p = fract(p * vec2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return fract((p.x + p.y) * p.x); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x),
               mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
vec3 toLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }

float ggxD(float ndh, float a) {
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}
float smithVis(float ndl, float ndv, float a) {
    float a2 = a * a;
    float gv = ndl * sqrt(ndv * ndv * (1.0 - a2) + a2);
    float gl = ndv * sqrt(ndl * ndl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-5);
}
vec3 schlick(vec3 f0, float c) { return f0 + (1.0 - f0) * pow(1.0 - c, 5.0); }
vec3 envBRDF(vec3 f0, float r, float ndv) {
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r4 = r * c0 + c1;
    float a004 = min(r4.x * r4.x, exp2(-9.28 * ndv)) * r4.x + r4.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + r4.zw;
    return f0 * ab.x + ab.y;
}

// Brushed steel in the knife's own frame: streaks run along the blade (z), so they stay on the
// metal as the knife turns; they vary across the face. Faded once a period is under a pixel.
// [chosen] share of the sky tint removed from a metal's environment reflection
const float KUNAI_ENV_DESAT = 0.8;

void brushed(inout vec3 alb, inout float rough) {
    float w = (v_lp.x + v_lp.y) * 900.0;
    float s = 2.0 * vnoise(vec2(v_lp.z * 12.0, w)) - 1.0;
    s = clamp(s, -1.0, 1.0) * (1.0 - smoothstep(0.35, 1.0, fwidth(w)));
    alb *= 1.0 + 0.15 * s;
    rough = clamp(rough + 0.1 * s, 0.0, 1.0);
}

// What a reflected ray sees: sky above the horizon, a dim ground bounce below.
vec3 envRadiance(vec3 d) {
    vec3 sky = toLinear(skyLight(d)) * u_sky_gain;
    vec3 ground = toLinear(u_hc) * u_sky_gain * 0.3;   // [chosen] ground bounce, a dim horizon colour
    return mix(ground, sky, smoothstep(-0.15, 0.25, d.y));
}

void main() {
    // Screen x cross screen y points at the viewer, whichever way the triangle winds.
    vec3 V = normalize(viewPos - v_wp);
    vec3 n = normalize(cross(dFdx(v_wp), dFdy(v_wp)));
    if (dot(n, V) < 0.0) n = -n;
    vec3 alb = v_alb;
    float rough = v_mat.x, metal = v_mat.y;
    if (v_mat.z > 0.5) brushed(alb, rough);
    rough = max(rough, 0.04);
    float a = rough * rough;
    float ndv = max(dot(n, V), 1e-4);
    vec3 f0 = mix(vec3(0.04), alb, metal);
    vec3 diffAlb = alb * (1.0 - metal);

    vec3 direct = vec3(0.0);
    float ndl = max(dot(n, u_key_dir), 0.0);
    if (ndl > 0.0) {
        vec3 H = normalize(u_key_dir + V);
        float ndh = max(dot(n, H), 0.0), vdh = max(dot(V, H), 0.0);
        vec3 F = schlick(f0, vdh);
        direct = u_key * ndl * (diffAlb * (1.0 - F) / PI + F * (ggxD(ndh, a) * smithVis(ndl, ndv, a)));
    }
    // Diffuse sky: the hemisphere a face sees, from below (ground) to above (zenith).
    vec3 skyUp = toLinear(skyLight(normalize(vec3(0.0, 0.35, 0.4)))) * u_sky_gain;
    vec3 amb = mix(toLinear(u_hc) * u_sky_gain * 0.3, skyUp, 0.5 + 0.5 * n.y);
    vec3 kS = envBRDF(f0, rough, ndv);
    vec3 env = envRadiance(reflect(-V, n));
    // The sky's blue would tint dark gunmetal bright blue; pull the reflection toward its own
    // luminance so the steel reads as neutral charcoal and the highlights stay white.
    float envLum = dot(env, vec3(0.2126, 0.7152, 0.0722));
    env = mix(env, vec3(envLum), KUNAI_ENV_DESAT * metal);
    vec3 lit = direct + diffAlb * (1.0 - kS) * amb + kS * env;
    float dist = length(v_wp - viewPos);
    vec3 c = pow(aces(lit * u_exposure), vec3(1.0 / 2.2));
    float fog = 0.82 * (1.0 - exp(-dist * 0.0085));
    vec3 hz = skyLight(normalize(vec3(v_wp.x - viewPos.x, 0.0, v_wp.z - viewPos.z)));
    fragColor = vec4(mix(c, hz, fog), 1.0);
}
