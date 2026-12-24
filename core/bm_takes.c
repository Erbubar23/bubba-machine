/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — biblioteca de tomas en flash. */
#include <string.h>
#include "bm_takes.h"
#include <math.h>
#include "bm_util.h"
#include "bm_snap.h"

#define TAKE_MAGIC 0x34544D42u   /* "BMT4": 16 cortes (las de "BMT3" ya no se leen) */

static void put32(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

static const int16_t IMA_STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73,
    80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
    544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499,
    2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t IMA_IDX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

uint32_t bm_take_data_bytes(uint8_t flags, uint32_t samples)
{
    if (!samples) return 0;
    if (flags & BM_TAKE_F_ADPCM) return ((samples + BM_ADPCM_PER_BLK - 1u) / BM_ADPCM_PER_BLK) * BM_ADPCM_BLK;
    return samples;
}

void bm_adpcm_enc_init(bm_adpcm_enc *e)
{
    memset(e, 0, sizeof *e);
}

bool bm_adpcm_enc_sample(bm_adpcm_enc *e, uint8_t *dst, uint32_t cap, int16_t s)
{
    if (e->in_blk == 0) {
        uint32_t boff = e->bytes;
        if (boff + BM_ADPCM_BLK > cap) return false;
        dst[boff + 0] = (uint8_t)(e->pred & 0xFF);
        dst[boff + 1] = (uint8_t)((e->pred >> 8) & 0xFF);
        dst[boff + 2] = e->idx;
        dst[boff + 3] = 0;
        memset(dst + boff + 4, 0, BM_ADPCM_BLK - 4);
    }
    int32_t st = IMA_STEP[e->idx];
    int32_t diff = (int32_t)s - e->pred;
    int code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    int32_t delta = st >> 3;
    if (diff >= st) { code |= 4; diff -= st; delta += st; }
    st >>= 1;
    if (diff >= st) { code |= 2; diff -= st; delta += st; }
    st >>= 1;
    if (diff >= st) { code |= 1; delta += st; }
    int32_t p = (code & 8) ? e->pred - delta : e->pred + delta;
    e->pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    int ix = (int)e->idx + IMA_IDX[code & 7];
    e->idx = (uint8_t)(ix < 0 ? 0 : ix > 88 ? 88 : ix);
    uint32_t byte_at = e->bytes + 4u + (e->in_blk >> 1);
    if (e->in_blk & 1u) dst[byte_at] |= (uint8_t)(code << 4);
    else dst[byte_at] = (uint8_t)(code & 15);
    if (++e->in_blk >= BM_ADPCM_PER_BLK) {
        e->in_blk = 0;
        e->bytes += BM_ADPCM_BLK;
    }
    return true;
}

void bm_adpcm_dec_init(bm_adpcm_dec *d)
{
    memset(d, 0, sizeof *d);
    d->blk = 0xFFFFFFFFu;
}

static inline void ima_step(int32_t *pred, uint8_t *idx, int code)
{
    int32_t st = IMA_STEP[*idx], d = st >> 3;
    if (code & 1) d += st >> 2;
    if (code & 2) d += st >> 1;
    if (code & 4) d += st;
    int32_t p = (code & 8) ? *pred - d : *pred + d;
    *pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    int ix = (int)*idx + IMA_IDX[code & 7];
    *idx = (uint8_t)(ix < 0 ? 0 : ix > 88 ? 88 : ix);
}

int32_t bm_adpcm_at(const uint8_t *data, uint32_t len, uint8_t flags, uint32_t pos, bm_adpcm_dec *st)
{
    if (!data || pos >= len) return 0;
    if (!(flags & BM_TAKE_F_ADPCM)) return (int32_t)(int8_t)data[pos] << 8;
    bm_adpcm_dec loc;
    if (!st) { bm_adpcm_dec_init(&loc); st = &loc; }
    if (st->src == data) {
        if (st->edge_pos[0] == pos) return st->edge[0];
        if (st->edge_pos[1] == pos) return st->edge[1];
    }
    uint32_t blk = pos / BM_ADPCM_PER_BLK, k = pos - blk * BM_ADPCM_PER_BLK;
    uint32_t w = k / BM_ADPCM_WIN;
    bool same = st->src == data && st->blk == blk;
    if (!same || st->w != w) {
        const uint8_t *b = data + blk * BM_ADPCM_BLK;
        if (st->src == data) {                                  /* las orillas de la ventana que se va */
            uint32_t p0 = st->blk * BM_ADPCM_PER_BLK + (uint32_t)st->w * BM_ADPCM_WIN;
            uint32_t n = st->w == BM_ADPCM_NWIN - 1 ? BM_ADPCM_PER_BLK - (BM_ADPCM_NWIN - 1) * BM_ADPCM_WIN : BM_ADPCM_WIN;
            st->edge_pos[0] = p0; st->edge[0] = st->win[0];
            st->edge_pos[1] = p0 + n - 1; st->edge[1] = st->win[n - 1];
        } else st->edge_pos[0] = st->edge_pos[1] = 0xFFFFFFFFu;
        if (!same) {
            st->src = data; st->blk = blk;
            st->cp_pred[0] = (int16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
            st->cp_idx[0] = b[2] > 88 ? 88 : b[2];
            st->ncp = 1;
        }
        uint32_t c = w < st->ncp ? w : st->ncp - 1u;
        int32_t pred = st->cp_pred[c];
        uint8_t idx = st->cp_idx[c];
        for (; c <= w; c++) {
            uint32_t at = c * BM_ADPCM_WIN, n = BM_ADPCM_PER_BLK - at;
            if (n > BM_ADPCM_WIN) n = BM_ADPCM_WIN;
            for (uint32_t i = 0; i < n; i++) {
                uint8_t byte = b[4 + ((at + i) >> 1)];
                ima_step(&pred, &idx, ((at + i) & 1u) ? (byte >> 4) : (byte & 15));
                st->win[i] = (int16_t)pred;
            }
            if (c + 1 < BM_ADPCM_NWIN && c + 1 == st->ncp) {
                st->cp_pred[c + 1] = (int16_t)pred; st->cp_idx[c + 1] = idx;
                st->ncp++;
            }
        }
        st->w = (uint8_t)w;
    }
    return st->win[k - w * BM_ADPCM_WIN];
}

static uint32_t sec_addr(int s) { return BM_TAKE_LO + (uint32_t)s * BM_SECTOR; }
static int sectors_for(uint32_t data_bytes) { return (int)((BM_TAKE_HDR + data_bytes + BM_SECTOR - 1) / BM_SECTOR); }

/* cabecera: magic 4 | id 1 | nmarks 1 | gain 1 | bars 1 | bpm 2 | flags 1 | rate_k 1 | len 4 | marks 16x4 | crc 4 | relleno */
#define HDR_CRC (16 + 4 * BM_SLICES)
static void make_hdr(uint8_t h[BM_TAKE_HDR], const bm_take *t, const void *data, uint32_t data_bytes)
{
    memset(h, 0xFF, BM_TAKE_HDR);
    put32(h, TAKE_MAGIC);
    h[4] = t->id; h[5] = t->nmarks; h[6] = t->gain; h[7] = t->bars;
    h[8] = (uint8_t)t->bpm_x10; h[9] = (uint8_t)(t->bpm_x10 >> 8);
    h[10] = t->flags;
    h[11] = (uint8_t)(t->rate ? t->rate / 1000u : 0u);
    put32(h + 12, t->len);
    for (int i = 0; i < BM_SLICES; i++) put32(h + 16 + 4 * i, i < t->nmarks ? t->marks[i] : 0);
    /* 0.11: el CRC-32 protege cabecera [4..HDR_CRC) + audio (read_take acepta también el CRC solo de audio de tomas viejas) */
    uint32_t crc = bm_crc32(0, h + 4, HDR_CRC - 4);
    crc = bm_crc32(crc, data, data_bytes);
    put32(h + HDR_CRC, crc);
}

static int program_span(const bm_flash_ops *f, uint32_t a, const uint8_t *src, uint32_t n)
{
    while (n) {
        uint32_t room = BM_PAGE - (a & (BM_PAGE - 1));
        uint32_t k = n < room ? n : room;
        if (f->program(a, src, k)) return -1;
        a += k; src += k; n -= k;
    }
    return 0;
}

static int read_take(const bm_flash_ops *f, bm_map_fn map, void *mu, int sec, bm_take *t)
{
    uint8_t h[HDR_CRC + 4];
    memset(t, 0, sizeof *t);
    if (f->read(sec_addr(sec), h, sizeof h)) return -1;
    uint32_t len = get32(h + 12);
    uint8_t flags = h[10];
    uint16_t rate = h[11] ? (uint16_t)((uint32_t)h[11] * 1000u) : (uint16_t)BM_SMP_RATE;
    uint32_t max_samp = (flags & BM_TAKE_F_ADPCM) ? BM_SMP_ADPCM_MAX : BM_SMP_REC_MAX;
    if (get32(h) != TAKE_MAGIC || h[4] >= BM_TAKES || !len || len > max_samp || h[5] > BM_SLICES) return -1;
    if (rate < 8000u || rate > 48000u) return -1;
    uint32_t dbytes = bm_take_data_bytes(flags, len);
    if (dbytes > BM_SMP_REC_MAX) return -1;
    int ns = sectors_for(dbytes);
    if (sec + ns > (int)BM_TAKE_SECTORS) return -1;
    const uint8_t *d = map ? map(mu, sec_addr(sec) + BM_TAKE_HDR) : NULL;
    if (!d) return -1;
    uint32_t want = get32(h + HDR_CRC);
    uint32_t crc_full = bm_crc32(bm_crc32(0, h + 4, HDR_CRC - 4), d, dbytes);
    if (crc_full != want && bm_crc32(0, d, dbytes) != want) return -1;
    t->valid = 1; t->id = h[4]; t->nmarks = h[5]; t->gain = h[6] ? h[6] : 64; t->bars = h[7];
    t->flags = flags; t->rate = rate;
    t->bpm_x10 = (uint16_t)(h[8] | h[9] << 8);
    if (t->bpm_x10 < 400 || t->bpm_x10 > 2400) t->bpm_x10 = 0;
    t->len = len; t->data_bytes = dbytes; t->sector = (uint8_t)sec; t->nsect = (uint8_t)ns; t->data = (const int8_t *)d;
    for (int i = 0; i < t->nmarks; i++) {
        t->marks[i] = get32(h + 16 + 4 * i);
        if (t->marks[i] >= len || (i && t->marks[i] <= t->marks[i - 1])) { t->nmarks = (uint8_t)i; break; }
    }
    return 0;
}

int bm_takes_scan(const bm_flash_ops *f, bm_map_fn map, void *mu, bm_take tk[BM_TAKES])
{
    memset(tk, 0, sizeof(bm_take) * BM_TAKES);
    int n = 0;
    for (int s = 0; s < (int)BM_TAKE_SECTORS;) {
        bm_take t;
        if (read_take(f, map, mu, s, &t) == 0 && !tk[t.id].valid) { tk[t.id] = t; n++; s += t.nsect; }
        else s++;
    }
    return n;
}

static void used_map(const bm_take tk[BM_TAKES], uint8_t used[BM_TAKE_SECTORS])
{
    memset(used, 0, BM_TAKE_SECTORS);
    bm_snaps_mark(used, (int)BM_TAKE_SECTORS);                /* la zona es compartida con los sonidos */
    for (int i = 0; i < BM_TAKES; i++)
        if (tk[i].valid) for (int k = 0; k < tk[i].nsect; k++) used[tk[i].sector + k] = 1;
}

static int largest_run(const uint8_t used[BM_TAKE_SECTORS], int *at)
{
    int best = 0, run = 0;
    for (int s = 0; s <= (int)BM_TAKE_SECTORS; s++) {
        if (s < (int)BM_TAKE_SECTORS && !used[s]) { run++; continue; }
        if (run > best) { best = run; if (at) *at = s - run; }
        run = 0;
    }
    return best;
}

void bm_takes_used(const bm_take tk[BM_TAKES], uint8_t *used)
{
    memset(used, 0, BM_TAKE_SECTORS);
    for (int i = 0; i < BM_TAKES; i++)
        if (tk[i].valid) for (int k = 0; k < tk[i].nsect; k++) used[tk[i].sector + k] = 1;
}

/* lo que ya ocupan las tomas en bytes, contra el tope (BM_TAKES_MAX_LEN = 96 KiB) */
uint32_t bm_takes_len(const bm_take tk[BM_TAKES])
{
    uint32_t n = 0;
    for (int i = 0; i < BM_TAKES; i++) if (tk[i].valid) n += tk[i].data_bytes ? tk[i].data_bytes : tk[i].len;
    return n;
}

static uint32_t cap_left(const bm_take tk[BM_TAKES])
{
    uint32_t n = bm_takes_len(tk);
    return n >= BM_TAKES_MAX_LEN ? 0 : BM_TAKES_MAX_LEN - n;
}

uint32_t bm_takes_room(const bm_take tk[BM_TAKES])
{
    int ids = 0;
    for (int i = 0; i < BM_TAKES; i++) ids += tk[i].valid;
    if (ids >= BM_TAKES) return 0;
    uint8_t used[BM_TAKE_SECTORS];
    used_map(tk, used);
    int run = largest_run(used, NULL);
    uint32_t bytes = run ? (uint32_t)run * BM_SECTOR - BM_TAKE_HDR : 0, cap = cap_left(tk);
    if (bytes > cap) bytes = cap;
    return bytes > BM_SMP_REC_MAX ? BM_SMP_REC_MAX : bytes;
}

uint32_t bm_takes_free(const bm_take tk[BM_TAKES])
{
    uint8_t used[BM_TAKE_SECTORS];
    used_map(tk, used);
    uint32_t n = 0;
    for (int s = 0; s < (int)BM_TAKE_SECTORS; s++) n += !used[s];
    uint32_t bytes = n ? n * BM_SECTOR - BM_TAKE_HDR : 0, cap = cap_left(tk);
    return bytes > cap ? cap : bytes;
}

int bm_takes_write_ex(const bm_flash_ops *f, bm_map_fn map, void *mu, bm_take tk[BM_TAKES],
                      const uint8_t *data, uint32_t data_bytes, uint32_t samples, uint8_t flags, uint16_t rate,
                      uint16_t bpm_x10, uint8_t bars)
{
    uint32_t expect = bm_take_data_bytes(flags, samples);
    if (!samples || !data_bytes || data_bytes < expect || data_bytes > BM_SMP_REC_MAX || data_bytes > cap_left(tk)) return -1;
    int id = -1;
    for (int i = 0; i < BM_TAKES && id < 0; i++) if (!tk[i].valid) id = i;
    if (id < 0) return -1;
    uint8_t used[BM_TAKE_SECTORS];
    used_map(tk, used);
    int need = sectors_for(expect), at = -1;
    for (int s = 0; s + need <= (int)BM_TAKE_SECTORS && at < 0; s++) {     /* primer hueco que cabe */
        int ok = 1;
        for (int k = 0; k < need; k++) if (used[s + k]) { ok = 0; break; }
        if (ok) at = s;
    }
    if (at < 0) return -1;
    for (int k = 0; k < need; k++) if (f->erase(sec_addr(at + k))) return -1;
    if (program_span(f, sec_addr(at) + BM_TAKE_HDR, data, expect)) return -1;
    bm_take t;
    memset(&t, 0, sizeof t);
    t.id = (uint8_t)id; t.len = samples; t.data_bytes = expect; t.gain = 64;
    t.bpm_x10 = bpm_x10; t.bars = bars; t.flags = flags; t.rate = rate ? rate : (uint16_t)BM_SMP_RATE;
    uint8_t h[BM_TAKE_HDR];
    make_hdr(h, &t, data, expect);
    if (program_span(f, sec_addr(at), h, BM_TAKE_HDR)) return -1;          /* commit al final */
    if (read_take(f, map, mu, at, &tk[id])) return -1;
    return id;
}

int bm_takes_write(const bm_flash_ops *f, bm_map_fn map, void *mu, bm_take tk[BM_TAKES],
                   const int8_t *data, uint32_t len, uint16_t bpm_x10, uint8_t bars)
{
    return bm_takes_write_ex(f, map, mu, tk, (const uint8_t *)data, len, len, 0, BM_SMP_RATE, bpm_x10, bars);
}

int bm_takes_update(const bm_flash_ops *f, bm_take *t, uint8_t *scratch)
{
    if (!t->valid || !t->data) return -1;
    uint32_t a = sec_addr(t->sector);
    if (f->read(a, scratch, BM_SECTOR)) return -1;
    if (get32(scratch) != TAKE_MAGIC) return -1;
    uint8_t h[BM_TAKE_HDR];
    uint32_t dbytes = t->data_bytes ? t->data_bytes : bm_take_data_bytes(t->flags, t->len);
    make_hdr(h, t, t->data, dbytes);
    if (f->erase(a)) return -1;
    if (program_span(f, a + BM_TAKE_HDR, scratch + BM_TAKE_HDR, BM_SECTOR - BM_TAKE_HDR)) return -1;
    return program_span(f, a, h, BM_TAKE_HDR);
}

int bm_takes_erase(const bm_flash_ops *f, bm_take *t)
{
    if (!t->valid) return -1;
    for (int k = 0; k < t->nsect; k++) if (f->erase(sec_addr(t->sector + k))) return -1;
    memset(t, 0, sizeof *t);
    return 0;
}

int bm_takes_format(const bm_flash_ops *f)
{
    for (int s = 0; s < (int)BM_TAKE_SECTORS; s++) if (f->erase(sec_addr(s))) return -1;
    bm_snaps_format();
    return 0;
}

/* Cortes en los ataques, pensado también para voces: energía y energía de la derivada (las
 * consonantes y los golpes) en ventanas de 16 ms cada 4 ms; un corte donde la energía salta
 * respecto de los 16 ms anteriores y supera un umbral que baja con la sensibilidad. Queda un poco
 * antes del ataque y en un cruce por cero, para que el corte no haga click. */
static void *takes_scratch_;
void bm_takes_set_scratch(void *buf) { takes_scratch_ = buf; }

static int slice_onsets_buf(const uint8_t *d, uint32_t len, uint8_t flags, uint16_t rate, uint32_t min_gap, int sens, uint32_t out[BM_SLICES], float *on, uint8_t *used)
{
    enum { WIN = 256, MAXF = 1024 };
    if (!rate) rate = BM_SMP_RATE;
    uint32_t hop = 64;                          /* 4 ms a 16 kHz; más si la toma no entra en MAXF ventanas */
    if (len > WIN && (len - WIN) / hop > MAXF) hop = ((len - WIN + MAXF - 1) / MAXF + 7u) & ~7u;
    int nf = (int)((len > WIN ? len - WIN : 0) / hop);
    if (nf > MAXF) nf = MAXF;
    float prev[4] = {0, 0, 0, 0};
    double sum = 0, sum2 = 0;
    bm_adpcm_dec dec;
    bm_adpcm_dec_init(&dec);
    for (int f = 0; f < nf; f++) {
        uint32_t base = (uint32_t)f * hop;
        float e = 0, h = 0, pv = 0;
        for (int i = 0; i < WIN; i++) {
            float v = (float)(bm_adpcm_at(d, len, flags, base + (uint32_t)i, &dec) >> 8);
            float dv = i ? (v - pv) : 0.0f;
            pv = v;
            e += v * v; h += dv * dv;
        }
        float lv = logf(1.0f + e + 0.5f * h);
        float ref = (prev[0] + prev[1] + prev[2] + prev[3]) * 0.25f;
        float o = lv - ref;
        on[f] = o > 0.0f && f >= 4 ? o : 0.0f;
        prev[f & 3] = lv;
        sum += on[f]; sum2 += (double)on[f] * on[f];
    }
    int n = 0;
    out[n++] = 0;
    if (nf < 8) return n;
    float mean = (float)(sum / nf), var = (float)(sum2 / nf) - mean * mean;
    float sd = sqrtf(var > 0.0f ? var : 0.0f);
    float thr = mean + sd * (2.4f - 2.0f * (float)bm_clampi(sens, 0, 127) / 127.0f);
    int gapf = (int)(min_gap / hop);
    if (gapf < 2) gapf = 2;
    /* los picos más fuertes primero, separados por al menos min_gap */
    memset(used, 0, MAXF);
    while (n < BM_SLICES) {
        int best = -1;
        for (int f = 4; f < nf; f++) if (!used[f] && on[f] > thr && (best < 0 || on[f] > on[best])) best = f;
        if (best < 0) break;
        for (int f = best - gapf; f <= best + gapf; f++) if (f >= 0 && f < nf) used[f] = 1;
        int32_t pos = best * (int32_t)hop + WIN / 2 - (int32_t)((uint32_t)rate * 6u / 1000u);    /* 6 ms antes del ataque */
        if (pos < (int32_t)min_gap / 2) continue;
        uint32_t p = (uint32_t)pos, z = p;
        for (uint32_t k = 0; k < (uint32_t)rate / 500u && p >= k + 1; k++) {           /* cruce por cero, hasta 2 ms antes */
            int32_t a0 = bm_adpcm_at(d, len, flags, p - k, &dec);
            int32_t a1 = bm_adpcm_at(d, len, flags, p - k - 1, &dec);
            if ((a0 >= 0) != (a1 >= 0)) { z = p - k; break; }
        }
        out[n++] = z;
    }
    for (int i = 1; i < n; i++) for (int j = i; j > 1 && out[j] < out[j - 1]; j--) { uint32_t t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    return n;
}

int bm_slice_onsets_ex(const uint8_t *d, uint32_t len, uint8_t flags, uint16_t rate, uint32_t min_gap, int sens, uint32_t out[BM_SLICES])
{
    enum { MAXF = 1024 };
    if (takes_scratch_) {
        float *on = (float *)takes_scratch_;
        uint8_t *used = (uint8_t *)(on + MAXF);
        return slice_onsets_buf(d, len, flags, rate, min_gap, sens, out, on, used);
    }
#ifndef __GCC_PI32V2__
    float on[MAXF];
    uint8_t used[MAXF];
    return slice_onsets_buf(d, len, flags, rate, min_gap, sens, out, on, used);
#else
    out[0] = 0;
    return 1;
#endif
}

int bm_slice_onsets(const int8_t *d, uint32_t len, uint32_t min_gap, int sens, uint32_t out[BM_SLICES])
{
    return bm_slice_onsets_ex((const uint8_t *)d, len, 0, BM_SMP_RATE, min_gap, sens, out);
}
