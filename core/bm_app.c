/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — aplicación: estado, guardado, tomas del sampler y tick (DISENO_3.0).
 * Los botones, las teclas y las perillas están en bm_input.c. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "bm_app_int.h"
#include "bm_util.h"
#include "bm_rom.h"
#include "bm_params.h"
#include "bm_snap.h"
#include "bm_wt.h"
#include "bm_kit.h"
#include "bm_mach.h"

static const uint8_t KNOB_PAL[4] = {5, 6, 8, 10};
static const int16_t ENTER_MS[5] = {0, 250, 400, 800, -1};

const char *bm_track_name(const bm_app *a, int t)
{
    t %= BM_TRACKS;
    return bm_engine_names[a->pat.trk[t].engine % ENG_COUNT];
}
uint16_t bm_track_color(int t) { return bm_pal[15 + t % BM_TRACKS]; }
const char *bm_kit_name(int kit) { return bm_kits[(kit % BM_KITS_N + BM_KITS_N) % BM_KITS_N].name; }

int bm_sound_count(const bm_app *a, int t)
{
    if (bm_is_tr(&a->pat, t)) return BM_KITS_N;
    if (a->pat.trk[t].engine == ENG_ACID) return BM_AC_PRESETS;
    if (a->pat.trk[t].engine == ENG_FM) return BM_FM_PATCHES;   /* bancos de usuario apagados hasta tener todas las máquinas */
    if (a->pat.trk[t].engine == ENG_STRING) return BM_ST_PRESETS;
    if (a->pat.trk[t].engine == ENG_MODAL) return BM_MD_PRESETS;
    if (a->pat.trk[t].engine == ENG_PIANO) return BM_PN_PRESETS;
    int n = bm_snap_count(a->pat.trk[t].engine);
    return n ? n : 1;
}

const char *bm_sound_name(const bm_app *a, int t)
{
    int s = a->pat.trk[t].source % bm_sound_count(a, t);
    if (bm_is_tr(&a->pat, t)) return bm_kit_name(s);
    if (a->pat.trk[t].engine == ENG_ACID) return bm_ac_presets[s].name;
    if (a->pat.trk[t].engine == ENG_FM) return bm_fm_patch_name(s);
    if (a->pat.trk[t].engine == ENG_STRING) return bm_st_presets[s].name;
    if (a->pat.trk[t].engine == ENG_MODAL) return bm_md_presets[s].name;
    if (a->pat.trk[t].engine == ENG_PIANO) return bm_pn_presets[s].name;
    return bm_snap_name(a->pat.trk[t].engine, s);
}
uint16_t bm_knob_color(int i) { return bm_pal[KNOB_PAL[i & 3]]; }
void bm_app_cpu(bm_app *a, int pct) { a->cpu = (uint8_t)bm_clampi(pct, 0, 255); }

int app_machine_track(const bm_app *a, int engine)
{
    for (int t = BM_TR_TRACKS; t < BM_TRACKS; t++) if (a->pat.trk[t].engine == engine) return t;
    return -1;
}

/* BITTAL (un canal a la vez): sus dos tablas, armadas en RAM desde el espectro del snapshot
 * (core/bm_wt.h). Se rearman cuando cambia el sonido o la tabla elegida con ALGORITHM; mientras,
 * ese oscilador calla. */
static void app_tables(bm_app *a)
{
    const int t = app_machine_track(a, ENG_BITTAL);
    if (t < 0) return;
    const uint8_t *q = a->pat.prm[t];
    int n = bm_snap_count(ENG_BITTAL);
    for (int o = 0; o < 2; o++) {
        int tab = q[o ? BT_TAB2 : BT_TAB1];
        int own = n ? a->pat.trk[t].source % n : 0;
        const uint8_t *s = bm_snap_get(ENG_BITTAL, tab ? tab - 1 : own);
        const uint8_t *spec = s ? bm_snap_table(s, tab ? 0 : o) : NULL;
        uint32_t sig = s ? (uint32_t)(s[8] | s[9] << 8) * 4u + (uint32_t)(tab ? 2 : o) + 1u : 0;
        if (sig == a->wt_sig[o]) continue;
        bm_wt_build(o, spec);
        a->wt_sig[o] = sig;
    }
}
int bm_app_layer(const bm_app *a) { return a->layer; }
int bm_app_enter_ms(const bm_app *a) { return ENTER_MS[a->set.enter % 5]; }

/* ------------------------------------------------------------ comandos */
static bool push_off(bm_app *a, uint8_t t, uint8_t note)
{
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = CMD_NOTE_OFF; c.a = t; c.b = note;
    return bm_cmd_push(&a->cmdq, &c);
}

/* un NOTE_OFF que espera: a su hora (at), o el primero que entre si la cola estaba llena */
void app_off_later(bm_app *a, uint8_t t, uint8_t note, uint32_t at)
{
    a->off_late++;
    if (a->offq_n >= sizeof a->offq / sizeof a->offq[0]) {   /* sin lugar: el más viejo sale ya */
        push_off(a, a->offq[0].t, a->offq[0].note);
        memmove(&a->offq[0], &a->offq[1], sizeof a->offq - sizeof a->offq[0]);
        a->offq_n--;
    }
    a->offq[a->offq_n].at = at; a->offq[a->offq_n].t = t; a->offq[a->offq_n].note = note;
    a->offq_n++;
}

/* los que esperan; con force, también los de esa nota aunque no sea su hora (va a sonar otra vez) */
static void offq_run(bm_app *a, uint32_t now, int t, int note)
{
    for (int i = 0; i < a->offq_n;) {
        bool mine = t >= 0 && a->offq[i].t == t && a->offq[i].note == note;
        if ((mine || (int32_t)(now - a->offq[i].at) >= 0) && push_off(a, a->offq[i].t, a->offq[i].note)) {
            memmove(&a->offq[i], &a->offq[i + 1], (size_t)(a->offq_n - i - 1) * sizeof a->offq[0]);
            a->offq_n--;
        } else i++;
    }
}

void app_push(bm_app *a, uint8_t type, uint8_t x, uint8_t y, uint8_t z)
{
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = type; c.a = x; c.b = y; c.c = z;
    if (type == CMD_NOTE_ON && a->offq_n) offq_run(a, a->now, x, y);   /* el NOTE_OFF pendiente de esa nota va antes */
    if (bm_cmd_push(&a->cmdq, &c)) return;
    a->cmd_lost++;
    if (type == CMD_NOTE_OFF) app_off_later(a, x, y, a->now);         /* un NOTE_OFF nunca se pierde: nota colgada */
}

void app_push_i(bm_app *a, uint8_t type, uint8_t x, uint8_t y, uint8_t z, int32_t i)
{
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = type; c.a = x; c.b = y; c.c = z; c.u.i = i;
    if (!bm_cmd_push(&a->cmdq, &c)) a->cmd_lost++;
}

void app_push_ptr(bm_app *a, uint8_t type, uint8_t x, const void *p)
{
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = type; c.a = x; c.u.ptr = p;
    if (!bm_cmd_push(&a->cmdq, &c)) a->cmd_lost++;
}

void app_push_ev(bm_app *a, int t, int s, int k, const bm_event *e)
{
    bm_cmd c;
    memset(&c, 0, sizeof c);
    c.type = CMD_SET_EVENT; c.a = (uint8_t)t; c.b = (uint8_t)s; c.c = (uint8_t)k; c.u.ev = *e;
    if (!bm_cmd_push(&a->cmdq, &c)) a->cmd_lost++;
}

void app_edited(bm_app *a) { a->dirty = 1; a->t_edit = a->now; }
void app_set_track(bm_app *a, int t, uint8_t off, int v) { app_push(a, CMD_SET_TRACK, (uint8_t)t, off, (uint8_t)v); app_edited(a); }
void app_set_meta(bm_app *a, uint8_t off, int v) { app_push(a, CMD_SET_META, 0, off, (uint8_t)v); app_edited(a); }

void app_toast(bm_app *a, const char *msg)
{
    snprintf(a->toast, sizeof a->toast, "%s", msg);
    a->toast_until = a->now + UI_TOAST_MS;
}

void app_overlay(bm_app *a, int enc, const char *title, const char *val, const char *unit, int pct, int ghost, uint16_t col)
{
    bm_overlay *o = &a->ov;
    o->on = 1; o->enc = (uint8_t)enc; o->pct = (uint8_t)bm_clampi(pct, 0, 255);
    o->ghost = (uint8_t)(ghost < 0 ? 255 : bm_clampi(ghost, 0, 254));
    o->color = col;
    o->beat = 0;
    o->knob = a->enc_cur;                  /* la perilla que gira (0 si no vino de una perilla) */
    snprintf(o->title, sizeof o->title, "%s", title);
    snprintf(o->val, sizeof o->val, "%s", val);
    snprintf(o->unit, sizeof o->unit, "%s", unit);
    o->until = a->now + UI_OVERLAY_MS;
}

int app_scale(const bm_app *a, int t, int *root)
{
    const bm_track *tk = &a->pat.trk[t % BM_TRACKS];
    if (tk->scl != 0xFF && tk->scl < BM_SCALES) { *root = tk->scl_root % 12; return tk->scl; }
    *root = a->pat.meta.root % 12;
    return a->pat.meta.scale % BM_SCALES;
}

const char *bm_lane_name(const bm_app *a, int t, int lane)
{
    static char buf[2][8];
    static int k;
    if (bm_is_tr(&a->pat, t)) return bm_lane_label(bm_trk_trc(&a->pat, t), a->pat.trk[t].source, lane);
    k ^= 1;
    if (t == 1) snprintf(buf[k], sizeof buf[k], "P%d", (lane & 15) + 1);     /* pads: P1..P16 */
    else snprintf(buf[k], sizeof buf[k], "%d", lane + 1);
    return buf[k];
}

int bm_app_grid_len(const bm_app *a, int t)
{
    int m = 1;
    for (int l = 0; l < BM_LANES; l++) { int n = bm_trk_len(&a->pat, t, l); if (n > m) m = n; }
    return m;
}

int bm_app_track_step(const bm_app *a, int t, int lane)
{
    if (!app_playing(a)) return -1;
    uint32_t n = a->ctx.st.tn[t];
    return (int)(n % (uint32_t)bm_trk_len(&a->pat, t, lane));
}

/* ------------------------------------------------------------ almacenamiento */
static const uint8_t *store_ptr(bm_app *a, int obj, int *len)
{
    if (!a->pf.flash_map || obj < 0 || obj >= BM_OBJ_COUNT || a->store.live[obj] < 0) return NULL;
    *len = a->store.live_len[obj];
    return a->pf.flash_map(a->pf.user, BM_STORE_LO + (uint32_t)a->store.live[obj] * BM_SLOT_SIZE + 16u);
}

static void empty_from(bm_pattern *p)
{
    for (int t = 0; t < BM_TRACKS; t++) bm_track_clear_events(p, t);    /* vacío: hereda sonidos */
    for (int i = 0; i < BM_SYN_TRACKS; i++) { p->loop[i].n = 0; p->loop[i].on = 0; }
}

static void pend_drop(bm_app *a, int obj)
{
    int at = a->pend_at[obj], n = a->pend_len[obj];
    memmove(a->pend + at, a->pend + at + n, (size_t)(a->pend_used - at - n));
    a->pend_used = (uint16_t)(a->pend_used - n);
    a->pend_len[obj] = 0;
    for (int i = 0; i < BM_PATTERNS; i++) if (a->pend_len[i] && a->pend_at[i] > at) a->pend_at[i] = (uint16_t)(a->pend_at[i] - n);
}

/* Empaca p en pend como el patrón obj, en lugar de lo que esperaba de él. -1: no cabe (y nada cambió). */
static int pend_put(bm_app *a, int obj, const bm_pattern *p)
{
    int cap = (int)BM_PENDING_LEN - a->pend_used;
    int n = bm_pattern_pack(p, a->pend + a->pend_used, cap < (int)BM_SLOT_BODY ? cap : (int)BM_SLOT_BODY);
    if (n < 0) return -1;
    a->pend_used = (uint16_t)(a->pend_used + n);
    if (a->pend_len[obj]) pend_drop(a, obj);
    a->pend_at[obj] = (uint16_t)(a->pend_used - n); a->pend_len[obj] = (uint16_t)n;
    return 0;
}

static void mutes_base(bm_app *a) { a->base_tm = bm_mutes_get(&a->pat, a->base_lm); }

/* Cambio de patrón: corre en la ISR de audio. Sin escrituras en flash. Lo que cambiaste del que dejas se
 * guarda solo (pedido del usuario, 2026-12-24): queda en pend y va a la flash al parar. Los silencios que
 * tocaste en vivo no: vuelve con los suyos (2026-10-25), salvo que lo guardes con SAVE. Si no cabe, no
 * cambia: antes que perderlo. */
static int app_swap(void *u, int from, int to, bm_pattern *p)
{
    bm_app *a = (bm_app *)u;
    if (a->keep) {
        if (pend_put(a, a->keep - 1, p)) return -1;
        a->keep = 0;
    } else if ((a->dirty || a->ctx.st.edits != a->edits_seen) && from >= 0 && from < BM_PATTERNS) {
        uint16_t lm[BM_TR_TRACKS];
        uint8_t tm = bm_mutes_get(p, lm);
        bm_mutes_set(p, a->base_tm, a->base_lm);
        if (pend_put(a, from, p)) { bm_mutes_set(p, tm, lm); return -1; }
    }
    if (a->pend_len[to]) bm_pattern_unpack(p, a->pend + a->pend_at[to], a->pend_len[to]);   /* guardado, todavía no en la flash */
    else {
        int len = 0;
        const uint8_t *src = store_ptr(a, to, &len);
        if (!(src && len > 0 && bm_pattern_unpack(p, src, len) > 0)) empty_from(p);
    }
    mutes_base(a);
    a->edits_seen = a->ctx.st.edits;
    a->dirty = 0;
    a->swaps++;
    a->set.last_pat = (uint8_t)to;
    a->set_dirty = 1;
    return 0;
}

bool bm_app_src_ok(const bm_app *a, uint8_t src)
{
    if (src & BM_SRC_ROM) return src != BM_SRC_NONE && (src & 0x7F) < bm_rom_nloops;
    return src < BM_TAKES && a->take[src].valid;
}

bool bm_app_src_info(const bm_app *a, uint8_t src, bm_smp_src *out)
{
    memset(out, 0, sizeof *out);
    out->kslice = out->sslice = 0xFF;
    if (!bm_app_src_ok(a, src)) return false;
    if (src & BM_SRC_ROM) {
        const bm_rom_loop *l = &bm_rom_loops[src & 0x7F];
        out->data = l->data; out->len = l->len; out->bpm_x10 = l->bpm_x10; out->bars = l->bars; out->gain = 64;
        return true;
    }
    const bm_take *t = &a->take[src];
    out->data = t->data; out->len = t->len; out->data_bytes = t->data_bytes ? t->data_bytes : t->len;
    out->flags = t->flags; out->rate = t->rate ? t->rate : BM_SMP_RATE;
    out->bpm_x10 = t->bpm_x10; out->bars = t->bars;
    out->gain = t->gain; out->nmarks = t->nmarks;
    memcpy(out->marks, t->marks, sizeof out->marks);
    return true;
}

void bm_app_src_name(const bm_app *a, uint8_t src, char *buf, int cap)
{
    if (src == BM_SRC_NONE) snprintf(buf, (size_t)cap, "NONE");
    else if (src & BM_SRC_ROM) snprintf(buf, (size_t)cap, "%s", (src & 0x7F) < bm_rom_nloops ? bm_rom_loops[src & 0x7F].name : "FAC ?");
    else snprintf(buf, (size_t)cap, TF("TAKE %02d%s"), src + 1, bm_app_src_ok(a, src) ? "" : T(" EMPTY"));
}

int bm_app_sources(const bm_app *a, uint8_t out[BM_TAKES + 8])
{
    int n = 0;
    for (int i = 0; i < bm_rom_nloops && i < 8; i++) out[n++] = (uint8_t)(BM_SRC_ROM | i);
    for (int i = 0; i < BM_TAKES; i++) if (a->take[i].valid) out[n++] = (uint8_t)i;
    return n;
}

void app_send_takes(bm_app *a)
{
    for (int i = 0; i < BM_TAKES; i++) bm_app_src_info(a, (uint8_t)i, &a->take_send[i]);
    app_push_ptr(a, CMD_SMP_TAKES, 0, a->take_send);
}

bool app_take_info(const bm_app *a, int src, bm_smp_src *m)
{
    if (src == BM_TAKE_NEW) {                                /* la recién grabada, todavía en la arena */
        *m = a->ctx.smp[0];
        return a->ctx.st.smp_unsaved && !a->ctx.st.smp_rec && m->len != 0;
    }
    return src >= 0 && src < BM_TAKES && bm_app_src_info(a, (uint8_t)src, m);
}

/* El kit en buffers temporales (para enviarlo al audio por cola de comandos, escritor único). */
static void kit_layout_buf(bm_tr *tr, bm_pad pads[BM_LANES], const bm_take *tk, int src, const uint32_t *marks, int n, bool seq)
{
    for (int i = 0; i < BM_LANES; i++) {
        bm_pad *d = &pads[i];
        bm_pad_clear(d);
        if (i >= n) continue;
        uint32_t e = i + 1 < n ? marks[i + 1] : tk->len;
        d->src = (uint8_t)src;
        d->flags = PAD_TEMPO;                                /* un loop cortado sigue el tempo */
        bm_pad_set_range(d, marks[i], e - marks[i]);
        tr->lane[i].choke = 1;                               /* y sus cortes se cortan entre sí, como el loop */
        tr->lane[i].level = 100;
    }
    if (!seq) return;
    int steps = 16 * bm_clampi(tk->bars ? tk->bars : 1, 1, 4);
    for (int l = 0; l < BM_LANES; l++) tr->lane[l].len = (uint8_t)steps;
    for (int i = 0; i < n; i++) {
        int s = (int)(((uint64_t)marks[i] * (uint32_t)steps + tk->len / 2) / (tk->len ? tk->len : 1u));
        if (s < steps && !(tr->st[i][s] & ST_ON)) tr->st[i][s] = ST_ON;
    }
}

int app_kit_from_take(bm_app *a, int src, int how)
{
    if (src < 0 || src >= BM_TAKES || !a->take[src].valid) return 0;
    const bm_take *tk = &a->take[src];
    uint32_t m[BM_SLICES];
    int n;
    if (how == 0) {
        uint32_t bpm = tk->bpm_x10 ? tk->bpm_x10 : (a->pat.meta.bpm_x10 ? a->pat.meta.bpm_x10 : 1200u);
        uint16_t rate = tk->rate ? tk->rate : BM_SMP_RATE;
        n = bm_slice_onsets_ex((const uint8_t *)tk->data, tk->len, tk->flags, rate, (uint32_t)rate * 150u / bpm, a->slice_sens, m);
    } else {
        n = how > BM_SLICES ? BM_SLICES : how;
        for (int i = 0; i < n; i++) m[i] = tk->len * (uint32_t)i / (uint32_t)n;
    }
    /* 2026-10-22 (pedido del usuario): al cortar, la secuencia se escribe siempre (vía cmdq) */
    bm_tr *tr = &a->scratch.tr;
    *tr = a->pat.tr[1];
    memset(tr->st, 0, sizeof tr->st);
    for (int i = 0; i < BM_LANE_LOCKS; i++) tr->lk[i].lane = 0xFF;
    kit_layout_buf(tr, a->pad_stage, tk, src, m, n, true);
    app_push_ptr(a, CMD_TRACK_BULK, 1, tr);
    {
        bm_cmd c;
        memset(&c, 0, sizeof c);
        c.type = CMD_SET_PAD; c.b = PAD_F_BULK; c.u.ptr = a->pad_stage;
        if (!bm_cmd_push(&a->cmdq, &c)) a->cmd_lost++;
    }
    a->sel_lane[1] = 0;
    app_edited(a);
    return n;
}

void app_pad_take(bm_app *a, int pad, int src)
{
    if (src < 0 || src >= BM_TAKES || !a->take[src].valid) return;
    app_push_i(a, CMD_SET_PAD, (uint8_t)(pad & 15), PAD_F_TAKE, (uint8_t)src, (int32_t)a->take[src].len);
    app_edited(a);
}

/* ------------------------------------------------------------ idioma */
const uint8_t *bm_app_lang_pack(const bm_app *a)
{
    if (!a->pf.flash_map) return NULL;
    const uint8_t *p = a->pf.flash_map(a->pf.user, BM_LANG_LO);
    return bm_lang_check(p, BM_LANG_HI - BM_LANG_LO, NULL) ? p : NULL;
}

int bm_app_lang_load(bm_app *a, int sub, uint32_t off, const uint8_t *d, uint32_t n)
{
    const bm_flash_ops *f = a->pf.flash;
    if (!f || app_playing(a) || a->njob) return -1;        /* escribir la flash corta el audio */
    if (sub == 0 || sub == 3) {
        app_push(a, CMD_ALL_OFF, 0, 0, 0);                  /* calla voces activas antes de tocar la flash */
        bm_lang_use(NULL);                                  /* lo que se borra ya no se lee */
        for (uint32_t s = BM_LANG_LO; s < BM_LANG_HI; s += BM_SECTOR) if (f->erase(s)) return -1;
        if (sub == 3) { a->set.lang = 0; a->set_dirty = 1; a->t_edit = a->now; app_toast(a, "ENGLISH"); }
        return 0;
    }
    if (sub == 1) {
        if (!d || off > BM_LANG_HI - BM_LANG_LO || n > BM_LANG_HI - BM_LANG_LO - off) return -1;
        while (n) {                                         /* de a una página, sin cruzarla */
            uint32_t addr = BM_LANG_LO + off, k = BM_PAGE - (addr % BM_PAGE);
            if (k > n) k = n;
            if (f->program(addr, d, k)) return -1;
            off += k; d += k; n -= k;
        }
        return 0;
    }
    if (sub != 2) return -1;
    const uint8_t *p = bm_app_lang_pack(a);
    if (!p) { app_toast(a, "LANGUAGE PACK IS DAMAGED"); return -1; }
    a->set.lang = 1; a->set_dirty = 1; a->t_edit = a->now;
    bm_lang_use(p);
    app_toast(a, bm_lang_name());
    return 0;
}

static void kit_use(bm_app *a)
{
    const uint8_t *p = a->pf.flash_map ? a->pf.flash_map(a->pf.user, BM_KIT_LO) : NULL;
    bm_kit_use(p, BM_KIT_HI - BM_KIT_LO);
}

int bm_app_kit_load(bm_app *a, int sub, uint32_t off, const uint8_t *d, uint32_t n)
{
    const bm_flash_ops *f = a->pf.flash;
    if (!f || app_playing(a) || a->njob) return -1;        /* escribir la flash corta el audio */
    if (sub == 0 || sub == 3) {
        app_push(a, CMD_ALL_OFF, 0, 0, 0);                  /* calla golpes acústicos antes de borrar la flash */
        bm_kit_use(NULL, 0);                                /* lo que se borra ya no se lee */
        for (uint32_t s = BM_KIT_LO; s < BM_KIT_HI; s += BM_SECTOR) if (f->erase(s)) return -1;
        if (sub == 3) app_toast(a, "DRUM HITS CLEARED");
        return 0;
    }
    if (sub == 1) {
        if (!d || off > BM_KIT_HI - BM_KIT_LO || n > BM_KIT_HI - BM_KIT_LO - off) return -1;
        while (n) {                                         /* de a una página, sin cruzarla */
            uint32_t addr = BM_KIT_LO + off, k = BM_PAGE - (addr % BM_PAGE);
            if (k > n) k = n;
            if (f->program(addr, d, k)) return -1;
            off += k; d += k; n -= k;
        }
        return 0;
    }
    if (sub != 2) return -1;
    const uint8_t *p = a->pf.flash_map ? a->pf.flash_map(a->pf.user, BM_KIT_LO) : NULL;
    if (!bm_kit_valid(p, BM_KIT_HI - BM_KIT_LO)) { app_toast(a, "DRUM KIT IS DAMAGED"); return -1; }
    kit_use(a);
    app_toast(a, "DRUM KIT LOADED");
    return 0;
}

int bm_app_sound_load(bm_app *a, int sub, uint32_t off, const uint8_t *d, uint32_t n)
{
    const bm_flash_ops *f = a->pf.flash;
    if (!f || app_playing(a) || a->njob) return -1;        /* escribir la flash corta el audio */
    switch (sub) {
    case 0: a->snap_len = 0; return 0;
    case 1:
        if (!d || off > BM_SNAP_MAX || n > BM_SNAP_MAX - off) return -1;
        memcpy(a->snap_buf + off, d, n);
        if (off + n > a->snap_len) a->snap_len = (uint16_t)(off + n);
        return 0;
    case 3: {                                               /* off = máquina << 8 | su número en PRESETS */
        app_push(a, CMD_ALL_OFF, 0, 0, 0);
        int eng = (int)(off >> 8), idx = (int)(off & 0xFF);
        const uint8_t *p = eng == ENG_FM ? bm_snap_get(ENG_FM, idx) : bm_snap_get(eng, idx);
        int u = p ? bm_snaps_user_of(p) : -1;
        int r = u < 0 ? -1 : bm_snaps_erase(f, u);
        app_toast(a, r ? "NOT A USER SOUND" : "SOUND DELETED");
        return r;
    }
    case 4: {                                               /* off = su índice entre los del usuario (consola) */
        app_push(a, CMD_ALL_OFF, 0, 0, 0);
        int r = bm_snaps_erase(f, (int)off);
        app_toast(a, r ? "NOT A USER SOUND" : "SOUND DELETED");
        return r;
    }
    case 2: break;
    default: return -1;
    }
    if (!bm_snap_ok(a->snap_buf, a->snap_len)) { app_toast(a, "THAT IS NOT A BUBBA SOUND"); return -1; }
    uint8_t used[BM_TAKE_SECTORS];
    bm_takes_used(a->take, used);
    int i = bm_snaps_write(f, a->pf.flash_map, a->pf.user, a->snap_buf, a->snap_len, used);
    if (i < 0) { app_toast(a, "NO ROOM: DELETE A TAKE OR A SOUND"); return -1; }
    char b[30];
    if (a->snap_buf[4] == ENG_FM) snprintf(b, sizeof b, TF("BX-7 BANK: %d VOICES"), 32);
    else { char nm[13]; memcpy(nm, a->snap_buf + 12, 12); nm[12] = 0; snprintf(b, sizeof b, TF("SOUND SAVED: %s"), nm); }
    app_toast(a, b);
    return 0;
}

void bm_app_takes_reload(bm_app *a)
{
    if (a->pf.flash) bm_takes_scan(a->pf.flash, a->pf.flash_map, a->pf.user, a->take);
    app_send_takes(a);
}

static void put16(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static void put32le(uint8_t *b, uint32_t v) { put16(b, v); put16(b + 2, v >> 16); }

int bm_app_report(const bm_app *a, int what, int idx, uint8_t *o, int cap)
{
    if (what == 0) {
        if (cap < BM_REPORT_LEN) return -1;
        memset(o, 0, BM_REPORT_LEN);
        uint8_t used[BM_TAKE_SECTORS];
        bm_takes_used(a->take, used);
        bm_snaps_mark(used, (int)BM_TAKE_SECTORS);
        uint32_t fs = 0, ss = 0;
        for (int s = 0; s < (int)BM_TAKE_SECTORS; s++) fs += !used[s];
        int nt = 0;
        for (int i = 0; i < BM_TAKES; i++) nt += a->take[i].valid;
        for (int i = 0; i < bm_snaps_user_n(); i++) { int k = 0; bm_snaps_user_p(i, &k); ss += (uint32_t)k; }
        const uint8_t *lp = bm_app_lang_pack(a);
        char ln[12] = {0};
        uint32_t lsz = lp ? bm_lang_check(lp, BM_LANG_HI - BM_LANG_LO, ln) : 0;
        o[0] = 1;                                   /* versión del informe */
        o[1] = (uint8_t)app_playing(a);
        o[2] = a->cpu;
        o[3] = a->set.dual_core;
        o[4] = (uint8_t)nt; o[5] = (uint8_t)bm_snaps_user_n(); o[6] = BM_SNAPS_USER; o[7] = (uint8_t)(lp != NULL);
        put32le(o + 8, bm_takes_len(a->take));
        put32le(o + 12, BM_TAKES_MAX_LEN);
        put32le(o + 16, bm_takes_free(a->take));
        put32le(o + 20, bm_app_rec_room(a));
        put32le(o + 24, BM_TAKE_HI - BM_TAKE_LO);
        put32le(o + 28, fs * BM_SECTOR);
        put32le(o + 32, ss * BM_SECTOR);
        put16(o + 36, BM_SMP_RATE);
        put32le(o + 38, BM_SMP_REC_MAX);
        memcpy(o + 42, ln, 12);
        put16(o + 54, lsz);
        put16(o + 56, BM_LANG_HI - BM_LANG_LO);
        strncpy((char *)o + 58, BM_VERSION_STR, 14);
        return BM_REPORT_LEN;
    }
    if (what == 1) {                                /* toma: id, largo, BPM, compases, ganancia, pads que la usan */
        if (idx < 0 || idx >= BM_TAKES || cap < 12) return -1;
        const bm_take *t = &a->take[idx];
        memset(o, 0, 12);
        o[0] = t->valid; o[1] = (uint8_t)idx;
        put32le(o + 2, t->valid ? t->len : 0);
        put16(o + 6, t->bpm_x10);
        o[8] = t->bars; o[9] = t->gain;
        for (int i = 0; i < BM_LANES; i++) o[10] += t->valid && a->pat.pad[i].src == idx && a->pat.pad[i].len;
        o[11] = t->nmarks;
        if (cap < 16) return 12;
        put16(o + 12, t->valid ? (t->rate ? t->rate : BM_SMP_RATE) : 0);   /* 0.11: las grabadas aquí van a 24 kHz */
        put16(o + 14, t->valid ? t->nsect : 0);
        return 16;
    }
    if (what == 2) {                                /* sonido del usuario: máquina, tamaño, sectores, nombre, autor, licencia, huella */
        int ns = 0;
        const uint8_t *p = bm_snaps_user_p(idx, &ns);
        if (!p || cap < 32) return -1;
        o[0] = p[4]; o[1] = p[6]; o[2] = (uint8_t)ns; o[3] = 0;
        o[4] = p[10]; o[5] = p[11];                /* tamaño (como en la cabecera) */
        o[6] = p[8]; o[7] = p[9];                  /* huella */
        memcpy(o + 8, p + 12, 12);
        memcpy(o + 20, p + 24, 12);
        return 32;
    }
    return -1;
}

void bm_app_take_delete(bm_app *a, int id)
{
    if (id >= 0 && id < BM_TAKES) a->ext_take_del = (uint8_t)(id + 1);
}

uint32_t bm_app_rec_room(const bm_app *a)
{
    uint32_t r = bm_takes_room(a->take);
    return r > BM_SMP_REC_MAX ? BM_SMP_REC_MAX : r;
}

/* ------------------------------------------------------------ trabajos de flash (solo en STOP) */
void app_job(bm_app *a, int type, int arg)
{
    for (int i = 0; i < a->njob; i++) if (a->job[i] == type && a->job_arg[i] == arg) return;
    if (a->njob < BM_JOBS) { a->job[a->njob] = (uint8_t)type; a->job_arg[a->njob] = (uint8_t)arg; a->njob++; }
}

void app_save_jobs(bm_app *a, int with_cur)
{
    if (a->pend_used) app_job(a, JOB_FLUSH_PEND, 0);
    if (with_cur) {
        app_job(a, JOB_SAVE_CUR, 0);
        a->save_swaps = a->swaps;
        if (app_playing(a)) a->keep = (uint8_t)(a->ctx.st.pattern + 1);
    }
}

void app_save_song(bm_app *a) { app_job(a, JOB_SAVE_SONG, 0); }

void app_save_as(bm_app *a, int obj)
{
    app_save_jobs(a, 0);
    app_job(a, JOB_SAVE_AS, obj);
    a->save_swaps = a->swaps;
    if (app_playing(a)) a->keep = (uint8_t)(obj + 1);
}

static int flush_one(bm_app *a)
{
    for (int i = 0; i < BM_PATTERNS; i++) {
        if (!a->pend_len[i]) continue;
        if (bm_store_write(&a->store, (uint8_t)i, a->pend + a->pend_at[i], a->pend_len[i])) return -1;
        pend_drop(a, i);
        return 0;
    }
    a->pend_used = 0;
    return 0;
}

static int flush_pend(bm_app *a)
{
    while (a->pend_used) if (flush_one(a)) return -1;
    return 0;
}

static int write_pattern(bm_app *a, int obj)
{
    int n = bm_pattern_pack(&a->pat, a->pend, BM_SLOT_BODY);     /* pend ya está vacío (flush_pend) */
    if (n < 0) { app_toast(a, "PATTERN FULL: NO ROOM"); return 0; }
    return bm_store_write(&a->store, (uint8_t)obj, a->pend, (uint16_t)n);
}

static int exec_job(bm_app *a, int type, int arg)
{
    char b[30];
    switch (type) {
    case JOB_FLUSH_PEND:
        return flush_pend(a);
    case JOB_SAVE_CUR:
    case JOB_SAVE_AS: {
        if (flush_pend(a)) return -1;
        a->keep = 0;
        if (a->swaps != a->save_swaps) return 0;               /* cambiaste de patrón sonando: ya quedó en pend */
        mutes_base(a);
        int obj = type == JOB_SAVE_AS ? arg : a->ctx.st.pattern;
        if (write_pattern(a, obj)) return -1;
        if (type == JOB_SAVE_AS) { a->ctx.cur_pat = (uint8_t)obj; a->ctx.st.pattern = (uint8_t)obj; a->set.last_pat = (uint8_t)obj; a->set_dirty = 1; }
        a->dirty = 0;
        return 0;
    }
    case JOB_SAVE_SONG: {
        uint8_t buf[2 + 2 * BM_SONG_MAX + sizeof a->song.scene];
        buf[0] = BM_SONG_VER; buf[1] = a->song.n;
        memcpy(buf + 2, a->song.pat, BM_SONG_MAX);
        memcpy(buf + 2 + BM_SONG_MAX, a->song.rep, BM_SONG_MAX);
        memcpy(buf + 2 + 2 * BM_SONG_MAX, a->song.scene, sizeof a->song.scene);
        if (bm_store_write(&a->store, BM_OBJ_SONG, buf, sizeof buf)) return -1;
        a->song_dirty = 0;
        return 0;
    }
    case JOB_SAVE_GLOB:
        a->set.ver = BM_FMT;
        if (bm_store_write_glob(&a->store, (const uint8_t *)&a->set, sizeof a->set)) return -1;
        a->set_dirty = 0;
        return 0;
    case JOB_LOAD:
        app_push(a, CMD_LOAD, (uint8_t)arg, 0, 0);
        return 0;
    case JOB_SAVE_TAKE: {
        const bm_smp_src *m = &a->ctx.smp[0];
        if (!a->ctx.st.smp_unsaved || !m->len) return 0;
        uint32_t db = m->data_bytes ? m->data_bytes : bm_take_data_bytes(m->flags, m->len);
        uint16_t rt = m->rate ? m->rate : BM_SMP_RATE;
        int id = bm_takes_write_ex(a->pf.flash, a->pf.flash_map, a->pf.user, a->take,
                                   (const uint8_t *)m->data, db, m->len, m->flags, rt, m->bpm_x10, m->bars);
        if (id < 0) {
            a->rec_pad = 0;
            app_push_ptr(a, CMD_SMP_DISCARD, 0, &a->smp_send[0]);
            app_toast(a, "NO ROOM IN TAKES: DISCARDED");
            return 0;
        }
        bm_app_src_info(a, (uint8_t)id, &a->smp_send[0]);
        app_push_ptr(a, CMD_SMP_SAVED, 0, &a->smp_send[0]);
        app_send_takes(a);
        uint8_t list[BM_TAKES + 8];
        int nl = bm_app_sources(a, list);
        for (int i = 0; i < nl; i++) if (list[i] == id) a->takes_row = (uint8_t)i;
        if (a->rec_pad >= 1 && a->rec_pad <= BM_LANES) {         /* REC + pad: asignar directo al pad elegido */
            int pi = a->rec_pad - 1;
            a->rec_pad = 0;
            app_pad_undo_save(a);
            app_pad_take(a, pi, id);
            a->sel_lane[1] = (uint8_t)pi;
            snprintf(b, sizeof b, TF("TAKE %02d ON PAD %d"), id + 1, pi + 1);
            app_toast(a, b);
            return 0;
        }
        /* 2026-10-29 (pedido del usuario): nada se reparte solo; la toma queda en la cinta (EDIT > SAMPLE)
         * para cortarla cuando quieras, salvo que CUT diga cómo */
        if (slicer_new_take(a, id)) return 0;
        snprintf(b, sizeof b, TF("TAKE %02d READY TO CUT"), id + 1);
        app_toast(a, b);
        return 0;
    }
    case JOB_TAKE_META:
        if (arg < BM_TAKES && a->take[arg].valid) {
            if (flush_pend(a)) return -1;
            if (bm_takes_update(a->pf.flash, &a->take[arg], a->pend)) return -1;
        }
        a->take_dirty &= (uint8_t)~(1u << arg);
        return 0;
    case JOB_TAKE_ERASE:
        if (arg < BM_TAKES && a->take[arg].valid) {
            if (bm_takes_erase(a->pf.flash, &a->take[arg])) return -1;
            for (int i = 0; i < BM_LANES; i++) if (a->pat.pad[i].src == arg) app_push_i(a, CMD_SET_PAD, (uint8_t)i, PAD_F_CLEAR, 0, 0);   /* sus pads quedan vacíos */
            app_send_takes(a);
            app_edited(a);
        }
        return 0;
    }
    return 0;
}

static void jobs_run(bm_app *a)
{
    if (!a->njob) return;
    int flash = 0;
    for (int i = 0; i < a->njob; i++) if (a->job[i] != JOB_LOAD) flash = 1;
    if (flash) {
        if (app_playing(a)) {                                   /* sonando: espera a que pares (la flash pausa el audio) */
            int n = 0;
            for (int i = 0; i < a->njob; i++) {
                if (a->job[i] == JOB_LOAD) { exec_job(a, JOB_LOAD, a->job_arg[i]); continue; }
                a->job[n] = a->job[i]; a->job_arg[n] = a->job_arg[i]; n++;
            }
            a->njob = n;
            if (a->job_fading) { app_push(a, CMD_FADE, 0, 0, 0); a->job_fading = 0; }   /* le diste PLAY mientras escribía */
            return;
        }
        if (!a->pf.flash) { a->njob = 0; return; }
        if (a->cmdq.r != a->cmdq.w) return;
        if (!a->job_fading) { app_push(a, CMD_FADE, 1, 0, 0); a->job_fading = 1; return; }
        if (!a->ctx.st.faded) return;
    }
    int err = 0;
    if (flash && a->pend_used) {                                /* de a uno por vuelta: varios seguidos pararían la pantalla y el watchdog es de 4 s */
        err = flush_one(a);
        if (!err && a->pend_used) return;
    }
    for (int i = 0; i < a->njob; i++) err |= exec_job(a, a->job[i], a->job_arg[i]);
    a->njob = 0;
    if (a->job_fading) { app_push(a, CMD_FADE, 0, 0, 0); a->job_fading = 0; }
    if (err) app_toast(a, "FLASH ERROR");
}

/* ------------------------------------------------------------ patrones de fábrica (primer arranque) */
static void ev_set(bm_pattern *p, int t, int s, int k, int note, int vel, int len, int prob)
{
    bm_event *e = bm_ev(p, t, s, k);
    bm_event_clear(e);
    e->note = (uint8_t)note; e->vel = (uint8_t)vel; e->len = (uint8_t)len; e->prob = (uint8_t)prob;
}

/* Patrones de fábrica (2026-10-24, pedido del usuario): "Around the World" (Daft Punk, 1997) entera con
 * solo dos patrones, las dos secuencias base: 1 VERSO y 2 ESTRIBILLO (lo único que cambia es el bajo).
 * Las demás secciones son instrumentos que entran y salen: escenas. Los patrones 3-9 quedan libres.
 * Fuentes: tempo y tono de Wikipedia (121.3 BPM, Mi menor). La armonía y la forma del bajo, de Attack
 * Magazine ("Daft Punk basslines: the ultimate guide": verso Am C Em D con los acordes una semicorchea
 * antes del tiempo, estribillo Em Em C Bm) y Ableton Learning Music (la escalera). Las notas de bajo,
 * teclados, guitarra y voz están transcritas de las pistas separadas del tema (seguimiento de altura,
 * rejilla de 1/16 a 121.3 BPM; los ecos de la guitarra quedaron para el delay). Coinciden con lo publicado.
 * Lo nuestro: la batería (no venía separada: house de cuatro con el 909), los sonidos de cada máquina y
 * las escenas.
 * Canales: T1 BR-8 909 · T2 Slicer, la voz: TOMA 01 = "a-round the world, a-" y TOMA 02 = "-round the
 * world" (un compás cada una; se suben aparte con tools/fm1/toma.py y nunca van en el firmware: sin ellas
 * los pads no suenan) · T3 BB-303 el riff del teclado · T4 B-MINI el bajo · T5 BX-7 la guitarra ·
 * T6 BUNO-6 los acordes del teclado. La escena B es todo muteado (scenes_default). */
static void tr_on(bm_tr *d, int lane, const char *pat, uint8_t extra)
{
    for (int s = 0; pat[s] && s < BM_STEPS; s++)
        if (pat[s] == 'x' || pat[s] == 'X') d->st[lane][s] = (uint8_t)(ST_ON | (pat[s] == 'X' ? ST_ACC : 0) | extra);
}

static void snd(bm_pattern *p, int t, int preset) { p->trk[t].source = (uint8_t)preset; bm_preset_apply(p, t, preset); }

/* una escena guardada: los canales muteados (bit = T1..T6) y los instrumentos muteados de la batería */
static void scene_set(bm_song *song, int pat, int i, uint8_t trk, uint16_t drums)
{
    bm_scene *s = &song->scene[pat][i];
    s->flags = SCN_STORED; s->trk_mute = trk; s->lane_mute[0] = drums;
}

/* una línea: paso, nota, largo en pasos; f = ATW_SL (liga con la siguiente: slide) o ATW_DN (nota muerta:
 * suave y corta). Varias notas en el mismo paso van en casillas distintas (un acorde). */
typedef struct { int8_t s, n, len, f; } atw_note;
#define ATW_SL 1
#define ATW_DN 2
static void atw_put(bm_pattern *p, int t, const atw_note *L, int n, int vel, int length)
{
    uint8_t k[BM_STEPS] = {0};
    for (int i = 0; i < n; i++) {
        int s = L[i].s;
        if (k[s] >= BM_EVENTS) continue;
        int l = L[i].len ? L[i].len : 1;
        ev_set(p, t, s, k[s], L[i].n, (L[i].f & ATW_DN) ? 40 : vel, l | ((L[i].f & ATW_SL) ? BM_LEN_TIE : 0), 100);
        if (L[i].f & ATW_DN) bm_ev(p, t, s, k[s])->gate = 35;
        k[s]++;
    }
    p->trk[t].length = (uint8_t)length;
}
#define ATW_PUT(p, t, L, vel, length) atw_put(p, t, L, (int)(sizeof L / sizeof L[0]), vel, length)

/* el bajo (B-MINI), transcrito: la escalera de la intro (un compás, el que abre la pista del bajo), el
 * verso de cuatro compases (el cuarto es la misma escalera) y el estribillo de cuatro */
static const atw_note ATW_RUN[] = {
    {0, 42, 1, 0}, {2, 40, 1, 0}, {4, 38, 1, ATW_DN}, {6, 36, 1, 0}, {8, 35, 1, ATW_DN}, {10, 33, 1, 0}, {12, 31, 3, 0}, {15, 33, 1, 0}};
static const atw_note ATW_VERSE[] = {
    {4, 33, 2, 0}, {8, 33, 2, 0}, {12, 33, 2, 0}, {14, 35, 1, ATW_SL}, {15, 36, 2, 0},
    {20, 36, 2, 0}, {24, 36, 2, 0}, {28, 36, 2, 0}, {30, 38, 1, ATW_SL}, {31, 40, 2, 0},
    {36, 40, 2, 0}, {40, 40, 2, 0}, {44, 40, 2, 0},
    {48, 42, 1, 0}, {50, 40, 1, 0}, {52, 38, 1, ATW_DN}, {54, 36, 1, 0}, {56, 35, 1, ATW_DN}, {58, 33, 1, 0}, {60, 31, 3, 0}, {63, 33, 2, 0}};
static const atw_note ATW_CHORUS[] = {
    {0, 40, 2, 0}, {2, 50, 1, 0}, {4, 52, 1, 0}, {6, 40, 1, 0}, {8, 50, 1, 0}, {10, 40, 1, 0}, {11, 50, 1, 0}, {13, 40, 1, 0}, {14, 50, 1, ATW_SL}, {15, 52, 1, 0},
    {16, 36, 1, 0}, {18, 48, 1, 0}, {20, 36, 1, ATW_DN}, {21, 48, 1, 0}, {22, 36, 1, 0}, {24, 35, 1, ATW_DN}, {26, 35, 1, 0}, {28, 43, 1, ATW_SL}, {29, 45, 1, ATW_SL}, {30, 43, 2, 0},
    {32, 40, 2, 0}, {34, 50, 1, 0}, {36, 52, 2, 0}, {40, 50, 1, 0}, {42, 40, 1, ATW_DN}, {43, 50, 1, 0}, {45, 40, 1, 0}, {46, 50, 1, ATW_SL}, {47, 52, 1, 0},
    {48, 36, 1, ATW_DN}, {50, 48, 1, 0}, {52, 36, 1, ATW_DN}, {53, 48, 1, 0}, {54, 36, 1, 0}, {56, 47, 1, ATW_DN}, {57, 35, 2, 0}, {59, 45, 1, ATW_DN}, {60, 45, 1, ATW_SL}, {61, 47, 1, ATW_SL}, {62, 43, 2, 0}};
/* los acordes del teclado (BUNO-6), dos compases: la voz de abajo baja Si, Mi, Re, Do#, Do */
static const atw_note ATW_KEYS[] = {
    {0, 54, 2, 0}, {0, 59, 2, 0}, {2, 52, 4, 0}, {2, 55, 4, 0}, {6, 52, 2, 0}, {6, 55, 2, 0}, {8, 50, 4, 0}, {8, 54, 4, 0},
    {12, 50, 3, 0}, {12, 55, 3, 0}, {15, 49, 9, 0}, {15, 57, 3, 0}, {18, 55, 2, 0}, {22, 55, 2, 0},
    {24, 48, 4, 0}, {24, 54, 4, 0}, {28, 48, 3, 0}, {28, 55, 3, 0}, {31, 54, 1, 0}, {31, 59, 1, 0}};
/* el riff del teclado (BB-303), un compás: 3 + 4 + 2 + 4 + 3 */
static const atw_note ATW_RIFF[] = {{0, 57, 3, 0}, {3, 55, 4, 0}, {7, 47, 2, 0}, {9, 50, 4, 0}, {13, 52, 3, 0}};
/* la guitarra (BX-7), cuatro compases: dos frases; el Re5 sube como un bend (slide) */
static const atw_note ATW_GTR[] = {
    {0, 62, 1, ATW_DN}, {1, 64, 1, 0}, {4, 74, 1, ATW_SL}, {5, 76, 1, 0}, {6, 71, 1, 0}, {8, 69, 1, 0}, {10, 67, 1, 0}, {12, 69, 1, 0}, {14, 67, 1, 0}, {16, 69, 1, 0}, {17, 64, 1, 0},
    {32, 62, 1, 0}, {33, 64, 1, 0}, {36, 72, 2, 0}, {40, 69, 1, 0}, {44, 69, 2, 0}, {46, 67, 1, 0}, {48, 69, 1, 0}, {49, 71, 2, 0}};

/* Las dos baterías del tema (Dissect): la disco (bombo en negras y hats abiertos a contratiempo) y la de
 * hats cerrados en corcheas; las dos con palmas. La pandereta suena una sola vez en el tema. Cada escena
 * elige una muteando los carriles de la otra. 909: 0 KICK, 2 CL HH, 3 OP HH, 5 CLAP, 12 = la pandereta. */
#define ATW_CHAT (1u << 2)
#define ATW_OHAT (1u << 3)
#define ATW_TAMB (1u << 12)
#define ATW_DISCO (ATW_CHAT | ATW_TAMB)                                 /* lo que se mutea para cada batería */
#define ATW_CLOSED (ATW_OHAT | ATW_TAMB)
static void atw_drums(bm_pattern *p)
{
    bm_tr *d = &p->tr[0];
    bm_kit_apply(d, 1); p->trk[0].source = 1;
    tr_on(d, 0, "x...x...x...x...", 0);
    tr_on(d, 2, "x.x.x.x.x.x.x.x.", 0); d->lane[2].level = 55;
    tr_on(d, 3, "..x...x...x...x.", 0); d->lane[3].level = 60;
    tr_on(d, 5, "....x.......x...", 0);
    tr_on(d, 12, "xxXxxxXxxxXxxxXx", 0); d->lane[12].level = 50;     /* SHAKE como pandereta: semicorcheas */
}

/* La voz (Slicer). Cada toma es un compás que empieza en el "a-", y el "a-" dura un tiempo (la
 * transcripción: "a" en los pasos 0-3 y 16-19, "round" en 4 y 20, "the" en 8 y 24, "world" en 12 y 28).
 * En el tema la voz entra a contratiempo, con el "a-" antes del compás (pedido del usuario, 2026-10-26: "la
 * primera al final del patrón"): "ROUND" cae en el 1. Pads 1 y 2 = la mitad entera de cada toma;
 * 3-8 = sus sílabas para tocar: "a-", "round the world", "the world" de cada una. Un paso de la toma
 * (16 kHz, 121.3 BPM) = 1978.6 muestras. */
#define ATW_STEP16K(n) ((uint16_t)((n) * 1978.6 + 0.5))
static void atw_vox_pads(bm_pattern *p)
{
    static const struct { uint8_t src; uint16_t start, len; } P[8] = {
        {0, 0, 31600}, {1, 0, 31600},
        {0, 0, ATW_STEP16K(4)}, {0, ATW_STEP16K(4), 31600 - ATW_STEP16K(4)}, {0, ATW_STEP16K(8), 31600 - ATW_STEP16K(8)},
        {1, 0, ATW_STEP16K(4)}, {1, ATW_STEP16K(4), 31600 - ATW_STEP16K(4)}, {1, ATW_STEP16K(8), 31600 - ATW_STEP16K(8)}};
    for (int i = 0; i < 8; i++) {
        bm_pad *d = &p->pad[i];
        bm_pad_clear(d);
        d->src = P[i].src; d->start = P[i].start; d->len = P[i].len;
        d->flags = PAD_TEMPO;                                           /* sigue el tempo (las tomas se suben a 121.3) */
        p->tr[1].lane[i].choke = 1;                                     /* una palabra corta a la otra, como la voz */
        p->tr[1].lane[i].level = 100;
    }
}

static void atw_vox(bm_pattern *p)
{
    bm_tr *v = &p->tr[1];
    v->st[0][28] = ST_ON; v->st[1][12] = ST_ON;                       /* el "a-" en el último tiempo: "ROUND" en el 1 */
    v->lane[0].len = v->lane[1].len = 32;
}

static void atw_setup(bm_pattern *p)
{
    p->meta.bpm_x10 = 1213; p->meta.swing = 50; p->meta.root = 4; p->meta.scale = 1;
    p->meta.dly_time = 1; p->meta.dly_fb = 40; p->meta.dly_mix = 35; p->meta.rv_mix = 40;   /* el eco de 1/8 de la guitarra */
    atw_drums(p);
    atw_vox_pads(p);
    atw_vox(p);
    snd(p, 2, 4);                                                       /* T3: BB-303 SYNTH BASS, abierto y corto: un pluck */
    p->trk[2].macro[0] = 88; p->trk[2].macro[1] = 30; p->trk[2].macro[2] = 45; p->trk[2].macro[3] = 30;
    snd(p, 3, 0);                                                       /* T4: B-MINI WIZARD BASS */
    bm_track_set_engine(p, 4, ENG_FM); snd(p, 4, 15);                   /* T5: BX-7 PLUCKED */
    p->trk[4].send = 45;
    snd(p, 5, 6); p->trk[5].rsend = 45;                                 /* T6: BUNO-6 DEEP CHORDS */
    p->trk[1].rsend = 20;
    p->trk[1].duck = p->trk[2].duck = p->trk[3].duck = 0;              /* la voz, el riff y el bajo caen con el bombo: sin agacharse */
    p->trk[5].duck = 0;
    p->trk[0].level = 84; p->trk[1].level = 80; p->trk[2].level = 40; p->trk[3].level = 76; p->trk[4].level = 42; p->trk[5].level = 38;
}

/* La forma del tema, de lo que documentó la gente (2026-10-25, pedido del usuario: "partamos desde la
 * documentación de las personas"): Dissect (The Ringer, episodio sobre el tema) cuenta dos baterías, una
 * pandereta, dos bajos, tres sintes (el rebotón que baja = riff, el "wah" = guitarra y uno legato que baja,
 * el único con armonía = acordes) y la voz por talk box, y el orden: la intro repite la cola del bajo con
 * un pasa-bajos que se abre durante ~30 s; entran batería disco, bajo y riff; después el wah; después la
 * voz; la batería pasa a hats cerrados; queda solo batería y bajo; vuelve la voz con los cerrados; el bajo
 * pasa al funk (el del estribillo) con todo: el pico; ahí, una sola vez, la pandereta. Dónde entran los
 * acordes no lo dice: aquí van con la voz y el bajo funk.
 * Cada patrón usa los seis canales (pedido del usuario: aprovechar las pistas para armar las secciones):
 * T4 lleva el bajo de la sección y T6 lo que la completa. Canales: T1 0x01, T2 voz 0x02, T3 riff 0x04,
 * T4 bajo 0x08, T5 wah 0x10, T6 0x20. Escena B: todo muteado. Cada patrón entra con su escena A.
 *  1 INTRO (T6 = la cola del bajo, en otra B-MINI, oscura: abre CUTOFF):
 *      A INTRO solo T6 · C ENTRA: disco, bajo y riff · D + WAH
 *  2 VERSO (T6 = los acordes):
 *      A + VOZ: todo menos acordes, disco · C SOLO BATERÍA Y BAJO · D VUELVE LA VOZ: cerrados, voz y bajo
 *  3 FUNK (el bajo funk; T6 = los acordes):
 *      A PICO: disco, bajo, riff y wah · C PICO + PANDERETA · D ACORDES: cerrados, voz, bajo y acordes */
#define BM_FACTORY_PATS 9

/* A04-A09: 6 demos originales de alta fidelidad que muestran los motores y funciones nuevas
 * sin tocar A01-A03 (Around the World). */
static const atw_note D_ACID_303[] = {
    {0, 36, 1, 0}, {2, 36, 1, ATW_SL}, {3, 48, 1, 0}, {5, 43, 1, 0}, {6, 36, 1, 0},
    {8, 39, 1, ATW_SL}, {9, 41, 1, 0}, {10, 36, 1, 0}, {12, 46, 1, ATW_SL}, {13, 48, 1, 0}, {14, 43, 1, 0}, {15, 39, 1, 0}};
static const atw_note D_ACID_SUB[] = {
    {0, 36, 4, 0}, {6, 36, 2, 0}, {8, 39, 4, 0}, {12, 41, 2, 0}, {14, 43, 2, 0}};
static const atw_note D_ACID_STAB[] = {
    {0, 60, 2, 0}, {0, 63, 2, 0}, {0, 67, 2, 0}, {10, 60, 2, 0}, {10, 63, 2, 0}, {10, 67, 2, 0}};

static const atw_note D_SW_BASS[] = {
    {0, 33, 2, 0}, {2, 33, 2, 0}, {4, 33, 2, 0}, {6, 33, 2, 0}, {8, 29, 2, 0}, {10, 29, 2, 0}, {12, 29, 2, 0}, {14, 29, 2, 0},
    {16, 36, 2, 0}, {18, 36, 2, 0}, {20, 36, 2, 0}, {22, 36, 2, 0}, {24, 31, 2, 0}, {26, 31, 2, 0}, {28, 31, 2, 0}, {30, 31, 2, 0}};
static const atw_note D_SW_PAD[] = {
    {0, 57, 8, 0}, {0, 60, 8, 0}, {0, 64, 8, 0}, {8, 53, 8, 0}, {8, 57, 8, 0}, {8, 60, 8, 0},
    {16, 55, 8, 0}, {16, 60, 8, 0}, {16, 64, 8, 0}, {24, 55, 8, 0}, {24, 59, 8, 0}, {24, 62, 8, 0}};
static const atw_note D_SW_ARP[] = {
    {0, 69, 2, 0}, {2, 72, 2, 0}, {4, 76, 2, 0}, {6, 72, 2, 0}, {8, 65, 2, 0}, {10, 69, 2, 0}, {12, 72, 2, 0}, {14, 76, 2, 0},
    {16, 72, 2, 0}, {18, 76, 2, 0}, {20, 79, 2, 0}, {22, 76, 2, 0}, {24, 71, 2, 0}, {26, 74, 2, 0}, {28, 79, 2, 0}, {30, 74, 2, 0}};

static const atw_note D_EL_FM[] = {
    {0, 40, 2, 0}, {3, 40, 1, 0}, {6, 43, 2, 0}, {8, 40, 1, 0}, {10, 47, 2, 0}, {12, 45, 2, 0}, {14, 43, 2, 0}};
static const atw_note D_EL_LEAD[] = {
    {0, 64, 2, 0}, {4, 67, 2, 0}, {6, 71, 2, 0}, {10, 69, 2, 0}, {12, 67, 2, 0}, {14, 64, 2, 0}};

static const atw_note D_DUB_CHORD[] = {
    {2, 57, 3, 0}, {2, 60, 3, 0}, {2, 64, 3, 0}, {10, 55, 2, 0}, {10, 59, 2, 0}, {10, 62, 2, 0}};
static const atw_note D_DUB_SUB[] = {
    {0, 33, 6, 0}, {6, 33, 2, 0}, {10, 31, 4, 0}, {14, 36, 2, 0}};

static const atw_note D_PHYS_STR[] = {
    {0, 57, 2, 0}, {2, 64, 2, 0}, {4, 69, 2, 0}, {6, 64, 2, 0}, {8, 53, 2, 0}, {10, 60, 2, 0}, {12, 65, 2, 0}, {14, 60, 2, 0},
    {16, 55, 2, 0}, {18, 62, 2, 0}, {20, 67, 2, 0}, {22, 62, 2, 0}, {24, 52, 2, 0}, {26, 59, 2, 0}, {28, 64, 2, 0}, {30, 59, 2, 0}};
static const atw_note D_PHYS_MOD[] = {
    {0, 76, 3, 0}, {4, 72, 2, 0}, {6, 74, 2, 0}, {8, 69, 4, 0}, {12, 72, 2, 0}, {14, 71, 2, 0},
    {16, 74, 3, 0}, {20, 76, 2, 0}, {22, 79, 2, 0}, {24, 76, 4, 0}, {28, 74, 2, 0}, {30, 72, 2, 0}};

static const atw_note D_DH_CHORD[] = {
    {0, 53, 3, 0}, {0, 56, 3, 0}, {0, 60, 3, 0}, {0, 63, 3, 0},
    {6, 53, 2, 0}, {6, 56, 2, 0}, {6, 60, 2, 0},
    {10, 51, 3, 0}, {10, 55, 3, 0}, {10, 58, 3, 0}, {10, 62, 3, 0},
    {14, 53, 2, 0}, {14, 56, 2, 0}, {14, 60, 2, 0}};
static const atw_note D_DH_BASS[] = {
    {0, 41, 3, 0}, {3, 41, 2, 0}, {6, 44, 2, 0}, {8, 41, 2, 0}, {10, 39, 3, 0}, {14, 41, 2, 0}};

static void demo_pattern(bm_pattern *p, bm_song *song, int i)
{
    bm_tr *d = &p->tr[0];
    p->meta.master = 2; p->meta.fill_every = 4;
    p->meta.comp_amt = 44; p->meta.comp_lvl = 68;
    if (i == 3) {                                                       /* A04: ACID TECHNO (BB-303 + 909 + Tape Delay) */
        p->meta.bpm_x10 = 1340; p->meta.root = 0; p->meta.scale = 1;
        p->meta.dly_time = 2; p->meta.dly_fb = 52; p->meta.dly_mix = 42; p->meta.dly_wow = 18; p->meta.dly_tone = 78;
        bm_kit_apply(d, 1); p->trk[0].source = 1;
        tr_on(d, 0, "X...X...X...X...", 0);
        tr_on(d, 2, "x.x.x.x.x.x.x.x.", 0); d->lane[2].level = 58;
        tr_on(d, 3, "..x...x...x...x.", 0); d->lane[3].level = 64;
        tr_on(d, 5, "....X.......X...", 0);
        tr_on(d, 6, "..x..x..x..x..x.", 0); d->lane[6].level = 45;
        snd(p, 2, 0);
        p->trk[2].macro[0] = 54; p->trk[2].macro[1] = 96; p->trk[2].macro[2] = 84; p->trk[2].macro[3] = 56;
        p->trk[2].send = 48; p->trk[2].level = 68;
        ATW_PUT(p, 2, D_ACID_303, 100, 16);
        bm_ev(p, 2, 3, 0)->vel = BM_VEL_ACC; bm_ev(p, 2, 13, 0)->vel = BM_VEL_ACC;
        snd(p, 3, 16); p->trk[3].level = 62;
        ATW_PUT(p, 3, D_ACID_SUB, 95, 16);
        snd(p, 5, 14); p->trk[5].send = 55; p->trk[5].rsend = 40; p->trk[5].level = 42;
        ATW_PUT(p, 5, D_ACID_STAB, 90, 16);
        p->trk[0].level = 86;
        scene_set(song, i, 0, 0x02, 0);
        scene_set(song, i, 2, 0x22, 0);
        scene_set(song, i, 3, 0x2A, 0);
    } else if (i == 4) {                                                /* A05: SYNTHWAVE (BUNO-6 + B-MINI + BX-7 + 808) */
        p->meta.bpm_x10 = 1120; p->meta.root = 9; p->meta.scale = 1;
        p->meta.dly_time = 1; p->meta.dly_fb = 48; p->meta.dly_mix = 45; p->meta.dly_wow = 36; p->meta.dly_tone = 72; p->meta.rv_mix = 58;
        bm_kit_apply(d, 0); p->trk[0].source = 0;
        tr_on(d, 0, "X.....x.X.......", 0);
        tr_on(d, 4, "....X.......X...", 0);
        tr_on(d, 2, "x.x.x.x.x.x.x.x.", 0); d->lane[2].level = 52;
        tr_on(d, 4, ".......x.......x", 0); bm_tr_ghost_set(d, 4, 7, 1); bm_tr_ghost_set(d, 4, 15, 1);
        snd(p, 3, 0); p->trk[3].level = 70;
        ATW_PUT(p, 3, D_SW_BASS, 96, 32);
        bm_track_set_engine(p, 4, ENG_FM); snd(p, 4, 6); p->trk[4].send = 58; p->trk[4].rsend = 52; p->trk[4].level = 48;
        ATW_PUT(p, 4, D_SW_ARP, 88, 32);
        snd(p, 5, 1); p->trk[5].rsend = 64; p->trk[5].level = 50;
        ATW_PUT(p, 5, D_SW_PAD, 82, 32);
        p->trk[0].level = 84;
        scene_set(song, i, 0, 0x06, 0);
        scene_set(song, i, 2, 0x16, 0);
        scene_set(song, i, 3, 0x07, 0);
    } else if (i == 5) {                                                /* A06: ELECTRO FM (BX-7 + 808 Ghost + Drum Morph + 303) */
        p->meta.bpm_x10 = 1260; p->meta.root = 4; p->meta.scale = 1;
        p->meta.dly_time = 2; p->meta.dly_fb = 44; p->meta.dly_mix = 38; p->meta.dly_wow = 14; p->meta.dly_tone = 92;
        bm_kit_apply(d, 0); p->trk[0].source = 0;
        tr_on(d, 0, "X.....x...x.....", 0);
        tr_on(d, 4, "....X.......X...", 0);
        tr_on(d, 2, "x.x.x.x.x.x.x.x.", 0); d->lane[2].level = 54;
        tr_on(d, 10, "..x...x...x..x..", 0); d->lane[10].level = 48;
        d->ab[4].tune = 84; d->ab[4].decay = 42; d->ab[4].tone = 96; d->ab[4].color = 90; d->morph[4] = 48;
        snd(p, 2, 2); p->trk[2].level = 52; p->trk[2].send = 35;
        ATW_PUT(p, 2, D_EL_LEAD, 92, 16);
        bm_track_set_engine(p, 4, ENG_FM); snd(p, 4, 2); p->trk[4].level = 72; p->trk[4].send = 22;
        ATW_PUT(p, 4, D_EL_FM, 100, 16);
        p->trk[0].level = 86;
        scene_set(song, i, 0, 0x2A, 0);
        scene_set(song, i, 2, 0x2E, 0);
        scene_set(song, i, 3, 0x2B, 0);
    } else if (i == 6) {                                                /* A07: WAVETABLE DUB (BITTAL + Motion + Tape Delay) */
        p->meta.bpm_x10 = 1180; p->meta.root = 9; p->meta.scale = 1;
        p->meta.dly_time = 2; p->meta.dly_fb = 72; p->meta.dly_mix = 64; p->meta.dly_wow = 46; p->meta.dly_tone = 64; p->meta.rv_mix = 68;
        bm_kit_apply(d, 0); p->trk[0].source = 0;
        tr_on(d, 0, "X.........x.....", 0);
        tr_on(d, 6, "....X.......X...", 0); d->lane[6].level = 64;
        tr_on(d, 2, "..x...x...x...x.", 0); d->lane[2].level = 50;
        snd(p, 3, 16); p->trk[3].level = 74;
        ATW_PUT(p, 3, D_DUB_SUB, 96, 16);
        bm_track_set_engine(p, 4, ENG_BITTAL); snd(p, 4, 8); p->trk[4].send = 86; p->trk[4].rsend = 64; p->trk[4].level = 54;
        ATW_PUT(p, 4, D_DUB_CHORD, 86, 16);
        for (int s = 0; s < 16; s++) p->motion[4][0][s] = (uint8_t)(38 + (s % 8) * 9);
        p->trk[0].level = 82;
        scene_set(song, i, 0, 0x26, 0);
        scene_set(song, i, 2, 0x36, 0);
        scene_set(song, i, 3, 0x27, 0);
    } else if (i == 7) {                                                /* A08: PHYSICAL ACOUSTIC (CUERDA + MODAL + B-MINI) */
        p->meta.bpm_x10 = 1080; p->meta.root = 9; p->meta.scale = 1;
        p->meta.dly_time = 2; p->meta.dly_fb = 38; p->meta.dly_mix = 34; p->meta.dly_wow = 16; p->meta.dly_tone = 88; p->meta.rv_mix = 58;
        bm_kit_apply(d, 0); p->trk[0].source = 0;
        tr_on(d, 0, "X.....x...x.....", 0);
        tr_on(d, 6, "....x.......x...", 0); d->lane[6].level = 62;
        tr_on(d, 12, "x.x.x.x.x.x.x.x.", 0); d->lane[12].level = 46;
        bm_track_set_engine(p, 2, ENG_STRING); snd(p, 2, 0); p->trk[2].send = 40; p->trk[2].rsend = 48; p->trk[2].level = 68;
        ATW_PUT(p, 2, D_PHYS_STR, 96, 32);
        snd(p, 3, 16); p->trk[3].level = 62;
        ATW_PUT(p, 3, D_SW_BASS, 90, 32);
        bm_track_set_engine(p, 4, ENG_MODAL); snd(p, 4, 0); p->trk[4].send = 46; p->trk[4].rsend = 58; p->trk[4].level = 64;
        ATW_PUT(p, 4, D_PHYS_MOD, 92, 32);
        p->trk[0].level = 78;
        scene_set(song, i, 0, 0x22, 0);
        scene_set(song, i, 2, 0x32, 0);
        scene_set(song, i, 3, 0x23, 0);
    } else {                                                            /* A09: DEEP HOUSE (BUNO-6 + B-MINI + CUERDA + MORPH A-B + MOTION) */
        p->meta.bpm_x10 = 1230; p->meta.swing = 58; p->meta.root = 5; p->meta.scale = 1;
        p->meta.dly_time = 2; p->meta.dly_fb = 44; p->meta.dly_mix = 36; p->meta.dly_wow = 22; p->meta.dly_tone = 82; p->meta.rv_mix = 52;
        bm_kit_apply(d, 1); p->trk[0].source = 1;
        tr_on(d, 0, "X...X...X...X...", 0);
        tr_on(d, 2, "x.x.x.x.x.x.x.x.", 0); d->lane[2].level = 48;
        tr_on(d, 3, "..x...x...x...x.", 0); d->lane[3].level = 58;
        tr_on(d, 5, "....X.......X...", 0);
        bm_track_set_engine(p, 2, ENG_STRING); snd(p, 2, 4); p->trk[2].send = 48; p->trk[2].rsend = 42; p->trk[2].level = 46;
        ATW_PUT(p, 2, D_PHYS_STR, 88, 16);
        snd(p, 3, 14); p->trk[3].level = 74;
        ATW_PUT(p, 3, D_DH_BASS, 96, 16);
        snd(p, 5, 6); p->trk[5].send = 38; p->trk[5].rsend = 58; p->trk[5].level = 54;
        ATW_PUT(p, 5, D_DH_CHORD, 86, 16);
        for (int s = 0; s < 16; s++) p->motion[5][0][s] = (uint8_t)(42 + (s < 8 ? s * 8 : (15 - s) * 8));
        /* Escenas MORPH A-B preconfiguradas: A cálido/cerrado -> B abierto/espacial */
        for (int t = 0; t < BM_TRACKS; t++) {
            for (int m = 0; m < 4; m++) p->morph_a[t][m] = p->morph_b[t][m] = p->trk[t].macro[m];
            p->morph_a[t][4] = p->morph_b[t][4] = p->trk[t].djf;
            p->morph_a[t][5] = p->morph_b[t][5] = p->trk[t].send;
        }
        p->morph_b[5][0] = 112; p->morph_b[5][5] = 84; p->morph_b[3][0] = 104; p->morph_b[2][0] = 116;
        p->morph_has = 3;
        p->trk[0].level = 84;
        scene_set(song, i, 0, 0x12, 0);
        scene_set(song, i, 2, 0x16, 0);
        scene_set(song, i, 3, 0x13, 0);
    }
}

static void factory_pattern(bm_pattern *p, bm_song *song, int i)
{
    bm_pattern_init(p);
    if (i >= 3) { demo_pattern(p, song, i); return; }
    p->meta.master = 4; p->meta.fill_every = 4;
    atw_setup(p);
    ATW_PUT(p, 2, ATW_RIFF, 95, 16);
    if (i == 2) ATW_PUT(p, 3, ATW_CHORUS, 100, 64);
    else ATW_PUT(p, 3, ATW_VERSE, 100, 64);
    ATW_PUT(p, 4, ATW_GTR, 95, 64);
    if (i == 0) {                                                       /* T6: la cola del bajo en otra B-MINI */
        bm_track_set_engine(p, 5, ENG_MINI); snd(p, 5, 0);
        p->trk[5].macro[0] = 40;                                        /* CUTOFF cerrado: la intro lo abre */
        p->trk[5].level = 76; p->trk[5].rsend = 0;
        ATW_PUT(p, 5, ATW_RUN, 100, 16);
        scene_set(song, i, 0, 0x1F, 0);
        scene_set(song, i, 2, 0x32, ATW_DISCO);
        scene_set(song, i, 3, 0x22, ATW_DISCO);
        return;
    }
    ATW_PUT(p, 5, ATW_KEYS, 80, 32);
    if (i == 1) {
        scene_set(song, i, 0, 0x20, ATW_DISCO);
        scene_set(song, i, 2, 0x36, ATW_DISCO);
        scene_set(song, i, 3, 0x34, ATW_CLOSED);
    } else {
        scene_set(song, i, 0, 0x22, ATW_DISCO);
        scene_set(song, i, 2, 0x22, ATW_CHAT);
        scene_set(song, i, 3, 0x14, ATW_CLOSED);
    }
}

/* La escena B de fábrica en todos los patrones: los seis canales muteados, la batería también (pedido del
 * usuario, 2026-10-24). Queda hasta que se guarde otra encima. */
static void scenes_default(bm_song *song)
{
    memset(song->scene, 0, sizeof song->scene);
    for (int p = 0; p < BM_PATTERNS; p++) { song->scene[p][1].flags = SCN_STORED; song->scene[p][1].trk_mute = (uint8_t)((1u << BM_TRACKS) - 1u); }
}

#ifdef BM_TEMAS
#include "privado/bm_tema_ets.inc"     /* no está en el repositorio: ver tools/build.py */
#endif

/* 0.4: sin loops de fábrica. El sampler toca tomas: las que se graban o se suben con
 * tools/fm1/toma.py. (El código de las fuentes de ROM queda sin fuentes.) */
const bm_rom_loop bm_rom_loops[1] = {{0, 0u, 0u, 0u, ""}};
const int bm_rom_nloops = 0;

/* ------------------------------------------------------------ init */
static void midi_out_cb(void *u, uint8_t b)
{
    bm_app *a = (bm_app *)u;
    if (a->pf.midi_out) a->pf.midi_out(a->pf.user, b);
}

static void settings_defaults(bm_settings *s)
{
    memset(s, 0, sizeof *s);
    s->ver = BM_FMT; s->factory = BM_FACTORY_VER; s->sync_ppqn = 2; s->drive = 25; s->led_dim = 1; s->autosave = 0; s->enter = 2;
    s->midi_pc = 1;
    s->cc_map[0] = 74; s->cc_map[1] = 71; s->cc_map[2] = 73; s->cc_map[3] = 72;
    /* dual_core apagado: en 0.6.1 venía encendido y en el aparato iba más lento que un núcleo (123 %
     * contra ~105 %). Desde 0.6.2 usa el núcleo 1 por interrupción (hal/fm1/fm1_cpu1.c), a prueba. */
}

void app_midi_sync(bm_app *a)
{
    const bm_settings *s = &a->set;
    int32_t packed = (int32_t)((uint32_t)s->cc_map[0] | ((uint32_t)s->cc_map[1] << 8) |
                               ((uint32_t)s->cc_map[2] << 16) | ((uint32_t)s->cc_map[3] << 24));
    app_push_i(a, CMD_MIDI_CFG, s->midi_pc, s->midi_learn, a->learn_slot & 3, packed);
}

static void apply_settings(bm_app *a)
{
    app_push(a, CMD_CLOCK, a->set.clock, 0, 0);
    app_push(a, CMD_SYNC, a->set.sync_mode, a->set.sync_ppqn, a->set.sync_lat);
    app_push(a, CMD_DRIVE, a->set.drive, 0, 0);
    app_midi_sync(a);
}

void bm_app_init(bm_app *a, const bm_platform *pf, uint32_t now)
{
    memset(a, 0, sizeof *a);
    a->pf = *pf;
    a->now = now;
    bm_wt_set_scratch(a->snap_buf);
    bm_takes_set_scratch(a->snap_buf);
    bm_tables_init();
    bm_pattern_init(&a->pat);
    bm_audio_init(&a->ctx, &a->pat, &a->song, &a->cmdq, &a->amem);
    a->ctx.swap = app_swap; a->ctx.swap_user = a;
    a->ctx.midi_out = midi_out_cb; a->ctx.midi_user = a;
    bm_gesture_init(&a->ges, app_on_gesture, a);
    a->held_step = -1; a->held_white = -1;
    a->slice_sens = 64; a->pad_key = -1;
    a->solo_key = -1; a->solo_track = -1;
    a->mach_trk = 0xFF;                                       /* ninguna máquina a medio elegir */
    static const uint8_t ln[BM_TRACKS] = {0, 0, 45, 57, 60, 64};
    memcpy(a->last_note, ln, sizeof ln);
    for (int k = 0; k < BM_KEYS; k++) a->key_rec_step[k] = -1;
    settings_defaults(&a->set);
    a->battery = 100;

    scenes_default(&a->song);
    int fresh = 1, mounted = 0;
    if (pf->flash && bm_store_mount(&a->store, pf->flash) == 0) {
        mounted = 1;
        bm_settings s;
        int has_glob = bm_store_read_glob(&a->store, (uint8_t *)&s, sizeof s) == (int)sizeof s;
        int ok = has_glob && s.ver == BM_FMT, old = has_glob && !ok, oldpat = 0;
        for (int i = 0; i < BM_PATTERNS; i++) {    /* patrones de otro formato: hasta la v1 no se convierten */
            int len = 0;
            const uint8_t *p = store_ptr(a, i, &len);
            if (p && len > (int)offsetof(bm_meta, fmt) && p[offsetof(bm_meta, fmt)] != BM_PAT_FMT && p[offsetof(bm_meta, fmt)] != 9) oldpat = 1;   /* el 9 se lee */
        }
        if (old) {                                 /* datos de 0.2: se empieza de cero */
            bm_store_format(&a->store, pf->flash);
            bm_takes_format(pf->flash);
        } else if (oldpat) {                       /* patrones de 0.3: se borran (canción y ajustes se rehacen); las tomas se quedan */
            bm_store_format(&a->store, pf->flash);
            ok = 0;
        }
        if (ok) {
            a->set = s;
            if (!a->set.cc_map[0] && !a->set.cc_map[1] && !a->set.cc_map[2] && !a->set.cc_map[3]) {
                a->set.midi_pc = 1;
                a->set.cc_map[0] = 74; a->set.cc_map[1] = 71; a->set.cc_map[2] = 73; a->set.cc_map[3] = 72;
            }
            a->set.midi_learn = 0;
        }
        a->set.autosave = 0;                       /* AUTOSAVE no está en SYSTEM: apagado (solo SAVE guarda) */
        if (ok && a->set.factory != BM_FACTORY_VER) {   /* patrones de fábrica nuevos: los guardados se borran (tomas, sonidos y ajustes se quedan) */
            bm_store_format(&a->store, pf->flash);
            a->set.factory = BM_FACTORY_VER;
        }
        uint8_t b[2 + 2 * BM_SONG_MAX + sizeof a->song.scene];   /* otra versión (0.8: escenas con patrón): se ignora */
        if (ok && bm_store_read(&a->store, BM_OBJ_SONG, b, sizeof b) == (int)sizeof b && b[0] == BM_SONG_VER) {
            a->song.n = b[1] > BM_SONG_MAX ? BM_SONG_MAX : b[1];
            memcpy(a->song.pat, b + 2, BM_SONG_MAX);
            memcpy(a->song.rep, b + 2 + BM_SONG_MAX, BM_SONG_MAX);
            memcpy(a->song.scene, b + 2 + 2 * BM_SONG_MAX, sizeof a->song.scene);
            for (int i = 0; i < a->song.n; i++) if (bm_song_pat(a->song.pat[i]) >= BM_PATTERNS) a->song.pat[i] = 0;
        }
        for (int i = 0; i < BM_PATTERNS; i++) if (bm_store_has(&a->store, (uint8_t)i)) fresh = 0;
        int len = 0;
        const uint8_t *src = store_ptr(a, a->set.last_pat % BM_PATTERNS, &len);
        bm_snaps_scan(pf->flash, pf->flash_map, pf->user);     /* los sonidos del usuario, antes que todo lo demás */
        if (src && len > 0 && bm_pattern_unpack(&a->pat, src, len) < 0) bm_pattern_init(&a->pat);
        bm_takes_scan(pf->flash, pf->flash_map, pf->user, a->take);
    }
    bm_lang_use(a->set.lang ? bm_app_lang_pack(a) : NULL);
    bm_gfx_theme(a->set.theme);
    kit_use(a);                                    /* la batería acústica: la del usuario donde la hay */
    if (fresh) {                                   /* los de fábrica: se escriben ya; el 1 queda cargado */
        if (mounted) for (int i = 1; i < BM_FACTORY_PATS; i++) { factory_pattern(&a->pat, &a->song, i); write_pattern(a, i); }
        factory_pattern(&a->pat, &a->song, 0);
        a->set.last_pat = 0;
        a->dirty = 1; a->song_dirty = 1; a->set_dirty = 1; a->t_edit = now;
    }
    mutes_base(a);
    if (fresh && mounted) {                        /* el 1 y sus escenas, ya */
        if (!write_pattern(a, 0)) a->dirty = 0;
        if (!exec_job(a, JOB_SAVE_SONG, 0)) a->song_dirty = 0;
    }
#ifdef BM_TEMAS
    if (mounted) tema_ets_instalar(a);
#endif
    a->set.last_pat %= BM_PATTERNS;
    a->ctx.cur_pat = a->set.last_pat;
    a->ctx.st.pattern = a->set.last_pat;
    bm_scene_home(&a->ctx);                        /* arranca en su escena A, como al cambiar de patrón */
    bm_engines_sync(&a->ctx);
    bm_seq_set_bpm(&a->ctx, a->pat.meta.bpm_x10);
    apply_settings(a);
    app_send_takes(a);
    a->view = V_BOOT;
    a->boot_t = now;
    a->scr.force = 1;
    a->scr.budget = BM_SCR_BUDGET;
}

void bm_app_audio(bm_app *a, int32_t *out, uint32_t frames) { bm_audio_render(&a->ctx, out, frames); }
void bm_app_midi_in(bm_app *a, uint8_t b) { app_push(a, CMD_MIDI, b, 0, 0); }
void bm_app_battery(bm_app *a, uint8_t pct) { a->battery = pct > 100 ? 100 : pct; }

void bm_app_master(bm_app *a, uint16_t adc)
{
    a->master_adc = (uint16_t)((a->master_adc * 3u + adc) / 4u);
    int d = (int)a->master_adc - (int)a->master_sent;
    if (d > 4 || d < -4 || (adc == 0 && a->master_sent) || (adc >= 1023 && a->master_sent < 1023)) {
        a->master_sent = (adc == 0 || adc >= 1023) ? adc : a->master_adc;
        app_push_i(a, CMD_MASTER, 0, 0, 0, a->master_sent);
    }
}

/* ------------------------------------------------------------ navegación */
/* HOME es la consola: salir de ella apaga PLAY/REC y cierra las capas. */
void app_set_view(bm_app *a, int v)
{
    if (v != V_HOME) { if (a->sloop) app_sloop(a, 0); a->home_ab = 0; }
    a->layer = L_NONE; a->layer_latch = 0;
    a->view = (uint8_t)v;
    a->ov.on = 0;
    a->clear_armed = 0;
}

/* La rejilla por pasos de la batería y del Slicer (V_CH). */
void app_enter(bm_app *a, int t, int page)
{
    (void)page;
    if (!bm_is_grid(&a->pat, t)) return;
    a->track = (uint8_t)t;
    a->held_step = -1; a->held_white = -1;
    a->mach_arm = 0;
    int len = bm_trk_len(&a->pat, t, a->sel_lane[t] & 15);
    if (a->step_page * BM_PAGE_STEPS >= len) a->step_page = 0;
    app_set_view(a, V_CH);
}

/* ------------------------------------------------------------ datos de un canal */
void *app_track_data(bm_app *a, int t) { return t < BM_TR_TRACKS ? (void *)&a->pat.tr[t] : (void *)&a->pat.nt[t - BM_TR_TRACKS]; }
size_t app_track_size(int t) { return t < BM_TR_TRACKS ? sizeof(bm_tr) : sizeof(bm_notes); }

void app_init_sound(bm_app *a, int t)
{
    if (app_kind(a, t) == KIND_NOTE) app_push(a, CMD_PRESET, (uint8_t)t, 0xFF, 0);   /* los ajustes de fábrica de la máquina */
    else {
        bm_track d; bm_track_defaults(&d, t);
        static const uint8_t F[] = {0, 1, 2, 3, TRK_OFF(attack), TRK_OFF(sustain), TRK_OFF(release), TRK_OFF(env_amt), TRK_OFF(glide), TRK_OFF(transpose)};
        for (unsigned i = 0; i < sizeof F; i++) app_push(a, CMD_SET_TRACK, (uint8_t)t, F[i], ((const uint8_t *)&d)[F[i]]);
    }
    app_edited(a);
    app_toast(a, "INIT SOUND");
}

/* T3-T6: otra máquina. Las notas quedan; el sonido pasa a su primer preset. 0 = se cambió. */
int app_set_machine(bm_app *a, int t, int eng)
{
    if (!bm_engine_ok(t, eng) || t < BM_TR_TRACKS || a->pat.trk[t].engine == eng) return -1;
    if (bm_machine_conflict(&a->pat, t, eng) >= 0) return -1;
    app_push(a, CMD_ENGINE, (uint8_t)t, (uint8_t)eng, 0);
    app_edited(a);
    char b[30]; snprintf(b, sizeof b, "T%d = %s", app_pos(t) + 1, bm_engine_names[eng]);
    app_toast(a, b);
    return 0;
}

void app_select_pattern(bm_app *a, int idx)
{
    char b[30];
    idx = bm_clampi(idx, 0, BM_PATTERNS - 1);
    if (app_playing(a)) {
        if (idx == a->ctx.st.pattern) { app_push(a, CMD_QUEUE, 0xFF, 0, 0); return; }
        app_push(a, CMD_QUEUE, (uint8_t)idx, 0, 0);
        snprintf(b, sizeof b, TF("A%02d QUEUED"), idx + 1);
    } else {
        if (idx == a->ctx.st.pattern) return;
        app_job(a, JOB_LOAD, idx);
        snprintf(b, sizeof b, TF("PATTERN A%02d"), idx + 1);
    }
    app_toast(a, b);
}

/* ------------------------------------------------------------ tick */
void bm_app_tick(bm_app *a, uint32_t now)
{
    a->now = now;
    app_euc_sync(a);
    bm_status *st = &a->ctx.st;
    if (a->offq_n) offq_run(a, now, -1, -1);
    if (a->view == V_BOOT && now - a->boot_t >= UI_BOOT_MS) { a->view = V_HOME; a->scr.force = 1; }
    bm_gesture_poll(&a->ges, now);
    app_input_tick(a);
    app_tables(a);
    if (a->view == V_HOME && a->home_ab == HOME_PATS) {          /* PATTERNS: un patrón por tick */
        int i = a->pat_look = (uint8_t)((a->pat_look + 1) % BM_PATTERNS), len = 0;
        const uint8_t *p = NULL;
        if (i == st->pattern) a->pat_busy[i] = bm_pattern_busy(&a->pat);
        else if (a->pend_len[i]) { p = a->pend + a->pend_at[i]; len = a->pend_len[i]; }
        else p = store_ptr(a, i, &len);
        if (i != st->pattern) a->pat_busy[i] = p ? bm_packed_busy(p, len) : 0;
    }
    if (a->ov.on && (int32_t)(now - a->ov.until) > 0) a->ov.on = 0;
    if (a->toast_until && (int32_t)(now - a->toast_until) > 0) a->toast_until = 0;
    for (int t = 0; t < BM_TRACKS; t++)
        if (st->trig[t] != a->last_trig[t]) { a->last_trig[t] = st->trig[t]; a->trig_until[t] = now + 90; }
    for (int t = 0; t < BM_TRACKS; t++) {
        uint16_t m = st->lane_trig[t];
        if (m) { st->lane_trig[t] = 0; for (int l = 0; l < BM_LANES; l++) if (m & (1u << l)) a->lane_flash[t][l] = now + 90; }
    }
    if (st->edits != a->edits_seen) { a->edits_seen = st->edits; app_edited(a); }
    if (st->midi_learned != a->midi_learn_seen) {
        a->midi_learn_seen = st->midi_learned;
        int sl = st->last_cc_slot & 3;
        a->set.cc_map[sl] = st->last_cc & 127;
        a->set.midi_learn = 0;
        a->set_dirty = 1; a->t_edit = now;
        char mb[30];
        snprintf(mb, sizeof mb, "CC %d -> M%d", a->set.cc_map[sl], sl + 1);
        app_toast(a, mb);
    }
    if (st->clip) { st->clip = 0; a->clip_until = now + 200; }
    if (st->swap_fail) { st->swap_fail = 0; app_toast(a, "NO CHANGE: STOP AND SAVE"); }
    if (a->swaps != a->pend_sw) {                                /* lo que se guardó solo al cambiar de patrón: ya, o al parar */
        a->pend_sw = a->swaps;
        if (a->pend_used) app_job(a, JOB_FLUSH_PEND, 0);
        if (a->song_dirty) app_save_song(a);
    }
    if (st->smp_unsaved && !st->smp_rec && !app_playing(a) && !a->njob && a->pf.flash) {   /* toma nueva: al parar */
        app_job(a, JOB_SAVE_TAKE, 0);
        app_toast(a, "SAVING THE TAKE");
    }
    if (a->take_dirty && !app_playing(a) && !a->njob && a->pf.flash && now - a->t_edit > 1500)
        for (int i = 0; i < BM_TAKES; i++) if (a->take_dirty & (1u << i)) app_job(a, JOB_TAKE_META, i);
    /* parado y quieto 10 s: los ajustes (no tienen SAVE) y lo que quedó en RAM van a la flash; el patrón
     * abierto y sus escenas, solo con AUTOSAVE, que viene apagado (pedido del usuario, 2026-10-25) */
    bool quiet = !app_playing(a) && !a->njob && a->pf.flash && now - a->t_edit > UI_AUTOSAVE_MS && now - a->t_key > UI_AUTOSAVE_MS;
    bool pats = a->set.autosave && (a->dirty || a->song_dirty);
    if (quiet && (pats || a->pend_used || a->set_dirty)) {
        app_save_jobs(a, a->set.autosave && a->dirty);
        if (a->set.autosave && a->song_dirty) app_save_song(a);
        if (a->set_dirty) app_job(a, JOB_SAVE_GLOB, 0);
        if (pats) a->autosave_until = now + UI_TOAST_MS;
    }
    if (a->ext_take_del && !app_playing(a)) {      /* pedido de la consola: como N11 en TOMAS */
        int id = a->ext_take_del - 1;
        a->ext_take_del = 0;
        if (id < BM_TAKES && a->take[id].valid) app_job(a, JOB_TAKE_ERASE, id);
    }
    jobs_run(a);
    app_leds(a);
    /* 25 cuadros por segundo como mucho, y un redibujo entero repartido en varios ticks (bm_gfx.h) */
    if (a->pf.blit && bm_screen_due(&a->scr, now)) bm_screen_render(&a->scr, bm_app_draw, a, a->pf.blit, a->pf.user);
}
