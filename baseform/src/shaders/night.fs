// Dusk sky for the light-grid mode (work list item 3). Same shape as the day sky in common.fs, so
// the fog, the flat ambient fill and the sky box all agree on the night, but dark enough that the
// lamps and windows carry the image. common.fs is concatenated before the defines, so this file is
// spliced in front of the body instead and renames skyCol for the rest of the program: everything
// that asked for the sky now gets the night one, and every day program keeps its own sky.
vec3 skyColNight(vec3 d) {
    float h = clamp(d.y, 0.0, 1.0);
    vec3 hor = vec3(0.32, 0.29, 0.36), zen = vec3(0.05, 0.07, 0.17);
    vec3 c = mix(hor, zen, pow(h, 0.5));
    float s = max(dot(normalize(d), normalize(SUN)), 0.0);
    // The sun direction keeps its place in the sky and reads as a moon: cold, and a fifth as bright.
    c += vec3(0.45, 0.55, 0.85) * (pow(s, 6.0) * 0.020 + pow(s, 48.0) * 0.030) +
         vec3(0.80, 0.86, 1.0) * smoothstep(0.9993, 0.9997, s) * 0.35;
    return c;
}
#define skyCol skyColNight
