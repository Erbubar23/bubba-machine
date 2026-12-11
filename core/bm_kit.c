/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — la batería acústica (core/bm_kit.h). */
#include <string.h>
#include "bm_kit.h"
#include "bm_util.h"

static const int16_t PASO[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73,
    80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
    544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499,
    2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t INDICE[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static bm_kit_slot slot_[BM_KIT_SLOTS];
volatile uint32_t bm_kit_gen;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t data_len(uint8_t flags, uint32_t n)
{
    if (flags & BM_KIT_F_ULAW) return n;
    return (n + BM_KIT_PER_BLOCK - 1u) / BM_KIT_PER_BLOCK * BM_KIT_BLOCK;
}

bool bm_kit_valid(const uint8_t *img, uint32_t cap)
{
    if (!img || cap < BM_KIT_HDR || memcmp(img, "BMK1", 4)) return false;
    uint32_t len = rd32(img + 4);
    if (len < BM_KIT_HDR || len > cap || img[12] != BM_KIT_SLOTS) return false;
    if (bm_crc32(0, img + 12, len - 12) != rd32(img + 8)) return false;
    for (int i = 0; i < BM_KIT_SLOTS; i++) {
        const uint8_t *e = img + 16 + 20 * i;
        uint32_t off = rd32(e + 12), n = rd32(e + 16);
        if (!n) continue;
        uint16_t hz = rd16(e + 8);
        if (hz < 8000u || hz > 48000u || off < BM_KIT_HDR || off > len || data_len(e[6], n) > len - off) return false;
        if ((e[6] & BM_KIT_F_LOOP) && (uint32_t)rd16(e + 10) * BM_KIT_PER_BLOCK >= n) return false;
    }
    return true;
}

static void load(const uint8_t *img, bool user)
{
    for (int i = 0; i < BM_KIT_SLOTS; i++) {
        const uint8_t *e = img + 16 + 20 * i;
        uint32_t n = rd32(e + 16);
        if (!n) continue;
        bm_kit_slot *s = &slot_[i];
        s->data = img + rd32(e + 12); s->n = n;
        s->hz = rd16(e + 8); s->loop_blk = rd16(e + 10); s->flags = e[6]; s->user = user;
        memcpy(s->name, e, 6); s->name[6] = 0;
        for (int k = 5; k >= 0 && s->name[k] == ' '; k--) s->name[k] = 0;
    }
}

void bm_kit_use(const uint8_t *user, uint32_t cap)
{
    bm_kit_gen++;                                       /* las voces que tocaban lo de antes se callan */
    memset(slot_, 0, sizeof slot_);
    if (bm_kit_valid(bm_kit_rom, bm_kit_rom_len)) load(bm_kit_rom, false);
    if (user && bm_kit_valid(user, cap)) load(user, true);
    bm_kit_gen++;
}

const bm_kit_slot *bm_kit_get(int i) { return (i >= 0 && i < BM_KIT_SLOTS && slot_[i].n) ? &slot_[i] : NULL; }

void bm_kit_rd_start(bm_kit_rd *r, const bm_kit_slot *s)
{
    memset(r, 0, sizeof *r);
    r->s = s;
}

static int32_t ulaw(uint8_t u)
{
    u = (uint8_t)~u;
    int32_t t = ((u & 0x0F) << 3) + 0x84;
    t <<= (u & 0x70) >> 4;
    return (u & 0x80) ? 0x84 - t : t - 0x84;
}

int32_t bm_kit_rd_next(bm_kit_rd *r, int *end)
{
    const bm_kit_slot *s = r->s;
    if (!s || !s->n) { *end = 1; return 0; }
    if (r->i >= s->n) {
        if (!(s->flags & BM_KIT_F_LOOP)) { *end = 1; return 0; }
        r->i = (uint32_t)s->loop_blk * BM_KIT_PER_BLOCK;
    }
    uint32_t i = r->i++;
    if (s->flags & BM_KIT_F_ULAW) return ulaw(s->data[i]);
    uint32_t b = i / BM_KIT_PER_BLOCK, k = i - b * BM_KIT_PER_BLOCK;
    const uint8_t *blk = s->data + b * BM_KIT_BLOCK;
    if (k == 0) { r->pred = (int16_t)rd16(blk); r->idx = blk[2] > 88 ? 88 : blk[2]; }   /* se lee en orden: el estado de cada bloque */
    uint8_t byte = blk[4 + k / 2];
    int code = (k & 1) ? byte >> 4 : byte & 15;
    int32_t st = PASO[r->idx], d = st >> 3;
    if (code & 1) d += st >> 2;
    if (code & 2) d += st >> 1;
    if (code & 4) d += st;
    int32_t p = (code & 8) ? r->pred - d : r->pred + d;
    r->pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    int ix = r->idx + INDICE[code & 7];
    r->idx = (uint8_t)(ix < 0 ? 0 : ix > 88 ? 88 : ix);
    return r->pred;
}
