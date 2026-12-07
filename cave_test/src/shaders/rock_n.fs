#version 300 es
// Startup bake, pass 2: normals and cavity from the baked height, so the frame shader does one fetch.
// Out: rg = normal xy * 0.5 + 0.5, b = albedo tone with cavity darkening folded in, a = height.
precision highp float;
uniform sampler2D texture0;  // pass 1
uniform vec2 u_texel_m;      // texel size, m
uniform float u_relief;      // m, height range of the rock
uniform float u_cavity;
out vec4 fragColor;

ivec2 sz;
float H(ivec2 q) {
    vec4 t = texelFetch(texture0, clamp(q, ivec2(0), sz - 1), 0);
    return t.r + t.g / 255.0;
}

void main() {
    sz = textureSize(texture0, 0);
    ivec2 q = ivec2(gl_FragCoord.xy);
    float h = H(q);
    // 2-texel central differences: smooths the 16-bit steps without blurring the joints away.
    float sx = (H(q + ivec2(2, 0)) - H(q - ivec2(2, 0))) * u_relief / (4.0 * u_texel_m.x);
    float sy = (H(q + ivec2(0, 2)) - H(q - ivec2(0, 2))) * u_relief / (4.0 * u_texel_m.y);
    vec3 n = normalize(vec3(-sx, -sy, 1.0));
    // Cavity: how far below its neighbourhood this point sits (8 taps on a ~4 cm ring).
    float avg = 0.0;
    for (int i = 0; i < 8; i++) {
        float a = float(i) * 0.78539816;
        avg += H(q + ivec2(round(vec2(cos(a), sin(a)) * 8.0)));
    }
    avg *= 0.125;
    float occ = clamp(1.0 - (avg - h) * 3.5 * u_cavity, 0.35, 1.0);
    float tone = texelFetch(texture0, q, 0).b * occ;
    fragColor = vec4(n.xy * 0.5 + 0.5, tone, h);
}
