#version 300 es
// Straight half-resolution copy. SVGF keeps the previous frame's normal plane for its
// reprojection test; the half target is rewritten every frame, so the plane is copied aside.
precision highp float;
uniform sampler2D texture0;
out vec4 fragColor;
void main() {
    fragColor = texelFetch(texture0, ivec2(gl_FragCoord.xy), 0);
}
