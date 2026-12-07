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

// draw.c
void draw_building(const Building *b);
void draw_pads(const JumpPads *ps);
void draw_hud(const Scene *s);
void init_shaders(Scene *s);
void ensure_half_target(Scene *s);
void blur_half_target(Scene *s);
void draw_world(Scene *s, Camera3D cam, int mode);
// Texture unit for the half-resolution bounce; nothing else in this scene binds past unit 0.
#define HALF_UNIT 3

// perf.c
void perf_init(Perf *p);
void perf_frame(Perf *p);
void perf_begin_gpu(void);
void perf_end_gpu(void);
void perf_draw(const Perf *p);

#endif // GAME_H
