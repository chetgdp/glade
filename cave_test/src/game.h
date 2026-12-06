// game.h
// the master header: includes scene.h and default.h, declares g and cross-file prototypes.
#ifndef GAME_H
#define GAME_H

#include "scene.h"
#include "default.h"

// THE piece of data that we are operating on
extern Scene g;

// init.c
void InitGame(void);           // derived values, the letter mask, meshes and shaders

// update.c
void sample_input(Scene *s);
void tick(Scene *s);           // one 64 Hz step: flicker, embers, camera sway
float noise1(float x);         // value noise, 0..1

// draw.c
void draw_frame(const Scene *s, float alpha);
void init_gpu(Scene *s);

#endif // GAME_H
