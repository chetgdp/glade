// init.c
// the Scene definition and the one-time startup.
#include "game.h"

// Plato, Republic, Book VII, 514a-517c, the allegory and Socrates' interpretation of it.
// Translated by Benjamin Jowett (1871). Public domain. Text taken from Project Gutenberg
// eBook #1497 (https://www.gutenberg.org/ebooks/1497), hard line breaks joined into paragraphs.
static const char article_txt[] = {
#embed "article.txt"
, 0 };

Scene g = {
    .view = DEFAULT_VIEW,
    .room = DEFAULT_ROOM,
    .page = DEFAULT_PAGE,
    .scroll = DEFAULT_SCROLL,
    .fire = DEFAULT_FIRE,
    .light = DEFAULT_LIGHTING,
    .trace = { .mode = TRACE_BVH, .preset = DEFAULT_SCENE_PRESET },
    .tick_dt = TICK_DT,
    .mouse = DEFAULT_MOUSE,
    .params = DEFAULT_MOVE_PARAMS,
    .esc_p = DEFAULT_ESCAPE,
    .shell_spec = DEFAULT_SHELL,
    .torch_spec = DEFAULT_TORCH, .torch = { .on = 1 },
    .exit_spec = DEFAULT_EXIT, .lad_p = DEFAULT_LADDER, .day_spec = DEFAULT_DAY,
};

// From the output end inward: the glyph meshes and the layout first (they only need the screen
// size), then the renderer, then the cave the renderer traces.
void InitGame(void) {
    Page *P = &g.page;
    P->src = article_txt;
    P->src_len = (int)sizeof article_txt - 1;
    text_init(&g);
    fit_layout(&g);
    // The body: Source's gravity from the documented jump (as raylib_3D_test derives it), the
    // Grotte Chauvet's shell (cave.c renders it, collision.c walks it), the boxes, and the chair.
    // Enter returns to the same state.
    g.params.gravity = g.params.jump_speed * g.params.jump_speed / (2.0f * g.params.jump_height);
    shell_build(&g);
    colliders_build(&g);
    exit_build(&g);
    reshackle(&g);
    g.frame.exposure = g.light.exposure;
    tick(&g);                  // fill fire.now, so the first frame has light
    g.fire.prev = g.fire.now;
    g.view.off_prev = g.view.off;
    init_shaders(&g);
    load_scene_preset(&g, g.trace.preset);
    perf_init(&g.perf);
    g.gpu.sky = LoadModelFromMesh(GenMeshCube(900, 900, 900));
    g.gpu.sky.materials[0].shader = g.gpu.sh_sky;
    init_taa_mode_programs(&g, g.light.taa_mode);
}
