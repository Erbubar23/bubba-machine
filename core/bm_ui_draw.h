/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — lo que comparten core/bm_ui_draw.c y las caras de las máquinas (core/bm_faces.c). */
#ifndef BM_UI_DRAW_H
#define BM_UI_DRAW_H

#include "bm_app.h"
#include "bm_gfx.h"
#include "bm_mach.h"

/* bm_ui_draw.c */
void  ui_control(bm_gfx *g, const bm_app *a, int eng, const bxp *P, int k, int y, bool on);   /* una perilla con su nombre y su valor */
void  ui_picture(bm_gfx *g, const bm_app *a, int y0, int h);                                  /* el dibujo de la página */
float ui_lfo_at(const bm_app *a, int eng, const uint8_t *p, float x);
float ui_lfo_now(const bm_gfx *g, const bm_app *a, int eng);

/* bm_faces.c */
typedef struct { uint8_t cols; uint16_t op[6]; } bm_alg_map;
extern const bm_alg_map bm_alg_maps[32];
bool face_draw(bm_gfx *g, const bm_app *a);        /* CUERDA, MODAL, PIANO y BX-7: su cara; false si la página es de las comunes */
void face_key(bm_gfx *g, const char *name, const char *val, int pct, int k, int y, int h, bool on, bool hot);

#endif
