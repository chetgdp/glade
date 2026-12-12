#version 300 es
// Shared by the sky box and the lit surfaces. matModel is identity for the sky,
// so v_lp is the view direction in the cube's own space.
precision highp float;
in vec3 vertexPosition;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
out vec3 v_wp;
out vec3 v_lp;
out vec4 v_col;
void main() {
    v_lp = vertexPosition;
    v_wp = (matModel * vec4(vertexPosition, 1.0)).xyz;
    v_col = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
