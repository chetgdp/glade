#version 300 es
// The visible flame: a billboard, additive. Shape from rising noise, colour from a heat ramp.
// u_level is the same flicker value that drives the light, so the flame and its light agree.
precision highp float;
in vec2 fragTexCoord;          // x 0..1, y 0 at the base .. 1 at the top
uniform float u_time;
uniform float u_level;
out vec4 fragColor;

float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), u.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), u.x), u.y);
}
float fbm(vec2 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) { s += a * vnoise(p); p = p * 2.03 + vec2(1.7, 9.2); a *= 0.5; }
    return s;
}

void main() {
    float x = fragTexCoord.x * 2.0 - 1.0;
    float y = fragTexCoord.y;
    float t = u_time;
    float n1 = fbm(vec2(x * 2.2, y * 2.8 - t * 2.4));
    float n2 = fbm(vec2(x * 4.5 + 3.0, y * 5.0 - t * 3.7));
    float xw = x + (n1 - 0.5) * 0.7 * y + (n2 - 0.5) * 0.18;        // tongues lick sideways more as they rise
    float width = 0.40 * pow(1.0 - y, 0.8) * (0.8 + 0.25 * u_level) + 0.02;
    float top = 0.60 + 0.30 * u_level;
    float body = 1.0 - smoothstep(0.0, width, abs(xw));
    float vert = 1.0 - smoothstep(top * 0.45, top, y + (n2 - 0.5) * 0.35);
    float heat = body * vert * smoothstep(0.0, 0.08, y);
    heat = clamp(heat * (0.75 + 0.7 * n1), 0.0, 1.2);
    vec3 col = vec3(0.9, 0.16, 0.02) * smoothstep(0.02, 0.35, heat)
             + vec3(0.8, 0.45, 0.10) * smoothstep(0.30, 0.75, heat)
             + vec3(0.5, 0.45, 0.30) * smoothstep(0.70, 1.10, heat);
    float r = length(vec2(x * 0.8, (y - 0.15) * 1.5));
    vec3 glow = vec3(1.0, 0.32, 0.06) * exp(-r * r * 5.0) * 0.22 * (0.7 + 0.6 * u_level);
    fragColor = vec4(col + glow, 1.0);
}
