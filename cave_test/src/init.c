// init.c
// the Scene definition, the one-time startup, and the layout fitted to the screen.
#include "game.h"
#include <string.h>

// Plato, Republic, Book VII, 514a-517c, the allegory and Socrates' interpretation of it.
// Translated by Benjamin Jowett (1871). Public domain. Text taken from Project Gutenberg
// eBook #1497 (https://www.gutenberg.org/ebooks/1497), hard line breaks joined into paragraphs.
static const char article_txt[] = {
#embed "article.txt"
, 0 };

// Libre Baskerville Bold (OFL, Impallari Type), a book serif drawn for body text on screens,
// and Cinzel Black (OFL, Natanael Gama) for the title. From nixpkgs; build.sh copies them to obj/.
static const unsigned char body_ttf[] = {
#embed "body.ttf"
};
static const unsigned char title_ttf[] = {
#embed "title.ttf"
};

Scene g = {
    .view = DEFAULT_VIEW,
    .room = DEFAULT_ROOM,
    .page = DEFAULT_PAGE,
    .scroll = DEFAULT_SCROLL,
    .fire = DEFAULT_FIRE,
    .embers = DEFAULT_EMBERS,
    .tick_dt = TICK_DT,
};

// ASCII plus the punctuation Jowett's text uses.
static Font load_font(const unsigned char *ttf, int len, int px) {
    int cps[95 + 7];
    int n = 0;
    for (int c = 32; c < 127; c++) cps[n++] = c;
    int extra[] = { 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2026 };
    for (int i = 0; i < 7; i++) cps[n++] = extra[i];
    Font f = LoadFontFromMemory(".ttf", ttf, len, px, cps, n);
    SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
    return f;
}

// --- line wrap --------------------------------------------------------------------------
// Input: the article and a column width in em. Output: Page.lines and Page.buf.

typedef struct Style { Font font; float size_em; float pitch_em; int centre; } Style;

static Style style_of(const Page *P, int kind) {
    if (kind == LINE_TITLE) return (Style){ P->title, P->title_em, P->title_em * 1.2f, 1 };
    if (kind == LINE_SUBTITLE) return (Style){ P->body, P->subtitle_em, P->subtitle_em * P->line_h, 1 };
    return (Style){ P->body, 1.0f, P->line_h, 0 };
}

static float width_em(const Style *st, const char *text) {
    float px = (float)st->font.baseSize;
    return MeasureTextEx(st->font, text, px, 0.0f).x / px * st->size_em;
}

static void emit(Page *P, int *used, float *y, int kind, const char *text, int len) {
    if (P->count >= MAX_LINES || *used + len + 1 > LINE_BUF) return;
    Line *L = &P->lines[P->count++];
    L->off = *used;
    memcpy(P->buf + *used, text, (size_t)len);
    P->buf[*used + len] = 0;
    *used += len + 1;
    Style st = style_of(P, kind);
    L->kind = (unsigned char)kind;
    L->y = *y;
    L->x = st.centre ? 0.5f * (P->col_em - width_em(&st, P->buf + L->off)) : 0.0f;
    *y += st.pitch_em;
}

// Greedy wrap of one paragraph.
static void wrap_block(Page *P, int *used, float *y, int kind, const char *p, int n) {
    Style st = style_of(P, kind);
    char line[1024];
    int len = 0;
    int i = 0;
    while (i < n) {
        while (i < n && p[i] == ' ') i++;
        int j = i;
        while (j < n && p[j] != ' ') j++;
        if (j == i) break;
        int wl = j - i;
        char cand[1024];
        int cl = 0;
        if (len) { memcpy(cand, line, (size_t)len); cand[len] = ' '; cl = len + 1; }
        if (cl + wl >= (int)sizeof cand) wl = (int)sizeof cand - cl - 1;
        memcpy(cand + cl, p + i, (size_t)wl);
        cand[cl + wl] = 0;
        if (len && width_em(&st, cand) > P->col_em) {
            emit(P, used, y, kind, line, len);
            memcpy(line, p + i, (size_t)wl);
            len = wl;
        } else {
            memcpy(line, cand, (size_t)(cl + wl));
            len = cl + wl;
        }
        i = j;
    }
    if (len) emit(P, used, y, kind, line, len);
}

static void wrap_article(Page *P) {
    P->count = 0;
    int used = 0;
    float y = 0.0f;
    const char *s = P->src, *end = P->src + P->src_len;
    char para[LINE_BUF];
    int pl = 0;
    int kind = LINE_BODY;
    while (s <= end) {
        const char *nl = s;
        while (nl < end && *nl != '\n') nl++;
        int n = (int)(nl - s);
        if (n == 0 || s == end) {                        // blank line or end: close the paragraph
            if (pl) {
                wrap_block(P, &used, &y, kind, para, pl);
                y += (kind == LINE_SUBTITLE) ? 2.0f * P->para_gap : P->para_gap;
            }
            pl = 0;
            kind = LINE_BODY;
        } else if (!pl && n > 3 && !strncmp(s, "## ", 3)) {
            kind = LINE_SUBTITLE; memcpy(para, s + 3, (size_t)(n - 3)); pl = n - 3;
            wrap_block(P, &used, &y, kind, para, pl); pl = 0;
            y += 2.0f * P->para_gap; kind = LINE_BODY;
        } else if (!pl && n > 2 && !strncmp(s, "# ", 2)) {
            kind = LINE_TITLE; memcpy(para, s + 2, (size_t)(n - 2)); pl = n - 2;
            wrap_block(P, &used, &y, kind, para, pl); pl = 0;
            y += 0.3f * P->para_gap; kind = LINE_BODY;
        } else {                                         // body text: join hard-wrapped lines with a space
            if (pl && pl < LINE_BUF - 1) para[pl++] = ' ';
            int c = n < LINE_BUF - 1 - pl ? n : LINE_BUF - 1 - pl;
            memcpy(para + pl, s, (size_t)c);
            pl += c;
        }
        if (nl >= end) break;
        s = nl + 1;
    }
    if (pl) wrap_block(P, &used, &y, kind, para, pl);
    P->total_em = y;
}

// --- fit ---------------------------------------------------------------------------------
// From the output end: the screen size sets how much wall is visible; the text must stay at a
// readable size, so the column narrows on narrow screens. The sheet is the wall window divided
// by the shadow scale, about the fire's light.

#define MAX_MASK 2048          // WebGL2 guarantees MAX_TEXTURE_SIZE >= 2048

void fit_layout(Scene *s) {
    View *v = &s->view;
    Page *P = &s->page;
    Scroll *sc = &s->scroll;
    int sw = s->input.width > 0 ? s->input.width : GetScreenWidth();
    int sh = s->input.height > 0 ? s->input.height : GetScreenHeight();
    float frac = sc->max > 0.0f ? sc->pos / sc->max : 0.0f;

    float aspect = (sh > 0) ? (float)sw / (float)sh : 1.0f;
    float half_h = atanf(tanf(0.5f * v->fovy * DEG2RAD) * aspect);
    v->visible_w = 2.0f * v->eye.z * tanf(half_h);
    v->px_per_m = (float)sw / v->visible_w;
    v->fit_w = sw; v->fit_h = sh;

    float avail = P->col_fill * v->visible_w;                     // m of wall for frame + column
    float edge_em = 2.0f * (P->pad_em + P->frame_em);
    float em = fminf(P->em_max, avail / (P->min_col_em + edge_em));
    P->em = em;
    float col_m = fminf(P->max_col_em * em, avail - edge_em * em);
    P->col_em = col_m / em;
    wrap_article(P);
    P->win_em = P->win_h / em;
    sc->max = fmaxf(0.0f, P->total_em + 2.0f * P->pad_em - P->win_em);

    // wall rects (m): the window is the column plus padding; the frame wraps it
    float M = P->shadow_scale;
    Vector3 Lp = { s->fire.base.x, s->fire.base.y + s->fire.light_y, s->fire.base.z };
    P->occ_z = Lp.z * (M - 1.0f) / M;
    float in_half = 0.5f * col_m + P->pad_em * em;
    float fr = P->frame_em * em;
    float in_x0 = -in_half, in_x1 = in_half, in_y0 = P->win_y0, in_y1 = P->win_y0 + P->win_h;
    float out_x0 = in_x0 - fr, out_x1 = in_x1 + fr, out_y1 = in_y1 + fr, out_y0 = in_y0 - fr;
    #define PX(a) (Lp.x + ((a) - Lp.x) / M)
    #define PY(a) (Lp.y + ((a) - Lp.y) / M)
    P->x0 = PX(out_x0);
    P->w = PX(out_x1) - P->x0;
    P->h = PY(out_y1);
    P->ppm = (float)P->mask_em_px / (em / M);
    float big = fmaxf(P->w, P->h) * P->ppm;
    if (big > MAX_MASK) P->ppm *= MAX_MASK / big;
    P->px_em = P->ppm * em / M;
    #define TX(a) ((PX(a) - P->x0) * P->ppm)
    #define TY(a) ((P->h - PY(a)) * P->ppm)
    P->win_px   = (Rectangle){ TX(in_x0), TY(in_y1), TX(in_x1) - TX(in_x0), TY(in_y0) - TY(in_y1) };
    P->frame_px = (Rectangle){ TX(out_x0), TY(out_y1), TX(out_x1) - TX(out_x0), TY(out_y0) - TY(out_y1) };
    P->pole_w_px = P->pole_w / M * P->ppm;
    P->pole_x_px[0] = P->frame_px.x + 0.2f * P->frame_px.width;
    P->pole_x_px[1] = P->frame_px.x + 0.8f * P->frame_px.width;
    #undef PX
    #undef PY
    #undef TX
    #undef TY

    int mw = (int)ceilf(P->w * P->ppm), mh = (int)ceilf(P->h * P->ppm);
    if (P->mask.id == 0 || P->mask.texture.width != mw || P->mask.texture.height != mh) {
        if (P->mask.id) UnloadRenderTexture(P->mask);
        P->mask = LoadRenderTexture(mw, mh);
        SetTextureFilter(P->mask.texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(P->mask.texture, TEXTURE_WRAP_CLAMP);
    }

    sc->pos = sc->prev = sc->target = frac * sc->max;
}

void InitGame(void) {
    Page *P = &g.page;
    P->src = article_txt;
    P->src_len = (int)sizeof article_txt - 1;
    P->body = load_font(body_ttf, (int)sizeof body_ttf, P->mask_em_px);
    P->title = load_font(title_ttf, (int)sizeof title_ttf, (int)(P->title_em * (float)P->mask_em_px));
    fit_layout(&g);
    tick(&g);                  // fill fire.now, so the first frame has light
    g.fire.prev = g.fire.now;
    g.view.off_prev = g.view.off;
    init_gpu(&g);
}
