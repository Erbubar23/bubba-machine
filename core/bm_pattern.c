/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — patrón, formato disperso, P-Locks TR, escalas y cuadrícula de acordes. */
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include "bm_pattern.h"
#include "bm_params.h"
#include "bm_drums.h"

typedef char bm_assert_event[(sizeof(bm_event) == 10) ? 1 : -1];
typedef char bm_assert_track[(sizeof(bm_track) == 48) ? 1 : -1];
typedef char bm_assert_meta[(sizeof(bm_meta) == 64) ? 1 : -1];
typedef char bm_assert_notes[(sizeof(bm_tr) <= sizeof(bm_notes)) ? 1 : -1];
typedef char bm_assert_lane[(sizeof(bm_lane) == 8) ? 1 : -1];
typedef char bm_assert_prm[((int)BT_NPRM <= (int)PX_FX && (int)MN_NPRM <= (int)PX_FX && (int)BN_NPRM <= (int)PX_FX &&
                            (int)ST_NPRM <= (int)PX_FX && (int)MD_NPRM <= (int)PX_FX && PX_END <= BM_PRM) ? 1 : -1];

const uint8_t bm_speed_tps[SPD_COUNT] = {12, 16, 24, 32, 48, 96};
const char *const bm_speed_names[SPD_COUNT] = {"X2", "X3/2", "X1", "X3/4", "X1/2", "X1/4"};
const char *const bm_engine_names[ENG_COUNT] = {"BR-8", "BP-1", "BB-303", "B-MINI", "BX-7", "BITTAL", "BUNO-6", "CUERDA", "MODAL", "PIANO"};

void bm_event_clear(bm_event *e)
{
    e->note = BM_EV_EMPTY; e->vel = BM_VEL_NORMAL; e->len = 1; e->prob = 100;
    e->lk[0] = e->lk[1] = e->lk[2] = e->lk[3] = BM_LOCK_NONE;
    e->gate = 0; e->micro = 0;
}

bool bm_event_empty(const bm_event *e) { return e->note == BM_EV_EMPTY; }

int bm_trk_len(const bm_pattern *p, int t, int lane)
{
    int len = bm_is_grid(p, t) ? bm_trk_trc(p, t)->lane[lane < 0 ? 0 : lane & 15].len : p->trk[t].length;
    return len >= 1 && len <= BM_STEPS ? len : 16;
}

void bm_track_defaults(bm_track *t, int track)
{
    memset(t, 0, sizeof *t);
    t->macro[0] = 96; t->macro[1] = 30; t->macro[2] = 60; t->macro[3] = 0;
    t->level = 100; t->pan = 64; t->send = 0; t->duck = (track >= 1) ? 60 : 0;
    t->attack = 0; t->sustain = 80; t->release = 40; t->env_amt = 40; t->glide = 30;
    t->interp = (track == 1) ? 1 : 0;
    t->transpose = 24;
    t->arp_mode = 0; t->arp_rate = 1; t->arp_oct = 1; t->arp_gate = 60;
    t->speed = SPD_X1; t->length = 16;
    t->accent = 100; t->midi_ch = (uint8_t)track; t->scl = 0xFF; t->scl_root = 9;
    t->engine = (uint8_t)bm_track_engine(track);
    t->loop_b = BM_SRC_NONE; t->pitch = 24;
    if (track == 0) { t->macro[0] = t->macro[1] = t->macro[2] = t->macro[3] = 64; }   /* batería: 64 = el kit tal cual */
    if (track == 1) {                                          /* pads: FILTER abierto, PITCH 0, DECAY nada, START 0 */
        t->macro[0] = 127; t->macro[1] = 64; t->macro[2] = 127; t->macro[3] = 0;
        t->source = BM_SRC_NONE;
        t->gen[0] = t->gen[1] = t->gen[2] = t->gen[3] = 0;    /* BREAK apagado: suena la rejilla */
        t->rt[0] = 100; t->rt[1] = 20; t->rt[2] = 40; t->rt[3] = 10;
    }
    /* canales de notas: el sonido de fábrica de su máquina, lo carga bm_pattern_init */
    if (track >= 2) t->source = 0;
    if (track == 3) { t->send = 30; t->rsend = 30; }
    if (track == 4) { t->send = 20; t->rsend = 40; }
    if (track == 5) { t->send = 10; t->rsend = 50; }
}

void bm_tr_defaults(bm_tr *tr)
{
    memset(tr, 0, sizeof *tr);
    for (int l = 0; l < BM_LANES; l++) {
        bm_lane *ln = &tr->lane[l];
        ln->len = 16; ln->level = 100; ln->tune = 64; ln->decay = 64; ln->tone = 64; ln->color = 64;
        tr->ab[l].tune = 64; tr->ab[l].decay = 64; tr->ab[l].tone = 64; tr->ab[l].color = 64;
        tr->morph[l] = 0;
    }
    for (int i = 0; i < BM_LANE_LOCKS; i++) tr->lk[i].lane = 0xFF;
}

void bm_track_clear_events(bm_pattern *p, int track)
{
    if (track >= 0 && track < BM_TRACKS)
        memset(p->motion[track], BM_LOCK_NONE, sizeof p->motion[track]);
    if (bm_is_grid(p, track)) {
        bm_tr *tr = bm_trk_tr(p, track);
        memset(tr->st, 0, sizeof tr->st);
        memset(tr->ghost, 0, sizeof tr->ghost);
        for (int i = 0; i < BM_LANE_LOCKS; i++) tr->lk[i].lane = 0xFF;
        return;
    }
    for (int s = 0; s < BM_STEPS; s++)
        for (int e = 0; e < BM_EVENTS; e++)
            bm_event_clear(bm_ev(p, track, s, e));
}

/* El tope de cada byte de la voz de la DX7 (VCED): 6 operadores de 21 y 30 de la voz */
int bm_fmv_max(int i)
{
    static const uint8_t OP[21] = {99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 3, 3, 7, 3, 7, 99, 1, 31, 99, 14};
    static const uint8_t V[30] = {99, 99, 99, 99, 99, 99, 99, 99, 31, 7, 1, 99, 99, 99, 99, 1, 5, 7, 48,
                                  126, 126, 126, 126, 126, 126, 126, 126, 126, 126, 63};
    if (i < 0 || i >= BM_FMV_BYTES) return 0;
    return i < 126 ? OP[i % 21] : V[i - 126];
}

int bm_track_engine(int track)
{
    static const uint8_t E[BM_TRACKS] = {ENG_DRUM, ENG_BREAK, ENG_ACID, ENG_MINI, ENG_BITTAL, ENG_BUNO};
    return E[(unsigned)track % BM_TRACKS];
}

bool bm_engine_ok(int track, int engine)
{
    if (track >= BM_TR_TRACKS && track < BM_TRACKS)            /* 2026-10-21: solo la batería y el Slicer son fijos */
        return engine == ENG_ACID || engine == ENG_MINI || engine == ENG_BUNO || engine == ENG_BITTAL ||
               engine == ENG_FM || engine == ENG_STRING || engine == ENG_MODAL || engine == ENG_PIANO;
    return engine == bm_track_engine(track);
}

int bm_machine_conflict(const bm_pattern *p, int track, int engine)
{
    if (!bm_engine_heavy(engine)) return -1;
    for (int o = BM_TR_TRACKS; o < BM_TRACKS; o++)
        if (o != track && p->trk[o].engine == engine) return o;
    return -1;
}

int bm_heavy_count(const bm_pattern *p, int skip)
{
    int n = 0;
    for (int o = BM_TR_TRACKS; o < BM_TRACKS; o++)
        if (o != skip && bm_engine_heavy(p->trk[o].engine)) n++;
    return n;
}

/* la máquina y su primer preset, sin P-Locks en las notas (los de otra máquina no significan nada) */
static void machine_put(bm_pattern *p, int track, int engine)
{
    bm_track *t = &p->trk[track];
    t->engine = (uint8_t)engine;
    t->source = 0;
    memset(p->prm[track], 0, BM_PRM);                 /* nada de la máquina anterior (los efectos de la BX-7 vuelven a fábrica) */
    bm_preset_apply(p, track, 0);
    for (int s = 0; s < BM_STEPS; s++)
        for (int k = 0; k < BM_EVENTS; k++) {
            bm_event *e = bm_ev(p, track, s, k);
            e->lk[0] = e->lk[1] = e->lk[2] = e->lk[3] = BM_LOCK_NONE;
        }
}

void bm_track_set_engine(bm_pattern *p, int track, int engine)
{
    if (track < BM_TR_TRACKS || !bm_engine_ok(track, engine)) return;
    if (p->trk[track].engine == engine || bm_machine_conflict(p, track, engine) >= 0) return;
    if (bm_engine_heavy(engine) && bm_heavy_count(p, track) >= BM_HEAVY_MAX) return;
    machine_put(p, track, engine);
}

/* Una máquina pesada dos veces (un patrón de afuera, o copiado): se queda en el canal donde es de
 * fábrica, o en el primero; el otro vuelve a su máquina de fábrica. */
static void heavy_fix(bm_pattern *p)
{
    for (int pass = 0; pass < BM_SYN_TRACKS; pass++) {
        int changed = 0;
        for (int t = BM_TR_TRACKS; t < BM_TRACKS; t++) {
            int e = p->trk[t].engine, o = bm_machine_conflict(p, t, e);
            if (o < 0) continue;
            int keep = bm_track_engine(t) == e ? t : bm_track_engine(o) == e ? o : (t < o ? t : o);
            int r = keep == t ? o : t;
            machine_put(p, r, bm_track_engine(r));
            changed = 1;
        }
        if (!changed) break;
    }
    /* más pesadas que las que caben: la que no es de fábrica en su canal vuelve a la de fábrica */
    for (int t = BM_TRACKS - 1; t >= BM_TR_TRACKS && bm_heavy_count(p, -1) > BM_HEAVY_MAX; t--)
        if (bm_engine_heavy(p->trk[t].engine) && bm_track_engine(t) != p->trk[t].engine && !bm_engine_heavy(bm_track_engine(t)))
            machine_put(p, t, bm_track_engine(t));
}

void bm_pattern_init(bm_pattern *p)
{
    memset(p, 0, sizeof *p);
    p->meta.bpm_x10 = 1200; p->meta.swing = 50; p->meta.master = 4;
    p->meta.dly_time = 2; p->meta.dly_fb = 50; p->meta.dly_mix = 60;
    p->meta.sc_release = 50; p->meta.root = 9; p->meta.scale = 1;
    p->meta.chord_oct = 3; p->meta.fmt = BM_PAT_FMT; p->meta.transpose = 24;
    for (int t = 0; t < BM_TRACKS; t++) bm_track_defaults(&p->trk[t], t);
    for (int t = 0; t < BM_TR_TRACKS; t++) bm_tr_defaults(&p->tr[t]);
    for (int i = 0; i < BM_LANES; i++) bm_pad_clear(&p->pad[i]);
    for (int t = BM_TR_TRACKS; t < BM_TRACKS; t++) bm_track_clear_events(p, t);
    for (int i = 0; i < BM_SYN_TRACKS; i++) p->loop[i].bars = 2;
    bm_kit_apply(&p->tr[0], 0);
    p->meta.rv_size = 80; p->meta.rv_damp = 60; p->meta.rv_mix = 90; p->meta.mfilt = 64;
    p->meta.dly_wow = 0; p->meta.dly_tone = 127; p->meta.comp_amt = 0; p->meta.comp_lvl = 64;
    memset(p->motion, BM_LOCK_NONE, sizeof p->motion);
    for (int t = BM_TR_TRACKS; t < BM_TRACKS; t++) bm_preset_apply(p, t, p->trk[t].source);
    bm_px_fx_defaults(p->prm[1]);                                  /* el Slicer: sus efectos (como las de panel) */
}

int bm_master_steps(const bm_meta *m) { return m->master * BM_PAGE_STEPS; }

int bm_pattern_count_events(const bm_pattern *p)
{
    int n = 0;
    for (int t = 0; t < BM_TRACKS; t++) {
        if (bm_is_grid(p, t)) {
            const bm_tr *tr = bm_trk_trc(p, t);
            for (int l = 0; l < BM_LANES; l++)
                for (int s = 0; s < BM_STEPS; s++) if (tr->st[l][s] & ST_ON) n++;
        } else {
            for (int s = 0; s < BM_STEPS; s++)
                for (int e = 0; e < BM_EVENTS; e++) if (!bm_event_empty(bm_evc(p, t, s, e))) n++;
        }
    }
    return n;
}

void bm_pad_clear(bm_pad *p)
{
    memset(p, 0, sizeof *p);
    p->src = BM_SRC_NONE; p->pitch = 24; p->release = 20;
}

/* ------------------------------------------------------------ P-Locks TR */
int bm_tr_lock_get(const bm_tr *tr, int step, int lane, int param)
{
    for (int i = 0; i < BM_LANE_LOCKS; i++) {
        const bm_lock *k = &tr->lk[i];
        if (k->lane == lane && k->step == step && k->param == param) return k->val;
    }
    return -1;
}

bool bm_tr_lock_set(bm_tr *tr, int step, int lane, int param, int val)
{
    int free_i = -1;
    for (int i = 0; i < BM_LANE_LOCKS; i++) {
        bm_lock *k = &tr->lk[i];
        if (k->lane == lane && k->step == step && k->param == param) {
            if (val < 0) k->lane = 0xFF; else k->val = (uint8_t)val;
            goto flag;
        }
        if (k->lane == 0xFF && free_i < 0) free_i = i;
    }
    if (val < 0) goto flag;
    if (free_i < 0) return false;
    tr->lk[free_i].step = (uint8_t)step; tr->lk[free_i].lane = (uint8_t)lane;
    tr->lk[free_i].param = (uint8_t)param; tr->lk[free_i].val = (uint8_t)val;
flag: {
        int any = 0;
        for (int i = 0; i < BM_LANE_LOCKS; i++) if (tr->lk[i].lane == lane && tr->lk[i].step == step) any = 1;
        if (any) tr->st[lane][step] |= ST_LOCK; else tr->st[lane][step] &= (uint8_t)~ST_LOCK;
    }
    return true;
}

void bm_tr_lock_clear_step(bm_tr *tr, int step, int lane)
{
    for (int i = 0; i < BM_LANE_LOCKS; i++)
        if (tr->lk[i].lane == lane && tr->lk[i].step == step) tr->lk[i].lane = 0xFF;
    tr->st[lane][step] &= (uint8_t)~ST_LOCK;
}

/* ------------------------------------------------------------ formato disperso (versión BM_FMT)
 * meta 64 (bpm LE, fmt) | canales 6x48 | parámetros 6x32 (formato 4) |
 * por canal, según su tipo:
 *   rejilla (T1, T2, KIT): líneas 16x8 + mute 2 | n u16 + n x (pos u16 = lane<<6|paso, valor u8) |
 *                          m u8 + m x 4 (P-Locks)
 *   notas: n u16 + n x (pos u8 = slot<<6|paso, evento 8)
 * loop x4: on, bars, n + n x (tick u16, nota, vel)
 * pads de T2: 16 x 12 */
#define NEED(k) do { if (o + (k) > cap) return -1; } while (0)

static int pack_tr(const bm_tr *tr, uint8_t *out, int o, int cap)
{
    NEED((int)sizeof tr->lane + 2 + 2);
    memcpy(out + o, tr->lane, sizeof tr->lane); o += (int)sizeof tr->lane;
    out[o++] = (uint8_t)tr->mute; out[o++] = (uint8_t)(tr->mute >> 8);
    int at = o; o += 2;
    int n = 0;
    for (int l = 0; l < BM_LANES; l++)
        for (int s = 0; s < BM_STEPS; s++) {
            uint8_t v = tr->st[l][s];
            if (!v) continue;
            NEED(3);
            uint16_t pos = (uint16_t)(l << 6 | s);
            out[o++] = (uint8_t)pos; out[o++] = (uint8_t)(pos >> 8); out[o++] = v;
            n++;
        }
    out[at] = (uint8_t)n; out[at + 1] = (uint8_t)(n >> 8);
    int mat = o; NEED(1); o++;
    int m = 0;
    for (int i = 0; i < BM_LANE_LOCKS; i++) {
        if (tr->lk[i].lane == 0xFF) continue;
        NEED(4); memcpy(out + o, &tr->lk[i], 4); o += 4; m++;
    }
    out[mat] = (uint8_t)m;
    return o;
}

int bm_pattern_pack(const bm_pattern *p, uint8_t *out, int cap)
{
    int o = 0;
    NEED(64 + (int)sizeof p->trk);
    memcpy(out, &p->meta, 64);
    out[0] = (uint8_t)(p->meta.bpm_x10 & 0xFF); out[1] = (uint8_t)(p->meta.bpm_x10 >> 8);
    out[offsetof(bm_meta, fmt)] = BM_PAT_FMT;
    o = 64;
    memcpy(out + o, p->trk, sizeof p->trk); o += (int)sizeof p->trk;
    NEED((int)sizeof p->prm);
    memcpy(out + o, p->prm, sizeof p->prm); o += (int)sizeof p->prm;
    for (int t = 0; t < BM_TRACKS; t++) {
        if (bm_is_grid(p, t)) { o = pack_tr(bm_trk_trc(p, t), out, o, cap); if (o < 0) return -1; continue; }
        int at = o; NEED(2); o += 2;
        int n = 0;
        for (int s = 0; s < BM_STEPS; s++)
            for (int e = 0; e < BM_EVENTS; e++) {
                const bm_event *ev = bm_evc(p, t, s, e);
                if (bm_event_empty(ev)) continue;
                bool x = ev->gate || ev->micro;                   /* gate y micro solo si hacen falta */
                NEED(x ? 11 : 9);
                out[o++] = (uint8_t)(s | (e << 6));
                memcpy(out + o, ev, 8);
                if (x) { out[o + 3] |= 0x80u; out[o + 8] = ev->gate; out[o + 9] = (uint8_t)ev->micro; o += 10; }
                else o += 8;
                n++;
            }
        out[at] = (uint8_t)n; out[at + 1] = (uint8_t)(n >> 8);
    }
    for (int t = 0; t < BM_SYN_TRACKS; t++) {
        const bm_loop *lp = &p->loop[t];
        int ln = lp->n > BM_LOOP_EVENTS ? BM_LOOP_EVENTS : lp->n;
        NEED(3 + 4 * ln);
        out[o++] = lp->on; out[o++] = lp->bars; out[o++] = (uint8_t)ln;
        for (int i = 0; i < ln; i++) {
            out[o++] = (uint8_t)lp->ev[i].tick; out[o++] = (uint8_t)(lp->ev[i].tick >> 8);
            out[o++] = lp->ev[i].note; out[o++] = lp->ev[i].vel;
        }
    }
    NEED((int)sizeof p->pad);
    memcpy(out + o, p->pad, sizeof p->pad); o += (int)sizeof p->pad;
    NEED((int)sizeof p->fmv);
    memcpy(out + o, p->fmv, sizeof p->fmv); o += (int)sizeof p->fmv;
    /* Extensión dispersa opcional "BMX1" (0 B si no hay ghost/morph/motion; 100% retrocompatible) */
    {
        const bm_tr *tr0 = &p->tr[0];
        int has_tr_extra = 0, n_mot = 0;
        for (int l = 0; l < BM_LANES; l++) {
            for (int k = 0; k < 8; k++) if (tr0->ghost[l][k]) has_tr_extra = 1;
            if (tr0->morph[l]) has_tr_extra = 1;
            if (tr0->ab[l].tune != tr0->lane[l].tune || tr0->ab[l].decay != tr0->lane[l].decay ||
                tr0->ab[l].tone != tr0->lane[l].tone || tr0->ab[l].color != tr0->lane[l].color) has_tr_extra = 1;
        }
        for (int t = 0; t < BM_TRACKS; t++)
            for (int m = 0; m < 4; m++)
                for (int s = 0; s < BM_STEPS; s++)
                    if (p->motion[t][m][s] != BM_LOCK_NONE) n_mot++;
        if (has_tr_extra || p->morph_has || n_mot) {
            NEED(4);
            out[o++] = 'B'; out[o++] = 'M'; out[o++] = 'X'; out[o++] = '1';
            if (has_tr_extra) {
                uint16_t slen = (uint16_t)(sizeof tr0->ghost + sizeof tr0->ab + sizeof tr0->morph);
                NEED(3 + (int)slen);
                out[o++] = 1; out[o++] = (uint8_t)slen; out[o++] = (uint8_t)(slen >> 8);
                memcpy(out + o, tr0->ghost, sizeof tr0->ghost); o += (int)sizeof tr0->ghost;
                memcpy(out + o, tr0->ab, sizeof tr0->ab); o += (int)sizeof tr0->ab;
                memcpy(out + o, tr0->morph, sizeof tr0->morph); o += (int)sizeof tr0->morph;
            }
            if (p->morph_has) {
                uint16_t slen = (uint16_t)(1 + sizeof p->morph_a + sizeof p->morph_b);
                NEED(3 + (int)slen);
                out[o++] = 2; out[o++] = (uint8_t)slen; out[o++] = (uint8_t)(slen >> 8);
                out[o++] = p->morph_has;
                memcpy(out + o, p->morph_a, sizeof p->morph_a); o += (int)sizeof p->morph_a;
                memcpy(out + o, p->morph_b, sizeof p->morph_b); o += (int)sizeof p->morph_b;
            }
            if (n_mot) {
                uint16_t slen = (uint16_t)(n_mot * 3);
                NEED(3 + (int)slen);
                out[o++] = 3; out[o++] = (uint8_t)slen; out[o++] = (uint8_t)(slen >> 8);
                for (int t = 0; t < BM_TRACKS; t++)
                    for (int m = 0; m < 4; m++)
                        for (int s = 0; s < BM_STEPS; s++)
                            if (p->motion[t][m][s] != BM_LOCK_NONE) {
                                out[o++] = (uint8_t)((t << 2) | m);
                                out[o++] = (uint8_t)s;
                                out[o++] = p->motion[t][m][s];
                            }
            }
        }
    }
    return o;
}

#define GET(k) do { if (o + (k) > len) return -1; } while (0)

static int unpack_tr(bm_tr *tr, const uint8_t *in, int o, int len)
{
    bm_tr_defaults(tr);
    GET((int)sizeof tr->lane + 4);
    memcpy(tr->lane, in + o, sizeof tr->lane); o += (int)sizeof tr->lane;
    tr->mute = (uint16_t)(in[o] | (in[o + 1] << 8)); o += 2;
    int n = in[o] | (in[o + 1] << 8); o += 2;
    for (int i = 0; i < n; i++) {
        GET(3);
        int pos = in[o] | (in[o + 1] << 8);
        tr->st[(pos >> 6) & 15][pos & 63] = in[o + 2];
        o += 3;
    }
    GET(1);
    int m = in[o++];
    for (int i = 0; i < m; i++) {
        GET(4);
        if (i < BM_LANE_LOCKS) memcpy(&tr->lk[i], in + o, 4);
        o += 4;
    }
    for (int l = 0; l < BM_LANES; l++) {
        bm_lane *ln = &tr->lane[l];
        if (ln->len < 1 || ln->len > BM_STEPS) ln->len = 16;
        if (ln->model >= DRM_COUNT) ln->model = 0;
        ln->choke &= 3;
        tr->ab[l].tune = ln->tune; tr->ab[l].decay = ln->decay;
        tr->ab[l].tone = ln->tone; tr->ab[l].color = ln->color;
    }
    return o;
}

uint8_t bm_pattern_busy(const bm_pattern *p)
{
    uint8_t m = 0;
    for (int t = 0; t < BM_TRACKS; t++) {
        bool any = false;
        if (bm_is_grid(p, t)) { for (int l = 0; l < BM_LANES && !any; l++) for (int s = 0; s < BM_STEPS; s++) any |= (bm_trk_trc(p, t)->st[l][s] & ST_ON) != 0; }
        else for (int s = 0; s < BM_STEPS && !any; s++) for (int e = 0; e < BM_EVENTS; e++) any |= !bm_event_empty(bm_evc(p, t, s, e));
        if (any) m |= (uint8_t)(1u << t);
    }
    return m;
}

/* Recorre el empacado (bm_pattern_pack) sin desempacarlo: sirve directo sobre la flash */
uint8_t bm_packed_busy(const uint8_t *in, int len)
{
    int fmt = len > 64 ? in[offsetof(bm_meta, fmt)] : 0, o = 64 + (int)sizeof(bm_track) * BM_TRACKS + BM_TRACKS * (fmt == 9 ? 48 : BM_PRM);
    uint8_t m = 0;
    if (fmt != BM_PAT_FMT && fmt != 9) return 0x80;
    for (int t = 0; t < BM_TRACKS; t++) {
        bool grid = t < BM_TR_TRACKS;                            /* T1 y T2 son siempre rejillas */
        if (grid) o += (int)sizeof(((bm_tr *)0)->lane) + 2;
        if (o + 2 > len) return 0x80;
        int n = in[o] | in[o + 1] << 8;
        o += 2;
        if (grid) {
            if (o + 3 * n >= len) return 0x80;
            for (int i = 0; i < n; i++) if (in[o + 3 * i + 2] & ST_ON) m |= (uint8_t)(1u << t);
            o += 3 * n;
            o += 1 + 4 * in[o];
            continue;
        }
        if (n) m |= (uint8_t)(1u << t);
        for (int i = 0; i < n; i++) {
            if (o + 9 > len) return 0x80;
            o += in[o + 4] & 0x80 ? 11 : 9;   /* paso + 8 del evento (+2: gate y micro) */
        }
    }
    return m;
}

int bm_pattern_unpack(bm_pattern *p, const uint8_t *in, int len)
{
    int o = 0;
    GET(64 + (int)sizeof p->trk);
    int fmt = in[offsetof(bm_meta, fmt)];
    if (fmt != BM_PAT_FMT && fmt != 9) return -1;                  /* hasta la v1: el de ahora y el anterior (prm de 48) */
    bm_pattern_init(p);
    memcpy(&p->meta, in, 64);
    p->meta.bpm_x10 = (uint16_t)(in[0] | (in[1] << 8));
    p->meta.fmt = BM_PAT_FMT;
    if (!p->meta.dly_wow && !p->meta.dly_tone && !p->meta.comp_amt && !p->meta.comp_lvl) {
        p->meta.dly_tone = 127;
        p->meta.comp_lvl = 64;
    }
    o = 64;
    memcpy(p->trk, in + o, sizeof p->trk); o += (int)sizeof p->trk;
    if (fmt == 9) {
        GET(BM_TRACKS * 48);
        for (int t = 0; t < BM_TRACKS; t++) { memcpy(p->prm[t], in + o, 48); memset(p->prm[t] + 48, 0, BM_PRM - 48); o += 48; }
    } else {
        GET((int)sizeof p->prm);
        memcpy(p->prm, in + o, sizeof p->prm); o += (int)sizeof p->prm;
    }
    for (int t = 0; t < BM_TRACKS; t++) {                          /* T1 y T2 no cambian de máquina */
        uint8_t e = p->trk[t].engine;
        if (!bm_engine_ok(t, e)) { p->trk[t].engine = (uint8_t)bm_track_engine(t); p->trk[t].source = 0; bm_preset_apply(p, t, 0); }
    }
    for (int t = 0; t < BM_TRACKS; t++) {
        if (bm_is_grid(p, t)) {
            o = unpack_tr(bm_trk_tr(p, t), in, o, len);
            if (o < 0) return -1;
            continue;
        }
        bm_track_clear_events(p, t);
        GET(2);
        int n = in[o] | (in[o + 1] << 8); o += 2;
        for (int i = 0; i < n; i++) {
            GET(9);
            int s = in[o] & 0x3F, slot = in[o] >> 6;
            o++;
            bm_event *ev = bm_ev(p, t, s, slot);
            memcpy(ev, in + o, 8);
            o += 8;
            ev->gate = 0; ev->micro = 0;
            if (ev->prob & 0x80u) {                               /* con gate y micro */
                GET(2);
                ev->prob &= 0x7Fu;
                ev->gate = in[o]; ev->micro = (int8_t)bm_clampi((int8_t)in[o + 1], -11, 11);
                o += 2;
            }
        }
    }
    heavy_fix(p);                                                  /* BUNO-6 y BITTAL, una vez cada una */
    for (int t = BM_TR_TRACKS; t < BM_TRACKS; t++)                 /* BB-303 de antes de sus FX: los de fábrica */
        if (p->trk[t].engine == ENG_ACID && !p->prm[t][AC_OD_G] && !p->prm[t][AC_OD_T] && !p->prm[t][AC_OD_L]) {
            uint8_t m = p->prm[t][AC_FX];
            bm_acid_fx_defaults(p->prm[t]);
            p->prm[t][AC_FX] = m;
        }
    for (int t = 1; t < BM_TRACKS; t++)                 /* B-MINI, BUNO-6, BITTAL de antes de sus FX: los de fábrica */
        if (bm_px_eng(p->trk[t].engine) && !p->prm[t][PX_DS_G] && !p->prm[t][PX_DS_T] && !p->prm[t][PX_DS_L])
            bm_px_fx_defaults(p->prm[t]);
    for (int t = 0; t < BM_SYN_TRACKS; t++) {
        GET(3);
        bm_loop *lp = &p->loop[t];
        lp->on = in[o++]; lp->bars = in[o++]; lp->n = in[o++];
        if (lp->n > BM_LOOP_EVENTS) return -1;
        for (int i = 0; i < lp->n; i++) {
            GET(4);
            lp->ev[i].tick = (uint16_t)(in[o] | (in[o + 1] << 8));
            lp->ev[i].note = in[o + 2]; lp->ev[i].vel = in[o + 3];
            o += 4;
        }
        if (lp->bars != 1 && lp->bars != 2 && lp->bars != 4) lp->bars = 2;
    }
    GET((int)sizeof p->pad);
    memcpy(p->pad, in + o, sizeof p->pad); o += (int)sizeof p->pad;
    for (int i = 0; i < BM_LANES; i++) {
        bm_pad *d = &p->pad[i];
        if (d->src >= 8) bm_pad_clear(d);
        if (d->mode >= PAD_MODES) d->mode = PAD_ONESHOT;
        if (d->pitch > 48) d->pitch = 24;
    }
    GET((int)sizeof p->fmv);
    memcpy(p->fmv, in + o, sizeof p->fmv); o += (int)sizeof p->fmv;
    for (int i = 0; i < BM_FMV_BYTES; i++) if (p->fmv[i] > bm_fmv_max(i)) p->fmv[i] = (uint8_t)bm_fmv_max(i);
    if (o + 4 <= len && in[o] == 'B' && in[o + 1] == 'M' && in[o + 2] == 'X' && in[o + 3] == '1') {
        o += 4;
        while (o + 3 <= len) {
            uint8_t tag = in[o];
            uint16_t slen = (uint16_t)(in[o + 1] | (in[o + 2] << 8));
            o += 3;
            if (o + (int)slen > len) break;
            if (tag == 1 && slen == sizeof p->tr[0].ghost + sizeof p->tr[0].ab + sizeof p->tr[0].morph) {
                int p0 = o;
                memcpy(p->tr[0].ghost, in + p0, sizeof p->tr[0].ghost); p0 += (int)sizeof p->tr[0].ghost;
                memcpy(p->tr[0].ab, in + p0, sizeof p->tr[0].ab); p0 += (int)sizeof p->tr[0].ab;
                memcpy(p->tr[0].morph, in + p0, sizeof p->tr[0].morph);
                for (int l = 0; l < BM_LANES; l++) if (p->tr[0].morph[l] > 127) p->tr[0].morph[l] = 127;
            } else if (tag == 2 && slen == 1 + sizeof p->morph_a + sizeof p->morph_b) {
                int p0 = o;
                p->morph_has = in[p0++] & 3u;
                memcpy(p->morph_a, in + p0, sizeof p->morph_a); p0 += (int)sizeof p->morph_a;
                memcpy(p->morph_b, in + p0, sizeof p->morph_b);
            } else if (tag == 3) {
                for (int k = 0; k + 3 <= (int)slen; k += 3) {
                    int tm = in[o + k], st = in[o + k + 1];
                    int t = tm >> 2, m = tm & 3;
                    if (t < BM_TRACKS && st < BM_STEPS) p->motion[t][m][st] = in[o + k + 2];
                }
            }
            o += (int)slen;
        }
    }
    if (p->meta.bpm_x10 < 400 || p->meta.bpm_x10 > 2400) p->meta.bpm_x10 = 1200;
    if (p->meta.swing < 50 || p->meta.swing > 75) p->meta.swing = 50;
    if (p->meta.master > 8) p->meta.master = 4;
    if (p->meta.scale >= BM_SCALES) p->meta.scale = 0;
    if (p->meta.transpose > 48) p->meta.transpose = 24;
    p->meta.root %= 12;
    for (int t = 0; t < BM_TRACKS; t++) {
        bm_track *tk = &p->trk[t];
        if (tk->speed >= SPD_COUNT) tk->speed = SPD_X1;
        if (tk->length < 1 || tk->length > BM_STEPS) tk->length = 16;
        if (tk->scl != 0xFF && tk->scl >= BM_SCALES) tk->scl = 0xFF;
        tk->scl_root %= 12; tk->midi_ch &= 15;
        if (tk->qfree > 3) tk->qfree = 0;
        if (tk->pitch > 48) tk->pitch = 24;
    }
    return o;
}

/* ------------------------------------------------------------ escalas */
const char *const bm_note_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char *const bm_scale_names[BM_SCALES] = {
    "MAJOR", "MINOR", "DORIAN", "PHRYG", "MIXO", "LYDIAN", "HARM MIN", "PENTA MA", "PENTA MI"};
static const int8_t SCALES[BM_SCALES][8] = {
    {0, 2, 4, 5, 7, 9, 11, -1}, {0, 2, 3, 5, 7, 8, 10, -1}, {0, 2, 3, 5, 7, 9, 10, -1},
    {0, 1, 3, 5, 7, 8, 10, -1}, {0, 2, 4, 5, 7, 9, 10, -1}, {0, 2, 4, 6, 7, 9, 11, -1},
    {0, 2, 3, 5, 7, 8, 11, -1}, {0, 2, 4, 7, 9, -1, -1, -1}, {0, 3, 5, 7, 10, -1, -1, -1}};

int bm_scale_len(int scale)
{
    scale = (scale % BM_SCALES + BM_SCALES) % BM_SCALES;
    int n = 0;
    while (n < 8 && SCALES[scale][n] >= 0) n++;
    return n;
}

int bm_scale_note(int root, int scale, int degree, int base_oct)
{
    scale = (scale % BM_SCALES + BM_SCALES) % BM_SCALES;
    int n = bm_scale_len(scale);
    int oct = degree / n, d = degree % n;
    if (d < 0) { d += n; oct--; }
    return bm_clampi(12 * (base_oct + 1) + root + SCALES[scale][d] + 12 * oct, 0, 127);
}

/* ext: 0 tríada, 1 +7, 2 +9, 3 SUS2, 4 SUS4 */
int bm_chord_notes(int root, int scale, int degree, int ext, int base_oct, uint8_t out[4])
{
    int k = 0;
    out[k++] = (uint8_t)bm_scale_note(root, scale, degree, base_oct);
    if (ext == 3) out[k++] = (uint8_t)bm_scale_note(root, scale, degree + 1, base_oct);
    else if (ext == 4) out[k++] = (uint8_t)bm_scale_note(root, scale, degree + 3, base_oct);
    else out[k++] = (uint8_t)bm_scale_note(root, scale, degree + 2, base_oct);
    out[k++] = (uint8_t)bm_scale_note(root, scale, degree + 4, base_oct);
    if (ext == 1) out[k++] = (uint8_t)bm_scale_note(root, scale, degree + 6, base_oct);
    if (ext == 2) out[k++] = (uint8_t)bm_scale_note(root, scale, degree + 8, base_oct);
    return k;
}

static int quality(int root, int scale, int degree)   /* 0 mayor, 1 menor, 2 dism, 3 aum */
{
    uint8_t n[4];
    bm_chord_notes(root, scale, degree, 0, 3, n);
    int third = (n[1] - n[0] + 24) % 12, fifth = (n[2] - n[0] + 24) % 12;
    if (third == 3 && fifth == 6) return 2;
    if (third == 3) return 1;
    if (third == 4 && fifth == 8) return 3;
    return 0;
}

void bm_chord_name(int root, int scale, int degree, int ext, char *buf, int cap)
{
    uint8_t n[4];
    bm_chord_notes(root, scale, degree, 0, 3, n);
    int qq = quality(root, scale, degree);
    const char *q = qq == 2 ? "~" : qq == 1 ? "m" : qq == 3 ? "+" : "";
    const char *x = "";
    if (ext == 1) {
        uint8_t m[4]; bm_chord_notes(root, scale, degree, 1, 3, m);
        int sev = (m[3] - m[0] + 24) % 12;
        x = (sev == 11) ? "M7" : "7";
    } else if (ext == 2) x = "9";
    else if (ext == 3) { q = ""; x = "S2"; }
    else if (ext == 4) { q = ""; x = "S4"; }
    snprintf(buf, (size_t)cap, "%s%s%s", bm_note_names[n[0] % 12], q, x);
}

void bm_note_str(int note, char *buf, int cap)
{
    note = bm_clampi(note, 0, 127);
    snprintf(buf, (size_t)cap, "%s%d", bm_note_names[note % 12], note / 12 - 1);
}

/* ------------------------------------------------------------ cuadrícula de acordes */
const char *const bm_chord_set_names[BM_CHORD_SETS] = {"DIATONIC", "PROGRESSIONS", "NEO SOUL"};

static const bm_pad_chord SETS[BM_CHORD_SETS][16] = {
    {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0},
     {0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}, {6, 1}, {7, 1}},
    {{0, 0}, {4, 0}, {5, 0}, {3, 0}, {5, 0}, {3, 0}, {0, 0}, {4, 0},
     {1, 1}, {4, 1}, {0, 1}, {5, 1}, {0, 0}, {5, 0}, {3, 0}, {4, 0}},
    {{0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 2}, {5, 2}, {1, 2}, {0, 2},
     {3, 1}, {2, 1}, {5, 1}, {4, 4}, {1, 2}, {4, 1}, {0, 3}, {5, 1}},
};

bm_pad_chord bm_chord_pad(int set, int pad)
{
    return SETS[(set % BM_CHORD_SETS + BM_CHORD_SETS) % BM_CHORD_SETS][pad & 15];
}

int bm_chord_function(int degree)
{
    int d = (degree % 7 + 7) % 7;
    if (d == 0 || d == 2 || d == 5) return 0;
    if (d == 1 || d == 3) return 1;
    return 2;
}

void bm_roman(int root, int scale, int degree, int ext, char *buf, int cap)
{
    static const char *const UP[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    static const char *const LO[7] = {"i", "ii", "iii", "iv", "v", "vi", "vii"};
    int d = (degree % 7 + 7) % 7, q = quality(root, scale, degree);
    const char *x = ext == 1 ? "7" : ext == 2 ? "9" : ext == 3 ? "S2" : ext == 4 ? "S4" : "";
    snprintf(buf, (size_t)cap, "%s%s%s", q == 0 || q == 3 ? UP[d] : LO[d], q == 2 ? "~" : "", x);
}
