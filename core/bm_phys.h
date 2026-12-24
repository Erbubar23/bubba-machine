/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — motores de modelado físico inspirados en Plaits (Mutable Instruments, MIT):
 *   CUERDA (ENG_STRING): cuerda por guía de onda con excitador pluck/pick/mallet/bow y dispersión.
 *   MODAL  (ENG_MODAL):  banco resonador modal de hasta 16 modos (marimba, campanas, placas).
 * Cada voz vive en el pool compartido (core/bm_vpool.h, <= 984 bytes, VP_PHYS), a Fs/2 con
 * sobremuestreo lineal 2x para bajo consumo de CPU y rango grave extendido en el FM-1. */
#ifndef BM_PHYS_H
#define BM_PHYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void  bm_phys_start(int voice, int eng, int note, float vel, int legato, const uint8_t *prm, const uint8_t mac[4]);
void  bm_phys_release(int voice);
int   bm_phys_render(int voice, int eng, const uint8_t *prm, const uint8_t mac[4], float *out, int n);
float bm_phys_level(int voice);

#ifdef __cplusplus
}
#endif

#endif
