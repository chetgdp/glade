#version 300 es
// Work list item 8: lit_vgi.vs plus the flat face's reflection factor. It is a separate file so the
// per-vertex GI pass of the other modes keeps its exact vertex shader (one extra fetch was enough to
// move a few pixels by one bit); only the mirror variant and its own depth twin read this one.
// The bounce light of a welded mesh vertex lives in a texture, so the rasteriser interpolates it
// across the triangle the way PS2 hardware lit vertices, and the fragment shader only adds the
// fire's direct light.
// Work list item 8 adds the corner's reflection factor here as well: the draw path passes its
// #defines to the fragment source only, so the fetch is unconditional and the screen pass that does
// not use it just leaves the unit unbound.
precision highp float;
in vec3 vertexPosition;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform int u_vgi_base;             // first corner of this mesh chunk in the corner map
uniform int u_vgi_ready;            // 0 when the light texture could not be built for this scene
uniform highp sampler2D u_vgi_map;  // corner -> welded vertex slot
uniform highp sampler2D u_vgi;      // slot -> rgb radiance sum, a = samples taken
uniform highp sampler2D u_refl_map; // corner -> its flat face's reflection factor
out vec3 v_wp;
out vec4 v_col;
out vec3 v_gi;
out float v_gi_ok;
flat out float v_refl;
void main() {
    v_wp = (matModel * vec4(vertexPosition, 1.0)).xyz;
    v_col = vertexColor;
    // Chunks are drawn without reordering, so gl_VertexID is the corner index inside the chunk.
    int corner = u_vgi_base + gl_VertexID;
    int slot = int(texelFetch(u_vgi_map, ivec2(corner & 4095, corner >> 12), 0).r + 0.5);
    v_refl = texelFetch(u_refl_map, ivec2(corner & 4095, corner >> 12), 0).r;
    vec4 s = texelFetch(u_vgi, ivec2(slot & 4095, slot >> 12), 0);
    // A vertex the tracer has not reached yet still has a valid image: the shader mixes the flat
    // ambient in by the corner weight, so a partial sweep never shows a black or undefined face.
    // A missing light texture reads as (0,0,0,1), hence the explicit ready flag.
    v_gi_ok = (u_vgi_ready != 0 && s.a > 0.0) ? 1.0 : 0.0;
    v_gi = v_gi_ok > 0.0 ? s.rgb / s.a : vec3(0.0);
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
