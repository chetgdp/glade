#version 300 es
// Startup bake passes: a full-target rectangle; the fragment shaders work in gl_FragCoord texels.
in vec3 vertexPosition;
uniform mat4 mvp;
void main() { gl_Position = mvp * vec4(vertexPosition, 1.0); }
