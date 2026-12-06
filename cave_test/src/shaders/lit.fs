#version 300 es
// Firelight on cave rock, with the soft shadow of the carried letters.
// The fire is an area light: an ellipse of N sample points. For each sample, the ray from this
// fragment to the sample crosses the plane z = u_occ_z; the mask there says whether that ray is
// blocked. Visibility is the unblocked fraction, so edges soften with distance from the letters.
precision highp float;
in vec3 wpos;
in vec3 wnrm;
uniform sampler2D texture0;  // letter mask, r = solid, v = 1 at the top of the window
uniform vec3 u_rock_lo;      // linear rgb, darkest rock tone (the floor uses u_floor_albedo)
uniform vec3 u_rock_hi;
uniform vec3 u_floor_albedo;
uniform vec4 u_rock_p;       // x scale 1/m, y bump, z cavity, w strata; w < 0 draws the floor (-w is its bump)
uniform vec3 u_light;        // flame light centroid, m
uniform vec2 u_flame_half;   // area light half extents (x, y), m
uniform vec3 u_light_col;    // linear rgb times intensity
uniform vec4 u_occ;          // letter window on the plane: x0, y0, w, h (m)
uniform float u_occ_z;       // plane z, m
uniform vec3 u_ambient;
uniform float u_exposure;
out vec4 fragColor;

const int N = 12;

float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), u.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), u.x), u.y);
}
float fbm(vec2 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 5; i++) { s += a * vnoise(p); p = p * 2.03 + vec2(3.1, 7.7); a *= 0.5; }
    return s;
}
// Interleaved gradient noise: a per-pixel rotation of the sample pattern turns banding into fine grain.
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

// Rock height at wall coordinates c (m): broken blocks (a ridged fbm), bedding bands, fine grain.
float rock_h(vec2 c) {
    vec2 p = c * u_rock_p.x;
    float w = fbm(p * 0.5 + 9.0);
    float blocks = 1.0 - abs(2.0 * fbm(p + w * 1.3) - 1.0);          // ridges: cracks between blocks
    float bands = 0.5 + 0.5 * sin((c.y * 2.1 + w * 3.0) * 6.2831853 * 0.8);
    float grain = fbm(p * 7.0);
    return 0.62 * blocks + u_rock_p.w * 0.25 * bands + 0.22 * grain;
}

float visibility(vec3 p) {
    if (p.z >= u_occ_z) return 1.0;                    // the plane can only shadow what is behind it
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
            blocked += textureLod(texture0, m, 0.0).r;
    }
    return 1.0 - blocked / float(N);
}

void main() {
    vec3 n = normalize(wnrm);
    vec3 albedo;
    if (u_rock_p.w < 0.0) {                              // floor: planar xz, a plain bump
        vec2 c = wpos.xz;
        float e = 0.01, h = fbm(c * 3.0);
        vec2 g = vec2(fbm((c + vec2(e, 0.0)) * 3.0) - h, fbm((c + vec2(0.0, e)) * 3.0) - h) / e;
        n = normalize(n - (-u_rock_p.w) * vec3(g.x, 0.0, g.y));
        albedo = u_floor_albedo * (0.7 + 0.6 * fbm(c * 0.9 + 11.0));
    } else {                                             // wall: planar xy
        vec2 c = wpos.xy;
        float e = 0.012;
        float h = rock_h(c);
        vec2 g = vec2(rock_h(c + vec2(e, 0.0)) - h, rock_h(c + vec2(0.0, e)) - h) / e;
        n = normalize(n - u_rock_p.y * vec3(g, 0.0));
        float tone = clamp(h * 0.9 + 0.2 * (fbm(c * 0.6 + 4.0) - 0.5), 0.0, 1.0);
        albedo = mix(u_rock_lo, u_rock_hi, tone) * mix(1.0, smoothstep(0.15, 0.7, h), u_rock_p.z);
    }
    vec3 L = u_light - wpos;
    float d2 = dot(L, L);
    float ndl = max(dot(n, L * inversesqrt(d2)), 0.0);
    vec3 lit = u_light_col * (ndl * visibility(wpos) / (d2 + 0.3));
    vec3 col = albedo * (u_ambient + lit);
    col = 1.0 - exp(-col * u_exposure);                  // tone map
    col = pow(col, vec3(1.0 / 2.2));                      // to display
    col += (ign(gl_FragCoord.xy + 17.0) - 0.5) / 255.0;   // dither the dark gradients
    fragColor = vec4(col, 1.0);
}
