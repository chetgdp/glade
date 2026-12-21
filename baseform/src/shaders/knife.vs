#version 300 es
// The kunai (knife.c). The mesh is in the knife's own frame; matModel places it in the world.
precision highp float;
in vec3 vertexPosition;
in vec4 vertexColor;       // linear albedo
in vec2 vertexTexCoord;    // roughness, metallic
in vec2 vertexTexCoord2;   // grain: 0 none, 1 brushed along the blade
uniform mat4 mvp;
uniform mat4 matModel;
out vec3 v_wp;
out vec3 v_lp;
out vec3 v_alb;
out vec3 v_mat;
void main() {
    v_lp = vertexPosition;
    v_wp = (matModel * vec4(vertexPosition, 1.0)).xyz;
    v_alb = vertexColor.rgb;
    v_mat = vec3(vertexTexCoord, vertexTexCoord2.x);
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
