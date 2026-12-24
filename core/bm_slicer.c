/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — el Slicer (T2) por dentro, 2026-10-22: un sampler de pads como el KO II que ya
 * teníamos (cada pad, su inicio y su largo dentro de una toma; pueden encimarse). Sus botones:
 *   SEQ        la rejilla por pasos (V_CH, la de la batería); SEQ otra vez: LENGTH AND SPEED
 *   LFO, SCL   en la rejilla: ACCENTS y MUTE PADS
 *   EDIT       PAD: la onda de la toma con el pad; dos filas de perillas (SELECT): START LENGTH PITCH MODE
 *              y ZOOM LEVEL REVERSE TEMPO; PRESETS le da una toma entera · SAMPLE: la cinta; BARS, START
 *              (el próximo compás, o mientras sostienes un pad), CUT (cómo se reparte sola al terminar) y
 *              SENS (los golpes); PRESETS elige la toma de la cinta
 *              en las dos, las negras: HITS, 8 y 16 cortan la toma en los pads 1..n y escriben la secuencia
 *              que suena como ella; COPY y PASTE el pad; PLAY escucha la toma, y cada blanca que tocas
 *              mientras suena corta ahí; UNDO; SAMPLE graba lo que suena
 *   ENV        ATTACK RELEASE y el loop (mover LOOP IN o LOOP OUT pone el modo LOOP)
 *   FX         como las de notas: DRIVE TONE LEVEL CHORUS; SELECT, VOLUME FILTER DELAY REVERB
 *   GLO        TAKES: las tomas y la memoria libre; TAKE, MIDI CH, MIDI OUT, RESET; la negra 11 borra
 *   blancas    los 16 pads (suena y se elige) · ALGORITHM el pad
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
enum { S_START = 1, S_LEN, S_ZOOM, S_BARS, S_PITCH, S_LEVEL, S_MODE, S_REV, S_ATK, S_REL, S_LOOPS, S_LOOPE, S_KLEN, S_RST,
       S_TEMPO, S_HOLD, S_CUT, S_SENS, S_TAKE };
#define SK(n, id, mx) {n, K_SLICE, id, 0, mx, F_INT, NULL}

static const char *const HOLDS[2] = {"NEXT BAR", "HOLD PAD"};
static const char *const CUTS[4] = {"OFF", "HITS", "8", "16"};

static const bxp SL_PAD[2][4] = {
    {SK("START", S_START, 255), SK("LENGTH", S_LEN, 255), SK("PITCH", S_PITCH, 48), SK("MODE", S_MODE, PAD_MODES - 1)},
    {SK("ZOOM", S_ZOOM, 3), SK("LEVEL", S_LEVEL, 127), SK("REVERSE", S_REV, 1), SK("TEMPO", S_TEMPO, 1)}};
static const bxp SL_SMP[4] = {SK("BARS", S_BARS, 2), SK("START", S_HOLD, 1), SK("CUT", S_CUT, 3), SK("SENS", S_SENS, 127)};
enum { B_HITS, B_8, B_16, B_COPY, B_PASTE, B_PLAY, B_UNDO = 8, B_SMP = 10 };   /* las negras (en TAKES, la 11 borra) */
static const bxp SL_ENV[4] = {SK("ATTACK", S_ATK, 127), SK("RELEASE", S_REL, 127), SK("LOOP IN", S_LOOPS, 254), SK("LOOP OUT", S_LOOPE, 255)};
static const bxp SL_GLO[4] = {
    SK("TAKE", S_TAKE, BM_TAKES - 1), {"MIDI CH", K_TRK, TRK(midi_ch), 0, 15, F_CH, NULL},
    {"MIDI OUT", K_TRK, TRK(midi_out), 0, 1, F_ONOFF, NULL}, SK("RESET", S_RST, 1)};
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

static int pages(int p) { return p == BXP_ENV || p == BXP_GLO ? 1 : 2; }
int slicer_sub(const bm_app *a) { return a->bx.sub[a->bx.page % BXP_N] % pages(a->bx.page); }
static bool tape_on(const bm_app *a) { return a->bx.page == BXP_GLO || (a->bx.page == BXP_MAIN && slicer_sub(a) == SLE_SAMPLE); }   /* la toma de la cinta, no la del pad */
const bxp *slicer_pad_row(int r) { return SL_PAD[r & 1]; }

const bxp *slicer_knobs(const bm_app *a)
{
    int s = slicer_sub(a);
    switch (a->bx.page) {
    case BXP_ENV: return SL_ENV;
    case BXP_FX: return s ? mach_common(a, 1) : PX_FX_STD;
    case BXP_GLO: return SL_GLO;
    default: return s == SLE_SAMPLE ? SL_SMP : SL_PAD[a->bx.row & 1];
    }
}

/* ------------------------------------------------------------ la toma del pad y la ventana de la onda */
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

void app_pad_undo_save(bm_app *a)
{
    memcpy(a->pad_undo, a->pat.pad, sizeof a->pad_undo);
    for (int i = 0; i < BM_LANES; i++) a->pad_undo_lv[i] = a->pat.tr[SL].lane[i].level;
    a->pad_undo_sw = a->swaps;
    a->pad_undo_ok = 1; a->pad_undo_seq = 0;
}

static bool undo_ok(const bm_app *a) { return a->pad_undo_ok && a->pad_undo_sw == a->swaps; }

void app_pad_undo(bm_app *a)
{
    if (!undo_ok(a)) { app_toast(a, "NOTHING TO UNDO"); return; }
    memcpy(a->pad_stage, a->pad_undo, sizeof a->pad_stage);
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = CMD_SET_PAD; c.b = PAD_F_BULK; c.u.ptr = a->pad_stage;
    if (!bm_cmd_push(&a->cmdq, &c)) a->cmd_lost++;
    if (a->pad_undo_seq) {                                /* cortar escribió la secuencia: vuelve la de antes */
        a->scratch.tr = a->pad_undo_tr;
        app_push_ptr(a, CMD_TRACK_BULK, SL, &a->scratch.tr);
    }
    for (int i = 0; i < BM_LANES; i++) app_push_i(a, CMD_SET_LANE, SL, (uint8_t)i, LN_LEVEL, a->pad_undo_lv[i]);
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

/* ------------------------------------------------------------ la cinta: la toma elegida */
/* la toma de la cinta (y de TAKES): la elegida; si no, la del pad elegido o la primera (-1 ninguna) */
int slicer_src(const bm_app *a)
{
    if (a->bx.cset && a->bx.csrc < BM_TAKES && a->take[a->bx.csrc].valid) return a->bx.csrc;
    const bm_pad *p = cpad(a);
    if (bm_pad_ok(p) && p->src < BM_TAKES && a->take[p->src].valid) return p->src;
    for (int i = 0; i < BM_TAKES; i++) if (a->take[i].valid) return i;
    return -1;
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
    case S_TEMPO: return (d->flags & PAD_TEMPO) != 0;
    case S_HOLD: return a->bx.shold & 1;
    case S_CUT: return a->bx.scut & 3;
    case S_SENS: return a->slice_sens;
    case S_TAKE: return slicer_src(a) < 0 ? 0 : slicer_src(a);
    default: return 0;
    }
}

/* ¿la perilla hace algo ahora? (el pad vacío no tiene sonido que tocar) */
bool slicer_live(const bm_app *a, const bxp *p)
{
    if (p->kind == K_NONE) return false;
    if (p->kind != K_SLICE) return true;
    bool ok = bm_pad_ok(cpad(a));
    switch (p->idx) {
    case S_LOOPS: case S_LOOPE: case S_TEMPO: case S_ZOOM: case S_LEVEL:
    case S_START: case S_LEN: case S_PITCH: case S_MODE: case S_REV: case S_ATK: case S_REL: return ok;
    case S_TAKE: return slicer_src(a) >= 0;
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
    case S_START: case S_LEN: {
        bm_smp_src m;
        uint32_t r = slicer_take(a, pad_sel(a), &m) && m.rate ? m.rate : BM_SMP_RATE;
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
    case S_TEMPO: snprintf(b, (size_t)cap, "%s", v ? "ON" : "OFF"); break;
    case S_HOLD: snprintf(b, (size_t)cap, "%s", HOLDS[v & 1]); break;
    case S_CUT: snprintf(b, (size_t)cap, "%s", CUTS[v & 3]); break;
    case S_SENS: snprintf(b, (size_t)cap, "%d%%", (v * 100 + 63) / 127); break;
    case S_TAKE: if (slicer_src(a) < 0) snprintf(b, (size_t)cap, "-"); else snprintf(b, (size_t)cap, "%d", v + 1); break;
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
    case S_BARS: return v * 127;
    case S_KLEN: return (v - 1) * 255 / (BM_STEPS - 1);
    default: return p->max ? v * 255 / p->max : 0;
    }
}

/* Todos los pads vuelven al sonido de fábrica (los cortes quedan) y los efectos a los de fábrica */
static void sound_reset(bm_app *a)
{
    app_pad_undo_save(a);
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

/* K1 y K2 de PAD: START mueve el inicio (el final queda), LENGTH el final. De a dos columnas de la ventana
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
    if (a->enc_new) app_pad_undo_save(a);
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

/* lo que no se deshace pide dos veces, en menos de 3 s */
enum { CF_NONE, CF_RESET, CF_DELETE };
static bool confirmed(bm_app *a, int what)
{
    bool y = a->bx.conf == what && a->now - a->bx.conf_t < 3000u;
    a->bx.conf = (uint8_t)(y ? CF_NONE : what); a->bx.conf_t = a->now;
    return y;
}

static void tape_pick(bm_app *a, int d);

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
    case S_HOLD: v = bm_clampi(cur + step, 0, 1); a->bx.shold = (uint8_t)v; return v == cur ? -1 : v;
    case S_CUT: v = bm_clampi(cur + step, 0, 3); a->bx.scut = (uint8_t)v; return v == cur ? -1 : v;
    case S_SENS: v = bm_clampi(cur + step, 0, 127); a->slice_sens = (uint8_t)v; return v == cur ? -1 : v;
    case S_TAKE: tape_pick(a, d); return -1;
    case S_ZOOM: v = bm_clampi(cur + step, 0, 3); a->bx.szoom = (uint8_t)v; return v == cur ? -1 : v;
    case S_BARS: v = bm_clampi(cur + step, 0, bars_max(a)); a->bx.sbars = (uint8_t)v; return v == cur ? -1 : v;
    case S_RST:                                           /* dos giros: el primero avisa */
        if (!a->enc_new) return -1;
        if (confirmed(a, CF_RESET)) sound_reset(a); else app_toast(a, "TURN AGAIN TO RESET");
        return -1;
    case S_KLEN: app_kit_len(a, SL, p == &SL_GRID[1] ? 1 : 0, d); return -1;   /* el aviso lo da ella (K2 en la rejilla, K1 en GLO) */
    default: break;
    }
    v = bm_clampi(cur + step, 0, p->max);
    if (v == cur) return -1;
    if (a->enc_new) app_pad_undo_save(a);
    if ((p->idx == S_LOOPS || p->idx == S_LOOPE) && q->mode != PAD_LOOP) app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_MODE, PAD_LOOP, 0);
    switch (p->idx) {
    case S_PITCH: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_PITCH, (uint8_t)v, 0); break;
    case S_LEVEL: app_push_i(a, CMD_SET_LANE, SL, (uint8_t)l, LN_LEVEL, v); break;
    case S_MODE: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_MODE, (uint8_t)v, 0); break;
    case S_REV: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_FLAGS, (uint8_t)(v ? q->flags | PAD_REV : q->flags & ~PAD_REV), 0); break;
    case S_TEMPO: app_push_i(a, CMD_SET_PAD, (uint8_t)l, PAD_F_FLAGS, (uint8_t)(v ? q->flags | PAD_TEMPO : q->flags & ~PAD_TEMPO), 0); break;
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

/* el giro: en EDIT y TAKES las perillas están dibujadas (sin el recuadro grande); en las demás, la
 * línea de arriba dice qué se movió */
static void turned(bm_app *a, int k, const bxp *p, int v)
{
    if (v < 0) return;
    if (a->view == V_MACH && slicer_knobs_shown(a)) { a->ov.on = 0; return; }
    char b[12], ti[22];
    slicer_fmt(a, p, v, b, sizeof b);
    snprintf(ti, sizeof ti, "P%d %s", pad_sel(a) + 1, T(p->name));
    app_overlay(a, k, ti, b, "", slicer_pct(a, p, v), p->idx == S_PITCH && p->kind == K_SLICE ? 128 : -1, bm_knob_color(k));
}

/* la rejilla (V_CH): K1-K4 del pad elegido */
void slicer_grid_knob(bm_app *a, int k, int d) { if (k >= 0 && k < 4) turned(a, k, &SL_GRID[k], slicer_turn(a, &SL_GRID[k], d)); }
void slicer_grid_legend(const bm_app *a, bm_legend L[4]) { slicer_legend_of(a, SL_GRID, L); }

/* ------------------------------------------------------------ cortar y grabar */
/* la toma que cortan HITS, 8 y 16: en SAMPLE la de la cinta; en PAD la del pad (vacío: ninguna) */
static int cut_src(const bm_app *a)
{
    if (tape_on(a)) return slicer_src(a);
    const bm_pad *p = cpad(a);
    return bm_pad_ok(p) && p->src < BM_TAKES ? p->src : -1;
}

/* how: 0 en los golpes, 8 o 16 partes iguales; UNDO regresa los pads y la secuencia */
static void cut_take(bm_app *a, int src, int how)
{
    app_pad_undo_save(a);
    a->pad_undo_tr = a->pat.tr[SL]; a->pad_undo_seq = 1;
    int n = app_kit_from_take(a, src, how);
    char b[30];
    snprintf(b, sizeof b, TF("%d PADS + SEQUENCE"), n);
    app_toast(a, b);
}

static void cut(bm_app *a, int how)
{
    int src = cut_src(a);
    if (src < 0) { app_toast(a, tape_on(a) ? "NO TAKE" : "EMPTY PAD: PICK A TAKE"); return; }
    cut_take(a, src, how);
}

static void pad_copy(bm_app *a)
{
    if (!bm_pad_ok(cpad(a))) { app_toast(a, "EMPTY PAD: PICK A TAKE"); return; }
    a->pad_clip = *cpad(a); a->pad_clip_lv = a->pat.tr[SL].lane[pad_sel(a)].level; a->pad_clip_ok = 1;
    char b[24]; snprintf(b, sizeof b, TF("PAD %d COPIED"), pad_sel(a) + 1);
    app_toast(a, b);
}

static void pad_paste(bm_app *a)
{
    if (!a->pad_clip_ok || !bm_app_src_ok(a, a->pad_clip.src)) { app_toast(a, "COPY A PAD FIRST"); return; }
    app_pad_undo_save(a);
    memcpy(a->pad_stage, a->pat.pad, sizeof a->pad_stage);
    a->pad_stage[pad_sel(a)] = a->pad_clip;
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = CMD_SET_PAD; c.b = PAD_F_BULK; c.u.ptr = a->pad_stage;
    if (!bm_cmd_push(&a->cmdq, &c)) a->cmd_lost++;
    app_push_i(a, CMD_SET_LANE, SL, (uint8_t)pad_sel(a), LN_LEVEL, a->pad_clip_lv);
    app_edited(a);
    char b[24]; snprintf(b, sizeof b, TF("PASTED ON PAD %d"), pad_sel(a) + 1);
    app_toast(a, b);
}

/* SAMPLE: graba lo que suena (la mezcla) desde el próximo compás, los compases de BARS; parado,
 * empieza con PLAY. Otra vez: para. La toma se guarda al parar y queda en la cinta. Con pad_target >= 0
 * empieza ya y la toma va a ese pad (REC + pad, o START en HOLD PAD). */
static void sample_on(bm_app *a, int pad_target)
{
    const bm_status *st = &a->ctx.st;
    if (st->smp_rec || st->smp_armed) { app_push_i(a, CMD_SMP_REC, 0, 0, 0, 0); app_toast(a, "SAMPLE STOPPED"); return; }
    if (st->smp_unsaved) { app_toast(a, "STOP: THE LAST SAMPLE IS SAVED FIRST"); return; }
    uint32_t room_samp = (bm_app_rec_room(a) / BM_ADPCM_BLK) * BM_ADPCM_PER_BLK;
    uint32_t cap = a->bx.hkey ? BM_SMP_ADPCM_MAX : (uint32_t)bars_of(bars_idx(a)) * bar_samples(a);   /* sostenido: hasta soltar */
    if (cap > BM_SMP_ADPCM_MAX) cap = BM_SMP_ADPCM_MAX;
    if (cap > room_samp) cap = room_samp;
    if (cap < BM_ADPCM_PER_BLK) { app_toast(a, "NO ROOM: DELETE A TAKE"); return; }
    a->bx.scap = cap;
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

static void sample(bm_app *a)
{
    if (a->bx.page != BXP_MAIN || slicer_sub(a) != SLE_SAMPLE) { a->bx.page = BXP_MAIN; a->bx.sub[BXP_MAIN] = SLE_SAMPLE; a->ov.on = 0; }
    if (a->bx.shold && !a->ctx.st.smp_rec && !a->ctx.st.smp_armed) { app_toast(a, "HOLD A WHITE KEY TO SAMPLE"); return; }
    sample_on(a, -1);
}

/* PLAY: suena la toma entera; otra vez, para. Cada blanca que tocas mientras suena corta ahí (live_cut). */
static void tape_play(bm_app *a)
{
    if (a->bx.cplay) { app_push_i(a, CMD_SMP_PREVIEW, 0, 0, 0, 0); a->bx.cplay = 0; return; }
    int s = cut_src(a);
    bm_smp_src m;
    if (s < 0 || !bm_app_src_info(a, (uint8_t)s, &m) || !m.len) { app_toast(a, "NO TAKE"); return; }
    a->bx.csrc = (uint8_t)s; a->bx.cset = 1;
    a->bx.cplay = 1; a->bx.cprev = 0; a->bx.cplay_t = a->now;
    uint8_t sh = m.len > 0xFFFFu;                         /* no entra en 16 bits: de a dos muestras */
    app_push_i(a, CMD_SMP_PREVIEW, 1, a->bx.csrc, sh, (int32_t)((m.len >> sh) << 16));
}

/* un corte donde va la toma: ese pad empieza ahí y llega al final; el del corte anterior termina ahí */
static void live_cut(bm_app *a, int w)
{
    bm_smp_src m;
    if (!bm_app_src_info(a, a->bx.csrc, &m) || m.len < 128) return;
    uint32_t at = a->ctx.st.smp_prev ? a->ctx.st.smp_pos : 0;
    if (at > m.len - 64) at = m.len - 64;
    uint8_t pi = (uint8_t)(w & 15);
    if (!a->bx.cprev) app_pad_undo_save(a);
    else if (a->bx.cprev != pi + 1) {
        if (at < a->bx.cin + 64) return;                  /* pegado al anterior: no cabe un pad */
        push_pad_range(a, (uint8_t)(a->bx.cprev - 1), a->bx.cin, at - a->bx.cin);
    }
    if (!bm_pad_ok(&a->pat.pad[pi])) app_push_i(a, CMD_SET_PAD, pi, PAD_F_CLEAR, 0, 0);
    app_push_i(a, CMD_SET_PAD, pi, PAD_F_SRC, a->bx.csrc, 0);
    push_pad_range(a, pi, at, m.len - at);
    a->bx.cin = at; a->bx.cprev = (uint8_t)(pi + 1);
    a->sel_lane[SL] = pi;
    app_edited(a);
    char b[24];
    snprintf(b, sizeof b, TF("CUT ON PAD %d"), pi + 1);
    app_toast(a, b);
}

/* la toma que se escucha llegó al final */
void slicer_tick(bm_app *a)
{
    if (a->bx.cplay && !a->ctx.st.smp_prev && a->now - a->bx.cplay_t > 150u) a->bx.cplay = 0;
}

void slicer_key_up(bm_app *a, int k)
{
    if (a->bx.hkey != k + 1) return;                      /* HOLD PAD: soltar termina la toma */
    a->bx.hkey = 0;
    if (a->ctx.st.smp_rec) app_push_i(a, CMD_SMP_REC, 0, 0, 0, 0);
}

/* PRESETS en SAMPLE y TAKES, y K1 de TAKES: la toma de la cinta */
static void tape_pick(bm_app *a, int d)
{
    uint8_t list[BM_TAKES];
    int n = 0, s = slicer_src(a), i = 0;
    for (int t = 0; t < BM_TAKES; t++) if (a->take[t].valid) list[n++] = (uint8_t)t;
    if (!n) { app_toast(a, "NO TAKE"); return; }
    while (i < n && list[i] != s) i++;
    i = i >= n ? 0 : ((i + app_lst(a, d)) % n + n) % n;
    if (a->bx.cplay) tape_play(a);                        /* otra toma: la que sonaba para */
    slicer_tape(a, list[i]);
    a->ov.on = 0;                                         /* la pantalla dice cuál */
}

void slicer_tape(bm_app *a, int src)
{
    if (src >= 0 && src < BM_TAKES && a->take[src].valid) { a->bx.csrc = (uint8_t)src; a->bx.cset = 1; }
}

/* la toma recién guardada: a la cinta; con CUT, además se reparte sola en los pads */
bool slicer_new_take(bm_app *a, int src)
{
    slicer_tape(a, src);
    if (!(a->bx.scut & 3)) return false;
    static const uint8_t HOW[4] = {0, 0, 8, 16};
    cut_take(a, src, HOW[a->bx.scut & 3]);
    return true;
}

/* TAKES, la negra 11: borrar la toma elegida (dos veces) */
static void take_delete(bm_app *a)
{
    int s = slicer_src(a);
    char b[30];
    if (s < 0) { app_toast(a, "NO TAKE"); return; }
    if (app_playing(a)) { app_toast(a, "STOP FIRST"); return; }
    if (!confirmed(a, CF_DELETE)) { app_toast(a, "DELETE AGAIN TO CONFIRM"); return; }
    if (a->bx.cplay) tape_play(a);
    bm_app_take_delete(a, s);
    snprintf(b, sizeof b, TF("TAKE %02d DELETED"), s + 1);
    app_toast(a, b);
}

/* ------------------------------------------------------------ botones, teclas y perillas */
bool slicer_button(bm_app *a, int id, bm_gkind k)
{
    if (id == BTN_REC) {                                  /* REC: graba los pads que tocas; 2 s borra la secuencia */
        if (k == G_LONG) mach_rec(a, k);
        else if (k == G_TAP) app_rec_set(a, !a->rec);
        return true;
    }
    if (id == BTN_OCT_DN && k == G_PRESS) { app_pad_undo(a); return true; }
    if (k != G_TAP && k != G_HOLD) return true;
    if (id == BTN_SEQ || id == BTN_LFO || id == BTN_SCL) {   /* la rejilla, o su capa */
        app_slicer_grid(a, id == BTN_LFO ? L_ACC : id == BTN_SCL ? L_MUTE : L_NONE);
        return true;
    }
    int p = slicer_page_of(id);
    if (p < 0) return true;                               /* lo demás (OCT, ARP...) no hace nada */
    bm_bx7ui *u = &a->bx;
    u->row = 0;
    if (u->page != p) { u->page = (uint8_t)p; u->sub[p] = 0; }
    else if (pages(p) > 1) u->sub[p] = (uint8_t)((u->sub[p] + 1) % pages(p));   /* la siguiente, en círculo */
    else { app_slicer_grid(a, L_NONE); return true; }    /* de una página: otra vez, la rejilla */
    a->ov.on = 0;
    return true;
}

void slicer_key(bm_app *a, int k, int w, int b)
{
    if (w >= 0) {                                         /* blancas: REC + pad graba directo al pad; con PLAY sonando, cortan; si no, tocan */
        if (bm_gesture_is_down(&a->ges, BTN_REC)) { sample_on(a, w & 15); return; }
        if (a->bx.page == BXP_MAIN && slicer_sub(a) == SLE_SAMPLE && a->bx.shold) {   /* HOLD PAD: graba mientras la sostienes */
            if (a->bx.hkey) return;
            a->bx.hkey = (uint8_t)(k + 1);
            sample_on(a, w & 15);
            return;
        }
        if (a->bx.cplay && a->bx.page == BXP_MAIN) live_cut(a, w); else app_pad_down(a, k, w);
        return;
    }
    if (a->bx.page == BXP_GLO) { if (b == B_PLAY) tape_play(a); else if (b == B_SMP) take_delete(a); return; }
    if (a->bx.page != BXP_MAIN) return;
    switch (b) {
    case B_HITS: cut(a, 0); return;
    case B_8: cut(a, 8); return;
    case B_16: cut(a, 16); return;
    case B_COPY: pad_copy(a); return;
    case B_PASTE: pad_paste(a); return;
    case B_PLAY: tape_play(a); return;
    case B_UNDO: app_pad_undo(a); return;
    case B_SMP: sample(a); return;
    default: return;
    }
}

void slicer_encoder(bm_app *a, int id, int d)
{
    char b[24];
    switch (id) {
    case ENC_SELECT:                                      /* la fila que mueven las perillas */
        if (a->bx.page == BXP_FX) { a->bx.sub[BXP_FX] ^= 1; a->ov.on = 0; }
        if (a->bx.page == BXP_MAIN && slicer_sub(a) == SLE_PAD) a->bx.row = (uint8_t)((a->bx.row + 1) & 1);
        return;
    case ENC_ALGO: {                                      /* el pad */
        int v = bm_clampi(pad_sel(a) + app_lst(a, d), 0, BM_LANES - 1);
        if (v == pad_sel(a)) return;
        a->sel_lane[SL] = (uint8_t)v;
        if (bm_pad_ok(cpad(a))) bm_app_src_name(a, cpad(a)->src, b, sizeof b); else snprintf(b, sizeof b, "%s", T("EMPTY"));
        char ti[12]; snprintf(ti, sizeof ti, TF("PAD %d"), v + 1);
        if (a->bx.page == BXP_MAIN) a->ov.on = 0;         /* PAD ya lo muestra */
        else app_overlay(a, -1, ti, b, "", v * 17, -1, bm_track_color(SL));
        return;
    }
    case ENC_PRESETS:                                     /* la toma del pad, entera (en SAMPLE y TAKES: la de la cinta) */
        if (tape_on(a)) tape_pick(a, d); else { if (a->enc_new) app_pad_undo_save(a); app_enc_source(a, SL, d); }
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
    *sel = a->bx.page == BXP_MAIN && slicer_sub(a) == SLE_PAD ? "ROW" : "-"; *alg = "PAD"; *pre = "TAKE";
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
    case BXP_FX: snprintf(buf, (size_t)cap, "%s", T("EFFECTS")); break;
    case BXP_GLO: snprintf(buf, (size_t)cap, "%s", T("TAKES")); break;
    default: if (s == SLE_SAMPLE) snprintf(buf, (size_t)cap, "%s", T("SAMPLE")); else snprintf(buf, (size_t)cap, TF("PAD %d"), pad_sel(a) + 1); break;
    }
    return buf;
}

static void tool(const bm_app *a, bm_keyfn K[BM_KEYS], int b, const char *n, uint8_t led, uint16_t c)
{
    (void)a;
    bm_keyfn *f = &K[bm_black_key(b)];
    snprintf(f->label, sizeof f->label, "%s", n);
    f->led = led; f->color = c;
}

/* las blancas son los 16 pads: el elegido ON, con toma MID (destella al sonar), vacío OFF (DIM si puede
 * recibir un corte o una toma). Las negras, las herramientas: apagadas si ahora no tienen con qué. */
void slicer_keys(const bm_app *a, bm_keyfn K[BM_KEYS])
{
    memset(K, 0, sizeof(bm_keyfn) * BM_KEYS);
    const bm_status *st = &a->ctx.st;
    bool main = a->bx.page == BXP_MAIN, takes = a->bx.page == BXP_GLO;
    bool put = main && (a->bx.cplay || (a->bx.shold && slicer_sub(a) == SLE_SAMPLE));
    for (int w = 0; w < 16; w++) {
        bm_keyfn *f = &K[bm_white_key(w)];
        bool ok = bm_pad_ok(&a->pat.pad[w]);
        snprintf(f->label, sizeof f->label, "P%d", w + 1);
        f->led = w == pad_sel(a) ? LED_ON : ok ? LED_MID : put ? LED_DIM : LED_OFF;
        f->color = bm_track_color(SL);
        f->live = (uint8_t)(ok && a->now < a->lane_flash[SL][w]);
    }
    if (!main && !takes) return;
    uint8_t ok = cut_src(a) >= 0 ? LED_MID : LED_OFF;
    tool(a, K, B_PLAY, "PLY", a->bx.cplay ? LED_ON : ok, C_GREEN);
    if (takes) { tool(a, K, B_SMP, "DEL", ok ? LED_DIM : LED_OFF, C_RED); return; }
    tool(a, K, B_HITS, "HIT", ok, C_CYAN); tool(a, K, B_8, "8", ok, C_CYAN); tool(a, K, B_16, "16", ok, C_CYAN);
    tool(a, K, B_COPY, "CPY", bm_pad_ok(cpad(a)) ? LED_MID : LED_OFF, C_WHITE);
    tool(a, K, B_PASTE, "PST", a->pad_clip_ok ? LED_MID : LED_OFF, C_WHITE);
    tool(a, K, B_UNDO, "UND", undo_ok(a) ? LED_MID : LED_OFF, C_YELLOW);
    tool(a, K, B_SMP, "SMP", st->smp_rec ? LED_ON : st->smp_armed ? LED_BREATH : LED_DIM, C_RED);
}

/* la cabecera: lo que graba SAMPLE; con PLAY, qué hacen las blancas; si no, la toma (de la cinta o del pad) */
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
    if (a->bx.cplay && a->bx.page == BXP_MAIN) { snprintf(b, (size_t)cap, "%s", T("TAP WHITE KEYS TO CUT")); return; }
    char tk[16];
    if (tape_on(a)) {
        int s = slicer_src(a);
        if (s < 0) snprintf(b, (size_t)cap, "%s", T("NO TAKE")); else bm_app_src_name(a, (uint8_t)s, b, cap);
        return;
    }
    if (bm_pad_ok(cpad(a))) bm_app_src_name(a, cpad(a)->src, tk, sizeof tk); else snprintf(tk, sizeof tk, "%s", T("EMPTY"));
    if (a->bx.page == BXP_MAIN) snprintf(b, (size_t)cap, "%s", tk);
    else snprintf(b, (size_t)cap, "P%d %s", pad_sel(a) + 1, tk);
}

bool slicer_knobs_shown(const bm_app *a) { return a->bx.page == BXP_MAIN || a->bx.page == BXP_ENV || a->bx.page == BXP_FX || a->bx.page == BXP_GLO; }
