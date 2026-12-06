// main.c
// window, main loop, and the keepalive exports used by the verify script.
#include "game.h"

EMSCRIPTEN_KEEPALIVE int cv_frames(void) { return g.frames; }
EMSCRIPTEN_KEEPALIVE int cv_ticks(void) { return g.ticks; }
EMSCRIPTEN_KEEPALIVE float cv_light(void) { return g.fire.now.level; }

// Keep the horizontal fov at least min_fov_h, so the shadow line fits on narrow screens.
static float fit_fovy(const View *v, int w, int h) {
    float aspect = (h > 0) ? (float)w / (float)h : 1.0f;
    float from_h = 2.0f * atanf(tanf(0.5f * v->min_fov_h * DEG2RAD) / aspect) * RAD2DEG;
    return fmaxf(v->min_fov_v, from_h);
}

static void frame(void) {
    Scene *s = &g;
    sample_input(s);
    s->view.fovy = fit_fovy(&s->view, s->input.width, s->input.height);

    // Fixed 64 Hz ticks; the frame draws between the last two.
    s->accum += s->input.dt;
    int n = 0;
    while (s->accum >= s->tick_dt && n < 8) {
        tick(s);
        s->accum -= s->tick_dt;
        n++;
    }
    if (n == 8) s->accum = 0.0f;

    draw_frame(s, s->accum / s->tick_dt);
    s->frames++;
}

int main(void) {
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(960, 540, "cave_test");
    InitGame();
    emscripten_set_main_loop(frame, 0, 1);
    return 0;
}
