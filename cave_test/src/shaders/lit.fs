// Cave rock lit by one fire: the shadowed direct term (the letters' shadows are in it) plus one
// diffuse bounce traced through the BVH. The face normal comes from the world position, because
// the mesh carries no normals; the rock's fine relief and tone are shader maths on top of it.
// The fire's flicker is not in u_sun: every traced quantity is computed against the fire's
// constant reference intensity and multiplied by u_flicker at the screen, so the half-res bounce,
// its filters and the per-vertex bake never see the flicker as noise to reject.
in vec3 v_wp;
in vec4 v_col;
#ifdef LIT_VERTEX_GI
// Bounce light of the three face corners, interpolated by the rasteriser, and a 0/1 validity.
in vec3 v_gi;
in float v_gi_ok;
#endif
layout(location = 0) out vec4 fragColor;
#ifdef LIT_AUX
layout(location = 1) out vec4 fragAux;   // rgb shading normal, a view distance
#endif
#ifdef LIT_FACE
layout(location = 2) out vec4 fragFace;  // r = flat face id, exact in R32F (work list item 2)
flat in float v_face;
#endif
#ifdef LIT_REFLECT
// Work list item 8: the flat face's mirror strength, fetched from the corner map by the vertex
// shader. 0 means the face traces nothing, so the branch below costs only the faces that ask.
flat in float v_refl;
#endif

uniform float u_exposure;
uniform int u_bounce;
uniform int u_nrays;
uniform int u_bounce_shadow_stride; // 1 in this many bounce hits traces its sun shadow ray
// LIT_MODE (defined by draw.c per program): 0 bounce inline, 1 write bounce + distance to the half target, 2 read it back
uniform sampler2D u_half;    // the half-resolution bounce target, for mode 2
uniform vec2 u_full;         // full framebuffer size in pixels
uniform sampler2D u_blue;    // blue noise ranks, BLUE_NOISE_SIZE (64) square
uniform sampler2D u_blue2;   // two 16-bit rank maps packed low byte / high byte
uniform int u_noise_mode;    // 0 IGN, 1 legacy blue map, 2 shifted Hammersley
// Nonzero only while SVGF is active: the temporal accumulator needs a fresh sample pattern
// every frame. Every other mode passes 0, so its noise, and therefore its image, is unchanged.
uniform int u_frame;
// The O key: radius of the flame disc the shadow rays aim at, m. 0 = a point fire, hard letters.
uniform float u_fire_r;
// This frame's flicker: colour temperature times level, over the reference intensity in u_sun.
uniform vec3 u_flicker;
// Work list item 7: bounce ray length cap, metres. A bounce ray with no surface this close is a
// miss and returns sky, and the walk stops at this distance. 0 means uncapped, which keeps the
// off path's exact ray.
uniform float u_ray_max;
#ifdef LIT_LETTERS
// Once the chains are broken the letters are seen as well as shadowed. This program draws a quad
// over the view; each fragment walks its primary ray into the letters' two trees (textWalk), shades
// a hit exactly as the world pass shades a surface (direct fire term with its shadows, then the
// bounce, all inline: LIT_MODE 0) and writes the hit's depth, so the depth test, the TAA
// reprojection and the next frame's history all see the letter where it is. v_wp is the ray's
// point on the far plane. No hit, no fragment.
uniform mat4 u_vp;          // this frame's (jittered) view-projection, for the depth it writes
#endif

// Offset added to the blue-noise lookup. Adding zero is exact, so non-SVGF modes keep their
// exact per-pixel seed.
ivec2 frameOffset(void) { return ivec2(u_frame * 37, u_frame * 17); }

// Hammersley's second axis: reverse the low six bits of the ray index. The key steps at most
// 64 rays, a power of two, so the values are exactly one per elevation stratum.
float vdc64(int i) {
    float r = 0.0;
    for (int b = 0; b < 6; b++) r += float((uint(i) >> b) & 1u) * exp2(-float(b + 1));
    return r;
}

// Per-pixel 2D shift of the sample set. The two axes come from two independently generated
// void-and-cluster maps: reading one map twice (even half a tile apart) correlates the axes and
// leaves striped clumps, while independent ranks keep the 2D shift itself blue. Sixteen bits per
// axis keep the shift finer than the 8-bit legacy map.
vec2 pixelShift(void) {
    ivec2 q = ivec2(gl_FragCoord.xy) + frameOffset();
    vec4 t = texelFetch(u_blue2, q & 63, 0);
    float a = round(t.r * 255.0) + 256.0 * round(t.g * 255.0);
    float b = round(t.b * 255.0) + 256.0 * round(t.a * 255.0);
    return vec2(a, b) * (1.0 / 4096.0);
}

// The torch's direct light, in every program set (it is not one of L's tongues): the same
// cos / (PI (d + soften)^2) law, one traced shadow ray to the flame, faded out by the window.
// It is its own flicker, already in u_torch_rgb, so it is added after the fire's flicker.
vec3 torchLight(vec3 p, vec3 n, float eps) {
    if (u_torch_rgb.r + u_torch_rgb.g + u_torch_rgb.b <= 0.0) return vec3(0.0);
    vec3 d = u_torch - p;
    float l = length(d);
    if (l >= u_torch_falloff.z) return vec3(0.0);
    float ds = l + u_torch_falloff.x;
    float ndl = max(dot(n, d / max(l, 1e-5)), 0.0);
    if (ndl <= 0.0) return vec3(0.0);
    float w = 1.0 - smoothstep(u_torch_falloff.y, u_torch_falloff.z, l);
    if (u_trace_mode == 0 && l > 1e-3 && occluded(p + n * eps, d / l, l - 1e-3)) return vec3(0.0);
    return u_torch_rgb * (ndl / (PI * ds * ds)) * w;
}

// The day: the sun's direct light with one traced shadow, and the sky's fill. Only in the open and
// in the passage; inside the cave they are zero and the fire is the only light. The sun is not in
// the light grid, the reservoirs or the vertex bake (those carry the fire): like the torch it is a
// direct term, and the bake runs without it. The fill stands in for the sky's bounce: strongest on
// faces turned up, and darkened toward the pit by the ramp along the passage.
vec3 dayLight(vec3 p, vec3 n, float eps) {
    if (u_day_sun.r + u_day_sun.g + u_day_sun.b <= 0.0) return vec3(0.0);
    bool inHut = all(greaterThan(p, u_hut_lo)) && all(lessThan(p, u_hut_hi));
    if (!inHut && p.y < u_day_ramp.z) return vec3(0.0);
    float t = inHut ? clamp((p.x - u_day_ramp.x) / (u_day_ramp.y - u_day_ramp.x), 0.0, 1.0) : 1.0;
    vec3 lit = u_day_sky * ((0.5 + 0.5 * n.y) * t * t * (3.0 - 2.0 * t));
    float ndl = dot(n, u_day_dir);
    if (ndl > 0.0 && !(u_trace_mode == 0 && occluded(p + n * eps, u_day_dir, 1000.0))) lit += u_day_sun * ndl;
    return lit;
}

#ifdef LIT_LIGHTS
// Work list item 3: the light grid. A cell of the town grid holds the nearest few lights, and every
// light is a point, so one shadow ray is exact for it. Without the BVH there is nothing cheap to
// walk (brute force is the scene 1 shadow comparison and off is off), so the ray is skipped there
// rather than paying a thousand triangle tests per light.
uniform highp sampler2D u_light_grid;  // one texel per cell: 4 light indices, -1 = none
uniform highp sampler2D u_light_data;  // two texels per light: (position, 0) (radiance, 0)
uniform vec2 u_light_origin;           // world xz of cell (0, 0)
uniform float u_light_cell;            // cell size, m
uniform ivec2 u_light_dim;             // grid size in cells
uniform float u_light_gain;            // linear multiplier on the grid's irradiance

vec3 lightOne(int i, vec3 p, vec3 n, float eps) {
    if (i < 0) return vec3(0.0);
    vec4 lp = texelFetch(u_light_data, ivec2((2 * i) & 4095, (2 * i) >> 12), 0);   // DATA_TEX_W
    vec4 li = texelFetch(u_light_data, ivec2((2 * i + 1) & 4095, (2 * i + 1) >> 12), 0);
    vec3 d = lp.xyz - p;
    // The 1/r^2 law holds inside half a metre: a fragment on the emitter itself would otherwise
    // divide by nearly nothing and clip to white for reasons no light had.
    float d2 = max(dot(d, d), 0.25);
    vec3 Ld = d * inversesqrt(d2);
    float ndl = dot(n, Ld);
    if (ndl <= 0.0) return vec3(0.0);
    if (u_trace_mode == 0 && occluded(p + n * eps, Ld, length(d))) return vec3(0.0);
    return li.rgb * (ndl / (PI * d2)) * u_light_gain;
}

vec3 lightGrid(vec3 p, vec3 n, float eps) {
    ivec2 c = ivec2(floor((p.xz - u_light_origin) / u_light_cell));
    vec4 idx = texelFetch(u_light_grid, clamp(c, ivec2(0), u_light_dim - 1), 0);
    return lightOne(int(floor(idx.x + 0.5)), p, n, eps) + lightOne(int(floor(idx.y + 0.5)), p, n, eps) +
           lightOne(int(floor(idx.z + 0.5)), p, n, eps) + lightOne(int(floor(idx.w + 0.5)), p, n, eps);
}
#ifdef LIT_RIS
// Work list item 9: the reservoir the passes above the screen built at bounce resolution. Its
// winning light stands for every candidate that lost the weighted draw, with W carrying the
// weight sum over samples times the inverse target, so this one shadow ray estimates the sum over
// all 473 lights where the grid's four rays estimate four of them. See ris_common.fs for the
// estimator and why the target leaves out the cosine.
uniform highp sampler2D u_ris;   // bounce texels: (light index, W, samples, view distance)

vec3 risLight(vec3 p, vec3 n, float eps) {
    ivec2 hs = textureSize(u_ris, 0);
    ivec2 q = clamp(ivec2(gl_FragCoord.xy * vec2(hs) / u_full), ivec2(0), hs - 1);
    vec4 r = texelFetch(u_ris, q, 0);
    int i = int(floor(r.x + 0.5));
    if (i < 0 || r.y <= 0.0) return vec3(0.0);
    vec4 lp = texelFetch(u_light_data, ivec2((2 * i) & 4095, (2 * i) >> 12), 0);
    vec4 li = texelFetch(u_light_data, ivec2((2 * i + 1) & 4095, (2 * i + 1) >> 12), 0);
    vec3 d = lp.xyz - p;
    float d2 = max(dot(d, d), 0.25);
    vec3 Ld = d * inversesqrt(d2);
    float ndl = dot(n, Ld);
    if (ndl <= 0.0) return vec3(0.0);
    if (u_trace_mode == 0 && occluded(p + n * eps, Ld, length(d))) return vec3(0.0);
    // radiance * cos / (PI d^2) * W: the one light the reservoir kept, weighted for all of them.
    return li.rgb * (ndl / (PI * d2)) * r.y * u_light_gain;
}
#endif
#endif

// The fire. A point: every shadow ray aims at the flame's centroid and the letters' edges are as
// sharp as the wall's relief allows. With O, a disc of radius u_fire_r facing the wall: each ray
// aims at its own random point on it, so an edge gets a penumbra 2 r occ_z / (fire_z - occ_z) wide
// on the wall, dithered one sample a pixel and averaged by TAA (u_frame advances while it is on).
vec3 fireShadowTarget() {
    if (u_fire_r <= 0.0) return u_fire;
    vec2 fs = vec2(float(u_frame)) * vec2(13.0, 7.0);
    float r = sqrt(ign(gl_FragCoord.xy + vec2(23.0, 41.0) + fs)) * u_fire_r;   // uniform over the disc
    float ang = 2.0 * PI * ign(gl_FragCoord.xy + fs);
    return u_fire + vec3(r * cos(ang), r * sin(ang), 0.0);
}

// 1 if the fire is visible from p, 0 if a letter, a head or the rock is in the way. The ray stops
// at the flame: what is behind the fire cannot shadow it.
float fireVis(vec3 p, vec3 n, float eps) {
    vec3 d = fireShadowTarget() - p;
    float l = length(d);
    return occluded(p + n * eps, d / l, l - 1e-3) ? 0.0 : 1.0;
}

// cos / (PI d^2) toward the fire's centroid: times u_sun (the intensity) and the albedo this is
// the Lambertian radiance of a point light. Floored at 20 cm so a stone beside the fire cannot
// divide by nothing.
float fireGeom(vec3 p, vec3 n) {
    vec3 d = u_fire - p;
    float d2 = max(dot(d, d), 0.04);
    return max(dot(n, d * inversesqrt(d2)), 0.0) / (PI * d2);
}

#ifdef LIT_REFLECT
// Work list item 8: one mirror ray per pixel, through the same closest_hit walk and the same hit
// shading the bounce uses. The normal is flat per face, so the reflected image is exact instead of
// a blurred gloss, and one ray is enough: no noise, so nothing has to be filtered or accumulated.
vec3 reflectionRadiance(vec3 p, vec3 n, float eps) {
    vec3 rd = reflect(normalize(p - viewPos), n);
    vec3 ro = p + n * eps;
    float t;
    // Work list item 7's cap applies here too: a reflection that finds no surface this close is sky.
    int j = closest_hit(ro, rd, t, u_ray_max);
    if (j < 0) return toLinear(skyCol(rd)) * u_sky_gain;
    vec3 hp = ro + rd * t;
    vec3 hn = tri_normal(j);
    if (dot(hn, -rd) < 0.0) hn = -hn;
    float g = fireGeom(hp, hn);
    float he = 1e-3 + 1e-4 * length(hp - viewPos);
    // The fire with its own shadow ray, plus the same flat fill the primary surface gets, so a
    // mirrored wall is not a hole in a lit scene.
    float vis = u_trace_mode == 2 ? 1.0 : (g > 0.0 ? fireVis(hp, hn, he) : 0.0);
    vec3 sky = toLinear(skyCol(normalize(vec3(0.0, 0.35, 0.4)))) * u_sky_gain;
    return toLinear(tri_albedo(j)) * (u_sun * (g * vis) + sky);
}
#endif

// Mean radiance arriving from one hemisphere. A cosine-weighted estimator of the
// irradiance divided by PI already cancels against the Lambertian albedo / PI.
vec3 indirectLight(vec3 p, vec3 n, float eps) {
    vec3 sum = vec3(0.0);
    vec3 ro = p + n * eps;
    // Blue noise: one value rotates the azimuths, a second read half a tile away (decorrelated
    // in a void-and-cluster map) jitters the elevation strata, which 1-2 rays need to cover the hemisphere.
    float rot = 0.0, jit = 0.5;
    vec2 shift = vec2(0.0);
    if (u_noise_mode == 1) {
        ivec2 q = ivec2(gl_FragCoord.xy) + frameOffset();
        rot = 2.0 * PI * texelFetch(u_blue, q & 63, 0).r;
        jit = texelFetch(u_blue, (q + ivec2(32, 32)) & 63, 0).r;
    } else if (u_noise_mode == 2) {
        shift = pixelShift();
    } else {
        rot = 2.0 * PI * ign(gl_FragCoord.xy + vec2(u_frame) * vec2(13.0, 7.0));
    }
    // Russian roulette on the bounce-hit shadow ray: 1 in K hits traces it and carries K times the
    // sun term, so the mean is unchanged and only grain grows. The per-pixel offset spreads the
    // tested rays over every elevation stratum; a fixed offset would bias the strata it skips.
    int k = u_bounce_shadow_stride;
    int off = int(ign(gl_FragCoord.xy + vec2(17.0, 31.0) + vec2(u_frame) * vec2(13.0, 7.0)) * float(k));
    for (int i = 0; i < u_nrays; i++) {
        float u, phi;
        if (u_noise_mode == 2) {
            // A wrapped toroidal shift keeps one sample in every elevation and azimuth stratum.
            u = fract((float(i) + 0.5) / float(u_nrays) + shift.x);
            phi = 2.0 * PI * fract(vdc64(i) + shift.y);
        } else {
            u = (float(i) + jit) / float(u_nrays);
            phi = rot + 2.3999632 * float(i);
        }
        vec3 d = cosineDir(n, u, phi);
        float t;
        // The bounce ray carries the cap (work list item 7): past it there is no surface, only sky.
        int j = closest_hit(ro, d, t, u_ray_max);
        if (j < 0) { sum += toLinear(skyCol(d)) * u_sky_gain; continue; }
        vec3 hp = ro + d * t;
        vec3 hn = tri_normal(j);
        if (dot(hn, -d) < 0.0) hn = -hn;
        if ((i + off) % k != 0) continue;
        float g = fireGeom(hp, hn);
        float he = 1e-3 + 1e-4 * length(hp - viewPos);
        float vis = g > 0.0 ? fireVis(hp, hn, he) * float(k) : 0.0;
        sum += toLinear(tri_albedo(j)) * u_sun * (g * vis);
    }
    return sum / float(u_nrays);
}

#ifdef LIT_PATH
uniform int u_path_bounces;  // maximum path length in bounces, from default.h

// Cheap deterministic hash from pixel, ray index and bounce depth. Later bounces need their own
// random numbers, but a time seed would make captures differ frame to frame.
float pathRand(ivec2 p, int ray, int depth) {
    highp uint h = uint(p.x) * 1973u + uint(p.y) * 9277u + uint(ray) * 26699u + uint(depth) * 3331u +
                   uint(u_frame) * 104729u;
    h ^= h >> 16u;
    h *= 0x7feb352du;
    h ^= h >> 15u;
    h *= 0x846ca68bu;
    h ^= h >> 16u;
    return float(h >> 8u) * (1.0 / 16777216.0);
}

// Multi-bounce path trace of the indirect term. At every hit: next-event estimation to the sun
// (the same K-stride roulette as the one-bounce estimate, rotated one stratum per depth) and a
// cosine-weighted continuation weighted by the hit albedo. A miss at any depth adds sky radiance.
// Russian roulette after bounce 2 keeps long paths cheap without biasing the mean.
vec3 pathIndirect(vec3 p, vec3 n, float eps) {
    vec3 sum = vec3(0.0);
    vec3 ro = p + n * eps;
    float rot = 0.0, jit = 0.5;
    vec2 shift = vec2(0.0);
    if (u_noise_mode == 1) {
        ivec2 q = ivec2(gl_FragCoord.xy) + frameOffset();
        rot = 2.0 * PI * texelFetch(u_blue, q & 63, 0).r;
        jit = texelFetch(u_blue, (q + ivec2(32, 32)) & 63, 0).r;
    } else if (u_noise_mode == 2) {
        shift = pixelShift();
    } else {
        rot = 2.0 * PI * ign(gl_FragCoord.xy + vec2(u_frame) * vec2(13.0, 7.0));
    }
    ivec2 px = ivec2(gl_FragCoord.xy);
    int k = u_bounce_shadow_stride;
    int off = int(ign(gl_FragCoord.xy + vec2(17.0, 31.0) + vec2(u_frame) * vec2(13.0, 7.0)) * float(k));
    for (int i = 0; i < u_nrays; i++) {
        float u, phi;
        if (u_noise_mode == 2) {
            u = fract((float(i) + 0.5) / float(u_nrays) + shift.x);
            phi = 2.0 * PI * fract(vdc64(i) + shift.y);
        } else {
            u = (float(i) + jit) / float(u_nrays);
            phi = rot + 2.3999632 * float(i);
        }
        vec3 d = cosineDir(n, u, phi);
        vec3 T = vec3(1.0);
        vec3 rad = vec3(0.0);
        for (int depth = 1; depth <= u_path_bounces; depth++) {
            float t;
            // Every path segment carries the same cap as the one-bounce ray: a segment that cannot
            // reach a surface within u_ray_max ends the path in sky.
            int j = closest_hit(ro, d, t, u_ray_max);
            if (j < 0) { rad += T * toLinear(skyCol(d)) * u_sky_gain; break; }
            vec3 hp = ro + d * t;
            vec3 hn = tri_normal(j);
            if (dot(hn, -d) < 0.0) hn = -hn;
            vec3 alb = toLinear(tri_albedo(j));
            // Depth 1 keeps the one-bounce estimate's sampled set exactly, so K=1 matches it.
            if ((i + off + depth - 1) % k == 0) {
                float g = fireGeom(hp, hn);
                float he = 1e-3 + 1e-4 * length(hp - viewPos);
                float vis = g > 0.0 ? fireVis(hp, hn, he) * float(k) : 0.0;
                rad += T * alb * u_sun * (g * vis);
            }
            T *= alb;
            if (depth == u_path_bounces) break;
            if (depth >= 2) {
                float q = clamp(max(T.r, max(T.g, T.b)), 0.05, 1.0);
                if (pathRand(px, i, depth * 2 + 1) >= q) break;
                T /= q;
            }
            float phi = 2.0 * PI * pathRand(px, i, depth * 2 + 3);
            d = cosineDir(hn, pathRand(px, i, depth * 2 + 2), phi);
            ro = hp + hn * (1e-3 + 1e-4 * length(hp - viewPos));
        }
        sum += rad;
    }
    return sum / float(u_nrays);
}
#endif


// Bilinear upsample of the half-resolution bounce, with each tap down-weighted by how far its
// stored view distance is from this pixel's: light does not leak across silhouettes.
vec3 halfIndirect(float dist) {
    ivec2 hs = textureSize(u_half, 0);
    vec2 hp = gl_FragCoord.xy * vec2(hs) / u_full - 0.5;
    ivec2 b = ivec2(floor(hp));
    vec2 f = hp - floor(hp);
    vec3 sum = vec3(0.0);
    float wsum = 0.0;
    vec3 nearest = vec3(0.0);
    float bestd = 1e30;
    for (int j = 0; j < 2; j++) {
        for (int i = 0; i < 2; i++) {
            vec4 t = texelFetch(u_half, clamp(b + ivec2(i, j), ivec2(0), hs - 1), 0);
            if (t.a <= 0.0) continue;
            float dd = abs(t.a - dist);
            if (dd < bestd) { bestd = dd; nearest = t.rgb; }
            float wb = (i == 1 ? f.x : 1.0 - f.x) * (j == 1 ? f.y : 1.0 - f.y);
            float w = wb * exp(-dd / (0.01 * dist + 0.02));
            sum += t.rgb * w;
            wsum += w;
        }
    }
    return wsum > 1e-4 ? sum / wsum : nearest;
}

// The rock below the polygons: a fine height field and tone in world metres, projected along the
// face's dominant axis (the generator's large relief is in the geometry). Returns the shading
// normal; alb and wet are updated. amount is 1 on rock, less on the earth floor, 0 on plain
// faces. Only the direct fire term uses the bumped normal; rays leave along the geometric one.
float rockH(vec2 c) {
    return 0.55 * vnoise(c * 9.0) + 0.30 * vnoise(c * 23.0 + 7.1) + 0.15 * vnoise(c * 57.0 + 3.7);
}
vec3 rockDetail(vec3 p, vec3 n, float amount, inout vec3 alb, out float wet) {
    vec3 an = abs(n);
    vec3 T, B;
    if (an.z >= an.x && an.z >= an.y) { T = vec3(1.0, 0.0, 0.0); B = vec3(0.0, 1.0, 0.0); }
    else if (an.y >= an.x) { T = vec3(1.0, 0.0, 0.0); B = vec3(0.0, 0.0, 1.0); }
    else { T = vec3(0.0, 0.0, 1.0); B = vec3(0.0, 1.0, 0.0); }
    vec2 c = vec2(dot(p, T), dot(p, B));
    float e = 0.004;
    float h = rockH(c);
    vec2 gr = vec2(rockH(c + vec2(e, 0.0)) - h, rockH(c + vec2(0.0, e)) - h) / e;
    // [chosen] slope scale: a few mm of relief over the finest 2 cm features.
    vec3 ns = normalize(n - amount * 0.006 * (gr.x * T + gr.y * B));
    if (dot(ns, n) < 0.2) ns = n;
    float stain = vnoise(vec2(c.x * 5.0, c.y * 1.3) + 40.0);
    wet = amount * smoothstep(0.62, 0.8, stain);
    alb *= mix(1.0, (0.78 + 0.44 * h) * (1.0 - 0.25 * wet), amount);
    return ns;
}

// GGX specular for the fire over the Lambert term: the rock is rough, a wet seep less so.
// Returned in the units of fireGeom's cos / (PI d^2), so it adds to the albedo.
vec3 fireSpec(vec3 p, vec3 ns, float rough) {
    vec3 L = normalize(u_fire - p), V = normalize(viewPos - p), H = normalize(L + V);
    float nl = max(dot(ns, L), 1e-4), nv = max(dot(ns, V), 1e-4), nh = max(dot(ns, H), 0.0);
    float a2 = rough * rough * rough * rough;
    float dd = nh * nh * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * dd * dd);
    float k = (rough + 1.0) * (rough + 1.0) / 8.0;
    float Vis = 0.25 / ((nl * (1.0 - k) + k) * (nv * (1.0 - k) + k));
    float F = 0.04 + 0.96 * pow(1.0 - max(dot(H, V), 0.0), 5.0);
    return vec3(PI * D * Vis * F);
}

void main() {
    vec3 wp = v_wp;
    vec3 n;
    vec3 alb;
    float detail = 1.0 - v_col.a;   // the generator's detail amount, in the vertex alpha
#ifdef LIT_LETTERS
    vec3 ro = viewPos;
    vec3 rd = normalize(v_wp - viewPos);
    float tl = 1e30;
    int ltri;
    int linst = textWalk(ro, rd, tl, ltri, false);
    if (linst < 0) discard;
    g_obj_inst = linst;
    g_obj_tri = ltri;
    wp = ro + rd * tl;
    n = tri_normal(0);
    if (dot(n, -rd) < 0.0) n = -n;
    alb = toLinear(tri_albedo(0));
    detail = 0.0;
    vec4 lc = u_vp * vec4(wp, 1.0);
    gl_FragDepth = clamp(0.5 * lc.z / lc.w + 0.5, 0.0, 1.0);
#else
    n = normalize(cross(dFdx(v_wp), dFdy(v_wp)));
    if (dot(n, viewPos - v_wp) < 0.0) n = -n;
    alb = toLinear(v_col.rgb);
#endif

    float dist = length(wp - viewPos);
    // Offset grows with distance so far flat faces stay free of shadow acne.
    float eps = 1e-3 + 1e-4 * dist;

    vec3 direct = vec3(0.0);
    if (LIT_MODE != 1) {
        float wet = 0.0;
        vec3 ns = n;
        float amount = detail;
        if (amount > 0.0) ns = rockDetail(wp, n, amount, alb, wet);
        // Visibility follows the geometric face (a face turned from the fire is dark whatever its
        // bump), the cosine follows the bumped one.
        float vis = 1.0;
        if (u_trace_mode != 2) vis = fireGeom(wp, n) > 0.0 ? fireVis(wp, n, eps) : 0.0;
        direct = u_sun * (fireGeom(wp, ns) * vis) * (alb + fireSpec(wp, ns, mix(0.8, 0.4, wet)));
    }
    // The flat fill: the stand-in for bounce when it is off, and for a vertex the per-vertex tracer
    // has not reached yet.
    vec3 ambient = toLinear(skyCol(normalize(vec3(0.0, 0.35, 0.4)))) * u_sky_gain;
    vec3 bounce;
    if (u_bounce == 0 || u_trace_mode != 0) bounce = ambient;
#ifdef LIT_VERTEX_GI
    else bounce = mix(ambient, v_gi, clamp(v_gi_ok, 0.0, 1.0));
#else
    else if (LIT_MODE == 2) bounce = halfIndirect(dist);
#ifdef LIT_PATH
    else bounce = pathIndirect(wp, n, eps);
#else
    else bounce = indirectLight(wp, n, eps);
#endif
#endif
    if (LIT_MODE == 1) {
#ifdef LIT_AUX
        fragAux = vec4(n, dist);
#endif
#ifdef LIT_FACE
        fragFace = vec4(v_face, 0.0, 0.0, 0.0);
#endif
        fragColor = vec4(bounce, dist); return;
    }
    // Everything above is against the reference intensity; the flicker scales it here, once.
    vec3 lit = (direct + alb * bounce) * u_flicker;
    // The handheld torch: direct light with its own shadow, in every set.
    lit += alb * torchLight(wp, n, eps);
    lit += alb * dayLight(wp, n, eps);
#ifdef LIT_LIGHTS
    // The L key's flame tongues: their records carry their own flicker, so they add as they are.
#ifdef LIT_RIS
    lit += alb * risLight(wp, n, eps);
#else
    lit += alb * lightGrid(wp, n, eps);
#endif
#endif
#ifdef LIT_REFLECT
    if (v_refl > 0.0) lit = mix(lit, reflectionRadiance(wp, n, eps) * u_flicker, clamp(v_refl, 0.0, 1.0));
#endif
    vec3 c = pow(aces(lit * u_exposure), vec3(1.0 / 2.2));
    // Vignette before the dither (the old cave's values): the eye adapts to the lit middle.
    vec2 sc = (gl_FragCoord.xy / u_full - 0.5) * vec2(1.0, 1.15);
    c *= 1.0 - smoothstep(0.25, 0.75, length(sc)) * 0.85;
    c += (ign(gl_FragCoord.xy + 17.0) - 0.5) / 255.0;
    fragColor = vec4(c, 1.0);
}
