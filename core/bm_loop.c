/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — grabar loops en las máquinas de notas, igual en todas (LOOP y KEEP, también en la rejilla):
 *   vacío      el loop crece por compases mientras se graba (hasta 64 pasos) y REC lo cierra; un compás
 *              del que se tocó menos de la mitad se descarta
 *   con notas  se graba encima; cada vuelta es un UNDO
 *   KEEP       guarda lo que se acaba de tocar sin haber grabado
 *   la cuenta  PLAY con REC armado y COUNT IN: un compás de clicks y REC empieza en el 1 */
#include <stdio.h>
#include <string.h>
#include "bm_mach.h"
#include "bm_util.h"
#include "bm_params.h"
#include "bm_lang.h"

static int tps_of(const bm_app *a, int t) { return bm_speed_tps[a->pat.trk[t].speed % SPD_COUNT]; }
static int len_of(const bm_app *a, int t) { if (t < BM_TR_TRACKS) return bm_app_grid_len(a, t); int L = a->pat.trk[t].length; return L > 0 && L <= BM_STEPS ? L : 16; }

static bool any_note(const bm_app *a, int t, int from, int to)
{
    if (t < BM_TR_TRACKS) {
        for (int s = from; s < to; s++) if (mach_step_has(a, s)) return true;
        return false;
    }
    for (int s = from; s < to; s++) for (int e = 0; e < BM_EVENTS; e++) if (!bm_event_empty(bm_evc(&a->pat, t, s, e))) return true;
    return false;
}

/* hasta cuántos pasos puede crecer: compases enteros que quepan justo en el ciclo maestro */
static int grow_max(const bm_app *a, int t)
{
    int m = bm_master_steps(&a->pat.meta) * BM_TICKS_STEP, M = BM_STEPS;
    while (M > 16 && m && m % (M * tps_of(a, t))) M -= 16;
    return M;
}

static void put_loop(bm_app *a, int t, int len)               /* a->scratch.nt, al canal */
{
    app_push_ptr(a, CMD_TRACK_BULK, (uint8_t)t, &a->scratch.nt);
    app_set_track(a, t, TRK(length), len);
    app_edited(a);
}

static bool add_note(bm_notes *n, int s, const bm_event *ev)
{
    for (int e = 0; e < BM_EVENTS; e++)
        if (bm_event_empty(&n->ev[s][e]) || n->ev[s][e].note == ev->note) { n->ev[s][e] = *ev; return true; }
    return false;
}

static void clear_from(bm_notes *n, int from)
{
    for (int s = from; s < BM_STEPS; s++) for (int e = 0; e < BM_EVENTS; e++) bm_event_clear(&n->ev[s][e]);
}

/* ------------------------------------------------------------ el loop que crece y las vueltas */
void mach_grow(bm_app *a)
{
    int t = a->track;
    a->lap_set = 0; a->grow.on = 0;
    if (a->view != V_MACH || app_kind(a, t) != KIND_NOTE || a->pat.trk[t].arp_mode || any_note(a, t, 0, len_of(a, t))) return;
    int M = grow_max(a, t);
    if (M <= 16) return;
    memset(&a->grow, 0, sizeof a->grow);
    a->grow.on = 1; a->grow.trk = (uint8_t)t; a->grow.max = (uint8_t)M; a->grow.len0 = (uint8_t)len_of(a, t); a->grow.sw = a->swaps;
    if (any_note(a, t, 0, BM_STEPS)) app_push(a, CMD_TRACK_CLEAR, (uint8_t)t, 0, 0);   /* lo que quedó escondido después del largo */
    app_set_track(a, t, TRK(length), M);
}

void mach_rec_note(bm_app *a, int t, uint32_t rt, uint32_t bt)
{
    uint32_t tps = (uint32_t)tps_of(a, t), lt = (uint32_t)len_of(a, t) * tps;
    if (a->grow.on && t == a->grow.trk) {
        if (a->grow.based) return;
        a->grow.from = (rt + tps / 2) / tps / 16 * 16;        /* el compás de la primera nota */
        a->grow.bt0 = bt + a->grow.from * tps - rt; a->grow.based = 1;
        return;
    }
    uint32_t start = bt + tps / 2 - (rt + tps / 2) % lt;      /* el btick donde empezó esta vuelta */
    if (!a->lap_set) { a->lap_set = 1; a->lap_bt = start; }
    else if ((int32_t)(start - a->lap_bt) >= (int32_t)(lt / 2)) { a->lap_bt = start; mach_undo_save(a); }
}

static int grown(const bm_app *a, uint32_t end)               /* los pasos que lleva */
{
    int32_t p = (int32_t)(end - a->grow.bt0) / tps_of(a, a->grow.trk);
    return p < 0 ? 0 : p;
}

int mach_grow_len(const bm_app *a, int *base)
{
    *base = 0;
    if (!a->grow.on || a->grow.trk != a->track) return 0;
    if (!a->grow.based) return 16;
    *base = (int)(a->grow.from % a->grow.max);
    int L = (grown(a, a->ctx.st.btick) / 16 + 1) * 16;
    return L < a->grow.max ? L : a->grow.max;
}

static void grow_close(bm_app *a)
{
    int t = a->grow.trk, M = a->grow.max, tps = tps_of(a, t);
    a->grow.on = 0;
    if (!a->grow.based || !any_note(a, t, 0, M)) { app_set_track(a, t, TRK(length), a->grow.len0); return; }
    int bars = bm_clampi((grown(a, a->grow.end) + 8) / 16, 1, M / 16), L = bars * 16;
    bm_notes *n = &a->scratch.nt;
    clear_from(n, 0);
    for (int r = 0; r < L; r++) {
        int s = (int)((a->grow.from + (uint32_t)r) % (uint32_t)M), to = (int)((a->grow.from + (uint32_t)r) % (uint32_t)L);
        for (int e = 0; e < BM_EVENTS; e++) {
            bm_event ev = *bm_evc(&a->pat, t, s, e);
            if (bm_event_empty(&ev)) continue;
            for (int k = 0; k < BM_KEYS; k++)                 /* una tecla que sigue apretada: su largo, hasta aquí */
                if (a->keys_down[k] && a->key_trk[k] == t && a->key_rec_step[k] == s && memchr(a->key_rec_slot[k], e, sizeof a->key_rec_slot[k])) {
                    int gate, l = app_held_len(a->grow.end - a->key_rec_bt[k], tps, s, &gate);
                    ev.len = (uint8_t)((ev.len & BM_LEN_TIE) | l); ev.gate = (uint8_t)gate;
                }
            if ((int)(ev.len & BM_LEN_MASK) > L) ev.len = (uint8_t)((ev.len & BM_LEN_TIE) | L);
            add_note(n, to, &ev);
        }
    }
    for (int k = 0; k < BM_KEYS; k++) if (a->key_trk[k] == t) a->key_rec_step[k] = -1;
    put_loop(a, t, L);
    a->rec_steps = 0;
    char b[24];
    snprintf(b, sizeof b, L > 16 ? TF("LOOP %d BARS") : TF("LOOP %d BAR"), bars);
    app_toast(a, b);
}

void mach_loop_tick(bm_app *a)
{
    const bm_status *st = &a->ctx.st;
    if (a->bx.cnt && st->playing) { a->bx.cnt = 0; app_rec_set(a, 1); }   /* terminó la cuenta */
    if (!a->grow.on) return;
    if (a->grow.sw != a->swaps) { a->grow.on = 0; return; }   /* otro patrón: ese canal ya no está */
    if (a->grow.on == 1) {
        if (st->playing) a->grow.seen = 1;
        if (a->rec && (st->playing || !a->grow.seen)) {       /* lleno: desde aquí se graba encima, por vueltas */
            if (a->grow.based && a->grow.seen && grown(a, st->btick) >= a->grow.max) { a->grow.on = 0; a->lap_set = 1; a->lap_bt = a->grow.bt0; }
            return;
        }
        a->grow.on = 2; a->grow.end = st->btick - app_lag_ticks(a);
    }
    if (a->cmdq.r == a->cmdq.w) grow_close(a);                /* con las últimas notas ya escritas */
}

/* ------------------------------------------------------------ KEEP */
void mach_heard(bm_app *a, int k, int t, uint8_t note, int vel)
{
    if (a->heard_sw != a->swaps) { a->heard_n = 0; a->heard_sw = a->swaps; }
    if (a->heard_n == BM_HEARD) memmove(&a->heard[0], &a->heard[1], sizeof a->heard[0] * (size_t)(--a->heard_n));
    int i = a->heard_n++;
    uint32_t lag = app_lag_ticks(a);
    a->heard[i].trk = (uint8_t)t; a->heard[i].note = note; a->heard[i].vel = (uint8_t)vel; a->heard[i].key = (uint8_t)(k + 1);
    a->heard[i].live = a->ctx.st.playing;
    a->heard[i].bt = a->ctx.st.btick - lag;
    a->heard[i].rt = a->ctx.st.rtick >= lag ? a->ctx.st.rtick - lag : 0;
    a->heard[i].ms = a->now; a->heard[i].dur = 0;
}

static uint32_t ms_ticks(const bm_app *a, uint32_t ms) { return (uint32_t)((uint64_t)ms * a->pat.meta.bpm_x10 * BM_PPQN / 600000u); }

void mach_heard_off(bm_app *a, int k)
{
    for (int i = a->heard_n - 1; i >= 0; i--)
        if (a->heard[i].key == k + 1) {
            a->heard[i].dur = ms_ticks(a, a->now - a->heard[i].ms); a->heard[i].key = 0;
        }
}

int mach_heard_n(const bm_app *a)
{
    int n = 0;
    if (a->heard_sw == a->swaps) for (int i = 0; i < a->heard_n; i++) n += a->heard[i].trk == a->track;
    return n;
}

void mach_keep(bm_app *a)
{
    int t = a->track, tps = tps_of(a, t), L = len_of(a, t), last = -1, first = -1, n = 0;
    if (!mach_heard_n(a)) { app_toast(a, "PLAY SOMETHING FIRST"); return; }
    for (int i = 0; i < a->heard_n; i++) if (a->heard[i].trk == t) last = i;
    bool empty = !any_note(a, t, 0, L), live = a->heard[last].live;
    int M = empty ? grow_max(a, t) : L, base = 0;
    /* el tick de cada nota: sonando, el del loop; parado, el del reloj, con la primera en el paso 1 */
#define AT(i) (live ? a->heard[i].bt : ms_ticks(a, a->heard[i].ms - a->heard[first].ms))
    for (int i = last; i >= 0; i--) {                         /* desde la última hacia atrás, lo que cabe en el loop */
        if (a->heard[i].trk != t || !a->heard[i].live != !live) continue;
        int was = first, wb = base;
        first = i;
        if (live) base = (int)((a->heard[i].rt + (uint32_t)tps / 2) / (uint32_t)tps % 16);   /* lo que lleva su compás */
        if (((int)(AT(last) - AT(i)) + tps / 2) / tps + (empty ? base : 0) >= M) { first = was; base = wb; break; }
    }
    uint32_t t0 = AT(first), q0 = live ? (a->heard[first].rt + (uint32_t)tps / 2) / (uint32_t)tps : 0;
    int32_t off0 = live ? (int32_t)a->heard[first].rt - (int32_t)(q0 * (uint32_t)tps) : 0;   /* lo que se corrió la primera */
    int span = ((int)(AT(last) - t0) + off0 + tps / 2) / tps + (int)(q0 % 16) + 1;
    int nl = empty ? bm_clampi((span + 15) / 16, 1, M / 16) * 16 : L;
    mach_undo_save(a);
    a->scratch = a->lp_undo;
    bm_tr *g = t < BM_TR_TRACKS ? &a->scratch.tr : NULL;      /* la rejilla: la nota es el sonido */
    if (g && empty) for (int l = 0; l < BM_LANES; l++) g->lane[l].len = (uint8_t)nl;
    if (!g && empty) clear_from(&a->scratch.nt, 0);
    for (int i = first; i <= last; i++) {
        if (a->heard[i].trk != t || !a->heard[i].live != !live) continue;
        int tk = (int)(AT(i) - t0) + off0, r = (tk + tps / 2) / tps, s = (int)((q0 + (uint32_t)r) % (uint32_t)nl), gate;
        if (g) {
            int l = a->heard[i].note % BM_LANES;
            s %= g->lane[l].len ? g->lane[l].len : 16;
            g->st[l][s] |= (uint8_t)(ST_ON | (a->heard[i].vel >= 127 ? ST_ACC : 0));
            n++;
            continue;
        }
        bm_event ev;
        bm_event_clear(&ev);
        ev.note = a->heard[i].note;
        ev.vel = a->heard[i].vel >= 127 ? BM_VEL_ACC : BM_VEL_NORMAL;
        ev.len = (uint8_t)bm_clampi(app_held_len(a->heard[i].key ? ms_ticks(a, a->now - a->heard[i].ms) : a->heard[i].dur, tps, s, &gate), 1, nl);
        ev.gate = (uint8_t)gate; ev.micro = (int8_t)app_rec_micro(a, t, tk - r * tps);
        n += add_note(&a->scratch.nt, s, &ev);
    }
#undef AT
    if (g) { app_push_ptr(a, CMD_TRACK_BULK, (uint8_t)t, g); app_edited(a); } else put_loop(a, t, nl);
    a->heard_n = 0;
    char b[24];
    snprintf(b, sizeof b, TF("%d NOTES KEPT"), n);
    app_toast(a, b);
}
