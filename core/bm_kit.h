/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — la batería acústica: 10 golpes grabados que tocan los modelos ACOUSTIC de la BR-8.
 * Los sube el usuario desde la web (web/control_kit.js) o tools/fm1/kit.py: su imagen va a la zona
 * BM_KIT_LO..BM_KIT_HI. El firmware puede traer golpes de fábrica (core/gen/bm_kit_rom.c,
 * tools/gen_kit.py --fabrica) y un golpe vacío del usuario deja el de fábrica; hoy no trae ninguno
 * (pedido del usuario, 2026-10-26: cada uno carga los suyos).
 *
 * Imagen (little-endian):
 *   0   "BMK1"  · 4 largo total · 8 crc32 de los bytes [12, largo)
 *   12  golpes (10) · 3 ceros
 *   16  10 entradas de 20 bytes: nombre (6, ASCII con espacios) · flags (1: bucle, 2: 8 bits mu-law)
 *       · 0 · Hz (u16) · bloque del bucle (u16) · desde dónde (u32, desde el inicio) · muestras (u32)
 *   256 los datos.
 * Datos de 4 bits (IMA ADPCM): bloques de 256 bytes = predictor (i16), índice (u8), 0 y 504 muestras
 * (el nibble bajo primero). El estado sigue de un bloque al otro; cada cabecera lo repite, así un
 * bucle puede volver al principio de cualquier bloque. Datos de 8 bits: una muestra mu-law por byte
 * (G.711), y el bucle cuenta en bloques de 504 muestras igual. */
#ifndef BM_KIT_H
#define BM_KIT_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BM_KIT_SLOTS     10
#define BM_KIT_HDR       256u
#define BM_KIT_BLOCK     256u
#define BM_KIT_PER_BLOCK 504u
#define BM_KIT_F_LOOP    0x01u
#define BM_KIT_F_ULAW    0x02u

typedef struct {
    const uint8_t *data;          /* el primer bloque */
    uint32_t n;                   /* muestras; 0 = no hay */
    uint16_t hz, loop_blk;
    uint8_t flags, user;          /* user: viene de la zona del usuario */
    char name[7];
} bm_kit_slot;

extern const uint8_t bm_kit_rom[];
extern const uint32_t bm_kit_rom_len;

/* Una imagen sana (magia, largo y crc, entradas dentro de la imagen). */
bool bm_kit_valid(const uint8_t *img, uint32_t cap);
/* Los golpes que suenan: los de user (si es válida) y, donde no hay, los de fábrica. NULL = solo
 * fábrica. Sube bm_kit_gen: las voces que tocaban la imagen de antes se callan. */
void bm_kit_use(const uint8_t *user, uint32_t cap);
const bm_kit_slot *bm_kit_get(int i);
extern volatile uint32_t bm_kit_gen;

/* Lectura de un golpe, muestra a muestra (las voces de bm_drums.cpp). */
typedef struct {
    const bm_kit_slot *s;
    uint32_t i;                   /* la muestra que sigue */
    int32_t pred;
    uint8_t idx;
} bm_kit_rd;

void bm_kit_rd_start(bm_kit_rd *r, const bm_kit_slot *s);
/* La muestra que sigue, en ±32767. Al final: vuelve al bucle o devuelve 0 con *end = 1. */
int32_t bm_kit_rd_next(bm_kit_rd *r, int *end);

#ifdef __cplusplus
}
#endif

#endif
