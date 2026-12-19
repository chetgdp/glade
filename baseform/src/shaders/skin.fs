#version 300 es
// Flat-faced body colour under the key light. The face normal comes from screen derivatives of
// the skinned position, so the mesh carries no normals and none are skinned.
precision highp float;
in vec3 v_wp;
uniform vec4 colDiffuse;
uniform vec3 u_light;   // direction toward the key light
layout(location = 0) out vec4 fragColor;
void main() {
    // Screen x cross screen y points at the viewer, whichever way the triangle winds.
    vec3 n = normalize(cross(dFdx(v_wp), dFdy(v_wp)));
    float d = 0.5 + 0.5 * dot(n, u_light);   // [chosen] half-Lambert, so the unlit side keeps its shape
    fragColor = vec4(colDiffuse.rgb * (0.35 + 0.65 * d * d), 1.0);
}
