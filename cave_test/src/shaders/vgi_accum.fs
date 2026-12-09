// Per-vertex GI tracer (work list item 1): one cosine-weighted bounce ray from one welded mesh
// vertex per pass, added into the vertex light texture. The scene is static, so the sweep runs
// once; draw.c hands out a bounded slice of slots per frame until every slot holds every pass.
//
// One texel is one welded vertex. draw.c maps every mesh corner to a slot, so the two triangles of
// a quad share their diagonal values and the interpolated light has no seam along it.
uniform highp sampler2D u_vgi_raw;  // slot -> one mesh corner that owns the slot
uniform int u_vgi_pass;             // pass index, also this pass's elevation stratum
uniform int u_vgi_samples;          // passes in total, one stratum each
uniform int u_vgi_row0;             // first slot row this frame traces
uniform int u_vgi_rows;             // rows traced this frame
uniform int u_vgi_count;            // welded slot count; beyond it the texels are padding
out vec4 fragColor;

// Same avalanche as pathRand in lit.fs: a per (slot, pass) sample set, independent between passes
// and identical for every corner welded into the slot.
float vgiRand(uint slot, int pass) {
    highp uint h = slot * 1973u + uint(pass) * 26699u + uint(pass) * uint(pass) * 7u + 0x9e3779b9u;
    h ^= h >> 16u;
    h *= 0x7feb352du;
    h ^= h >> 15u;
    h *= 0x846ca68bu;
    h ^= h >> 16u;
    return float(h >> 8u) * (1.0 / 16777216.0);
}

void main() {
    ivec2 q = ivec2(gl_FragCoord.xy);
    if (q.y < u_vgi_row0 || q.y >= u_vgi_row0 + u_vgi_rows) discard;
    int slot = q.y * 4096 + q.x;   // DATA_TEX_W
    if (slot >= u_vgi_count) discard;

    int raw = int(texelFetch(u_vgi_raw, q, 0).r + 0.5);
    int t = raw / 3, corner = raw - 3 * t;
    vec3 v0 = fetch(u_tris, 3 * t).xyz;
    vec3 e1 = fetch(u_tris, 3 * t + 1).xyz, e2 = fetch(u_tris, 3 * t + 2).xyz;
    vec3 p = v0 + (corner == 1 ? e1 : (corner == 2 ? e2 : vec3(0.0)));
    // The generator emits faces counter-clockwise seen from outside, so the winding normal is the
    // one the raster pass shades from and the hemisphere to trace.
    vec3 n = normalize(cross(e1, e2));

    // Stratified over the passes: one elevation stratum each, azimuth from the slot's own rank.
    float r = vgiRand(uint(slot), u_vgi_pass);
    float u = (float(u_vgi_pass) + r) / float(u_vgi_samples);
    float phi = 2.0 * PI * vgiRand(uint(slot) * 7u + 3u, u_vgi_pass + 101);
    vec3 d = cosineDir(n, u, phi);

    // No camera in the ray origin: the vertex light is view independent, so it is traced once and
    // keeps its value while the player walks.
    float eps = 2e-3 + 1e-4 * length(p);
    vec3 ro = p + n * eps;
    float th;
    // No ray cap (work list item 7): this sweep is baked once per scene and costs nothing per
    // frame, so a cap here could only change the baked light, never the frame time.
    int j = closest_hit(ro, d, th, 0.0);
    vec3 rad;
    if (j < 0) {
        rad = toLinear(skyCol(d)) * u_sky_gain;
    } else {
        vec3 hp = ro + d * th;
        vec3 hn = tri_normal(j);
        if (dot(hn, -d) < 0.0) hn = -hn;
        // The fire at rest (u_fire is its base centroid here, draw.c): the bake is flicker-free and
        // lit.fs multiplies it by this frame's flicker. The letters move, so they are not in it.
        vec3 dl = u_fire - hp;
        float d2 = max(dot(dl, dl), 0.04);
        vec3 ld = dl * inversesqrt(d2);
        float ndl = max(dot(hn, ld), 0.0);
        float he = 2e-3 + 1e-4 * length(hp - p);
        float vis = ndl > 0.0 && !occluded(hp + hn * he, ld, sqrt(d2) - 1e-3) ? 1.0 : 0.0;
        rad = toLinear(tri_albedo(j)) * u_sun * (ndl * vis / (PI * d2));
    }
    // Additive blend: rgb sums the radiance, a counts the samples.
    fragColor = vec4(rad, 1.0);
}
