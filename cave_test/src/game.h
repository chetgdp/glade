// game.h
// the master header: includes scene.h and default.h, declares g and cross-file prototypes.
#ifndef GAME_H
#define GAME_H

#include "scene.h"
#include "default.h"

// THE piece of data that we are operating on
extern Scene g;

// init.c
void InitGame(void);           // fonts, glyph meshes, layout, renderer, first scene

// update.c
void sample_input(Scene *s);   // keys, mouse and the page's wheel/touch accumulators
void reshackle(Scene *s);      // back to the chair, chains on (Enter)
void tick(Scene *s);           // one 64 Hz step: scroll, flicker, camera sway
float noise1(float x);

// move.c: the movement system, copied from raylib_3D_test
void update_fov(Scene *s);
void move_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed);
Vector3 eye_of(const Player *p);
Vector3 look_dir(float yaw, float pitch);
void source_mouse_delta(SourceMouse *m, float inmousex, float inmousey, float *out_x, float *out_y);
void source_mouse_scale(SourceMouse *m, float *x, float *y);
void source_mouse_apply(SourceMouse *m, float *yaw_deg, float *pitch_deg, float mouse_x, float mouse_y);
float scale_fov_by_width_ratio(float fovDegrees, float ratio);

// collision.c: vertical capsule vs boxes (colliders_build) and the cave's shell (shell.c)
float capsule_box(Vector3 feet, float eye_h, float r, const Collider *b, Vector3 *n);
void resolve_body(Vector3 *feet, float eye_h, const Scene *s, Vector3 *vel, int *ground);
int move_body(Scene *s, Vector3 delta);
int ground_probe(Scene *s);
int body_free(const Scene *s, Vector3 feet, float eye_h);
void colliders_build(Scene *s);
int torch_clear(const Scene *s, Vector3 q);   // the flame is radius off every solid

// shell.c: the Grotte Chauvet from chauvet_plan.h and the chamber table
void shell_build(Scene *s);
int shell_inside(const Shell *sh, Vector2 p);
int shell_heights(const Shell *sh, float x, float z, float *floor_y, float *ceil_y);   // triangle or -1
float shell_wall(const Shell *sh, float x, float z, float r, Vector2 *n);  // nearest wall within r (negative: behind it)

// exit.c: the way out (boxes over the plan's shaft hole), built after shell_build
void exit_build(Scene *s);
float exit_day(const Scene *s, Vector3 p);      // 0 in the cave .. 1 in the open

// ladder.c: the ladder's rules. Returns 1 while the ladder owns the body this tick (no movement tick).
int ladder_tick(Scene *s, enum KEYBINDS keys, enum KEYBINDS pressed);
int ladder_hint(const Scene *s);                // 0 none, 1 "W climbs", 2 "S goes down", 3 "W: down the shaft"
void movement_reset(Scene *s);
const Colliders *solids_of(const Scene *s);     // the boxes of the zone he is in

// cave.c: fills s->world.tris (allocated on first call, reused after) and face_refl from s->spec.
void generate_world(Scene *s);

// text.c: the article as glyph meshes and glyph instances.
void text_init(Scene *s);      // parse the two fonts, extrude every glyph the article uses, upload the glyph trees
void fit_layout(Scene *s);     // camera fit, line wrap, glyph instances and their top-level tree for this screen
void text_frame(Scene *s, float scroll);   // this frame's page offset and window band

// bvh.c
void bvh_build(Bvh *b, const Tri *tris, int n);  // allocates on first call; sets nodes, order, depth, build_ms
void bvh_upload(Bvh *b, const Tri *tris, int n); // (re)creates node_tex and tri_tex; unloads old ones

// vgi.c
void vgi_build(Scene *s);      // weld the corners, (re)create the vertex light and its maps
void vgi_reset(Scene *s);      // drop the accumulated light, restarting the sweep
void vgi_frame(Scene *s);      // trace one budget slice of vertices; nothing once every vertex is done
void vgi_bind(Scene *s);       // bind the vertex light and the corner map for the world pass
void vgi_draw_world(Scene *s); // world draw with the per-vertex light interpolated in the vertex shader
void vgi_draw_depth(Scene *s); // depth prepass from the same vertex shader, so EQUAL depth matches

// light.c: work list item 3's light grid, fed by the fire's tongues (the L key).
void light_build(Scene *s);   // lay out the cell grid and upload the light textures
void light_update(Scene *s);  // the tongues' positions and flicker, re-uploaded each frame while L is on
void light_bind(Scene *s);    // publish the grid constants once, hand both textures to their units

// ris.c: work list item 9, the many-light reservoir chain behind the L toggle's lights.
int ris_init_programs(Scene *s);   // compile the three reservoir passes on first use
void ris_reset(Scene *s);          // drop the temporal reservoir after a toggle, scene change or resize
void ris_frame(Scene *s, Matrix vp, Vector3 eye);  // build this frame's reservoir, bind it for the screen
void init_ris_programs(Scene *s);  // compile the two RIS screen programs on first use

// draw.c
RenderTexture2D load_color_target(int w, int h, int fmt);  // colour-only FBO, no depth
void draw_hud(const Scene *s);
void ensure_letters(Scene *s);     // compile the letters pass's variant for the current settings, once
void draw_letters(Scene *s, Matrix vp);  // the walking view's primary-ray letters, after the world
void init_shaders(Scene *s);
void init_world_meshes(Scene *s);  // unloads any previous world models first
void bind_trace_data(Scene *s);    // per frame: node/tri textures to their units, mode and count uniforms
void draw_world(Scene *s, Camera3D cam, enum LitPass pass);
void svgf_reset(Scene *s);         // drop accumulated history after a setting or scene change
void temporal_accumulate(Scene *s, Matrix vp, Vector3 eye);  // reproject + blend one SVGF frame
void ensure_taa_targets(Scene *s); // full-res frame target + two history slots, following the window
void taa_reset(Scene *s);          // drop the TAA history after a toggle, scene change or resize
void taa_jitter_projection(Scene *s);  // offset this frame's projection by a Halton sample
void taa_resolve(Scene *s, Matrix vp, Vector3 eye);  // reproject + clamp + blend one TAA frame
void taa_blit(Scene *s);           // resolved frame to the screen, before the HUD
// work list item 12: X modes 2 and 3
void init_taa_mode_programs(Scene *s, int mode);  // compile a new resolve on the first press that selects it
void taa_resolve2(Scene *s, Matrix vp, Vector3 eye);     // variance clip in YCoCg + Catmull-Rom history
void taa_resolve_msaa(Scene *s, Matrix vp, Vector3 eye); // MSAA frame, geometry edges stay current
int ensure_msaa_target(Scene *s);  // 4x MSAA colour + depth renderbuffers; 0 = the driver refused
void taa_msaa_resolve(Scene *s);   // blit colour and depth from the MSAA target into taa_cur
void init_reflect_programs(Scene *s);  // work list item 8: compile the mirror screen passes on first use
int reflections_on(const Scene *s);    // 1 while the M toggle can actually draw a mirror ray

// noise.c
void blue_noise_build(unsigned char *out8, unsigned char *out_rgba);  // legacy byte map + two packed 16-bit rank maps

// main.c
void load_scene_preset(Scene *s, int preset);  // generate, build, upload, mesh

// perf.c
void perf_init(Perf *p);
void perf_frame(Perf *p);
void perf_begin_gpu(void);
void perf_end_gpu(void);
void perf_draw(const Perf *p);

#endif // GAME_H
