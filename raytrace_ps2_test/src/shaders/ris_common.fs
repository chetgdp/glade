// Work list item 9: shared pieces of the reservoir passes. Concatenated after common.fs and
// trace.fs (the candidate stage traces its visibility rays with the same walk as the shading).
//
// The estimator, once: candidate lights are drawn from a proposal p, each candidate's visibility
// is traced, and the reservoir keeps one light with a weight sum over every candidate. The screen
// pass then shades that one light and multiplies by W, which estimates the sum over all of them.
// The target that decides the draw and the weight is luminance * cos / d^2, the same radiance the
// shading uses without its PI and without the visibility: the visibility has to enter the *weight*
// (one ray a candidate) or the estimate would be all-or-nothing, one light's shadow gating a whole
// pixel. Sampling proportional to the target makes every candidate of a cell carry nearly the same
// weight, so the noise that is left is how many of them are visible, not which light was drawn.
uniform highp sampler2D u_aux;         // bounce-target geometry: normal rgb, view distance a
uniform highp sampler2D u_light_data;  // two texels per light: (position, 0) (radiance * area, 0)
uniform int u_light_count;             // lights recorded for this scene, 0 renders no light
uniform mat4 u_inv_vp;                 // this frame's jittered view-projection, inverted
uniform vec3 u_eye;
uniform int u_frame;                   // per-frame seed; advances only while temporal reuse is on
// Work list item 3's town cells, widened to LIGHT_PROP_K lights a cell: the reservoir's proposal
// set. A light further down a cell's list than the shading grid's four still has a way in, which is
// what this item is for; a light outside every cell's list is outside the estimator's support.
uniform highp sampler2D u_light_prop;
uniform vec2 u_light_origin;
uniform float u_light_cell;
uniform ivec2 u_light_dim;

vec4 risLightPos(int i) { return texelFetch(u_light_data, ivec2((2 * i) & 4095, (2 * i) >> 12), 0); }
vec4 risLightRad(int i) { return texelFetch(u_light_data, ivec2((2 * i + 1) & 4095, (2 * i + 1) >> 12), 0); }

float risLuma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// Small avalanche hash: independent per (texel, salt, frame), and deterministic while the temporal
// mode keeps the frame at 0, so every mode but the temporal one captures the same image twice.
float risRand(ivec2 p, int salt) {
    highp uint h = uint(p.x) * 1973u + uint(p.y) * 9277u + uint(salt) * 26699u + uint(u_frame) * 104729u;
    h ^= h >> 16u;
    h *= 0x7feb352du;
    h ^= h >> 15u;
    h *= 0x846ca68bu;
    h ^= h >> 16u;
    return float(h >> 8u) * (1.0 / 16777216.0);
}

// The target: luminance * cos / d^2, floored at the same quarter square metre the grid's shading
// uses so a light on the surface cannot dominate the whole reservoir. Zero for a light behind the
// surface, which can neither be drawn nor win.
float risPhat(int i, vec3 p, vec3 n) {
    vec3 d = risLightPos(i).xyz - p;
    float d2 = max(dot(d, d), 0.25);
    float ndl = dot(n, d * inversesqrt(d2));
    if (ndl <= 0.0) return 0.0;
    return risLuma(risLightRad(i).rgb) * ndl / d2;
}

// A bounce texel's world position: u_aux stores the view distance, so walk this pixel's ray that
// far. Same reconstruction SVGF's reprojection uses, and the same one the camera jitter moves.
vec3 risTexelWorld(vec2 frag, ivec2 sz, float dist) {
    vec2 ndc = 2.0 * frag / vec2(sz) - 1.0;
    vec4 nv = u_inv_vp * vec4(ndc, -1.0, 1.0);
    vec4 fv = u_inv_vp * vec4(ndc, 1.0, 1.0);
    vec3 dir = normalize(fv.xyz / fv.w - nv.xyz / nv.w);
    return u_eye + dir * dist;
}
