#version 300 es
// World vertex shader for the per-vertex GI program (work list item 1). The bounce light of a
// welded mesh vertex lives in a texture, so the rasteriser interpolates it across the triangle the
// way PS2 hardware lit vertices, and the fragment shader only adds sun, ambient and fog.
// The flat face's material comes from the corner map in the same fetch pattern; the draw path
// passes its #defines to the fragment source only, so the fetch is unconditional here.
precision highp float;
in vec3 vertexPosition;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform int u_vgi_base;             // first corner of this mesh chunk in the corner map
uniform int u_vgi_ready;            // 0 when the light texture could not be built for this scene
uniform highp sampler2D u_vgi_map;  // corner -> welded vertex slot
uniform highp sampler2D u_vgi;      // slot -> rgb radiance sum, a = samples taken
uniform highp sampler2D u_mat_map;  // corner -> roughness, metallic, clearcoat, grain id / 255
out vec3 v_wp;
out vec4 v_col;
out vec3 v_gi;
out float v_gi_ok;
flat out vec4 v_mat;
void main() {
    v_wp = (matModel * vec4(vertexPosition, 1.0)).xyz;
    v_col = vertexColor;
    // Chunks are drawn without reordering, so gl_VertexID is the corner index inside the chunk.
    int corner = u_vgi_base + gl_VertexID;
    int slot = int(texelFetch(u_vgi_map, ivec2(corner & 4095, corner >> 12), 0).r + 0.5);
    v_mat = texelFetch(u_mat_map, ivec2(corner & 4095, corner >> 12), 0);
    vec4 s = texelFetch(u_vgi, ivec2(slot & 4095, slot >> 12), 0);
    // A vertex the tracer has not reached yet still has a valid image: the shader mixes the flat
    // ambient in by the corner weight, so a partial sweep never shows a black or undefined face.
    // A missing light texture reads as (0,0,0,1), hence the explicit ready flag.
    v_gi_ok = (u_vgi_ready != 0 && s.a > 0.0) ? 1.0 : 0.0;
    v_gi = v_gi_ok > 0.0 ? s.rgb / s.a : vec3(0.0);
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
