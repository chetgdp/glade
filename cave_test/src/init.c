// init.c
// the Scene definition and the one-time startup sequence.
#include "game.h"
#include <stdlib.h>

// Cinzel Black (OFL, Natanael Gama), from nixpkgs#cinzel. build.sh copies it to obj/font.ttf.
static const unsigned char font_ttf[] = {
#embed "font.ttf"
};

Scene g = {
    .view = DEFAULT_VIEW,
    .room = DEFAULT_ROOM,
    .letters = DEFAULT_LETTERS,
    .fire = DEFAULT_FIRE,
    .embers = DEFAULT_EMBERS,
    .tick_dt = TICK_DT,
};

// The occluder mask: the text in Cinzel, each letter held up on a stick like the puppets
// carried behind Plato's prisoners. One plane, alpha = solid, row 0 is the top of the plane.
// Layout in metres, rasterised at font_px per em.
static void build_mask(Letters *L) {
    float px_per_m = (float)L->font_px / L->em_m;
    Font font = LoadFontFromMemory(".ttf", font_ttf, (int)sizeof font_ttf, L->font_px, NULL, 0);
    float spacing = L->spacing_em * (float)L->font_px;
    Vector2 text = MeasureTextEx(font, L->text, (float)L->font_px, spacing);

    // Baseline: the bottom of a cap. The sticks run from there to the floor.
    int gi = GetGlyphIndex(font, 'N');
    float base_px = (float)font.glyphs[gi].offsetY + font.recs[gi].height;
    int margin = (int)(L->side_margin * px_per_m);
    int lift = (int)(L->lift * px_per_m);
    int top = (int)(0.08f * L->font_px);
    int w = (int)text.x + 2 * margin;
    int h = top + (int)base_px + lift;
    int base_row = top + (int)base_px - 2;       // 2 px overlap, so each stick joins its letter

    Image img = GenImageColor(w, h, BLANK);
    ImageDrawTextEx(&img, font, L->text, (Vector2){ (float)margin, (float)top }, (float)L->font_px, spacing, WHITE);
    // One stick under the middle of each visible glyph; same advance rule as ImageDrawTextEx.
    int stick = (int)(L->stick_w * px_per_m);
    float x = (float)margin;
    for (const char *c = L->text; *c; c++) {
        int k = GetGlyphIndex(font, (unsigned char)*c);
        float adv = font.glyphs[k].advanceX ? (float)font.glyphs[k].advanceX : font.recs[k].width;
        if (*c != ' ') {
            float mid = x + (float)font.glyphs[k].offsetX + 0.5f * font.recs[k].width;
            ImageDrawRectangle(&img, (int)mid - stick / 2, base_row, stick, h - base_row, WHITE);
        }
        x += adv + spacing;
    }
    L->mask = LoadTextureFromImage(img);
    GenTextureMipmaps(&L->mask);
    SetTextureFilter(L->mask, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(L->mask, TEXTURE_WRAP_CLAMP);
    UnloadImage(img);
    UnloadFont(font);

    L->w = (float)w / px_per_m;
    L->h = (float)h / px_per_m;
    L->x0 = -0.5f * L->w;
}

void InitGame(void) {
    build_mask(&g.letters);
    tick(&g);                  // fill fire.now, so the first frame has light
    g.fire.prev = g.fire.now;
    g.view.off_prev = g.view.off;
    init_gpu(&g);
}
