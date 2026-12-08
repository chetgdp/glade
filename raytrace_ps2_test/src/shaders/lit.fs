// Flat-coloured world: shadowed sun term plus one diffuse bounce traced through the BVH.
// The face normal comes from the world position, because the mesh carries no normals.
in vec3 v_wp;
in vec4 v_col;
out vec4 fragColor;

uniform vec3 u_sun;          // linear radiance
uniform float u_sky_gain;    // sky radiance reaching a surface; also the bounce-off ambient
uniform float u_exposure;
uniform int u_bounce;
uniform int u_nrays;
uniform int u_bounce_shadow_stride; // 1 in this many bounce hits traces its sun shadow ray
// LIT_MODE (defined by draw.c per program): 0 bounce inline, 1 write bounce + distance to the half target, 2 read it back
uniform sampler2D u_half;    // the half-resolution bounce target, for mode 2
uniform vec2 u_full;         // full framebuffer size in pixels
uniform sampler2D u_blue;    // blue noise ranks, BLUE_NOISE_SIZE (64) square
uniform int u_blue_on;

// Cosine-weighted direction around n; u picks the elevation, phi the azimuth.
vec3 cosineDir(vec3 n, float u, float phi) {
    float r = sqrt(u);
    vec3 t = normalize(abs(n.y) < 0.9 ? cross(vec3(0.0, 1.0, 0.0), n) : cross(vec3(1.0, 0.0, 0.0), n));
    vec3 b = cross(n, t);
    return normalize(t * (r * cos(phi)) + b * (r * sin(phi)) + n * sqrt(max(0.0, 1.0 - u)));
}

// Mean radiance arriving from one hemisphere. A cosine-weighted estimator of the
// irradiance divided by PI already cancels against the Lambertian albedo / PI.
vec3 indirectLight(vec3 p, vec3 n, float eps) {
    vec3 sum = vec3(0.0);
    vec3 L = normalize(SUN);
    vec3 ro = p + n * eps;
    // Blue noise: one value rotates the azimuths, a second read half a tile away (decorrelated
    // in a void-and-cluster map) jitters the elevation strata, which 1-2 rays need to cover the hemisphere.
    float rot, jit = 0.5;
    if (u_blue_on == 1) {
        ivec2 q = ivec2(gl_FragCoord.xy);
        rot = 2.0 * PI * texelFetch(u_blue, q & 63, 0).r;
        jit = texelFetch(u_blue, (q + ivec2(32, 32)) & 63, 0).r;
    } else {
        rot = 2.0 * PI * ign(gl_FragCoord.xy);
    }
    // Russian roulette on the bounce-hit shadow ray: 1 in K hits traces it and carries K times the
    // sun term, so the mean is unchanged and only grain grows. The per-pixel offset spreads the
    // tested rays over every elevation stratum; a fixed offset would bias the strata it skips.
    int k = u_bounce_shadow_stride;
    int off = int(ign(gl_FragCoord.xy + vec2(17.0, 31.0)) * float(k));
    for (int i = 0; i < u_nrays; i++) {
        float u = (float(i) + jit) / float(u_nrays);
        vec3 d = cosineDir(n, u, rot + 2.3999632 * float(i));
        float t;
        int j = closest_hit(ro, d, t);
        if (j < 0) { sum += toLinear(skyCol(d)) * u_sky_gain; continue; }
        vec3 hp = ro + d * t;
        vec3 hn = tri_normal(j);
        if (dot(hn, -d) < 0.0) hn = -hn;
        if ((i + off) % k != 0) continue;
        float ndl = max(dot(hn, L), 0.0);
        float he = 1e-3 + 1e-4 * length(hp - viewPos);
        float vis = ndl > 0.0 && !occluded(hp + hn * he, L) ? float(k) : 0.0;
        sum += toLinear(tri_albedo(j)) * u_sun * (ndl * vis / PI);
    }
    return sum / float(u_nrays);
}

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
    float ndl = max(dot(n, normalize(SUN)), 0.0);
    // Offset grows with distance so far flat faces stay free of shadow acne.
    float eps = 1e-3 + 1e-4 * dist;
    float vis = (ndl > 0.0 && u_trace_mode != 2 && LIT_MODE != 1 && occluded(v_wp + n * eps, normalize(SUN))) ? 0.0 : 1.0;
    vec3 direct = alb * u_sun * (ndl * vis / PI);
    vec3 bounce;
    // A vertical face sees mostly the bright horizon, not the zenith: flat ambient for bounce off.
    if (u_bounce == 0 || u_trace_mode != 0) bounce = toLinear(skyCol(normalize(vec3(0.0, 0.35, 0.4)))) * u_sky_gain;
    else if (LIT_MODE == 2) bounce = halfIndirect(dist);
    else bounce = indirectLight(v_wp, n, eps);
    if (LIT_MODE == 1) { fragColor = vec4(bounce, dist); return; }

    vec3 c = pow(aces((direct + alb * bounce) * u_exposure), vec3(1.0 / 2.2));
    float fog = 0.82 * (1.0 - exp(-dist * 0.0085));
    vec3 hz = skyCol(normalize(vec3(v_wp.x - viewPos.x, 0.0, v_wp.z - viewPos.z)));
    fragColor = vec4(mix(c, hz, fog), 1.0);
}
