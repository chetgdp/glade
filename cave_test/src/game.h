// game.h
// the master header: includes scene.h and default.h, declares g and cross-file prototypes.
#ifndef GAME_H
#define GAME_H

#include "scene.h"
#include "default.h"

// THE piece of data that we are operating on
extern Scene g;

// init.c
void InitGame(void);           // fonts, layout, meshes and shaders
void fit_layout(Scene *s);     // camera fit, line wrap and sheet geometry for the current screen size

// update.c
void sample_input(Scene *s);
void tick(Scene *s);           // one 64 Hz step: scroll, flicker, embers, camera sway
float noise1(float x);

// draw.c
void init_gpu(Scene *s);
void draw_mask(const Scene *s, float scroll);   // the visible window of the article into the sheet mask
void draw_frame(const Scene *s, float alpha);

#endif // GAME_H
