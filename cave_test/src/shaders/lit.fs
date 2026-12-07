#version 300 es
// Firelight on cave rock, with the soft shadow of the carried letters.
// The fire is an area light: an ellipse of N sample points. For each sample, the ray from this
// fragment to the sample crosses the plane z = u_occ_z; the mask there says whether that ray is
// blocked. Visibility is the unblocked fraction, so edges soften with distance from the letters.
precision highp float;
in vec3 wpos;
in vec3 wnrm;
uniform sampler2D texture0;  // letter mask, r = solid, v = 1 at the top of the window
uniform sampler2D texture1;  // baked rock (rock_n.fs): rg normal, b tone, a height
uniform vec4 u_rock_rect;    // wall area the rock is baked over: x0, y0, w, h (m)
uniform float u_relief;      // m, the rock's height range: the shadow lands on the relief, not the plane
uniform vec3 u_eye;
uniform vec2 u_res;          // framebuffer px, for the vignette
uniform vec3 u_rock_lo;      // linear rgb, darkest rock tone (the floor uses u_floor_albedo)
uniform vec3 u_rock_hi;
uniform vec3 u_floor_albedo;
uniform vec4 u_rock_p;       // w < 0 draws the floor (-w is its bump); w >= 0 the wall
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
    vec3 p = wpos;
    float wet = 0.0;
    if (u_rock_p.w < 0.0) {                              // floor: planar xz, a plain bump
        vec2 c = wpos.xz;
        float e = 0.01, h = fbm(c * 3.0);
        vec2 g = vec2(fbm((c + vec2(e, 0.0)) * 3.0) - h, fbm((c + vec2(0.0, e)) * 3.0) - h) / e;
        n = normalize(n - (-u_rock_p.w) * vec3(g.x, 0.0, g.y));
        albedo = u_floor_albedo * (0.7 + 0.6 * fbm(c * 0.9 + 11.0));
    } else {                                             // wall: one fetch of the startup bake
        vec4 r = texture(texture1, (wpos.xy - u_rock_rect.xy) / u_rock_rect.zw);
        vec2 nxy = r.xy * 2.0 - 1.0;
        n = vec3(nxy, sqrt(max(1.0 - dot(nxy, nxy), 0.0)));
        // Albedo curve: dark tones stay warm brown, pale ones go to limestone, so the relief is not one flat orange.
        albedo = mix(u_rock_lo, u_rock_hi, r.b * r.b * (3.0 - 2.0 * r.b));
        // Half the relief for the shadow ray: the letters bend over ledges and bulges, but a fissure
        // does not tear a stroke apart.
        p.z += (r.a - 0.5) * 0.5 * u_relief;
        wet = smoothstep(0.55, 0.8, r.b);                // pale polished faces catch a little sheen
    }
    vec3 L = u_light - p;
    float d2 = dot(L, L);
    vec3 l = L * inversesqrt(d2);
    float ndl = dot(n, l);
    // Soft terminator: rock is rough, its faces turned from the flame still catch a sliver of light.
    float diff = max(ndl * 0.85 + 0.15, 0.0) / 1.15;
    vec3 v = normalize(u_eye - p);
    float spec = pow(max(dot(n, normalize(l + v)), 0.0), 24.0) * 0.08 * wet;
    float vis = visibility(p);
    vec3 lit = u_light_col * ((diff + spec) * vis / (d2 + 0.3));
    // Bounce: firelight off the floor and the cave behind, from below and behind; unshadowed by the
    // letters (a broad source), kept small so the shadow keeps its contrast.
    // Its direction (from below, toward the viewer) keeps the rock's form visible inside the letter shadows.
    vec3 bounce = u_light_col * (0.0015 * max(0.35 - 0.55 * n.y + 0.3 * n.x, 0.05));
    vec3 col = albedo * (u_ambient + lit + bounce);
    col = 1.0 - exp(-col * u_exposure);                  // tone map
    // Vignette in the shader, before the dither: an 8-bit overlay texture bands in the dark corners.
    vec2 sc = (gl_FragCoord.xy / u_res - 0.5) * vec2(1.0, 1.15);
    col *= 1.0 - smoothstep(0.25, 0.75, length(sc)) * 0.85;
    col = pow(col, vec3(1.0 / 2.2));                      // to display
    col += (ign(gl_FragCoord.xy + 17.0) - 0.5) / 255.0;   // dither the dark gradients
    fragColor = vec4(col, 1.0);
}
