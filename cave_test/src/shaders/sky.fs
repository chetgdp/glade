in vec3 v_lp;
out vec4 fragColor;
// The cave's sky is what a ray meets past the passage (skyCol). Out in the day it is a blue
// gradient and the sun, blended in by u_day_amt (the eye's height up the shaft, main.c).
uniform float u_day_amt;
uniform vec3 u_day_hor;
uniform vec3 u_day_zen;
void main() {
    vec3 d = normalize(v_lp);
    vec3 c = skyCol(d);
    if (u_day_amt > 0.0) {
        vec3 day = mix(u_day_hor, u_day_zen, pow(clamp(d.y, 0.0, 1.0), 0.55));
        if (d.y < 0.0) day = u_day_hor * 0.85;
        float sd = max(dot(d, u_day_dir), 0.0);
        day += vec3(1.0, 0.92, 0.75) * (smoothstep(0.9993, 0.9997, sd) * 3.0 + pow(sd, 48.0) * 0.18);
        c = mix(c, day, u_day_amt);
    }
    fragColor = vec4(c, 1.0);
}
