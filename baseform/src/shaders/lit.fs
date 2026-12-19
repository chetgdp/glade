// Flat-coloured world: shadowed sun term plus one diffuse bounce traced through the BVH.
// The face normal comes from the world position, because the mesh carries no normals.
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
#ifdef LIT_MATERIAL
// The flat face's material from the corner map: roughness, metallic, clearcoat, grain id / 255.
flat in vec4 v_mat;
#endif

uniform float u_exposure;
uniform float u_fog_off;     // 1 removes the distance fog (the ?top=1 map view); unset is 0, the fog as authored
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
// Work list item 4: tangent of the sun's angular radius. 0 means a point sun and the hard shadow.
uniform float u_sun_tan;
// Work list item 7: bounce ray length cap, metres. A bounce ray with no surface this close is a
// miss and returns sky, and the walk stops at this distance. 0 means uncapped, which keeps the
// off path's exact ray.
uniform float u_ray_max;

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
uniform float u_light_emit;            // an emissive face's albedo times this is its radiance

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
    // The shadow ray ends at the light; anything past it is behind the light.
    if (u_trace_mode == 0 && occludedT(p + n * eps, Ld, length(d))) return vec3(0.0);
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
    if (u_trace_mode == 0 && occludedT(p + n * eps, Ld, length(d))) return vec3(0.0);
    // radiance * cos / (PI d^2) * W: the one light the reservoir kept, weighted for all of them.
    return li.rgb * (ndl / (PI * d2)) * r.y * u_light_gain;
}
#endif
#endif

// Work list item 4: soft sun shadow. A shadow ray aimed at the sun's centre leaves a hard step at
// every silhouette; aimed at a random point of the sun's disk it leaves a penumbra, as wide as the
// disk seen from the occluder's edge. One sample a pixel, so the penumbra is dithered rather than
// smooth; the a-trous chain filters the bounce and not the direct term, so work list item 5's TAA is
// what averages it, and its seed has to advance with the frame for that to converge.
// The shading cosine keeps the centre direction: the disk is small, so its own cosine barely moves
// and the direct term stays flat across the penumbra instead of darkening at the edge.
vec3 sunShadowDir() {
    vec3 L = u_key_dir;
    if (u_sun_tan <= 0.0) return L;   // off: the centre ray, bit for bit what the hard shadow traced
    // The cycle keeps the sun 44 deg off the zenith at noon, but the basis must not depend on that.
    vec3 t = normalize(abs(L.y) < 0.99 ? cross(vec3(0.0, 1.0, 0.0), L) : cross(vec3(1.0, 0.0, 0.0), L));
    vec3 b = cross(L, t);
    // u_frame advances only while a temporal accumulator is on (SVGF or TAA), so the disk sample
    // moves from frame to frame and the history averages it; off, the offset is exactly 0 and the
    // seed is the one the hard shadow has always used.
    vec2 fs = vec2(float(u_frame)) * vec2(13.0, 7.0);
    float r = sqrt(ign(gl_FragCoord.xy + vec2(23.0, 41.0) + fs)) * u_sun_tan;   // uniform over the disk
    float ang = 2.0 * PI * ign(gl_FragCoord.xy + fs);
    return normalize(L + r * (cos(ang) * t + sin(ang) * b));
}

// Clearcoat is a thin varnish over the base: one fixed, near-smooth roughness is what makes it read
// as a separate gloss above a rough wood or paint rather than a second base lobe.
const float COAT_ROUGHNESS = 0.1;
// Past this roughness the GGX lobe is so wide that one traced ray is noise, not a reflection, and
// the environment estimate is already the right answer.
const float REFLECT_MAX_ROUGHNESS = 0.8;

float ggxD(float ndh, float a) {
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

// Height-correlated Smith G folded with the 1 / (4 ndl ndv) of the microfacet BRDF.
float smithVis(float ndl, float ndv, float a) {
    float a2 = a * a;
    float gv = ndl * sqrt(ndv * ndv * (1.0 - a2) + a2);
    float gl = ndv * sqrt(ndl * ndl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-5);
}

vec3 schlick(vec3 f0, float c) { return f0 + (1.0 - f0) * pow(1.0 - c, 5.0); }

// Karis's analytic fit of the split-sum environment BRDF: the directional albedo of the specular
// lobe without a lookup texture, so the environment term costs a handful of ALU.
vec3 envBRDF(vec3 f0, float r, float ndv) {
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r4 = r * c0 + c1;
    float a004 = min(r4.x * r4.x, exp2(-9.28 * ndv)) * r4.x + r4.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + r4.zw;
    return f0 * ab.x + ab.y;
}

// Procedural grain from world position, so the style stays texture-free. The pattern runs in the
// face's own plane (horizontal tangent on walls, x on floors) and fades out once one period is
// smaller than a pixel, where it would only shimmer.
void applyGrain(int grain, vec3 p, vec3 n, inout vec3 alb, inout float rough) {
    if (grain == 0) return;
    vec3 t = abs(n.y) < 0.9 ? normalize(vec3(-n.z, 0.0, n.x)) : vec3(1.0, 0.0, 0.0);
    vec3 b = cross(n, t);
    vec2 uv = vec2(dot(p, t), dot(p, b));
    float s, f;
    if (grain == 1) {
        // Wood: growth rings as bands across the plank, warped by low-frequency noise along it.
        float w = uv.y * 9.0 + 2.5 * vnoise(uv * vec2(0.7, 4.0));
        float ring = fract(w);
        s = mix(0.5, -1.0, smoothstep(0.55, 0.95, ring)) + 0.4 * (vnoise(uv * vec2(1.5, 40.0)) - 0.5);
        f = fwidth(w);
    } else if (grain == 2) {
        // Brushed: fine streaks along the tangent, nearly constant along it, random across it.
        float w = uv.y * 120.0;
        s = 2.0 * vnoise(vec2(uv.x * 1.5, w)) - 1.0;
        f = fwidth(w);
    } else {
        // Speckle: independent cells, like aggregate in stone or flecks in a glaze.
        vec2 c = floor(uv * 50.0);
        s = 2.0 * hash(c) - 1.0;
        f = fwidth(uv.x * 50.0) + fwidth(uv.y * 50.0);
    }
    s = clamp(s, -1.0, 1.0) * (1.0 - smoothstep(0.35, 1.0, f));
    alb *= 1.0 + 0.15 * s;
    rough = clamp(rough + 0.1 * s, 0.0, 1.0);
}

#ifdef LIT_REFLECT
// Work list item 8: one reflection ray per pixel through the same closest_hit walk and the same hit
// shading the bounce uses. The direction is a GGX sample of the lobe, so a rough surface blurs its
// reflection; the per-frame seed lets TAA or SVGF average the jitter into a gloss.
vec3 reflectionRadiance(vec3 p, vec3 n, float eps, float rough) {
    vec3 v = normalize(viewPos - p);
    float a = rough * rough;
    vec2 fs = vec2(float(u_frame)) * vec2(13.0, 7.0);
    float u1 = ign(gl_FragCoord.xy + vec2(59.0, 11.0) + fs);
    float u2 = ign(gl_FragCoord.xy + vec2(5.0, 83.0) + fs);
    float phi = 2.0 * PI * u1;
    float ct = sqrt((1.0 - u2) / (1.0 + (a * a - 1.0) * u2));
    float st = sqrt(max(1.0 - ct * ct, 0.0));
    vec3 t = normalize(abs(n.y) < 0.99 ? cross(vec3(0.0, 1.0, 0.0), n) : cross(vec3(1.0, 0.0, 0.0), n));
    vec3 h = st * cos(phi) * t + st * sin(phi) * cross(n, t) + ct * n;
    vec3 rd = reflect(-v, h);
    // A sample below the surface would trace into the face itself; the mirror direction stands in.
    if (dot(rd, n) <= 0.0) rd = reflect(-v, n);
    vec3 ro = p + n * eps;
    float th;
    // Work list item 7's cap applies here too: a reflection that finds no surface this close is sky.
    int j = closest_hit(ro, rd, th, u_ray_max);
    // The visible sky, discs and halos included: a smooth face reflects what the camera would see.
    if (j < 0) return toLinear(skyCol(rd)) * u_sky_gain;
    vec3 hp = ro + rd * th;
    vec3 hn = tri_normal(j);
    if (dot(hn, -rd) < 0.0) hn = -hn;
    vec3 L = u_key_dir;
    float ndl = max(dot(hn, L), 0.0);
    float he = 1e-3 + 1e-4 * length(hp - viewPos);
    // Sun with its own shadow ray (so work list item 4's disk reaches the reflection too) plus the
    // same flat sky fill the primary surface gets, so a reflected wall is not a hole in a lit scene.
    float vis = (u_trace_mode != 2 && ndl > 0.0 && !occluded(hp + hn * he, sunShadowDir())) ? 1.0 : 0.0;
    vec3 sky = toLinear(skyLight(normalize(vec3(0.0, 0.35, 0.4)))) * u_sky_gain;
    return toLinear(tri_albedo(j)) * (u_key * (ndl * vis / PI) + sky);
}
#endif

// Mean radiance arriving from one hemisphere. A cosine-weighted estimator of the
// irradiance divided by PI already cancels against the Lambertian albedo / PI.
vec3 indirectLight(vec3 p, vec3 n, float eps) {
    vec3 sum = vec3(0.0);
    vec3 L = u_key_dir;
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
        if (j < 0) { sum += toLinear(skyLight(d)) * u_sky_gain; continue; }
        vec3 hp = ro + d * t;
        vec3 hn = tri_normal(j);
        if (dot(hn, -d) < 0.0) hn = -hn;
        if ((i + off) % k != 0) continue;
        float ndl = max(dot(hn, L), 0.0);
        float he = 1e-3 + 1e-4 * length(hp - viewPos);
        float vis = ndl > 0.0 && !occluded(hp + hn * he, sunShadowDir()) ? float(k) : 0.0;
        sum += toLinear(tri_albedo(j)) * u_key * (ndl * vis / PI);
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
    vec3 L = u_key_dir;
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
            if (j < 0) { rad += T * toLinear(skyLight(d)) * u_sky_gain; break; }
            vec3 hp = ro + d * t;
            vec3 hn = tri_normal(j);
            if (dot(hn, -d) < 0.0) hn = -hn;
            vec3 alb = toLinear(tri_albedo(j));
            // Depth 1 keeps the one-bounce estimate's sampled set exactly, so K=1 matches it.
            if ((i + off + depth - 1) % k == 0) {
                float ndl = max(dot(hn, L), 0.0);
                float he = 1e-3 + 1e-4 * length(hp - viewPos);
                float vis = ndl > 0.0 && !occluded(hp + hn * he, sunShadowDir()) ? float(k) : 0.0;
                rad += T * alb * u_key * (ndl * vis / PI);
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

void main() {
    vec3 n = normalize(cross(dFdx(v_wp), dFdy(v_wp)));
    if (dot(n, viewPos - v_wp) < 0.0) n = -n;
    vec3 alb = toLinear(v_col.rgb);

    float dist = length(v_wp - viewPos);
    float ndl = max(dot(n, u_key_dir), 0.0);
    // Offset grows with distance so far flat faces stay free of shadow acne.
    float eps = 1e-3 + 1e-4 * dist;

    float vis = (ndl > 0.0 && u_trace_mode != 2 && LIT_MODE != 1 && occluded(v_wp + n * eps, sunShadowDir())) ? 0.0 : 1.0;
    // A vertical face sees mostly the bright horizon, not the zenith: flat ambient for bounce off,
    // and the stand-in for a vertex the per-vertex tracer has not reached yet.
    vec3 ambient = toLinear(skyLight(normalize(vec3(0.0, 0.35, 0.4)))) * u_sky_gain;
    vec3 bounce;
    if (u_bounce == 0 || u_trace_mode != 0) bounce = ambient;
#ifdef LIT_VERTEX_GI
    // Work list item 1: no per-pixel ray at all. The rasteriser interpolated the traced light of
    // the three face corners; v_gi_ok fades in the ambient along the sweep's moving edge.
    else bounce = mix(ambient, v_gi, clamp(v_gi_ok, 0.0, 1.0));
#else
    else if (LIT_MODE == 2) bounce = halfIndirect(dist);
#ifdef LIT_PATH
    else bounce = pathIndirect(v_wp, n, eps);
#else
    else bounce = indirectLight(v_wp, n, eps);
#endif
#endif
    if (LIT_MODE == 1) {
#ifdef LIT_AUX
        fragAux = vec4(n, dist);
#endif
#ifdef LIT_FACE
        // One value per flat polygon, so the filter can blur across a quad's diagonal and stop
        // at the face boundary. Written for the visible fragment only, like the normal plane.
        fragFace = vec4(v_face, 0.0, 0.0, 0.0);
#endif
        fragColor = vec4(bounce, dist); return;
    }

#ifdef LIT_MATERIAL
    float rough = v_mat.r, metal = v_mat.g, coat = v_mat.b;
    applyGrain(int(v_mat.a * 255.0 + 0.5), v_wp, n, alb, rough);
#else
    float rough = 1.0, metal = 0.0, coat = 0.0;
#endif
    // The floor keeps the GGX peak (1 / (PI a^2)) finite for a mirror-flat face under the sun disk.
    rough = max(rough, 0.04);
    float a = rough * rough, ac = COAT_ROUGHNESS * COAT_ROUGHNESS;
    vec3 V = normalize(viewPos - v_wp);
    float ndv = max(dot(n, V), 1e-4);
    vec3 f0 = mix(vec3(0.04), alb, metal);
    vec3 diffAlb = alb * (1.0 - metal);

    // Sun: diffuse plus the GGX base lobe, both under the coat's Fresnel, plus the coat lobe.
    vec3 direct = vec3(0.0);
    if (ndl > 0.0 && vis > 0.0) {
        vec3 H = normalize(u_key_dir + V);
        float ndh = max(dot(n, H), 0.0), vdh = max(dot(V, H), 0.0);
        vec3 F = schlick(f0, vdh);
        vec3 base = diffAlb * (1.0 - F) / PI + F * (ggxD(ndh, a) * smithVis(ndl, ndv, a));
        float fc = coat * schlick(vec3(0.04), vdh).x;
        float coatSpec = fc * ggxD(ndh, ac) * smithVis(ndl, ndv, ac);
        direct = u_key * ndl * (base * (1.0 - fc) + coatSpec);
    }
    vec3 emitted = vec3(0.0);
#ifdef LIT_LIGHTS
    // The primary's own lights, only on the passes that reach the screen: the half pass returned
    // above, so no bounce texel pays for them. Emission is the face's albedo times the vertex
    // alpha the generator stamped on it, so a pane and a lamp head glow by themselves.
    //
    // The bounce does not sample the grid. Tracing the four lights again at every bounce hit cost
    // 4.6 ms (1.45 -> 6.04 over the baseline) for a 0.005 RMSE change: the bounce hits are spread
    // over the whole town, so their shadow rays miss the node and triangle texture caches that the
    // primary's coherent rays hit. The lamps light the surfaces the camera sees; the indirect term
    // keeps the moon and the dusk sky. A metal has no diffuse response, so it takes none of it.
#ifdef LIT_RIS
    direct += risLight(v_wp, n, eps) * (1.0 - metal);
#else
    direct += lightGrid(v_wp, n, eps) * (1.0 - metal);
#endif
    emitted = toLinear(v_col.rgb) * (v_col.a * u_light_emit);
#endif

    // Environment: the bounce estimate is the incoming radiance for every lobe; a traced reflection
    // replaces it by (1 - roughness), so a glossy face shows its surroundings and a rough one does not.
    vec3 kS = envBRDF(f0, rough, ndv);
    float fcEnv = coat * schlick(vec3(0.04), ndv).x;
    vec3 envBase = bounce, envCoat = bounce;
#ifdef LIT_REFLECT
    // A coated face spends its one ray on the sharp coat lobe, which is the reflection the eye reads.
    float rayRough = coat > 0.0 ? COAT_ROUGHNESS : rough;
    if (rayRough < REFLECT_MAX_ROUGHNESS) {
        vec3 refl = reflectionRadiance(v_wp, n, eps, rayRough);
        if (rough < REFLECT_MAX_ROUGHNESS) envBase = mix(bounce, refl, 1.0 - rough);
        envCoat = refl;
    }
#endif
    vec3 baseEnv = diffAlb * (1.0 - kS) * bounce + kS * envBase;
    vec3 lit = direct + baseEnv * (1.0 - fcEnv) + fcEnv * envCoat + emitted;
    vec3 c = pow(aces(lit * u_exposure), vec3(1.0 / 2.2));
    float fog = 0.82 * (1.0 - exp(-dist * 0.0085)) * (1.0 - u_fog_off);
    vec3 hz = skyFog(normalize(vec3(v_wp.x - viewPos.x, 0.0, v_wp.z - viewPos.z)));
    fragColor = vec4(mix(c, hz, fog), 1.0);
}
