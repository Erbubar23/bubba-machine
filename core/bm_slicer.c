/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — el Slicer (T2) por dentro, 2026-10-22: un sampler de pads como el KO II que ya
 * teníamos (cada pad, su inicio y su largo dentro de una toma; pueden encimarse). Sus botones:
 *   SEQ        la rejilla por pasos (V_CH, la de la batería); SEQ otra vez: LENGTH AND SPEED
 *   LFO, SCL   en la rejilla: ACCENTS y MUTE PADS
 *   EDIT       CHOP: la toma entera y un corte que se arma con START LENGTH (ZOOM); una blanca lo pone
 *              en ese pad (y suena) y el corte siguiente empieza donde terminó; la negra 6 (PLAY) lo
 *              escucha; PRESETS elige la toma · TRIM: la onda de la toma con el pad, START LENGTH ZOOM ·
 *              en las dos, negras AUTO, 8 y 16 cortan la toma en los pads 1..n y escriben la secuencia
 *              que suena como ella; la negra 11 (SAMPLE) graba lo que suena (K4: cuántos compases) ·
 *              SOUND: PITCH LEVEL MODE REVERSE
 *   ENV        ATTACK RELEASE y el loop del modo LOOP (LOOP START / END)
 *   FX         como las de panel: DISTORTION; pág 2 CHORUS y REVERB (el DELAY, desde HOME)
 *   GLO        LENGTH (todos los pads), MIDI CH, MIDI OUT; pág 2 RESET
 *   blancas    los 16 pads (suena y se elige; en CHOP, además recibe el corte) · ALGORITHM el pad ·
 *              PRESETS su toma (entera; en CHOP, la toma que se corta)
 * Un menú con páginas no se sale: su botón otra vez pasa a la siguiente; el de una página, otra vez,
 * vuelve a la rejilla. HOME sale a la consola. */
#include <stdio.h>
#include <string.h>
#include "bm_mach.h"
#include "bm_util.h"
#include "bm_params.h"
#include "bm_lang.h"

#define SL 1                                          /* el canal del Slicer (pista interna T2) */

const char *const slicer_mode_names[PAD_MODES] = {"ONESHOT", "KEY", "THRU", "LOOP"};
static const char *const DIRS[2] = {"FWD", "REV"};
static const char *const ZOOMS[4] = {"X1", "X2", "X4", "X8"};

/* lo que mueve cada perilla del Slicer (además de las de siempre: K_PRM, K_ON, K_TRK) */
enum { S_START = 1, S_LEN, S_ZOOM, S_BARS, S_PITCH, S_LEVEL, S_MODE, S_REV, S_ATK, S_REL, S_LOOPS, S_LOOPE, S_KLEN, S_RST, S_CIN, S_CLEN };
#define SK(n, id, mx) {n, K_SLICE, id, 0, mx, F_INT, NULL}

static const bxp SL_EDIT[3][4] = {
    {SK("START", S_CIN, 255), SK("LENGTH", S_CLEN, 255), SK("ZOOM", S_ZOOM, 3), SK("SAMPLE", S_BARS, 2)},
    {SK("START", S_START, 255), SK("LENGTH", S_LEN, 255), SK("ZOOM", S_ZOOM, 3), SK("SAMPLE", S_BARS, 2)},
    {SK("PITCH", S_PITCH, 48), SK("LEVEL", S_LEVEL, 127), SK("MODE", S_MODE, PAD_MODES - 1), SK("REVERSE", S_REV, 1)}};
static const char *const SL_EDIT_N[3] = {"CHOP", "TRIM", "SOUND"};
#define CHOP_PLAY 5                                   /* la negra 6: escuchar el corte */
static const bxp SL_ENV[4] = {SK("ATTACK", S_ATK, 127), SK("RELEASE", S_REL, 127), SK("LOOP IN", S_LOOPS, 254), SK("LOOP OUT", S_LOOPE, 255)};
static const bxp SL_FX[2][4] = {
    {{"DRIVE", K_PRM, PX_DS_G, 0, 127, F_PCT, NULL}, {"TONE", K_PRM, PX_DS_T, 0, 127, F_PCT, NULL},
     {"LEVEL", K_PRM, PX_DS_L, 0, 127, F_PCT, NULL}, {"ON", K_ON, PXF_DIST, 0, 1, F_ONOFF, NULL}},
    {{"CHORUS", K_PRM, PX_CHORUS, 0, 2, F_LIST, bm_px_chorus_names}, NONE,
     {"REVERB", K_TRK, TRK(rsend), 0, 127, F_PCT, NULL}, {"REV ON", K_ON, PXF_REVERB, 0, 1, F_ONOFF, NULL}}};
static const bxp SL_GLO[2][4] = {
    {SK("LENGTH", S_KLEN, BM_STEPS), NONE, {"MIDI CH", K_TRK, TRK(midi_ch), 0, 15, F_CH, NULL}, {"MIDI OUT", K_TRK, TRK(midi_out), 0, 1, F_ONOFF, NULL}},
    {NONE, NONE, NONE, SK("RESET", S_RST, 1)}};
/* la rejilla (V_CH): LEVEL, LENGTH (todos los pads), PITCH y RELEASE del pad elegido */
static const bxp SL_GRID[4] = {SK("LEVEL", S_LEVEL, 127), SK("LENGTH", S_KLEN, BM_STEPS), SK("PITCH", S_PITCH, 48), SK("RELEASE", S_REL, 127)};

static int pad_sel(const bm_app *a) { return a->sel_lane[SL] & 15; }
static const bm_pad *cpad(const bm_app *a) { return &a->pat.pad[pad_sel(a)]; }

int slicer_page_of(int btn)
{
    switch (btn) {
    case BTN_EDIT: return BXP_MAIN;
    case BTN_ENV: return BXP_ENV;
    case BTN_FX: return BXP_FX;
    case BTN_GLO: return BXP_GLO;
    default: return -1;                                   /* SEQ, LFO y SCL: la rejilla */
    }
}

static int pages(int p) { return p == BXP_ENV ? 1 : p == BXP_MAIN ? 3 : 2; }
int slicer_sub(const bm_app *a) { return a->bx.sub[a->bx.page % BXP_N] % pages(a->bx.page); }
static bool chop_on(const bm_app *a) { return a->bx.page == BXP_MAIN && slicer_sub(a) == SLE_CHOP; }

const bxp *slicer_knobs(const bm_app *a)
{
    int s = slicer_sub(a);
    switch (a->bx.page) {
    case BXP_ENV: return SL_ENV;
    case BXP_FX: return SL_FX[s];
    case BXP_GLO: return SL_GLO[s];
    default: return SL_EDIT[s];
    }
}

/* ------------------------------------------------------------ la toma del pad y la ventana de TRIM */
bool slicer_take(const bm_app *a, int pad, bm_smp_src *m)
{
    const bm_pad *p = &a->pat.pad[pad & 15];
    return bm_pad_ok(p) && bm_app_src_info(a, p->src, m) && m->len;
}

/* la ventana de la onda: la toma entera (X1) o, con zoom, alrededor del inicio del pad (a un tercio,
 * para ver más de lo que sigue) */
static void view_at(uint32_t len, uint32_t at, int zoom, uint32_t *v0, uint32_t *v1)
{
    uint32_t span = len >> (zoom & 3);
    if (span < 232) span = len < 232 ? len : 232;
    uint32_t s = at > span / 3 ? at - span / 3 : 0;
    if (s + span > len) s = len - span;
    *v0 = s; *v1 = s + span;
}

static void undo_save(bm_app *a)
{
    memcpy(a->pad_undo, a->pat.pad, sizeof a->pad_undo);
    a->pad_undo_ok = 1;
}

static void undo_restore(bm_app *a)
{
    if (!a->pad_undo_ok) { app_toast(a, "NOTHING TO UNDO"); return; }
    memcpy(a->pad_stage, a->pad_undo, sizeof a->pad_stage);
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = CMD_SET_PAD; c.b = PAD_F_BULK; c.u.ptr = a->pad_stage;
    if (!bm_cmd_push(&a->cmdq, &c)) a->cmd_lost++;
    a->pad_undo_ok = 0;
    app_edited(a);
    app_toast(a, "PAD UNDO");
}

static void push_pad_range(bm_app *a, uint8_t pi, uint32_t s, uint32_t n)
{
    if (s > 65535u || n > 65535u)
        app_push_i(a, CMD_SET_PAD, pi, PAD_F_RANGE, 1, (int32_t)(((s >> 1) & 0xFFFFu) | (((n >> 1) & 0xFFFFu) << 16)));
    else
        app_push_i(a, CMD_SET_PAD, pi, PAD_F_RANGE, 0, (int32_t)((s & 0xFFFFu) | ((n & 0xFFFFu) << 16)));
}

void slicer_view(const bm_app *a, uint32_t *v0, uint32_t *v1)
{
    bm_smp_src m;
    *v0 = *v1 = 0;
    if (slicer_take(a, pad_sel(a), &m)) view_at(m.len, bm_pad_start(cpad(a)), a->bx.szoom, v0, v1);
}

/* ------------------------------------------------------------ CHOP: un corte sobre una toma */
static uint32_t take_end(const bm_smp_src *m) { return m->len > 0xFFFFu ? 0xFFFFu : m->len; }   /* cin/clen u16 en CHOP */

/* la toma que se corta: la elegida (con el corte armado); si no, la del pad elegido o la primera */
static int chop_src(const bm_app *a)
{
    if (a->bx.clen && a->bx.csrc < BM_TAKES && a->take[a->bx.csrc].valid) return a->bx.csrc;
    const bm_pad *p = cpad(a);
    if (bm_pad_ok(p) && p->src < BM_TAKES && a->take[p->src].valid) return p->src;
    for (int i = 0; i < BM_TAKES; i++) if (a->take[i].valid) return i;
    return -1;
}

/* el corte: sin armar (o de otra toma), la toma entera */
int slicer_chop(const bm_app *a, bm_smp_src *m, uint32_t *in, uint32_t *len)
{
    int s = chop_src(a);
    if (s < 0 || !bm_app_src_info(a, (uint8_t)s, m) || !m->len) return -1;
    uint32_t e = take_end(m), i = a->bx.cin, n = a->bx.clen;
    if (s != a->bx.csrc || !n || i >= e) { i = 0; n = e; }
    if (i + n > e) n = e - i;
    *in = i; *len = n;
    return s;
}

void slicer_chop_view(const bm_app *a, uint32_t *v0, uint32_t *v1)
{
    bm_smp_src m;
    uint32_t i, n;
    *v0 = *v1 = 0;
    if (slicer_chop(a, &m, &i, &n) >= 0) view_at(m.len, i, a->bx.szoom, v0, v1);
}

/* el corte queda armado (para moverlo o ponerlo en un pad) */
static int chop_fix(bm_app *a, bm_smp_src *m)
{
    uint32_t i, n;
    int s = slicer_chop(a, m, &i, &n);
    if (s < 0) return -1;
    a->bx.csrc = (uint8_t)s; a->bx.cin = (uint16_t)i; a->bx.clen = (uint16_t)n;
    return s;
}

/* compases que entran en una toma nueva (SAMPLE, ADPCM 24 kHz): 1, 2 o 4 */
static uint32_t bar_samples(const bm_app *a) { return (uint32_t)BM_SMP_REC_RATE * 2400u / (a->pat.meta.bpm_x10 ? a->pat.meta.bpm_x10 : 1200u); }
static int bars_of(int i) { return 1 << (i & 3); }
static int bars_max(const bm_app *a)                  /* el índice más alto que cabe (0 = 1 compás) */
{
    int i = 2;
    while (i > 0 && (uint32_t)bars_of(i) * bar_samples(a) > BM_SMP_ADPCM_MAX) i--;
    return i;
}
static int bars_idx(const bm_app *a) { int i = a->bx.sbars > 2 ? 0 : a->bx.sbars, mx = bars_max(a); return i > mx ? mx : i; }

/* ------------------------------------------------------------ leer y escribir */
int slicer_get(const bm_app *a, const bxp *p)
{
    if (p->kind != K_SLICE) return mach_get(a, p);
    const bm_pad *d = cpad(a);
    const bm_tr *tr = &a->pat.tr[SL];
    switch (p->idx) {
    case S_START: return (int)bm_pad_start(d);
    case S_LEN: return (int)bm_pad_len(d);
    case S_ZOOM: return a->bx.szoom & 3;
    case S_BARS: return bars_idx(a);
    case S_PITCH: return d->pitch;
    case S_LEVEL: return tr->lane[pad_sel(a)].level;
    case S_MODE: return d->mode % PAD_MODES;
    case S_REV: return (d->flags & PAD_REV) != 0;
    case S_ATK: return d->attack;
    case S_REL: return d->release;
    case S_LOOPS: return d->loop_s;
    case S_LOOPE: return d->loop_e;
    case S_KLEN: return tr->lane[pad_sel(a)].len ? tr->lane[pad_sel(a)].len : 16;
    case S_CIN: case S_CLEN: {
        bm_smp_src m;
        uint32_t i, n;
        if (slicer_chop(a, &m, &i, &n) < 0) return 0;
        return (int)(p->idx == S_CIN ? i : n);
    }
    default: return 0;
    }
}

/* ¿la perilla hace algo ahora? (el loop solo en modo LOOP; el pad vacío no tiene sonido que tocar) */
bool slicer_live(const bm_app *a, const bxp *p)
{
    if (p->kind == K_NONE) return false;
    if (p->kind != K_SLICE) return true;
    bool ok = bm_pad_ok(cpad(a));
    switch (p->idx) {
    case S_LOOPS: case S_LOOPE: return ok && cpad(a)->mode == PAD_LOOP;
    case S_START: case S_LEN: case S_PITCH: case S_MODE: case S_REV: case S_ATK: case S_REL: return ok;
    case S_CIN: case S_CLEN: return chop_src(a) >= 0;
    default: return true;
    }
}

static void ms_rate(char *b, int cap, uint32_t samples, uint32_t rate)
{
    if (!rate) rate = BM_SMP_RATE;
    unsigned t = (unsigned)((uint64_t)samples * 1000u / rate);
    if (t >= 1000) snprintf(b, (size_t)cap, "%u.%03u S", t / 1000, t % 1000);
    else snprintf(b, (size_t)cap, "%u MS", t);
}

void slicer_fmt(const bm_app *a, const bxp *p, int v, char *b, int cap)
{
    if (p->kind != K_SLICE) { mach_fmt(p, v, b, cap); return; }
    switch (p->idx) {
    case S_START: case S_LEN: case S_CIN: case S_CLEN: {
        bm_smp_src m;
        uint32_t r = (p->idx == S_CIN || p->idx == S_CLEN) ?
                     (chop_src(a) >= 0 && bm_app_src_info(a, (uint8_t)chop_src(a), &m) && m.rate ? m.rate : BM_SMP_RATE) :
                     (slicer_take(a, pad_sel(a), &m) && m.rate ? m.rate : BM_SMP_RATE);
        ms_rate(b, cap, (uint32_t)v, r);
        break;
    }
    case S_ZOOM: snprintf(b, (size_t)cap, "%s", ZOOMS[v & 3]); break;
    case S_BARS: snprintf(b, (size_t)cap, v ? "%d BARS" : "%d BAR", bars_of(v)); break;
    case S_PITCH: snprintf(b, (size_t)cap, v > 24 ? "+%d ST" : "%d ST", v - 24); break;   /* el snprintf del SDK no tiene %+d */
    case S_MODE: snprintf(b, (size_t)cap, "%s", slicer_mode_names[v % PAD_MODES]); break;
    case S_REV: snprintf(b, (size_t)cap, "%s", DIRS[v & 1]); break;
    case S_ATK: snprintf(b, (size_t)cap, "%u MS", (unsigned)bm_attack_ms(v)); break;
    case S_REL: case S_LEVEL: snprintf(b, (size_t)cap, "%d%%", (v * 100 + 63) / 127); break;
    case S_LOOPS: snprintf(b, (size_t)cap, "%d%%", v * 100 / 255); break;
    case S_LOOPE: if (v) snprintf(b, (size_t)cap, "%d%%", v * 100 / 255); else snprintf(b, (size_t)cap, "%s", "END"); break;
    case S_KLEN: snprintf(b, (size_t)cap, v > 1 ? "%d STEPS" : "%d STEP", v); break;
    case S_RST: snprintf(b, (size_t)cap, "%s", "TURN"); break;
    default: snprintf(b, (size_t)cap, "%d", v); break;
    }
}

int slicer_pct(const bm_app *a, const bxp *p, int v)
{
    if (p->kind != K_SLICE) return mach_pct(p, v);
    bm_smp_src m;
    switch (p->idx) {
    case S_START: return slicer_take(a, pad_sel(a), &m) ? (int)((uint32_t)v * 255u / m.len) : 0;
    case S_LEN: return slicer_take(a, pad_sel(a), &m) ? (int)((uint32_t)v * 255u / m.len) : 0;
    case S_CIN: case S_CLEN: {
        uint32_t i, n;
        return slicer_chop(a, &m, &i, &n) >= 0 ? (int)((uint32_t)v * 255u / m.len) : 0;
    }
    case S_BARS: return v * 127;
    case S_KLEN: return (v - 1) * 255 / (BM_STEPS - 1);
    default: return p->max ? v * 255 / p->max : 0;
    }
}

/* Todos los pads vuelven al sonido de fábrica (los cortes quedan) y los efectos a los de fábrica */
static void sound_reset(bm_app *a)
{
    undo_save(a);
    for (int i = 0; i < BM_LANES; i++) {
        app_push_i(a, CMD_SET_PAD, (uint8_t)i, PAD_F_RESET, 0, 0);
        app_push_i(a, CMD_SET_LANE, SL, (uint8_t)i, LN_LEVEL, 100);
    }
    uint8_t def[BM_PRM];
    memset(def, 0, sizeof def);
    bm_px_fx_defaults(def);
    for (int p = PX_FX; p < PX_END; p++) app_push(a, CMD_SET_PRM, SL, (uint8_t)p, def[p]);
    app_edited(a);
    app_toast(a, "SOUND RESET");
}

/* K de TRIM: START mueve el inicio (el final queda), LENGTH el final. De a dos columnas de la ventana
 * por detent (con aceleración); ni más corto que 64 muestras ni fuera de la toma. */
static int trim(bm_app *a, int which, int d)
{
    bm_smp_src m;
    if (!slicer_take(a, pad_sel(a), &m)) return -1;
    const bm_pad *p = cpad(a);
    uint32_t v0, v1;
    slicer_view(a, &v0, &v1);
    int32_t px = (int32_t)((v1 - v0) / 116u);
    if (px < 8) px = 8;
    int32_t ps0 = (int32_t)bm_pad_start(p), pl0 = (int32_t)bm_pad_len(p);
    int32_t end = ps0 + pl0;
    if (end > (int32_t)m.len) end = (int32_t)m.len;
    if (end < 64 || (int32_t)m.len < 64) return -1;
    if (a->enc_new) undo_save(a);
    uint32_t ns = (uint32_t)ps0, nl = (uint32_t)pl0;
    if (which == 0) {
        int32_t s = bm_clampi(ps0 + d * px, 0, end - 64);
        ns = (uint32_t)s; nl = (uint32_t)(end - s);
    } else {
        int32_t e = bm_clampi(end + d * px, ps0 + 64, (int32_t)m.len);
        nl = (uint32_t)(e - ps0);
    }
    push_pad_range(a, (uint8_t)pad_sel(a), ns, nl);
    app_edited(a);
    return (int)(which ? nl : ns);
}

/* K de CHOP: igual que TRIM, sobre el corte (no toca ningún pad hasta que una blanca lo recibe) */
static int chop_trim(bm_app *a, int which, int d)
{
    bm_smp_src m;
    if (chop_fix(a, &m) < 0) return -1;
    int32_t top = (int32_t)take_end(&m);
    if (top < 64) return -1;
    uint32_t v0, v1;
    slicer_chop_view(a, &v0, &v1);
    int32_t px = (int32_t)((v1 - v0) / 116u);
    if (px < 8) px = 8;
    int32_t s = a->bx.cin, end = s + a->bx.clen;
    if (which == 0) s = bm_clampi(s + d * px, 0, end - 64);
    else end = bm_clampi(end + d * px, s + 64, top);
    a->bx.cin = (uint16_t)s; a->bx.clen = (uint16_t)(end - s);
    return which ? a->bx.clen : a->bx.cin;
}

int slicer_turn(bm_app *a, const bxp *p, int d)
{
    if (p->kind != K_SLICE) return mach_turn(a, p, d);
    if (!slicer_live(a, p)) return -1;                    /* sin función ahora: no hace nada */
    const bm_pad *q = cpad(a);
    int l = pad_sel(a), cur = slicer_get(a, p), v;
    int step = p->max <= 16 ? app_lst(a, d) : d;
    switch (p->idx) {
    case S_START: return trim(a, 0, d);
    case S_LEN: return trim(a, 1, d);
    case S_CIN: return chop_trim(a, 0, d);
    case S_CLEN: return chop_trim(a, 1, d);
    case S_ZOOM: v = bm_clampi(cur + step, 0, 3); a->bx.szoom = (uint8_t)v; return v == cur ? -1 : v;
    case S_BARS: v = bm_clampi(cur + step, 0, bars_max(a)); a->bx.sbars = (uint8_t)v; return v == cur ? -1 : v;
    case S_RST: sound_reset(a); return -1;
    case S_KLEN: app_kit_len(a, SL, p == &SL_GRID[1] ? 1 : 0, d); return -1;   /* el aviso lo da ella (K2 en la rejilla, K1 en GLO) */
    default: break;
    }
    v = bm_clampi(cur + step, 0, p->max);
    if (v == cur) return -1;
    if (a->enc_new) undo_save(a);
    switch (p->idx) {
    case S_PITCH: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_PITCH, (uint8_t)v, 0); break;
    case S_LEVEL: app_push_i(a, CMD_SET_LANE, SL, (uint8_t)l, LN_LEVEL, v); break;
    case S_MODE: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_MODE, (uint8_t)v, 0); break;
    case S_REV: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_FLAGS, (uint8_t)(v ? q->flags | PAD_REV : q->flags & ~PAD_REV), 0); break;
    case S_ATK: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_ATK, (uint8_t)v, 0); break;
    case S_REL: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_REL, (uint8_t)v, 0); break;
    case S_LOOPS: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_LOOPS, (uint8_t)v, 0); break;
    case S_LOOPE: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_LOOPE, (uint8_t)v, 0); break;
    default: return -1;
    }
    app_edited(a);
    return v;
}

void slicer_legend_of(const bm_app *a, const bxp *P, bm_legend L[4])
{
    char b[12];
    for (int k = 0; k < 4; k++) {
        if (!slicer_live(a, &P[k])) continue;             /* sin función: nada (ni el nombre) */
        int v = slicer_get(a, &P[k]);
        slicer_fmt(a, &P[k], v, b, sizeof b);
        app_layer_legend(a, L, k, P[k].name, b, slicer_pct(a, &P[k], v));
    }
}

void slicer_legend(const bm_app *a, bm_legend L[4]) { slicer_legend_of(a, slicer_knobs(a), L); }

/* el giro: en TRIM y SOUND las perillas están dibujadas (sin el recuadro grande); en las demás, la
 * línea de arriba dice qué se movió */
static void turned(bm_app *a, int k, const bxp *p, int v)
{
    if (v < 0) return;
    if (a->view == V_MACH && a->bx.page == BXP_MAIN) { a->ov.on = 0; return; }
    char b[12], ti[22];
    slicer_fmt(a, p, v, b, sizeof b);
    snprintf(ti, sizeof ti, "P%d %s", pad_sel(a) + 1, T(p->name));
    app_overlay(a, k, ti, b, "", slicer_pct(a, p, v), p->idx == S_PITCH && p->kind == K_SLICE ? 128 : -1, bm_knob_color(k));
}

/* la rejilla (V_CH): K1-K4 del pad elegido */
void slicer_grid_knob(bm_app *a, int k, int d) { if (k >= 0 && k < 4) turned(a, k, &SL_GRID[k], slicer_turn(a, &SL_GRID[k], d)); }
void slicer_grid_legend(const bm_app *a, bm_legend L[4]) { slicer_legend_of(a, SL_GRID, L); }

/* ------------------------------------------------------------ cortar y grabar */
/* la toma que cortan AUTO, 8 y 16: en CHOP la que se corta; en TRIM la del pad (vacío: ninguna) */
static int cut_src(const bm_app *a)
{
    if (chop_on(a)) return chop_src(a);
    const bm_pad *p = cpad(a);
    return bm_pad_ok(p) && p->src < BM_TAKES ? p->src : -1;
}

static void cut(bm_app *a, int how)
{
    int src = cut_src(a);
    if (src < 0) return;                                  /* no hay qué cortar */
    undo_save(a);
    int n = app_kit_from_take(a, src, how);
    char b[30];
    snprintf(b, sizeof b, TF("%d PADS + SEQUENCE"), n);
    app_toast(a, b);
}

/* SAMPLE: graba lo que suena (la mezcla) desde el próximo compás, los compases de K4; parado,
 * empieza con PLAY. Otra vez: para. La toma se guarda al parar y queda en el pad elegido. */
static void sample_on(bm_app *a, int pad_target)
{
    const bm_status *st = &a->ctx.st;
    if (st->smp_rec || st->smp_armed) { app_push_i(a, CMD_SMP_REC, 0, 0, 0, 0); app_toast(a, "SAMPLE STOPPED"); return; }
    if (st->smp_unsaved) { app_toast(a, "STOP: THE LAST SAMPLE IS SAVED FIRST"); return; }
    uint32_t room_samp = (bm_app_rec_room(a) / BM_ADPCM_BLK) * BM_ADPCM_PER_BLK;
    uint32_t cap = (uint32_t)bars_of(bars_idx(a)) * bar_samples(a);
    if (cap > BM_SMP_ADPCM_MAX) cap = BM_SMP_ADPCM_MAX;
    if (cap > room_samp) cap = room_samp;
    if (cap < BM_ADPCM_PER_BLK) { app_toast(a, "NO ROOM: DELETE A TAKE"); return; }
    if (pad_target >= 0) {
        a->rec_pad = (uint8_t)(pad_target + 1);
        a->sel_lane[SL] = (uint8_t)pad_target;
        app_push_i(a, CMD_SMP_REC, 1, 0, 0, (int32_t)cap);
        char b[24]; snprintf(b, sizeof b, TF("REC PAD %d"), pad_target + 1);
        app_toast(a, b);
    } else {
        a->rec_pad = 0;
        app_push_i(a, CMD_SMP_REC, 2, 0, 0, (int32_t)cap);
        app_toast(a, app_playing(a) ? "SAMPLE: NEXT BAR" : "SAMPLE ARMED: PRESS PLAY");
    }
}

static void sample(bm_app *a) { sample_on(a, -1); }

/* CHOP: la blanca recibe el corte (el resto del pad queda: tono, modo, envolvente) y suena; el corte
 * siguiente empieza donde terminó este, del mismo largo (lo que quede de la toma) */
static void chop_put(bm_app *a, int k, int w)
{
    bm_smp_src m;
    if (chop_fix(a, &m) < 0) { app_pad_down(a, k, w); return; }   /* sin tomas: la tecla solo toca */
    undo_save(a);
    uint8_t pi = (uint8_t)(w & 15);
    if (!bm_pad_ok(&a->pat.pad[pi])) app_push_i(a, CMD_SET_PAD, pi, PAD_F_CLEAR, 0, 0);
    app_push_i(a, CMD_SET_PAD, pi, PAD_F_SRC, a->bx.csrc, 0);
    push_pad_range(a, pi, a->bx.cin, a->bx.clen);
    app_edited(a);
    app_pad_down(a, k, w);
    uint32_t e = take_end(&m), s = (uint32_t)a->bx.cin + a->bx.clen;
    if (s + 64 <= e) {
        a->bx.cin = (uint16_t)s;
        if (s + a->bx.clen > e) a->bx.clen = (uint16_t)(e - s);
    }
    char b[24];
    snprintf(b, sizeof b, TF("CUT ON PAD %d"), (w & 15) + 1);
    app_toast(a, b);
}

/* PLAY: el corte suena mientras se sostiene */
static void chop_play(bm_app *a, int k)
{
    bm_smp_src m;
    if (chop_fix(a, &m) < 0) return;
    a->bx.cplay = (uint8_t)(k + 1);
    app_push_i(a, CMD_SMP_PREVIEW, 1, a->bx.csrc, 0, (int32_t)((uint32_t)a->bx.cin | (uint32_t)a->bx.clen << 16));
}

void slicer_key_up(bm_app *a, int k)
{
    if (a->bx.cplay != k + 1) return;
    a->bx.cplay = 0;
    app_push_i(a, CMD_SMP_PREVIEW, 0, 0, 0, 0);
}

/* PRESETS en CHOP: la toma que se corta (entera) */
static void chop_pick(bm_app *a, int d)
{
    uint8_t list[BM_TAKES];
    int n = 0, s = chop_src(a), i = 0;
    for (int t = 0; t < BM_TAKES; t++) if (a->take[t].valid) list[n++] = (uint8_t)t;
    if (!n) { app_toast(a, "NO TAKE"); return; }
    while (i < n && list[i] != s) i++;
    i = i >= n ? 0 : ((i + app_lst(a, d)) % n + n) % n;
    slicer_chop_take(a, list[i]);
    a->ov.on = 0;                                         /* la cabecera dice cuál */
}

/* la toma nueva (o la elegida) queda lista para cortar, entera */
void slicer_chop_take(bm_app *a, int src)
{
    bm_smp_src m;
    if (src < 0 || src >= BM_TAKES || !bm_app_src_info(a, (uint8_t)src, &m) || !m.len) return;
    a->bx.csrc = (uint8_t)src; a->bx.cin = 0; a->bx.clen = (uint16_t)take_end(&m);
}

/* ------------------------------------------------------------ botones, teclas y perillas */
bool slicer_button(bm_app *a, int id, bm_gkind k)
{
    if (id == BTN_REC) {                                  /* REC: graba los pads que tocas; 2 s borra la secuencia */
        if (k == G_LONG) mach_rec(a, k);
        else if (k == G_TAP) app_rec_set(a, !a->rec);
        return true;
    }
    if (id == BTN_OCT_DN && k == G_PRESS) { undo_restore(a); return true; }
    if (k != G_TAP && k != G_HOLD) return true;
    if (id == BTN_SEQ || id == BTN_LFO || id == BTN_SCL) {   /* la rejilla, o su capa */
        app_slicer_grid(a, id == BTN_LFO ? L_ACC : id == BTN_SCL ? L_MUTE : L_NONE);
        return true;
    }
    int p = slicer_page_of(id);
    if (p < 0) return true;                               /* lo demás (OCT, ARP...) no hace nada */
    bm_bx7ui *u = &a->bx;
    if (u->page != p) { u->page = (uint8_t)p; u->sub[p] = 0; }
    else if (pages(p) > 1) u->sub[p] = (uint8_t)((u->sub[p] + 1) % pages(p));   /* la siguiente, en círculo */
    else { app_slicer_grid(a, L_NONE); return true; }    /* de una página: otra vez, la rejilla */
    a->ov.on = 0;
    return true;
}

void slicer_key(bm_app *a, int k, int w, int b)
{
    if (w >= 0) {                                         /* blancas: REC + pad graba directo al pad; si no, CHOP o tocar */
        if (bm_gesture_is_down(&a->ges, BTN_REC)) { sample_on(a, w & 15); return; }
        if (chop_on(a)) chop_put(a, k, w); else app_pad_down(a, k, w);
        return;
    }
    if (a->bx.page != BXP_MAIN || slicer_sub(a) == SLE_SOUND) return;   /* las negras, solo en CHOP y TRIM */
    switch (b) {
    case 0: cut(a, 0); return;                            /* AUTO: en los golpes */
    case 1: cut(a, 8); return;
    case 2: cut(a, 16); return;
    case CHOP_PLAY: if (chop_on(a)) chop_play(a, k); return;
    case 9: undo_restore(a); return;                      /* UNDO de ediciones de pad */
    case 10: sample(a); return;
    default: return;
    }
}

void slicer_encoder(bm_app *a, int id, int d)
{
    char b[24];
    switch (id) {
    case ENC_SELECT: return;                              /* las páginas, con su botón */
    case ENC_ALGO: {                                      /* el pad */
        int v = bm_clampi(pad_sel(a) + app_lst(a, d), 0, BM_LANES - 1);
        if (v == pad_sel(a)) return;
        a->sel_lane[SL] = (uint8_t)v;
        if (bm_pad_ok(cpad(a))) bm_app_src_name(a, cpad(a)->src, b, sizeof b); else snprintf(b, sizeof b, "%s", T("EMPTY"));
        char ti[12]; snprintf(ti, sizeof ti, TF("PAD %d"), v + 1);
        if (a->bx.page == BXP_MAIN) a->ov.on = 0;         /* TRIM y SOUND ya lo muestran */
        else app_overlay(a, -1, ti, b, "", v * 17, -1, bm_track_color(SL));
        return;
    }
    case ENC_PRESETS:                                     /* la toma del pad, entera (en CHOP: la que se corta) */
        if (chop_on(a)) chop_pick(a, d); else app_enc_source(a, SL, d);
        return;
    default: break;
    }
    int k = id - ENC_K1;
    if (k < 0 || k > 3) return;
    const bxp *P = slicer_knobs(a);
    turned(a, k, &P[k], slicer_turn(a, &P[k], d));
}

void slicer_bigknobs(const bm_app *a, const char **sel, const char **alg, const char **pre)
{
    (void)a;
    *sel = "-"; *alg = "PAD"; *pre = "TAKE";
}

uint8_t slicer_btn_led(const bm_app *a, int i)
{
    switch (i) {
    case BTN_HOME: return LED_DIM;
    case BTN_REC: return a->rec ? LED_ON : LED_DIM;
    case BTN_SEQ: case BTN_LFO: case BTN_SCL: return LED_DIM;
    default: break;
    }
    int p = slicer_page_of(i);
    if (p < 0) return LED_OFF;
    return p == a->bx.page ? LED_ON : LED_DIM;
}

const char *slicer_title(const bm_app *a, char *buf, int cap)
{
    int s = slicer_sub(a);
    switch (a->bx.page) {
    case BXP_ENV: snprintf(buf, (size_t)cap, "%s", "ENV"); break;
    case BXP_FX: snprintf(buf, (size_t)cap, "FX %d/2 %s", s + 1, T(s ? "CHORUS REVERB" : "DISTORTION")); break;
    case BXP_GLO: snprintf(buf, (size_t)cap, "GLO %d/2", s + 1); break;
    default: snprintf(buf, (size_t)cap, "%s %d/3", T(SL_EDIT_N[s]), s + 1); break;
    }
    return buf;
}

/* las blancas son los 16 pads: el elegido ON, con toma MID (destella al sonar), vacío OFF (en CHOP DIM:
 * puede recibir el corte). En CHOP y TRIM, las negras AUTO, 8 y 16 (con una toma que cortar), en CHOP
 * PLAY, y SAMPLE (armado respira, grabando ON). */
void slicer_keys(const bm_app *a, bm_keyfn K[BM_KEYS])
{
    memset(K, 0, sizeof(bm_keyfn) * BM_KEYS);
    uint16_t col = bm_track_color(SL);
    char b[6];
    for (int w = 0; w < 16; w++) {
        bm_keyfn *f = &K[bm_white_key(w)];
        bool ok = bm_pad_ok(&a->pat.pad[w]);
        snprintf(b, sizeof b, "P%d", w + 1);
        snprintf(f->label, sizeof f->label, "%s", b);
        f->led = w == pad_sel(a) ? LED_ON : ok ? LED_MID : chop_on(a) ? LED_DIM : LED_OFF;
        f->color = col;
        f->live = (uint8_t)(ok && a->now < a->lane_flash[SL][w]);
    }
    if (a->bx.page != BXP_MAIN || slicer_sub(a) == SLE_SOUND) return;
    bool ok = cut_src(a) >= 0;
    static const char *const CUT[3] = {"AUTO", "8", "16"};
    for (int i = 0; i < 3; i++) {
        bm_keyfn *f = &K[bm_black_key(i)];
        snprintf(f->label, sizeof f->label, "%s", CUT[i]);
        f->led = ok ? LED_MID : LED_OFF; f->color = C_CYAN;
    }
    if (chop_on(a)) {
        bm_keyfn *f = &K[bm_black_key(CHOP_PLAY)];
        snprintf(f->label, sizeof f->label, "%s", "PLAY");
        f->led = a->bx.cplay ? LED_ON : ok ? LED_MID : LED_OFF; f->color = C_GREEN;
    }
    if (a->pad_undo_ok) {
        bm_keyfn *fu = &K[bm_black_key(9)];
        snprintf(fu->label, sizeof fu->label, "%s", "UNDO");
        fu->led = LED_MID; fu->color = C_YELLOW;
    }
    const bm_status *st = &a->ctx.st;
    bm_keyfn *f = &K[bm_black_key(10)];
    snprintf(f->label, sizeof f->label, "%s", "SMP");
    f->led = st->smp_rec ? LED_ON : st->smp_armed ? LED_BREATH : LED_DIM; f->color = C_RED;
}

/* la cabecera: lo que graba SAMPLE; en CHOP la toma que se corta y qué hacen las blancas; si no, el
 * pad elegido y su toma */
void slicer_status(const bm_app *a, char *b, int cap, uint16_t *col)
{
    const bm_status *st = &a->ctx.st;
    *col = C_WHITE;
    if (st->smp_rec) {
        unsigned t = (unsigned)(st->smp_len * 10u / BM_SMP_REC_RATE);
        snprintf(b, (size_t)cap, TF("SAMPLING %u.%u S"), t / 10, t % 10);
        *col = C_RED;
        return;
    }
    if (st->smp_armed) { snprintf(b, (size_t)cap, "%s", T(app_playing(a) ? "SAMPLE: NEXT BAR" : "SAMPLE ARMED")); *col = C_RED; return; }
    char tk[16];
    if (chop_on(a)) {
        int s = chop_src(a);
        if (s < 0) { snprintf(b, (size_t)cap, "%s", T("NO TAKE")); return; }
        bm_app_src_name(a, (uint8_t)s, tk, sizeof tk);
        snprintf(b, (size_t)cap, TF("%s  WHITE = PUT CUT"), tk);
        return;
    }
    if (bm_pad_ok(cpad(a))) bm_app_src_name(a, cpad(a)->src, tk, sizeof tk); else snprintf(tk, sizeof tk, "%s", T("EMPTY"));
    snprintf(b, (size_t)cap, "P%d %s", pad_sel(a) + 1, tk);
}

bool slicer_knobs_shown(const bm_app *a) { return a->bx.page == BXP_MAIN || a->bx.page == BXP_GLO; }
