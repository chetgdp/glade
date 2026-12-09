in vec3 v_lp;
out vec4 fragColor;
void main() { fragColor = vec4(skyCol(normalize(v_lp)), 1.0); }
