#version 300 es
// Work list item 5: the resolved frame to the screen, one texel per pixel. The render target and
// the window share the GL bottom-up row order, so the copy is an identity; alpha is forced
// opaque because the target's alpha is the view distance, not coverage.
precision highp float;
uniform sampler2D texture0;
out vec4 fragColor;
void main() {
    fragColor = vec4(texelFetch(texture0, ivec2(gl_FragCoord.xy), 0).rgb, 1.0);
}
