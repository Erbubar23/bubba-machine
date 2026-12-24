/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — PIANO (ENG_PIANO): dos cuerdas por nota que leen la onda de su zona del teclado,
 * de brillante a oscura en cuatro momentos, más el martillo, el cuerpo y los apagadores.
 * Cada voz vive en el pool compartido (core/bm_vpool.h, VP_PIANO); las ondas, en la flash. */
#ifndef BM_PIANO_H
#define BM_PIANO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BM_PIANO_ZONES 7
typedef struct { uint8_t bits; uint16_t off; } bm_piano_zone;   /* 1 << bits muestras por ciclo; las cuatro ondas, seguidas desde off */
extern const bm_piano_zone bm_piano_zones[BM_PIANO_ZONES];
extern const int16_t bm_piano_rom[];                             /* tools/gen_piano.py */

void  bm_piano_start(int voice, int note, float vel, int legato, const uint8_t *prm, const uint8_t mac[4]);
void  bm_piano_release(int voice);
int   bm_piano_render(int voice, const uint8_t *prm, const uint8_t mac[4], float *out, int n);   /* 1 suena, 0 terminó, -1 se saneó */
float bm_piano_level(int voice);

#ifdef __cplusplus
}
#endif

#endif
