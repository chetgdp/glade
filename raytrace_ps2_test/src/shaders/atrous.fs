#version 300 es
// One pass of an edge-avoiding a-trous wavelet filter over the half-resolution bounce (the
// spatial part of SVGF). Each pass samples a 5x5 B3-spline kernel at a wider step and rejects
// taps whose normal or view depth differs from the centre, so light stays on its own surface
// and silhouettes stay sharp. With u_use_var on (SVGF mode) the luminance stop is scaled by the
// temporal variance, so a converged region can be smoothed hard while a noisy one is left alone.
// Compiled twice: without ATROUS_FACE it is the plain filter, byte for byte the program every
// other mode had before the face stop existed; with it, a tap on a different flat face is
// rejected outright, so the bounce never bleeds onto a coplanar neighbour.
precision highp float;
uniform sampler2D texture0;  // rgb bounce irradiance, a = view distance
uniform sampler2D u_aux;     // rgb shading normal, a = view distance (0 = no geometry)
uniform sampler2D u_var;     // svgf moments: b = accumulated luminance variance
#ifdef ATROUS_FACE
uniform sampler2D u_face;    // r = flat face id of the visible fragment (work list item 2)
#endif
uniform int u_step;          // tap spacing in half-resolution texels
uniform float u_sigma_n;     // normal edge stop: exponent on dot(centre, tap)
uniform float u_sigma_z;     // depth edge stop, in units of the depth gradient across one step
uniform float u_sigma_l;     // luminance edge stop; 0 disables the weight
uniform int u_use_var;       // 1 = luminance stop uses the temporal variance instead of u_sigma_l
uniform float u_sigma_v;     // variance-scaled luminance edge stop, in standard deviations
out vec4 fragColor;

// B3-spline weights for taps -2..2, separable.
float spline(int i) {
    int a = i < 0 ? -i : i;
    return a == 0 ? 0.375 : (a == 1 ? 0.25 : 0.0625);
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 hi = textureSize(texture0, 0) - 1;
    vec4 c = texelFetch(texture0, p, 0);
    vec4 a0 = texelFetch(u_aux, p, 0);
    if (c.a <= 0.0 || a0.a <= 0.0) { fragColor = c; return; }

    // Depth change the centre surface makes across one step, so a flat slope seen at a grazing
    // angle is not mistaken for an edge while a true silhouette still is.
    float gx = abs(texelFetch(u_aux, min(p + ivec2(u_step, 0), hi), 0).a - a0.a);
    float gy = abs(texelFetch(u_aux, min(p + ivec2(0, u_step), hi), 0).a - a0.a);
    float grad = max(max(gx, gy), 0.002 * a0.a);
    float lum0 = dot(c.rgb, vec3(0.2126, 0.7152, 0.0722));
    float var0 = 0.0;
    if (u_use_var != 0) var0 = max(texelFetch(u_var, p, 0).b, 0.0);
#ifdef ATROUS_FACE
    // The face id is a hard stop, not a weight: a tap on another flat polygon contributes
    // nothing at any distance, while the two triangles of one quad share the id so the
    // diagonal stays interior.
    float f0 = texelFetch(u_face, p, 0).r;
#endif

    vec3 sum = c.rgb;
    float wsum = 1.0;
    for (int j = -2; j <= 2; j++) {
        for (int i = -2; i <= 2; i++) {
            if (i == 0 && j == 0) continue;
            ivec2 q = clamp(p + ivec2(i, j) * u_step, ivec2(0), hi);
            vec4 t = texelFetch(texture0, q, 0);
            vec4 an = texelFetch(u_aux, q, 0);
            if (t.a <= 0.0 || an.a <= 0.0) continue;
#ifdef ATROUS_FACE
            if (texelFetch(u_face, q, 0).r != f0) continue;
#endif
            float wn = pow(max(dot(an.rgb, a0.rgb), 0.0), u_sigma_n);
            float wz = exp(-abs(an.a - a0.a) / (u_sigma_z * grad));
            float wl = 1.0;
            if (u_use_var != 0) {
                float lum = dot(t.rgb, vec3(0.2126, 0.7152, 0.0722));
                wl = exp(-abs(lum - lum0) / (u_sigma_v * sqrt(var0) + 0.001));
            } else if (u_sigma_l > 0.0) {
                float lum = dot(t.rgb, vec3(0.2126, 0.7152, 0.0722));
                wl = exp(-abs(lum - lum0) / (u_sigma_l * (lum0 + 0.05)));
            }
            float w = spline(i) * spline(j) * wn * wz * wl;
            sum += t.rgb * w;
            wsum += w;
        }
    }
    // Alpha keeps the centre view distance: the composite's upsample still needs it.
    fragColor = vec4(sum / wsum, c.a);
}
