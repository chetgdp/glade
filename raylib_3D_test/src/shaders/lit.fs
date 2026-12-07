// Ground, buildings and pads. One shadow ray to the low sun plus two cosine-weighted
// bounce rays, all traced per pixel against the boxes from scene.h. No history: the
// per-pixel interleaved gradient noise only rotates the bounce pattern.
in vec3 v_wp;
in vec4 v_col;
out vec4 fragColor;

#define MAX_BOXES 16
uniform vec3 u_bmin[MAX_BOXES];
uniform vec3 u_bmax[MAX_BOXES];
uniform vec3 u_balb[MAX_BOXES];
uniform int u_nb;
uniform vec3 u_sun;          // linear radiance
uniform float u_sky_gain;    // sky radiance reaching a surface; also the bounce-off ambient
uniform float u_exposure;
uniform int u_bounce;
uniform int u_nrays;
uniform int u_ground;        // 1 draws the grass plane, 0 the vertex-coloured geometry
uniform int u_mode;          // 0 bounce inline, 1 write bounce + distance to the half target, 2 read it back
uniform sampler2D u_half;    // the half-resolution bounce target, for mode 2
uniform vec2 u_full;         // full framebuffer size in pixels

// Slab test. Returns the entry distance, 0 for a ray starting inside the box, -1 for a miss.
float slab(vec3 ro, vec3 rd, vec3 lo, vec3 hi) {
    vec3 inv = 1.0 / (rd + vec3(1e-6));
    vec3 t0 = (lo - ro) * inv;
    vec3 t1 = (hi - ro) * inv;
    vec3 tn = min(t0, t1), tf = max(t0, t1);
    float a = max(max(tn.x, tn.y), tn.z);
    float b = min(min(tf.x, tf.y), tf.z);
    if (b < max(a, 0.0)) return -1.0;
    return max(a, 0.0);
}

bool sunBlocked(vec3 p) {
    vec3 L = normalize(SUN);
    for (int i = 0; i < u_nb; i++) {
        if (slab(p, L, u_bmin[i], u_bmax[i]) > 0.01) return true;
    }
    return false;
}

// Nearest box along rd; -1 if none.
int traceBoxes(vec3 ro, vec3 rd, out float tOut) {
    int idx = -1;
    float best = 1e30;
    for (int i = 0; i < u_nb; i++) {
        float t = slab(ro, rd, u_bmin[i], u_bmax[i]);
        if (t > 0.002 && t < best) { best = t; idx = i; }
    }
    tOut = best;
    return idx;
}

// Nearest of the boxes and the y = 0 ground plane. MAX_BOXES marks the ground.
int traceScene(vec3 ro, vec3 rd, out float tOut) {
    int idx = traceBoxes(ro, rd, tOut);
    if (rd.y < -1e-4) {
        float tg = -ro.y / rd.y;
        if (tg > 0.002 && tg < tOut) { tOut = tg; idx = MAX_BOXES; }
    }
    if (idx < 0) tOut = 1e30;
    return idx;
}

vec3 boxNormal(vec3 p, vec3 lo, vec3 hi) {
    vec3 d = min(p - lo, hi - p);
    if (d.x < d.y && d.x < d.z) return vec3(p.x < (lo.x + hi.x) * 0.5 ? -1.0 : 1.0, 0.0, 0.0);
    if (d.y < d.z) return vec3(0.0, p.y < (lo.y + hi.y) * 0.5 ? -1.0 : 1.0, 0.0);
    return vec3(0.0, 0.0, p.z < (lo.z + hi.z) * 0.5 ? -1.0 : 1.0);
}

// Procedural grass albedo, in sRGB like the original ground shader.
vec3 groundAlb(vec2 p, float dist) {
    float lod = 1.0 - smoothstep(6.0, 70.0, dist);
    float broad = vnoise(p * 0.035) * 0.6 + vnoise(p * 0.11 + 7.0) * 0.4;
    float mid = vnoise(p * 0.7);
    float blade = vnoise(vec2(p.x * 9.0, p.y * 2.2)) * 0.6 + vnoise(vec2(p.x * 23.0, p.y * 5.0)) * 0.4;
    vec3 straw = vec3(0.78, 0.66, 0.34), gold = vec3(0.66, 0.52, 0.22);
    vec3 green = vec3(0.40, 0.50, 0.20), dark = vec3(0.30, 0.34, 0.14);
    vec3 c = mix(green, straw, smoothstep(0.25, 0.75, broad));
    c = mix(c, gold, smoothstep(0.55, 0.9, vnoise(p * 0.3 + 3.0)) * 0.5);
    c = mix(c, c * 0.78 + dark * 0.22, (mid - 0.5) * 0.9 * lod);
    c *= 1.0 + (blade - 0.5) * 0.55 * lod;
    return c;
}

// Cosine-weighted direction around n; u picks the elevation, phi the azimuth.
vec3 cosineDir(vec3 n, float u, float phi) {
    float r = sqrt(u);
    vec3 t = normalize(abs(n.y) < 0.9 ? cross(vec3(0.0, 1.0, 0.0), n) : cross(vec3(1.0, 0.0, 0.0), n));
    vec3 b = cross(n, t);
    return normalize(t * (r * cos(phi)) + b * (r * sin(phi)) + n * sqrt(max(0.0, 1.0 - u)));
}

// Mean radiance arriving from one hemisphere. A cosine-weighted estimator of the
// irradiance divided by PI already cancels against the Lambertian albedo / PI.
vec3 indirectLight(vec3 p, vec3 n) {
    vec3 sum = vec3(0.0);
    // One rotation per pixel. Elevation strata plus golden-angle azimuths spread any ray
    // count evenly over the hemisphere, so a wall always sees both the sky and the ground.
    float rot = 2.0 * PI * ign(gl_FragCoord.xy);
    for (int i = 0; i < u_nrays; i++) {
        float u = (float(i) + 0.5) / float(u_nrays);
        vec3 d = cosineDir(n, u, rot + 2.3999632 * float(i));
        float t;
        int idx = traceScene(p + n * 0.01, d, t);
        if (idx < 0) { sum += toLinear(skyCol(d)) * u_sky_gain; continue; }
        vec3 hp = p + n * 0.01 + d * t;
        vec3 hn, alb;
        if (idx == MAX_BOXES) {
            hn = vec3(0.0, 1.0, 0.0);
            alb = groundAlb(hp.xz, length(hp - viewPos));
        } else {
            hn = boxNormal(hp, u_bmin[idx], u_bmax[idx]);
            alb = u_balb[idx];
        }
        float ndl = max(dot(hn, normalize(SUN)), 0.0);
        float vis = ndl > 0.0 && !sunBlocked(hp + hn * 0.01) ? 1.0 : 0.0;
        sum += toLinear(alb) * u_sun * (ndl * vis / PI);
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
    float dist = length(v_wp - viewPos);
    vec3 n, alb;
    if (u_ground == 1) {
        n = vec3(0.0, 1.0, 0.0);
        alb = groundAlb(v_wp.xz, dist);
    } else {
        // Face normals straight from the world position; the box geometry has no normals.
        n = normalize(cross(dFdx(v_wp), dFdy(v_wp)));
        if (dot(n, viewPos - v_wp) < 0.0) n = -n;
        alb = v_col.rgb;
    }
    alb = toLinear(alb);

    float ndl = max(dot(n, normalize(SUN)), 0.0);
    float vis = ndl > 0.0 && !sunBlocked(v_wp + n * 0.01) ? 1.0 : 0.0;
    vec3 direct = alb * u_sun * (ndl * vis / PI);
    // A vertical face sees mostly the bright horizon, not the zenith: flat ambient for bounce off.
    vec3 ambient = toLinear(skyCol(normalize(vec3(0.0, 0.35, 0.4)))) * u_sky_gain;
    vec3 bounce;
    if (u_bounce == 0) bounce = ambient;
    else if (u_mode == 2) bounce = halfIndirect(dist);
    else bounce = indirectLight(v_wp, n);
    if (u_mode == 1) { fragColor = vec4(bounce, dist); return; }
    vec3 indirect = alb * bounce;

    vec3 c = pow(aces((direct + indirect) * u_exposure), vec3(1.0 / 2.2));
    float fog = 0.82 * (1.0 - exp(-dist * 0.0085));
    vec3 hz = skyCol(normalize(vec3(v_wp.x - viewPos.x, 0.0, v_wp.z - viewPos.z)));
    fragColor = vec4(mix(c, hz, fog), 1.0);
}
