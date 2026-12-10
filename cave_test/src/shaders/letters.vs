#version 300 es
// The letters pass's quad: it covers the view, and v_wp is that pixel's point on the far plane,
// from the same (jittered) view-projection the world was drawn with.
precision highp float;
in vec3 vertexPosition;
uniform mat4 u_inv_vp;
out vec3 v_wp;
out vec4 v_col;
void main() {
    vec4 f = u_inv_vp * vec4(vertexPosition.xy, 1.0, 1.0);
    v_wp = f.xyz / f.w;
    v_col = vec4(0.0);
    gl_Position = vec4(vertexPosition.xy, 0.0, 1.0);
}
