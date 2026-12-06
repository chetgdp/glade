#version 300 es
// Firelight on a surface, with the soft shadow of the letter plane.
// The fire is an area light: an ellipse of N sample points facing the wall. For each sample,
// the ray from this fragment to the sample crosses the plane z = u_occ_z; the mask there says
// whether that ray is blocked. Visibility is the unblocked fraction. A point is fully lit,
// in penumbra, or in umbra by how much of the flame it can see, so the edge softens with distance.
precision highp float;
in vec3 wpos;
in vec3 wnrm;
in vec2 uv;
uniform sampler2D texture0;  // occluder mask, alpha = solid, v = 0 at the top of the plane
uniform vec3 u_albedo;       // linear rgb
uniform vec3 u_light;        // flame light centroid, m
uniform vec2 u_flame_half;   // area light half extents (x, y), m
uniform vec3 u_light_col;    // linear rgb times intensity
uniform vec4 u_occ;          // occluder plane rect: x0, y0, w, h (m)
uniform float u_occ_z;       // occluder plane z, m
uniform float u_self;        // 1 when drawing the occluder plane itself
uniform vec3 u_ambient;
uniform float u_exposure;
uniform float u_rock;        // bump strength of the procedural rock
out vec4 fragColor;

const int N = 24;

float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), u.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), u.x), u.y);
}
float rock(vec2 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) { s += a * vnoise(p); p = p * 2.07 + vec2(3.1, 7.7); a *= 0.5; }
    return s;
}
// Interleaved gradient noise: a per-pixel rotation of the sample pattern turns banding into fine grain.
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

float visibility(vec3 p) {
    if (u_self > 0.5 || p.z >= u_occ_z) return 1.0;    // the plane can only shadow what is behind it
    float rot = ign(gl_FragCoord.xy) * 6.2831853;
    float blocked = 0.0;
    for (int i = 0; i < N; i++) {
        float r = sqrt((float(i) + 0.5) / float(N));      // Vogel disk: even area coverage
        float th = float(i) * 2.3999632 + rot;
        vec3 lp = u_light + vec3(cos(th) * r * u_flame_half.x, sin(th) * r * u_flame_half.y, 0.0);
        float t = (u_occ_z - p.z) / (lp.z - p.z);
        vec2 q = p.xy + t * (lp.xy - p.xy);
        vec2 m = (q - u_occ.xy) / u_occ.zw;
        if (m.x >= 0.0 && m.x <= 1.0 && m.y >= 0.0 && m.y <= 1.0)
            blocked += textureLod(texture0, vec2(m.x, 1.0 - m.y), 0.0).a;
    }
    return 1.0 - blocked / float(N);
}

void main() {
    if (u_self > 0.5 && texture(texture0, uv).a < 0.5) discard;
    vec3 n = normalize(wnrm);
    vec3 albedo = u_albedo;
    if (u_rock > 0.0) {
        // planar coordinates on the surface: xy on the wall, xz on the floor
        vec2 c = abs(n.y) > 0.5 ? wpos.xz : wpos.xy;
        float e = 0.01;
        float h = rock(c * 2.2);
        float hx = rock((c + vec2(e, 0.0)) * 2.2), hy = rock((c + vec2(0.0, e)) * 2.2);
        vec2 grad = vec2(hx - h, hy - h) / e;
        vec3 t1 = abs(n.y) > 0.5 ? vec3(1, 0, 0) : vec3(1, 0, 0);
        vec3 t2 = abs(n.y) > 0.5 ? vec3(0, 0, 1) : vec3(0, 1, 0);
        n = normalize(n - u_rock * (grad.x * t1 + grad.y * t2));
        albedo *= 0.7 + 0.6 * rock(c * 0.7 + 11.0);
    }
    vec3 L = u_light - wpos;
    float d2 = dot(L, L);
    float ndl = max(dot(n, L * inversesqrt(d2)), 0.0);
    vec3 lit = u_light_col * (ndl * visibility(wpos) / (d2 + 0.3));   // the bias keeps the floor next to the fire from blowing out
    vec3 col = albedo * (u_ambient + lit);
    col = 1.0 - exp(-col * u_exposure);                  // tone map
    col = pow(col, vec3(1.0 / 2.2));                      // to display
    col += (ign(gl_FragCoord.xy + 17.0) - 0.5) / 255.0;   // dither the dark gradients
    fragColor = vec4(col, 1.0);
}
