// game.h
// the master header: includes scene.h and default.h, declares g and cross-file prototypes.
#ifndef GAME_H
#define GAME_H

#include "scene.h"
#include "default.h"

// THE piece of data that we are operating on
extern Scene g;

// init.c
void InitGame(void);

// update.c
void sample_input(Scene *s);
void update_fov(Scene *s);
void move_tick(Scene *s, enum KEYBINDS down, enum KEYBINDS pressed);
Vector3 eye_of(const Player *p);
Vector3 look_dir(float yaw, float pitch);
void source_mouse_delta(SourceMouse *m, float inmousex, float inmousey, float *out_x, float *out_y);
void source_mouse_scale(SourceMouse *m, float *x, float *y);
void source_mouse_apply(SourceMouse *m, float *yaw_deg, float *pitch_deg, float mouse_x, float mouse_y);
float scale_fov_by_width_ratio(float fovDegrees, float ratio);

// collision.c
float capsule_box(Vector3 feet, float eye_h, float r, const Building *b, Vector3 *n);
void resolve_body(Vector3 *feet, float eye_h, const Buildings *bs, Vector3 *vel, int *ground);
int move_body(Scene *s, Vector3 delta);
int ground_probe(Scene *s);
int body_free(const Scene *s, Vector3 feet, float eye_h);

// generate.c: fills s->world.tris (allocated on first call, reused after) and s->buildings from s->spec.
void generate_world(Scene *s);

// bvh.c
void bvh_build(Bvh *b, const Tri *tris, int n);  // allocates on first call; sets nodes, order, depth, build_ms
void bvh_upload(Bvh *b, const Tri *tris, int n); // (re)creates node_tex and tri_tex; unloads old ones

// draw.c
void draw_hud(const Scene *s);
void init_shaders(Scene *s);
void init_world_meshes(Scene *s);  // unloads any previous world models first
void bind_trace_data(Scene *s);    // per frame: node/tri textures to their units, mode and count uniforms
void draw_world(Scene *s, Camera3D cam, enum LitPass pass);
void svgf_reset(Scene *s);         // drop accumulated history after a setting or scene change
void temporal_accumulate(Scene *s, Matrix vp, Vector3 eye);  // reproject + blend one SVGF frame

// noise.c
void blue_noise_build(unsigned char *out8, unsigned char *out_rgba);  // legacy byte map + two packed 16-bit rank maps

// main.c
void load_scene_preset(Scene *s, int preset);  // generate, build, upload, mesh, respawn

// perf.c
void perf_init(Perf *p);
void perf_frame(Perf *p);
void perf_begin_gpu(void);
void perf_end_gpu(void);
void perf_draw(const Perf *p);

#endif // GAME_H
