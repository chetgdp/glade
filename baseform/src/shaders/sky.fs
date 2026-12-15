in vec3 v_lp;
out vec4 fragColor;
float h21(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
// The splash's stars, hashed per direction cell instead of per 5 px screen cell so they stay put as
// the view turns. Cells are on an equal-angle cube: atan of the face coordinates keeps them near
// square in angle. A star's size is measured in this frame's pixels, as the splash's is.
vec3 stars(vec3 d) {
    if (u_stars <= 0.0) return vec3(0.0);
    vec3 a = abs(d);
    vec2 uv;
    float face;
    if (a.x >= a.y && a.x >= a.z) { uv = d.zy / a.x; face = d.x > 0.0 ? 0.0 : 1.0; }
    else if (a.y >= a.z) { uv = d.xz / a.y; face = d.y > 0.0 ? 2.0 : 3.0; }
    else { uv = d.xy / a.z; face = d.z > 0.0 ? 4.0 : 5.0; }
    uv = atan(uv);
    vec2 q = floor(uv / u_star_shape.x);
    vec2 cl = q + vec2(face * 137.0, 0.0);
    vec2 sp = (q + 0.2 + 0.6 * vec2(h21(cl + 7.0), h21(cl + 3.0))) * u_star_shape.x;
    float px = max(length(dFdx(d)), length(dFdy(d)));
    float hs = h21(cl), ha = h21(cl + 17.3), hb = h21(cl + 29.1), hc = h21(cl + 41.7);
    float tw = step(u_star.w, hb) * (0.2 + 0.45 * hc) *
               (0.5 + 0.5 * sin(u_time * (u_star.y + (u_star.z - u_star.y) * ha) + hb * 43.0));
    float st = step(u_star.x, hs) * smoothstep(u_star_shape.y, u_star_shape.z, length(uv - sp) / max(px, 1e-6)) *
               (0.35 + 0.75 * hc * hc) * (1.0 - tw);
    return u_star_col.rgb * st * u_stars * smoothstep(u_star_col.w, u_star_shape.w, clamp(d.y, 0.0, 1.0));
}
void main() {
    vec3 d = normalize(v_lp);
    fragColor = vec4(skyColAdd(d, stars(d), 1.0, 1.0), 1.0);
}
