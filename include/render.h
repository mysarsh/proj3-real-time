#ifndef RENDER_H
#define RENDER_H

#include "sim.h"

void render_gl_init(Simulation *sim, int win_w, int win_h);
void render_gl_display(void);
void render_gl_reshape(int w, int h);
void render_gl_timer(int value);

// Optional UI controls (registered in main.c)
void render_gl_keyboard(unsigned char key, int x, int y);
void render_gl_special(int key, int x, int y);

#endif
