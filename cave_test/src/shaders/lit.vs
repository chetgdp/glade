#version 300 es
// Wall, floor and letter plane. Meshes are built in world space; matModel is identity.
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
uniform mat4 mvp;
uniform mat4 matModel;
out vec3 wpos;
out vec3 wnrm;
out vec2 uv;
void main() {
    wpos = (matModel * vec4(vertexPosition, 1.0)).xyz;
    wnrm = mat3(matModel) * vertexNormal;
    uv = vertexTexCoord;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
