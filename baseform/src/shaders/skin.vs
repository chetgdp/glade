#version 300 es
// Linear blend skinning for the player body (player_rig.c). Each joint is three vec4 rows of a
// 3x4 bind-to-world matrix: 77 joints take 231 uniform vectors, under the 256 that WebGL2
// guarantees a vertex shader, where 77 mat4 would need 308.
precision highp float;
in vec3 vertexPosition;
in vec4 vertexBoneIndices;   // unsigned bytes, delivered as floats
in vec4 vertexBoneWeights;
uniform mat4 mvp;            // view-projection: the joint matrices already end in world space
uniform vec4 u_bone[231];
out vec3 v_wp;
void main() {
    vec4 p = vec4(vertexPosition, 1.0);
    vec3 wp = vec3(0.0);
    for (int k = 0; k < 4; k++) {
        int b = int(vertexBoneIndices[k]) * 3;
        wp += vertexBoneWeights[k] * vec3(dot(u_bone[b], p), dot(u_bone[b + 1], p), dot(u_bone[b + 2], p));
    }
    v_wp = wp;
    gl_Position = mvp * vec4(wp, 1.0);
}
