// update.c
// frame input sampling and the 64 Hz simulation: scroll, fire flicker, camera sway, the chains
// (escape.h) and, once they are broken, the walking body (move.c).
#include "game.h"

static int ptr_locked(void) {
    return EM_ASM_INT({ return (document.pointerLockElement === Module.canvas) ? 1 : 0; });
}

// Per frame: raylib for keys and mouse; the page's JS listeners for wheel and touch, which
// accumulate between frames (window.__wheel, __drag, __touching). The next tick consumes it all.
void sample_input(Scene *s) {
    FrameInput *in = &s->input;
    float dt = GetFrameTime();
    if (dt > 0.1f) dt = 0.1f;
    in->dt = dt;
    in->width = GetScreenWidth();
    in->height = GetScreenHeight();
    Vector2 d = GetMouseDelta();
    if (d.x != 0.0f || d.y != 0.0f) in->mouse_seen = 1;
    in->mouse = GetMousePosition();

    // Walking input. Look counts accumulate in the page (window.__lookX/__lookY): raylib's locked
    // GetMouseDelta keeps only the last mousemove of a frame. Key edges wait for the next tick.
    in->pointer_locked = ptr_locked();
    in->mouse_dx = (float)EM_ASM_DOUBLE({ var x = window["__lookX"] || 0; window["__lookX"] = 0; return x; });
    in->mouse_dy = (float)EM_ASM_DOUBLE({ var y = window["__lookY"] || 0; window["__lookY"] = 0; return y; });
    static const struct { int key; enum KEYBINDS bind; } map[] = {
        { KEY_W, BIND_FORWARD }, { KEY_S, BIND_BACK }, { KEY_A, BIND_LEFT }, { KEY_D, BIND_RIGHT },
        { KEY_SPACE, BIND_JUMP }, { KEY_LEFT_SHIFT, BIND_DASH }, { KEY_LEFT_CONTROL, BIND_CROUCH },
    };
    enum KEYBINDS keys = 0;
    for (int i = 0; i < (int)(sizeof map / sizeof map[0]); i++) {
        if (IsKeyDown(map[i].key)) keys |= map[i].bind;
        if (IsKeyPressed(map[i].key)) in->pressed |= map[i].bind;
        if (IsKeyReleased(map[i].key)) in->released |= map[i].bind;
    }
    in->keys = keys;
    // The chains count key-down edges, never auto-repeat, in the order they came.
    if (IsKeyPressed(KEY_A) && in->esc_n < 8) in->esc_q[in->esc_n++] = ESC_KEY_A;
    if (IsKeyPressed(KEY_D) && in->esc_n < 8) in->esc_q[in->esc_n++] = ESC_KEY_D;
    if (IsKeyPressed(KEY_ENTER)) in->reshackle = 1;
    if (IsKeyPressed(KEY_F) && s->esc.free) in->torch = 1;   // the torch is the free prisoner's; shackled he sees the fire only

    in->wheel_px += (float)EM_ASM_DOUBLE({ var v = window["__wheel"] || 0; window["__wheel"] = 0; return v; });
    in->drag_px  += (float)EM_ASM_DOUBLE({ var v = window["__drag"] || 0; window["__drag"] = 0; return v; });
    in->touching  = EM_ASM_INT({ return window["__touching"] ? 1 : 0; });

    const Page *P = &s->page;
    const Scroll *sc = &s->scroll;
    float line = sc->key_lines * P->line_h, page = sc->page_frac * P->win_em / (1.0f + P->win_margin);
    int shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    #define HIT(k) (IsKeyPressed(k) || IsKeyPressedRepeat(k))
    if (HIT(KEY_DOWN)) in->key_em += line;
    if (HIT(KEY_UP)) in->key_em -= line;
    // Space and Shift are jump and dash once the chains are off; chained, they scroll as before.
    int space_scrolls = !s->esc.free;
    if (HIT(KEY_PAGE_DOWN) || (space_scrolls && HIT(KEY_SPACE) && !shift)) in->key_em += page;
    if (HIT(KEY_PAGE_UP) || (space_scrolls && HIT(KEY_SPACE) && shift)) in->key_em -= page;
    #undef HIT
    if (IsKeyPressed(KEY_HOME)) in->jump = -1;
    if (IsKeyPressed(KEY_END)) in->jump = 1;
}

// 1D value noise, 0..1, smooth between integer lattice points.
static float hash1(int i) {
    unsigned int h = (unsigned int)i * 0x27d4eb2du;
    h ^= h >> 15; h *= 0x85ebca6bu; h ^= h >> 13;
    return (float)(h & 0xffffffu) / (float)0xffffff;
}
float noise1(float x) {
    float fl = floorf(x), f = x - fl;
    int i = (int)fl;
    float u = f * f * (3.0f - 2.0f * f);
    return hash1(i) + (hash1(i + 1) - hash1(i)) * u;
}

// Flicker: three octaves of noise. Slow breathing, a medium waver, and the fast puffing.
// One value, level, drives intensity, colour temperature and the centroid's rise, so they agree.
// The renderer gets it as a multiplier over the reference intensity (lit.fs u_flicker).
static void tick_fire(Fire *f, float dt) {
    f->prev = f->now;
    f->t += dt * f->rate;
    float t = (float)f->t;
    float level = 0.50f * noise1(t * 0.9f) + 0.33f * noise1(t * 2.6f + 17.0f) + 0.17f * noise1(t * 10.0f + 41.0f);
    level = Clamp((level - 0.5f) * 1.6f + 0.5f, 0.0f, 1.0f);    // stretch the octave sum back toward 0..1
    float k = 1.0f + f->flicker_depth * (level - 0.5f);
    f->now.level = level;
    f->now.flicker = Vector3Scale(Vector3Lerp(f->col_low, f->col_high, level), k);
    f->now.pos = (Vector3){
        f->base.x + f->sway.x * (2.0f * noise1(t * 1.7f + 5.0f) - 1.0f),
        f->base.y + f->light_y + f->sway.y * (2.0f * level - 1.0f),
        f->base.z,
    };
    // The L key's tongues: each wanders on its own noise around the centroid and carries an equal
    // share of what the core leaves, scaled by its own level.
    float share = f->intensity * (1.0f - f->core_frac) / (float)FIRE_TONGUES;
    for (int i = 0; i < FIRE_TONGUES; i++) {
        float ph = (float)i * 7.31f;
        float lv = Clamp(0.6f * noise1(t * 3.3f + ph) + 0.4f * noise1(t * 9.0f + ph * 1.7f), 0.0f, 1.0f);
        float a = 2.0f * PI * ((float)i + 0.5f * noise1(t * 0.7f + ph)) / (float)FIRE_TONGUES;
        float r = f->tongue_spread * (0.5f + 0.5f * noise1(t * 1.3f + ph * 2.3f));
        f->tongue_pos[i] = (Vector3){ f->now.pos.x + r * cosf(a), f->now.pos.y + f->tongue_rise * lv, f->now.pos.z + r * sinf(a) };
        f->tongue_rgb[i] = Vector3Scale(Vector3Lerp(f->col_low, f->col_high, lv), share * (0.4f + 1.2f * lv));
    }
}

// The handheld torch: the fire's flicker (three octaves, one level for intensity and colour
// temperature) on its own clock, and its place in the right hand, from the eye along the look.
static void tick_torch(Scene *s, float dt) {
    Torch *T = &s->torch;
    const TorchSpec *P = &s->torch_spec;
    const Player *pl = &s->player;
    T->prev_pos = T->pos;
    T->prev_rgb = T->rgb;
    T->t += dt * P->rate;
    float t = (float)T->t + 131.0f;   // its own phase: not in step with the fire
    float level = 0.50f * noise1(t * 0.9f) + 0.33f * noise1(t * 2.6f + 17.0f) + 0.17f * noise1(t * 10.0f + 41.0f);
    level = Clamp((level - 0.5f) * 1.6f + 0.5f, 0.0f, 1.0f);
    float k = 1.0f + P->flicker_depth * (level - 0.5f);
    T->lit = T->on && s->esc.free;
    T->rgb = T->lit ? Vector3Scale(Vector3Lerp(P->col_low, P->col_high, level), k * P->intensity) : (Vector3){ 0, 0, 0 };
    Vector3 fwd = look_dir(pl->yaw, pl->pitch);
    Vector3 right = { cosf(pl->yaw), 0.0f, sinf(pl->yaw) };
    Vector3 up = Vector3CrossProduct(right, fwd);
    Vector3 eye = eye_of(pl);
    T->pos = Vector3Add(eye, Vector3Add(Vector3Scale(right, P->offset.x),
                      Vector3Add(Vector3Scale(up, P->offset.y), Vector3Scale(fwd, P->offset.z))));
    // Against a wall the hand comes back toward the eye: the flame keeps radius off the rock.
    Vector3 d = Vector3Subtract(T->pos, eye);
    for (int i = 1; i <= 4; i++) {
        float kk = 1.0f - 0.25f * (float)(i - 1);
        Vector3 q = Vector3Add(eye, Vector3Scale(d, kk));
        if (torch_clear(s, q)) { T->pos = q; break; }
        if (i == 4) T->pos = eye;
    }
}

// Screen px to article em: px / (px per wall metre) / (wall metres per em).
static void tick_scroll(Scroll *sc, FrameInput *in, const Page *P, const View *v, float dt) {
    sc->prev = sc->pos;
    float px_to_em = 1.0f / (v->px_per_m * P->em);
    if (in->touching) {
        // the text follows the finger 1:1; finger up = read on
        float before = sc->pos;
        sc->pos = Clamp(sc->pos - in->drag_px * px_to_em, 0.0f, sc->max);
        sc->target = sc->pos;
        sc->vel = Lerp(sc->vel, (sc->pos - before) / dt, 0.35f);
        sc->dragging = 1;
    } else {
        if (sc->dragging) { sc->target = sc->pos + sc->vel * sc->fling; sc->vel = 0.0f; sc->dragging = 0; }
        sc->target += in->wheel_px * px_to_em * sc->wheel_gain + in->key_em - in->drag_px * px_to_em;
        if (in->jump < 0) sc->target = 0.0f;
        if (in->jump > 0) sc->target = sc->max;
        sc->target = Clamp(sc->target, 0.0f, sc->max);
        sc->pos += (sc->target - sc->pos) * (1.0f - expf(-sc->follow * dt));
    }
    in->wheel_px = in->drag_px = in->key_em = 0.0f;
    in->jump = 0;
}

static void tick_view(View *v, const FrameInput *in, float dt, int chained) {
    v->off_prev = v->off;
    if (chained && in->mouse_seen && !in->touching && in->width > 0 && in->height > 0) {
        v->aim.x = Clamp(2.0f * in->mouse.x / (float)in->width - 1.0f, -1.0f, 1.0f);
        v->aim.y = Clamp(1.0f - 2.0f * in->mouse.y / (float)in->height, -1.0f, 1.0f);
    }
    // Free, the camera is the body's: the head's sway fades out, it does not jump.
    Vector2 goal = chained ? (Vector2){ v->aim.x * v->sway.x, v->aim.y * v->sway.y } : (Vector2){ 0.0f, 0.0f };
    float k = 1.0f - expf(-v->follow * dt);
    v->off = Vector2Lerp(v->off, goal, k);
}

// The chains hold: the seat is the view's eye, on the floor. Used at start and by Enter.
void reshackle(Scene *s) {
    s->esc = (Escape){ 0 };
    movement_reset(s);
    s->lad = (Ladder){ 0 };
    s->day = 0.0f;
    Player *pl = &s->player;
    pl->upper = 0;
    pl->feet = (Vector3){ s->view.eye.x, 0.0f, s->view.eye.z };
    pl->eye_h = s->view.eye.y;
    Vector3 d = Vector3Subtract(s->view.target, s->view.eye);
    pl->yaw = atan2f(d.x, -d.z);
    pl->pitch = atan2f(d.y, sqrtf(d.x * d.x + d.z * d.z));
    pl->prev_eye = eye_of(pl);
    s->input.esc_n = 0;
    s->input.pressed = s->input.released = 0;
    s->view.off = s->view.off_prev = (Vector2){ 0.0f, 0.0f };
    // The torch starts in the hand, not at the origin: no slide-in on the first frames.
    tick_torch(s, 0.0f);
    s->torch.prev_pos = s->torch.pos;
    s->torch.prev_rgb = s->torch.rgb;
}

// The eye's adaptation to the day: the exposure and the sky follow this (0 cave .. 1 open air).
static void tick_day(Scene *s, float dt) {
    float target = s->esc.free ? exit_day(s, eye_of(&s->player)) : 0.0f;
    s->day += (target - s->day) * (1.0f - expf(-s->day_spec.adapt_rate * dt));
}

// The tick the chains break: stand up from where the head was, so the camera does not jump.
static void break_chains(Scene *s) {
    Player *pl = &s->player;
    Vector3 eye = s->view.eye;
    pl->feet = (Vector3){ eye.x + s->view.off.x, 0.0f, eye.z };
    pl->eye_h = eye.y + s->view.off.y;
    pl->prev_eye = eye_of(pl);
    movement_reset(s);
    s->lad = (Ladder){ 0 };
    pl->upper = 0;
    s->torch.on = 1;           // the torch comes on with the freedom; F turns it off
}

void tick(Scene *s) {
    float dt = s->tick_dt;
    FrameInput *in = &s->input;
    tick_scroll(&s->scroll, in, &s->page, &s->view, dt);
    tick_fire(&s->fire, dt);
    tick_view(&s->view, in, dt, !s->esc.free);

    // The chains: each queued A or D goes through escape_press in the order it came.
    int was_free = s->esc.free;
    for (int i = 0; i < in->esc_n; i++) escape_press(&s->esc, &s->esc_p, in->esc_q[i]);
    in->esc_n = 0;
    escape_tick(&s->esc, &s->esc_p, dt);
    if (s->esc.free && !was_free) break_chains(s);

    if (s->esc.free) {
        if (!ladder_tick(s, in->keys, in->pressed)) move_tick(s, in->keys, in->pressed);
    }
    tick_day(s, dt);
    // After the body moved and the chains were settled this tick.
    if (in->torch) { s->torch.on = !s->torch.on; in->torch = 0; }
    tick_torch(s, dt);
    in->pressed = 0;
    in->released = 0;
}
