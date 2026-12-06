// update.c
// frame input sampling and the 64 Hz simulation: scroll, fire flicker, embers, camera sway.
#include "game.h"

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

    in->wheel_px += (float)EM_ASM_DOUBLE({ var v = window["__wheel"] || 0; window["__wheel"] = 0; return v; });
    in->drag_px  += (float)EM_ASM_DOUBLE({ var v = window["__drag"] || 0; window["__drag"] = 0; return v; });
    in->touching  = EM_ASM_INT({ return window["__touching"] ? 1 : 0; });

    const Page *P = &s->page;
    const Scroll *sc = &s->scroll;
    float line = sc->key_lines * P->line_h, page = sc->page_frac * P->win_em;
    int shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    #define HIT(k) (IsKeyPressed(k) || IsKeyPressedRepeat(k))
    if (HIT(KEY_DOWN)) in->key_em += line;
    if (HIT(KEY_UP)) in->key_em -= line;
    if (HIT(KEY_PAGE_DOWN) || (HIT(KEY_SPACE) && !shift)) in->key_em += page;
    if (HIT(KEY_PAGE_UP) || (HIT(KEY_SPACE) && shift)) in->key_em -= page;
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

static unsigned int xorshift(unsigned int *st) {
    unsigned int x = *st;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *st = x;
}
static float frand(unsigned int *st) { return (float)(xorshift(st) & 0xffffffu) / (float)0xffffff; }   // 0..1

// Flicker: three octaves of noise. Slow breathing, a medium waver, and the fast puffing.
// One value, level, drives intensity, colour temperature and the flame's look, so they agree.
static void tick_fire(Fire *f, float dt) {
    f->prev = f->now;
    f->t += dt * f->rate;
    float t = (float)f->t;
    float level = 0.50f * noise1(t * 0.9f) + 0.33f * noise1(t * 2.6f + 17.0f) + 0.17f * noise1(t * 10.0f + 41.0f);
    level = Clamp((level - 0.5f) * 1.6f + 0.5f, 0.0f, 1.0f);    // stretch the octave sum back toward 0..1
    float k = f->intensity * (1.0f + f->flicker_depth * (level - 0.5f));
    f->now.level = level;
    f->now.color = Vector3Scale(Vector3Lerp(f->col_low, f->col_high, level), k);
    f->now.pos = (Vector3){
        f->base.x + f->sway.x * (2.0f * noise1(t * 1.7f + 5.0f) - 1.0f),
        f->base.y + f->light_y + f->sway.y * (2.0f * level - 1.0f),
        f->base.z,
    };
}

static void tick_embers(Embers *e, const Fire *f, float dt) {
    e->spawn_accum += e->rate * dt;
    for (int i = 0; i < MAX_EMBERS; i++) {
        if (e->life[i] <= 0.0f) {
            if (e->spawn_accum < 1.0f) continue;
            e->spawn_accum -= 1.0f;
            float a = frand(&e->rng) * 2.0f * PI, r = 0.15f * sqrtf(frand(&e->rng));
            e->pos[i] = (Vector3){ f->base.x + r * cosf(a), f->base.y + 0.25f, f->base.z + r * sinf(a) };
            e->vel[i] = (Vector3){ (frand(&e->rng) - 0.5f) * 0.6f, 0.6f + frand(&e->rng) * 0.9f, (frand(&e->rng) - 0.5f) * 0.6f };
            e->life[i] = e->lifetime * (0.5f + 0.5f * frand(&e->rng));
            continue;
        }
        e->life[i] -= dt;
        e->vel[i].x += (frand(&e->rng) - 0.5f) * 3.0f * dt;     // turbulence
        e->vel[i].z += (frand(&e->rng) - 0.5f) * 3.0f * dt;
        e->vel[i].y += e->rise * dt;
        e->vel[i] = Vector3Scale(e->vel[i], 1.0f - e->drag * dt);
        e->pos[i] = Vector3Add(e->pos[i], Vector3Scale(e->vel[i], dt));
    }
    if (e->spawn_accum > 4.0f) e->spawn_accum = 4.0f;            // no burst after a full pool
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

static void tick_view(View *v, const FrameInput *in, float dt) {
    v->off_prev = v->off;
    if (in->mouse_seen && !in->touching && in->width > 0 && in->height > 0) {
        v->aim.x = Clamp(2.0f * in->mouse.x / (float)in->width - 1.0f, -1.0f, 1.0f);
        v->aim.y = Clamp(1.0f - 2.0f * in->mouse.y / (float)in->height, -1.0f, 1.0f);
    }
    Vector2 goal = { v->aim.x * v->sway.x, v->aim.y * v->sway.y };
    float k = 1.0f - expf(-v->follow * dt);
    v->off = Vector2Lerp(v->off, goal, k);
}

void tick(Scene *s) {
    float dt = s->tick_dt;
    tick_scroll(&s->scroll, &s->input, &s->page, &s->view, dt);
    tick_fire(&s->fire, dt);
    tick_embers(&s->embers, &s->fire, dt);
    tick_view(&s->view, &s->input, dt);
    s->ticks++;
}
