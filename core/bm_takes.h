/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — biblioteca de tomas del sampler (DISENO_3.0, Grabadora).
 *
 * 100 KiB de flash compartidos con los snapshots del usuario (core/bm_snap.h): las tomas se ubican
 * desde abajo y los snapshots desde arriba. Hasta 3 s por toma (la RAM). Cada toma ocupa sectores seguidos:
 * cabecera de 128 B al inicio del primero y el audio detrás (8 bit a 16 kHz). Se
 * reproducen directo desde la flash (XIP). La cabecera se escribe al final (commit). */
#ifndef BM_TAKES_H
#define BM_TAKES_H

#include "bm_store.h"

#define BM_TAKE_SECTORS   ((BM_TAKE_HI - BM_TAKE_LO) / BM_SECTOR)
#define BM_TAKE_F_ADPCM   0x01u   /* 4-bit IMA-ADPCM en bloques de 256 B (504 muestras/bloque, igual que bm_kit) */
#define BM_ADPCM_BLK      256u
#define BM_ADPCM_PER_BLK  504u
#define BM_SMP_REC_RATE   24000u  /* grabación ADPCM en vivo: 24 kHz (hasta 4.03 s/toma en 48 KiB de RAM) */
#define BM_SMP_ADPCM_MAX  ((BM_SMP_REC_MAX / BM_ADPCM_BLK) * BM_ADPCM_PER_BLK)

typedef struct {
    uint8_t valid, id;          /* id 0..BM_TAKES-1: TOMA 01..08 */
    uint8_t nmarks, gain;       /* cortes (0 = 8 iguales) · ganancia, 64 = 0 dB */
    uint16_t bpm_x10;           /* tempo al grabar */
    uint8_t bars;
    uint8_t flags;              /* 0 = PCM 8-bit clásico, BM_TAKE_F_ADPCM = IMA-ADPCM 4-bit */
    uint16_t rate;              /* frecuencia en Hz (16000 clásico, 24000/32000 ADPCM) */
    uint8_t sector, nsect;      /* dónde vive */
    uint32_t len;               /* muestras */
    uint32_t data_bytes;        /* bytes reales en flash (len en PCM, bloques*256 en ADPCM) */
    uint32_t marks[BM_SLICES];
    const int8_t *data;         /* XIP */
} bm_take;

/* Codificador y decodificador IMA-ADPCM de 4 bits en bloques de 256 B (504 muestras por bloque) */
typedef struct {
    int32_t pred;
    uint8_t idx, half;
    uint16_t in_blk;
    uint32_t bytes;
} bm_adpcm_enc;

/* Lector con memoria: guarda la ventana de 32 muestras que se está leyendo, las dos orillas de la
 * anterior (interpolar lee i e i+1, que pueden caer en ventanas distintas) y el estado al empezar cada
 * ventana del bloque, para ir hacia atrás sin decodificar el bloque desde el principio. */
#define BM_ADPCM_WIN  32
#define BM_ADPCM_NWIN 16                        /* 504 muestras por bloque: 15 ventanas y 24 muestras */
typedef struct {
    const uint8_t *src;
    uint32_t blk, edge_pos[2];
    int16_t win[BM_ADPCM_WIN], edge[2];
    int16_t cp_pred[BM_ADPCM_NWIN];
    uint8_t cp_idx[BM_ADPCM_NWIN];
    uint8_t ncp, w;                             /* estados guardados del bloque; ventana en win */
} bm_adpcm_dec;

void    bm_adpcm_enc_init(bm_adpcm_enc *e);
bool    bm_adpcm_enc_sample(bm_adpcm_enc *e, uint8_t *dst, uint32_t cap, int16_t s);
void    bm_adpcm_dec_init(bm_adpcm_dec *d);
int32_t bm_adpcm_at(const uint8_t *data, uint32_t len, uint8_t flags, uint32_t pos, bm_adpcm_dec *st);
uint32_t bm_take_data_bytes(uint8_t flags, uint32_t samples);

typedef const uint8_t *(*bm_map_fn)(void *user, uint32_t addr);

/* Lee la biblioteca. Devuelve cuántas tomas válidas hay (tk[id].valid). */
int  bm_takes_scan(const bm_flash_ops *f, bm_map_fn map, void *mu, bm_take tk[BM_TAKES]);
/* Bytes (muestras en 8-bit) que caben en la toma más grande que se puede grabar ahora (hueco contiguo). */
uint32_t bm_takes_room(const bm_take tk[BM_TAKES]);
/* Bytes libres en total (para la barra de memoria). */
uint32_t bm_takes_free(const bm_take tk[BM_TAKES]);
uint32_t bm_takes_len(const bm_take tk[BM_TAKES]);    /* bytes que ocupan las tomas (tope: BM_TAKES_MAX_LEN) */
/* Guarda una toma nueva (8-bit PCM clásica). Devuelve su id, o -1 si no cabe o falla la flash. */
int  bm_takes_write(const bm_flash_ops *f, bm_map_fn map, void *mu, bm_take tk[BM_TAKES],
                    const int8_t *data, uint32_t len, uint16_t bpm_x10, uint8_t bars);
/* Guarda una toma con formato y frecuencia explícitos (PCM 8-bit o IMA-ADPCM 4-bit @ 24/32 kHz). */
int  bm_takes_write_ex(const bm_flash_ops *f, bm_map_fn map, void *mu, bm_take tk[BM_TAKES],
                       const uint8_t *data, uint32_t data_bytes, uint32_t samples, uint8_t flags, uint16_t rate,
                       uint16_t bpm_x10, uint8_t bars);
/* Reescribe la cabecera (cortes, BPM, compases, ganancia). scratch: 4 KiB prestados. */
int  bm_takes_update(const bm_flash_ops *f, bm_take *t, uint8_t *scratch);
int  bm_takes_erase(const bm_flash_ops *f, bm_take *t);
/* Búfer temporal compartido (>= 5120 B, alineado a 4) para bm_slice_onsets: evita 5 KiB en BSS. */
void bm_takes_set_scratch(void *buf);
/* Cortes en los ataques (golpes o sílabas). min_gap: muestras mínimas entre cortes; sens 0..127. */
int  bm_slice_onsets(const int8_t *d, uint32_t len, uint32_t min_gap, int sens, uint32_t out[BM_SLICES]);
int  bm_slice_onsets_ex(const uint8_t *d, uint32_t len, uint8_t flags, uint16_t rate, uint32_t min_gap, int sens, uint32_t out[BM_SLICES]);
/* sectores de la zona que ocupan las tomas (used[BM_TAKE_SECTORS], sin los sonidos) */
void bm_takes_used(const bm_take tk[BM_TAKES], uint8_t *used);
/* Borra toda la zona (al pasar de 0.2 a 0.3). */
int  bm_takes_format(const bm_flash_ops *f);

#endif
