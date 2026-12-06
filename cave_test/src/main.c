// main.c
// window, main loop, and the keepalive exports used by the verify script.
#include "game.h"

EMSCRIPTEN_KEEPALIVE int cv_frames(void) { return g.frames; }
EMSCRIPTEN_KEEPALIVE int cv_ticks(void) { return g.ticks; }
EMSCRIPTEN_KEEPALIVE float cv_light(void) { return g.fire.now.level; }
EMSCRIPTEN_KEEPALIVE float cv_scroll(void) { return g.scroll.pos; }
EMSCRIPTEN_KEEPALIVE float cv_scroll_max(void) { return g.scroll.max; }
EMSCRIPTEN_KEEPALIVE int cv_lines(void) { return g.page.count; }
EMSCRIPTEN_KEEPALIVE float cv_col_em(void) { return g.page.col_em; }

static void frame(void) {
    Scene *s = &g;
    sample_input(s);
    if (s->input.width != s->view.fit_w || s->input.height != s->view.fit_h) fit_layout(s);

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
