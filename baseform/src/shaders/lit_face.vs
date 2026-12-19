#version 300 es
// lit.vs with the flat face id for the face-aware filter (work list item 2). GLSL ES 3.00 has no
// primitive id, so the id comes from a map texture addressed by the vertex index: the mesh is
// indexed, so gl_VertexID is the corner index and u_face_base is the chunk's first corner. Only
// the programs built on this shader read the maps, so the half-resolution bounce passes keep the
// plain vertex fetch.
//
// The second map is the corner's flat face material, read by every screen program. The draw path
// passes its #defines to the fragment source only, so both fetches are unconditional here; a
// program that does not use one simply leaves its varying dead.
precision highp float;
in vec3 vertexPosition;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform highp sampler2D u_face_map;   // one texel per mesh corner: its flat face id
uniform highp sampler2D u_mat_map;    // one texel per mesh corner: roughness, metallic, clearcoat, grain id / 255
uniform int u_face_base;              // this chunk's first corner index
out vec3 v_wp;
out vec3 v_lp;
out vec4 v_col;
flat out float v_face;
flat out vec4 v_mat;
void main() {
    v_lp = vertexPosition;
    v_wp = (matModel * vec4(vertexPosition, 1.0)).xyz;
    v_col = vertexColor;
    int idx = u_face_base + gl_VertexID;
    v_face = texelFetch(u_face_map, ivec2(idx & 4095, idx >> 12), 0).r;   // DATA_TEX_W = 4096
    v_mat = texelFetch(u_mat_map, ivec2(idx & 4095, idx >> 12), 0);
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
