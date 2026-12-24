/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — la máquina de un canal de notas por dentro (V_MACH), 2026-10-22.
 *
 * Se entra desde HOME con el cursor en el canal y un botón de menú: cada máquina dice qué botones
 * tiene (mach_page_of) y a qué página llevan. Adentro la máquina toma el FM-1 entero; HOME sale.
 * Todas tienen su piano roll (SEQ) con REC tipo SLOOP y sus menús, como el aparato de verdad: la BX-7
 * (core/bm_bx7.c), el BB-303 (core/bm_b303.c) y las de panel, B-MINI, BUNO-6 y BITTAL (core/bm_panel.c). */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "bm_mach.h"
#include "bm_util.h"
#include "bm_params.h"
#include "bm_fm.h"
#include "bm_lang.h"

static const char *const ARPM[ARP_MODES] = {"OFF", "UP", "DOWN", "INCL", "EXCL", "RANDOM", "ORDER", "REPEAT"};
static const char *const ARPR[3] = {"1/8", "1/16", "1/32"};

static const char *const QUANTS[4] = {"25%", "50%", "75%", "100%"}, *const COUNTS[2] = {"OFF", "1 BAR"};
static const bxp SEQ[4] = {                                   /* el paso del cursor */
    {"NOTE", K_SNOTE, 0, 0, 127, F_NN, NULL}, {"ACCENT", K_SACC, 0, 0, 1, F_ONOFF, NULL},
    {"LENGTH", K_SLEN, 0, 0, 64, F_STEPS, NULL}, {"GLIDE", K_SGLD, 0, 0, 1, F_ONOFF, NULL}};
static const bxp SEQC[4] = {                                  /* lo mismo con las teclas de acordes */
    {"CHORD", K_SCHD, 0, 0, 255, F_CHORD, NULL}, {"ACCENT", K_SACC, 0, 0, 1, F_ONOFF, NULL},
    {"LENGTH", K_SLEN, 0, 0, 64, F_STEPS, NULL}, {"GLIDE", K_SGLD, 0, 0, 1, F_ONOFF, NULL}};
static const bxp BOX[4] = {
    {"CHANCE", K_SPROB, 0, 0, 100, F_CHN, NULL}, {"REPEAT", K_SREP, 0, 0, 4, F_REP, NULL},
    {"NUDGE", K_SMIC, 0, 1, 23, F_NUD, NULL}, {"LENGTH", K_SLEN, 0, 0, 64, F_STEPS, NULL}};
static const char *const INVS[3] = {"ROOT", "1ST", "2ND"};
static const bxp CHORDS[4] = {
    {"BANK", K_CHSET, 0, 0, BM_CHORD_SETS - 1, F_LIST, bm_chord_set_names}, {"INVERT", K_CHINV, 0, 0, 2, F_LIST, INVS},
    {"ROOT", K_META, offsetof(bm_meta, root), 0, 11, F_LIST, bm_note_names},
    {"SCALE", K_META, offsetof(bm_meta, scale), 0, BM_SCALES - 1, F_LIST, bm_scale_names}};
static const bxp LOOP[4] = {
    {"LENGTH", K_LEN, 0, 1, BM_STEPS, F_STEPS, NULL}, {"SPEED", K_TRK, TRK(speed), 0, SPD_COUNT - 1, F_LIST, bm_speed_names},
    {"QUANT", K_QUANT, 0, 0, 3, F_LIST, QUANTS}, {"COUNT IN", K_COUNT, 0, 0, 1, F_LIST, COUNTS}};
static const bxp KEYS[4] = {                                  /* SCL: qué tocan las teclas (escala y raíz, del proyecto) */
    {"SCALE", K_META, offsetof(bm_meta, scale), 0, BM_SCALES - 1, F_LIST, bm_scale_names},
    {"ROOT", K_META, offsetof(bm_meta, root), 0, 11, F_LIST, bm_note_names},
    {"TRANSP", K_TRK, TRK(transpose), 0, 48, F_TRSP, NULL}, {"LATCH", K_LATCH, 0, 0, 1, F_ONOFF, NULL}};
static const bxp ARP[4] = {
    {"MODE", K_TRK, TRK(arp_mode), 0, ARP_MODES - 1, F_LIST, ARPM}, {"OCTAVE", K_TRK, TRK(arp_oct), 1, 4, F_INT, NULL},
    {"RATE", K_TRK, TRK(arp_rate), 0, 2, F_LIST, ARPR}, {"GATE", K_TRK, TRK(arp_gate), 20, 100, F_RAWPCT, NULL}};   /* FM-1: 20-100 % */
static const bxp GLO[4] = {                                   /* MACHINE: solo las que se pueden */
    {"MACHINE", K_MACH, 0, 0, ENG_COUNT - 1, F_LIST, bm_engine_names}, {"MIDI CH", K_TRK, TRK(midi_ch), 0, 15, F_CH, NULL},
    {"MIDI OUT", K_TRK, TRK(midi_out), 0, 1, F_ONOFF, NULL}, {"RESET", K_RST, 0, 0, 1, F_INT, NULL}};
static const bxp CHANNEL[4] = {                               /* las mismas cuatro de HOME */
    {"VOLUME", K_TRK, TRK(level), 0, 127, F_PCT, NULL}, {"FILTER", K_DJF, 0, 0, 126, F_DJF, NULL},
    {"DELAY", K_TRK, TRK(send), 0, 127, F_PCT, NULL}, {"REVERB", K_TRK, TRK(rsend), 0, 127, F_PCT, NULL}};

const bxp *mach_common(const bm_app *a, int row)
{
    switch (a->bx.page) {
    case BXP_SEQ: return a->bx.sub[BXP_SEQ] == 2 ? LOOP : a->bx.sub[BXP_SEQ] ? BOX : mach_chords(a) ? SEQC : SEQ;
    case BXP_SCL: return mach_chords(a) ? CHORDS : KEYS;
    case BXP_ARP: return ARP;
    case BXP_GLO: return GLO;
    case BXP_FX: return row == 1 ? CHANNEL : NULL;
    default: return NULL;
    }
}

const bxp *mach_setup_row(void) { return GLO; }

static int op_byte(const bm_app *a, int field) { return (5 - a->bx.edit % 6) * BM_FM_OP + field; }   /* OPn está en el dato 6-n */
static int eng_of(const bm_app *a) { return a->pat.trk[a->track].engine; }
static int latch_prm(const bm_app *a) { return eng_of(a) == ENG_FM ? BX_LATCH : bm_panel_eng(eng_of(a)) ? PX_LATCH : AC_LATCH; }

static int fx_on(const bm_app *a, int slot)
{
    const uint8_t *p = a->pat.prm[a->track];
    return eng_of(a) == ENG_ACID ? bm_acid_fx_on(p, slot) : bm_px_eng(eng_of(a)) ? bm_px_fx_on(p, eng_of(a), slot) : (p[BX_FXON] >> slot) & 1;
}

static void fx_set(bm_app *a, int t, int slot, int on)
{
    const uint8_t *p = a->pat.prm[t];
    int e = a->pat.trk[t].engine;
    if (e == ENG_ACID) app_push(a, CMD_SET_PRM, (uint8_t)t, AC_FX, bm_acid_fx_set(p[AC_FX], slot, on));
    else if (bm_px_eng(e)) {                                  /* bit 0 DISTORTION prendida, bit 1 REVERB apagada */
        uint8_t bit = slot == PXF_DIST ? 1u : 2u;
        app_push(a, CMD_SET_PRM, (uint8_t)t, PX_FX, (uint8_t)((slot == PXF_DIST) == !!on ? p[PX_FX] | bit : p[PX_FX] & ~bit));
    } else app_push(a, CMD_SET_PRM, (uint8_t)t, BX_FXON, (uint8_t)(on ? p[BX_FXON] | (1u << slot) : p[BX_FXON] & ~(1u << slot)));
}

int mach_send(const bm_app *a, int t, int rev)
{
    return !bm_send_on(&a->pat, t, rev) ? 0 : rev ? a->pat.trk[t].rsend : a->pat.trk[t].send;
}

void mach_set_send(bm_app *a, int t, int rev, int v)
{
    int e = a->pat.trk[t].engine;
    if (v && !bm_send_on(&a->pat, t, rev))
        fx_set(a, t, e == ENG_ACID ? (rev ? ACF_REVERB : ACF_DELAY) : e == ENG_FM ? (rev ? BXF_REVERB : BXF_DELAY) : PXF_REVERB, 1);
    app_set_track(a, t, rev ? TRK(rsend) : TRK(send), v);
}

static int step_flag(const bm_app *a, bool glide)
{
    for (int e = 0; e < BM_EVENTS; e++) {
        const bm_event *ev = bm_evc(&a->pat, a->track, a->bx.step % mach_len(a), e);
        if (!bm_event_empty(ev) && (glide ? (ev->len & BM_LEN_TIE) != 0 : ev->vel >= BM_VEL_ACC)) return 1;
    }
    return 0;
}

static int step_top(const bm_app *a)                          /* la nota del paso, o la que pondrían las blancas */
{
    for (int e = 0; e < BM_EVENTS; e++) {
        const bm_event *ev = bm_evc(&a->pat, a->track, a->bx.step % mach_len(a), e);
        if (!bm_event_empty(ev)) return ev->note;
    }
    return mach_step_note(a);
}

static int step_pick(const bm_app *a, uint8_t n[4]);

int mach_get(const bm_app *a, const bxp *p)
{
    const bm_track *tr = &a->pat.trk[a->track];
    switch (p->kind) {
    case K_FMV: return a->pat.fmv[p->idx];
    case K_OP: return a->pat.fmv[op_byte(a, p->idx)];
    case K_TRK: return p->idx == TRK(send) || p->idx == TRK(rsend) ? mach_send(a, a->track, p->idx == TRK(rsend)) : ((const uint8_t *)tr)[p->idx];
    case K_META: return ((const uint8_t *)&a->pat.meta)[p->idx];
    case K_DJF: return app_djf_get(a, a->track);
    case K_DRV: return fx_on(a, PXF_DIST) ? a->pat.prm[a->track][p->idx] : 0;
    case K_COUNT: return a->set.count_in != 0;
    case K_SNOTE: return step_top(a);
    case K_SCHD: {                                            /* el acorde del paso, o el que pondrían las blancas */
        uint8_t n[4];
        int id = mach_step_chord(a, a->bx.step % mach_len(a));
        return id >= 0 ? id : bm_chord_id(n, step_pick(a, n));
    }
    case K_SPROB: case K_SREP: case K_SMIC:                   /* 0: el paso está vacío */
        for (int e = 0; e < BM_EVENTS; e++) {
            const bm_event *ev = bm_evc(&a->pat, a->track, a->bx.step % mach_len(a), e);
            if (!bm_event_empty(ev)) return p->kind == K_SPROB ? (ev->prob > 100 ? 100 : ev->prob) : p->kind == K_SREP ? bm_ev_reps(ev) : ev->micro + 12;
        }
        return 0;
    case K_CHSET: return (tr->chd >> 1 & 3) % BM_CHORD_SETS;
    case K_CHINV: return (tr->chd >> 3 & 3) % 3;
    case K_SACC: return step_flag(a, false);
    case K_SGLD: return step_flag(a, true);
    case K_MAC: return tr->macro[p->idx & 3];
    case K_PRM: return a->pat.prm[a->track][p->idx];
    case K_LEN: return bm_clampi(tr->length ? tr->length : 16, 1, BM_STEPS);
    case K_ON: return fx_on(a, p->idx);
    case K_LATCH: return a->pat.prm[a->track][latch_prm(a)] != 0;
    case K_MACH: return app_mach_shown(a);
    case K_QUANT: return 3 - (tr->qfree & 3);
    case K_SLEN: {                                            /* 0: el paso está vacío */
        int l = 0;
        for (int e = 0; e < BM_EVENTS; e++) {
            const bm_event *ev = bm_evc(&a->pat, a->track, a->bx.step % mach_len(a), e);
            int n = ev->len & BM_LEN_MASK;
            if (!bm_event_empty(ev) && n > l) l = n;
        }
        return l;
    }
    case K_PRMI: return p->max - a->pat.prm[a->track][p->idx];
    case K_R3: { int r = a->pat.prm[a->track][p->idx]; return r >= MN_R_LO ? 0 : r + 1; }
    default: return 0;
    }
}

void mach_fmt(const bxp *p, int v, char *b, int cap)
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    switch (p->fmt) {
    case F_P1: snprintf(b, (size_t)cap, "%d", v + 1); break;
    case F_LIST: snprintf(b, (size_t)cap, "%s", p->list && v >= 0 && v <= p->max ? p->list[v] : "?"); break;
    case F_ONOFF: snprintf(b, (size_t)cap, "%s", v ? "ON" : "OFF"); break;
    case F_BIP: snprintf(b, (size_t)cap, v > 64 ? "+%d" : "%d", v - 64); break;      /* el snprintf del SDK no tiene %+d */
    case F_PCT: snprintf(b, (size_t)cap, "%d%%", (v * 100 + 63) / 127); break;
    case F_RAWPCT: snprintf(b, (size_t)cap, "%d%%", v); break;
    case F_TRSP: snprintf(b, (size_t)cap, v > 24 ? "+%d" : "%d", v - 24); break;
    case F_DT: snprintf(b, (size_t)cap, v > 7 ? "+%d" : "%d", v - 7); break;
    case F_HZ: { unsigned hz = (unsigned)(100.0f * powf(200.0f, (float)v / 127.0f)); if (hz < 1000) snprintf(b, (size_t)cap, "%u HZ", hz); else snprintf(b, (size_t)cap, "%u.%uK", hz / 1000, hz % 1000 / 100); break; }
    case F_NOTE: { int n = v + 21; snprintf(b, (size_t)cap, n / 12 - 2 < 0 ? "%s-%d" : "%s%d", NN[n % 12], n / 12 - 2 < 0 ? 2 - n / 12 : n / 12 - 2); break; }   /* DX7: 0 = A-1, 39 = C3 */
    case F_BARS: snprintf(b, (size_t)cap, v > 1 ? "%d BARS" : "%d BAR", v); break;
    case F_STEPS: snprintf(b, (size_t)cap, v == 1 ? "%d STEP" : v ? "%d STEPS" : "-", v); break;
    case F_CH: snprintf(b, (size_t)cap, "%d", v + 1); break;
    case F_NN: bm_note_str(v, b, cap); break;
    case F_DJF: app_djf_fmt(v, b, cap); break;
    case F_CHORD: snprintf(b, (size_t)cap, "%s%s", bm_note_names[v % 12], bm_chord_q[v / 12]); break;
    case F_REP: snprintf(b, (size_t)cap, v ? "X%d" : "-", v); break;
    case F_CHN: snprintf(b, (size_t)cap, v ? "%d%%" : "-", v); break;
    case F_NUD: snprintf(b, (size_t)cap, !v ? "-" : v == 12 ? "ON GRID" : v > 12 ? "+%d" : "%d", v - 12); break;
    case F_MIX:                                               /* B-MINI: a la izquierda el OSC 3, a la derecha el LFO */
        if (v <= 0) snprintf(b, (size_t)cap, "%s", "OSC 3");
        else if (v >= 127) snprintf(b, (size_t)cap, "%s", "LFO");
        else { int l = (v * 100 + 63) / 127; snprintf(b, (size_t)cap, "%d/%d", 100 - l, l); }
        break;
    case F_OHZ: case F_DMS: case F_GLIDE: case F_PHZ: case F_TIME: case F_RATE: case F_SEMI: case F_CENT: {   /* como en el editor */
        static const uint8_t PF[] = {PF_OHZ, PF_DMS, PF_GLIDE, PF_HZ, PF_TIME, PF_RATE, 0, PF_SEMI, PF_CENT};
        bm_pdef d = {p->name, 0, 0, p->max, PF[p->fmt - F_OHZ], NULL};
        bm_prm_fmt(&d, v, b, cap);
        break;
    }
    default: snprintf(b, (size_t)cap, "%d", v); break;
    }
}

int mach_pct(const bxp *p, int v) { return p->max > p->lo ? (v - p->lo) * 255 / (p->max - p->lo) : 0; }

/* SEQ, NOTE: con notas en el paso, las corre de a semitono; vacío, elige la nota que ponen las blancas */
static int step_note_turn(bm_app *a, int d)
{
    bm_bx7ui *u = &a->bx;
    int t = a->track, s = u->step % mach_len(a), root, top = -1, sl = bm_scale_len(app_scale(a, t, &root));
    for (int e = 0; e < BM_EVENTS; e++) {
        bm_event ev = *bm_evc(&a->pat, t, s, e);
        if (bm_event_empty(&ev)) continue;
        if (top < 0 && a->enc_new) mach_undo_save(a);
        ev.note = (uint8_t)bm_clampi(ev.note + d, 0, 127);
        if (top < 0) top = ev.note;
        app_push_ev(a, t, s, e, &ev);
    }
    if (top >= 0) { u->hused = 1; app_edited(a); return top; }
    int g = bm_clampi(u->deg % sl + sl * (a->oct + u->deg / sl) + d, -3 * sl, 4 * sl - 1);
    a->oct = (int8_t)(g < 0 ? -((sl - 1 - g) / sl) : g / sl);
    u->deg = (uint8_t)(g - a->oct * sl);
    return mach_step_note(a);
}

/* un ajuste a todas las notas del paso */
static void step_apply(bm_app *a, int s, int kind, int v)
{
    for (int e = 0; e < BM_EVENTS; e++) {
        bm_event ev = *bm_evc(&a->pat, a->track, s, e);
        if (bm_event_empty(&ev)) continue;
        switch (kind) {
        case K_SPROB: ev.prob = (uint8_t)v; break;
        case K_SREP: ev.gate = (uint8_t)(v > 1 ? (int)BM_GATE_REP + v : 0); break;
        case K_SMIC: ev.micro = (int8_t)(v - 12); break;
        default: ev.len = (uint8_t)((ev.len & BM_LEN_TIE) | v); if (bm_ev_reps(&ev) < 2) ev.gate = 0; break;
        }
        app_push_ev(a, a->track, s, e, &ev);
    }
    app_edited(a);
}

/* el paso s pasa a tener esas notas, con los ajustes que ya tenía */
static void step_put(bm_app *a, int s, const uint8_t *n, int cnt)
{
    bm_event ev, z;
    bm_event_clear(&z);
    ev = z;
    for (int e = BM_EVENTS - 1; e >= 0; e--) if (!bm_event_empty(bm_evc(&a->pat, a->track, s, e))) ev = *bm_evc(&a->pat, a->track, s, e);
    for (int e = 0; e < BM_EVENTS; e++) {
        if (e < cnt) ev.note = n[e];
        app_push_ev(a, a->track, s, e, e < cnt ? &ev : &z);
    }
    app_edited(a);
}

/* STEPS, CHORD: el acorde elegido; si el paso tiene notas, las cambia por ese */
static int step_chord_turn(bm_app *a, int d)
{
    bm_bx7ui *u = &a->bx;
    int s = u->step % mach_len(a), v = bm_clampi(u->cp + d, 0, 15);
    uint8_t n[4];
    if (v == u->cp) return -1;
    u->cp = (uint8_t)v; u->cb = (uint8_t)(v & 8);
    int cnt = step_pick(a, n);
    if (mach_step_has(a, s)) {
        if (a->enc_new) mach_undo_save(a);
        step_put(a, s, n, cnt);
        u->hused = 1;
    }
    return bm_chord_id(n, cnt);
}

int mach_turn(bm_app *a, const bxp *p, int d)
{
    int t = a->track;
    if (p->kind == K_NONE) return -1;
    if (p->kind == K_MACH) { app_mach_pick(a, d); return -1; }   /* la cuenta y el aviso: bm_input.c */
    if (p->kind == K_DJF) return app_djf_turn(a, t, d);
    if (p->kind == K_SACC || p->kind == K_SGLD) {
        if (mach_get(a, p) == (d > 0)) return -1;
        mach_scl_toggle(a, a->bx.step % mach_len(a), p->kind == K_SGLD);
        a->bx.hused = 1;
        return d > 0;
    }
    if (p->kind == K_SNOTE) return step_note_turn(a, app_lst(a, d));
    if (p->kind == K_SCHD) return step_chord_turn(a, app_lst(a, d));
    if (p->kind == K_RST) {                                   /* el sonido vuelve al del preset */
        app_push(a, CMD_PRESET, (uint8_t)t, a->pat.trk[t].source, 0);
        app_edited(a);
        app_toast(a, eng_of(a) == ENG_FM ? "VOICE RESET" : "SOUND RESET");
        return -1;
    }
    if (p->kind == K_SLEN || p->kind == K_SPROB || p->kind == K_SREP || p->kind == K_SMIC) {   /* todas las notas del paso, igual */
        int u5 = p->kind == K_SPROB ? 5 : 1, l = mach_get(a, p);
        int v = bm_clampi(l + u5 * app_lst(a, d), u5, p->kind == K_SLEN ? mach_len(a) : p->max);
        if (!l) { app_toast(a, "EMPTY STEP"); return -1; }
        if (v == l) return -1;
        if (a->enc_new) mach_undo_save(a);
        step_apply(a, a->bx.step % mach_len(a), p->kind, v);
        a->bx.hused = 1;
        return v;
    }
    int cur_v = mach_get(a, p), step = p->max - p->lo <= 16 ? app_lst(a, d) : d;
    if (p->kind == K_ON || p->kind == K_LATCH || p->kind == K_COUNT) step = d > 0 ? 1 : -1;
    int v = bm_clampi(cur_v + step, p->lo, p->max);
    if (v == cur_v) return -1;
    switch (p->kind) {
    case K_FMV: app_push(a, CMD_FMV, p->idx, (uint8_t)v, 0); app_edited(a); break;
    case K_OP: app_push(a, CMD_FMV, (uint8_t)op_byte(a, p->idx), (uint8_t)v, 0); app_edited(a); break;
    case K_META: app_set_meta(a, p->idx, v); break;
    case K_COUNT: a->set.count_in = (uint8_t)v; a->set_dirty = 1; a->t_edit = a->now; break;
    case K_DRV:
        app_push(a, CMD_SET_PRM, (uint8_t)t, p->idx, (uint8_t)v);
        if (!v != !fx_on(a, PXF_DIST)) fx_set(a, t, PXF_DIST, v);
        app_edited(a);
        break;
    case K_TRK:
        if (p->idx == TRK(send) || p->idx == TRK(rsend)) { mach_set_send(a, t, p->idx == TRK(rsend), v); break; }
        app_set_track(a, t, p->idx, v);
        if (p->idx == TRK(arp_mode) && !v) app_push(a, CMD_ARP, (uint8_t)t, 0, 0);   /* sin arpegiador: suelta lo que tenía */
        break;
    case K_MAC:
        a->learn_slot = (uint8_t)(p->idx & 3);
        if (a->set.midi_learn) app_midi_sync(a);
        app_set_track(a, t, (uint8_t)(offsetof(bm_track, macro) + (p->idx & 3)), v);
        if (a->rec && a->ctx.st.playing) {
            int ms = bm_app_track_step(a, t, -1);
            if (ms >= 0) app_push_i(a, CMD_SET_MOTION, (uint8_t)t, (uint8_t)ms, (uint8_t)(p->idx & 3), v);
        }
        break;
    case K_PRM: app_push(a, CMD_SET_PRM, (uint8_t)t, p->idx, (uint8_t)v); app_edited(a); break;
    case K_LATCH: app_push(a, CMD_SET_PRM, (uint8_t)t, (uint8_t)latch_prm(a), (uint8_t)v); app_edited(a); break;
    case K_LEN: app_set_track(a, t, TRK(length), v); break;
    case K_CHSET: app_set_track(a, t, TRK(chd), (a->pat.trk[t].chd & ~0x06) | v << 1); break;
    case K_CHINV: app_set_track(a, t, TRK(chd), (a->pat.trk[t].chd & ~0x18) | v << 3); break;
    case K_QUANT: app_set_track(a, t, TRK(qfree), 3 - v); break;
    case K_PRMI: app_push(a, CMD_SET_PRM, (uint8_t)t, p->idx, (uint8_t)(p->max - v)); app_edited(a); break;
    case K_R3: app_push(a, CMD_SET_PRM, (uint8_t)t, p->idx, (uint8_t)(v ? v - 1 : MN_R_LO)); app_edited(a); break;
    case K_ON: fx_set(a, t, p->idx, v); app_edited(a); break;
    default: break;
    }
    return v;
}

void mach_dial(bm_app *a, int k, const bxp *p, int d)
{
    static const char *const PRE[BXP_N] = {NULL, NULL, "FX", "ENV", "LFO", NULL, NULL, "ARP", "KEYS"};
    int v = mach_turn(a, p, d), t = a->track;
    if (v < 0) return;
    const bm_bx7ui *u = &a->bx;
    char b[12], ti[22];
    mach_fmt(p, v, b, sizeof b);
    const char *pre = PRE[u->page % BXP_N];
    if (k >= 0 && u->page == BXP_EDIT && u->edit <= BXE_OP6) snprintf(ti, sizeof ti, "OP%d %s", u->edit + 1, T(p->name));
    else {
        if (k < 0 || !pre) pre = bm_engine_names[eng_of(a) % ENG_COUNT];
        else if (eng_of(a) == ENG_FM && u->page == BXP_FX && !u->sub[BXP_FX]) pre = T(bx7_fx_names[a->pat.prm[t][BX_ORD0 + u->fxpos % BXF_N] % BXF_N]);
        snprintf(ti, sizeof ti, "%s %s", pre, T(p->name));
    }
    bool bip = p->fmt == F_BIP || p->fmt == F_SEMI || p->fmt == F_CENT || p->fmt == F_TRSP || p->fmt == F_DJF;
    app_overlay(a, k, ti, b, "", mach_pct(p, v), bip ? 128 : -1, k >= 0 ? bm_knob_color(k) : C_ORANGE);
}

void mach_legend(const bm_app *a, const bxp *P, bm_legend L[4])
{
    char b[12];
    for (int k = 0; k < 4; k++) {
        if (P[k].kind == K_NONE) continue;
        int v = mach_get(a, &P[k]);
        if (P[k].kind == K_RST) snprintf(b, sizeof b, "%s", "TURN");
        else mach_fmt(&P[k], v, b, sizeof b);
        app_layer_legend(a, L, k, P[k].name, b, mach_pct(&P[k], v));
    }
}

bool mach_oct(bm_app *a, int id, bm_gkind k)
{
    char b[30];
    if (id != BTN_OCT_DN && id != BTN_OCT_UP) return false;
    int other = id == BTN_OCT_UP ? BTN_OCT_DN : BTN_OCT_UP;
    if (k == G_PRESS) {
        a->oct_used = 0;
        if (bm_gesture_is_down(&a->ges, other)) {             /* los dos: todo a cero, como el FM-1 */
            a->oct = 0;
            a->oct_used = 1;
            app_set_track(a, a->track, TRK(transpose), 24);
            app_toast(a, "OCTAVE 0  TRANSPOSE 0");
        }
        return true;
    }
    if (k != G_UP || a->oct_used) return true;                /* al soltar; sostenido con ALGORITHM era transposición */
    a->oct_used = 1;
    if (mach_steps(a) && mach_chords(a)) {                    /* SEQ con acordes: los otros ocho en las negras */
        a->bx.cb = id == BTN_OCT_UP ? 8 : 0;
        app_toast(a, a->bx.cb ? "CHORDS 9-16" : "CHORDS 1-8");
        return true;
    }
    a->oct = (int8_t)bm_clampi(a->oct + (id == BTN_OCT_UP ? 1 : -1), -3, 3);
    snprintf(b, sizeof b, a->oct > 0 ? TF("OCTAVE +%d") : TF("OCTAVE %d"), a->oct);
    app_toast(a, b);
    return true;
}

void mach_rec(bm_app *a, bm_gkind k)
{
    int t = a->track;
    char b[30];
    if (k == G_LONG) {                                        /* 2 s: borra las notas del canal */
        if (a->rec) app_rec_set(a, 0);
        a->bx.armed = 0;
        app_push(a, CMD_TRACK_CLEAR, (uint8_t)t, 0, 0);
        app_edited(a);
        snprintf(b, sizeof b, TF("T%d CLEARED"), app_pos(t) + 1);
        app_toast(a, b);
        return;
    }
    if (k != G_TAP) return;
    if (mach_boxes(a)) { a->bx.sub[BXP_SEQ] = 0; a->bx.lay = 0; }   /* se graba viendo el piano roll */
    if (a->bx.cnt) { a->bx.cnt = 0; app_push(a, CMD_PLAY, 0, 0, 0); app_toast(a, "REC OFF"); return; }
    if (a->rec) { app_rec_set(a, 0); a->bx.armed = 0; return; }
    if (a->bx.armed) { a->bx.armed = 0; app_toast(a, "REC OFF"); return; }
    if (a->ctx.st.playing) app_rec_set(a, 1);
    else if (a->bx.page == BXP_SEQ) {                         /* parado en el SEQ: paso a paso, desde el paso del cursor */
        a->bx.chord = 0; a->bx.sub[BXP_SEQ] = 0;
        if (a->bx.step >= mach_len(a)) a->bx.step = 0;
        mach_undo_save(a);
        app_step_rec(a);
    } else { a->bx.armed = 1; app_toast(a, "REC ARMED: PLAY A NOTE"); }
}

int mach_len(const bm_app *a)
{
    if (a->track < BM_TR_TRACKS) return bm_app_grid_len(a, a->track);
    int L = a->pat.trk[a->track].length;
    return L > 0 && L <= BM_STEPS ? L : 16;
}

/* la página de 16 pasos que muestra el piano roll: la del cabezal (sonando) o la del cursor */
int mach_view_page(const bm_app *a)
{
    int L = mach_len(a), s = a->ctx.st.playing && !mach_steps(a) ? bm_app_track_step(a, a->track, -1) : a->bx.step;
    if (s < 0) s = 0;
    return (s % L) / 16;
}

bool mach_step_mode(const bm_app *a) { return a->rec && !a->ctx.st.playing && a->view == V_MACH && a->bx.page == BXP_SEQ; }

/* Paso a paso: la primera tecla reescribe el paso del cursor (lo de antes se borra), las que se suman
 * mientras está apretada hacen un acorde; al soltarlas todas, el cursor pasa al siguiente. Cada nota,
 * un paso de largo (los largos se graban sonando). */
static void step_write(bm_app *a, uint8_t note, int vel)
{
    bm_bx7ui *u = &a->bx;
    int t = a->track, s = u->step % mach_len(a);
    bm_event ev;
    if (!u->chord) {
        bm_event_clear(&ev);
        for (int e = 0; e < BM_EVENTS; e++) app_push_ev(a, t, s, e, &ev);
        u->chord = 1; u->nslot = 0;
    }
    if (u->nslot >= BM_EVENTS) return;
    bm_event_clear(&ev);
    ev.note = note; ev.len = 1;
    ev.vel = (uint8_t)bm_clampi(vel, 1, BM_VEL_ACC - 1);      /* el ACCENT del BB-303 se pone con SCL */
    app_push_ev(a, t, s, u->nslot++, &ev);
    a->rec_steps |= 1ull << s;
    app_edited(a);
}

void mach_key_up(bm_app *a, int k)
{
    bm_bx7ui *u = &a->bx;
    if (eng_of(a) == ENG_BREAK) slicer_key_up(a, k);
    if (u->hk == k + 1) {                                     /* la blanca de un paso con notas: sin usarlo, lo borra */
        u->hk = 0;
        if (!u->hused && mach_steps(a)) {
            bm_event ev;
            bm_event_clear(&ev);
            mach_undo_save(a);
            for (int e = 0; e < BM_EVENTS; e++) app_push_ev(a, a->track, u->hstep, e, &ev);
            app_edited(a);
        }
    }
    if (!u->chord) return;
    for (int k2 = 0; k2 < BM_KEYS; k2++) if (k2 != k && a->keys_down[k2]) return;   /* el acorde sigue apretado */
    u->chord = 0;
    u->step = (uint8_t)((u->step + 1) % mach_len(a));
}

/* ------------------------------------------------------------ SEQ: los pasos y el loop, iguales en todas
 * Las negras dicen qué (la nota de la escala), las blancas cuándo (el paso). Con REC, el teclado vuelve a
 * ser cromático y graba. SEQ otra vez: LOOP. */
bool mach_is_loop(const bm_app *a)
{
    return a->view == V_MACH && a->bx.page == BXP_SEQ && a->bx.sub[BXP_SEQ] == 2 && eng_of(a) != ENG_BREAK;
}

bool mach_steps(const bm_app *a)
{
    return a->view == V_MACH && a->bx.page == BXP_SEQ && a->bx.sub[BXP_SEQ] != 2 && !a->rec && !a->bx.armed && eng_of(a) != ENG_BREAK;
}

bool mach_boxes(const bm_app *a) { return mach_steps(a) && a->bx.sub[BXP_SEQ] == 1; }

/* ------------------------------------------------------------ las teclas de acordes (SCL > CHORDS)
 * Cada blanca es un acorde de la escala; las negras 1-5 sostenidas cambian el tipo, la 6 y la 7 lo invierten
 * y las tres últimas eligen el juego. En SEQ, las negras eligen el acorde y las blancas lo ponen. */
bool mach_chords(const bm_app *a) { return a->track >= BM_TR_TRACKS && eng_of(a) >= ENG_FM && (a->pat.trk[a->track].chd & 1); }

static bool chord_pads(const bm_app *a)                       /* ¿las negras son las de los acordes? */
{
    return a->view == V_MACH && mach_chords(a) && a->bx.page != BXP_EDIT && !mach_is_motion(a) && !mach_steps(a) &&
           !(mach_is_loop(a) && !a->rec && !a->bx.armed);
}

static int held_black(const bm_app *a, int from, int to)
{
    for (int b = from; b <= to; b++) if (a->keys_down[bm_black_key(b)]) return b;
    return -1;
}

int mach_chord(const bm_app *a, int pad, uint8_t n[4])
{
    const bm_track *tr = &a->pat.trk[a->track];
    int root, sc = app_scale(a, a->track, &root), inv = (tr->chd >> 3 & 3) % 3;
    bm_pad_chord c = bm_chord_pad(tr->chd >> 1 & 3, pad);
    if (bm_scale_len(sc) < 7) sc = sc == BM_SCALES - 1 ? 1 : 0;   /* PENTA: la de siete notas que la contiene */
    if (chord_pads(a)) {
        int x = held_black(a, 0, 4), i = held_black(a, 5, 6);
        if (x >= 0) c.ext = (uint8_t)x;
        if (i >= 0) inv = i - 4;
    }
    int cnt = bm_chord_notes(root, sc, c.degree, c.ext, 3 + a->oct, n);
    for (; inv > 0; inv--) {                                  /* la más grave sube una octava */
        int lo = 0;
        for (int i = 1; i < cnt; i++) if (n[i] < n[lo]) lo = i;
        if (n[lo] < 116) n[lo] = (uint8_t)(n[lo] + 12);
    }
    return cnt;
}

int mach_step_chord(const bm_app *a, int s)
{
    uint8_t n[4];
    int cnt = 0;
    for (int e = 0; e < BM_EVENTS; e++) {
        const bm_event *ev = bm_evc(&a->pat, a->track, s, e);
        if (!bm_event_empty(ev)) n[cnt++] = ev->note;
    }
    return cnt ? bm_chord_id(n, cnt) : -1;
}

static int degree(const bm_app *a, int d)
{
    int root, sc = app_scale(a, a->track, &root);
    return bm_clampi(bm_scale_note(root, sc, d, 2) + 12 * a->oct, 0, 127);
}
int mach_step_note(const bm_app *a) { return degree(a, a->bx.deg); }

static int step_pick(const bm_app *a, uint8_t n[4])           /* lo que ponen las blancas: el acorde o la nota */
{
    if (mach_chords(a)) return mach_chord(a, a->bx.cp, n);
    n[0] = (uint8_t)mach_step_note(a);
    return 1;
}

/* Un UNDO que se vuelve REDO: guarda el canal de ahora; UNDO lo cambia por el guardado. */
static bool undo_ok(const bm_app *a) { return a->lp_undo_ok && a->lp_undo_t == a->track && a->lp_undo_sw == a->swaps; }

void mach_undo_save(bm_app *a)
{
    int t = a->track;
    if (t < BM_TR_TRACKS) a->lp_undo.tr = a->pat.tr[t];
    else a->lp_undo.nt = a->pat.nt[t - BM_TR_TRACKS];
    a->lp_undo_len = (uint8_t)mach_len(a); a->lp_undo_t = (uint8_t)t; a->lp_undo_sw = a->swaps; a->lp_undo_ok = 1;
}

static void undo_swap(bm_app *a)
{
    int t = a->track, len = a->lp_undo_len, was = a->lp_undo_ok;
    a->scratch = a->lp_undo;
    mach_undo_save(a);
    a->lp_undo_ok = was == 1 ? 2 : 1;
    if (t < BM_TR_TRACKS) {                                   /* la rejilla: los pasos y sus largos; los sonidos y silencios, como están */
        bm_tr *s = &a->scratch.tr;
        const bm_tr *now = &a->pat.tr[t];
        for (int l = 0; l < BM_LANES; l++) { uint8_t n = s->lane[l].len; s->lane[l] = now->lane[l]; s->lane[l].len = n; }
        s->mute = now->mute;
        memcpy(s->ab, now->ab, sizeof s->ab);
        memcpy(s->morph, now->morph, sizeof s->morph);
    }
    app_push_ptr(a, CMD_TRACK_BULK, (uint8_t)t, &a->scratch);
    if (t >= BM_TR_TRACKS) app_set_track(a, t, TRK(length), len);
    app_edited(a);
    app_toast(a, was == 1 ? "UNDONE" : "REDONE");
}

bool mach_step_has(const bm_app *a, int s)
{
    int t = a->track;
    if (t < BM_TR_TRACKS) {
        for (int l = 0; l < BM_LANES; l++) if (s < bm_trk_len(&a->pat, t, l) && a->pat.tr[t].st[l][s] & ST_ON) return true;
        return false;
    }
    for (int e = 0; e < BM_EVENTS; e++) if (!bm_event_empty(bm_evc(&a->pat, t, s, e))) return true;
    return false;
}

static bool has_notes(const bm_app *a)
{
    for (int s = 0; s < mach_len(a); s++) if (mach_step_has(a, s)) return true;
    return false;
}

/* el largo del loop: en la rejilla, el de todos los sonidos */
static void loop_len_set(bm_app *a, int len)
{
    int t = a->track;
    if (t >= BM_TR_TRACKS) { app_set_track(a, t, TRK(length), len); return; }
    for (int l = 0; l < BM_LANES; l++) app_push_i(a, CMD_SET_LANE, (uint8_t)t, (uint8_t)l, LN_LEN, len);
    if (a->step_page * 16 >= len) a->step_page = (uint8_t)((len - 1) / 16);
    app_edited(a);
}

/* X2 y /2 de la rejilla: cada sonido el doble o la mitad de lo suyo (con sus largos distintos) */
static void grid_scale(bm_app *a, bool dbl)
{
    int t = a->track;
    bm_tr *r = &a->scratch.tr;
    mach_undo_save(a);
    *r = a->lp_undo.tr;
    for (int l = 0; l < BM_LANES; l++) {
        int n = bm_trk_len(&a->pat, t, l);
        r->lane[l].len = (uint8_t)(dbl ? n * 2 : n > 1 ? n / 2 : 1);
        for (int s = 0; dbl && s < n; s++) {
            r->st[l][n + s] = r->st[l][s] & (uint8_t)~ST_LOCK;
            bm_tr_lock_clear_step(r, n + s, l);
            bm_tr_ghost_set(r, l, n + s, bm_tr_ghost(r, l, s));
        }
    }
    for (int i = 0; dbl && i < BM_LANE_LOCKS; i++) {          /* los P-Locks, mientras quepan en la lista */
        const bm_lock k = a->lp_undo.tr.lk[i];
        int n = k.lane < BM_LANES ? bm_trk_len(&a->pat, t, k.lane) : 0;
        if (k.step < n) bm_tr_lock_set(r, n + k.step, k.lane, k.param, k.val);
    }
    app_push_ptr(a, CMD_TRACK_BULK, (uint8_t)t, r);
    if (!dbl && a->step_page * 32 >= mach_len(a)) a->step_page = 0;
    app_edited(a);
}

void mach_loop_key(bm_app *a, int w, int b)
{
    int t = a->track, L = mach_len(a), nl = L;
    if (w >= 0) nl = (L - 1) / 16 * 16 + w + 1;               /* el largo exacto, dentro del último compás */
    else if (b >= 6 && b < 10) nl = (b - 5) * 16;
    else if (b == 0 || b == 1) {
        if (undo_ok(a) && a->lp_undo_ok == b + 1) undo_swap(a); else app_toast(a, b ? "NOTHING TO REDO" : "NOTHING TO UNDO");
        return;
    } else if (b == 3) {                                      /* X2: el loop, dos veces */
        if (L > BM_STEPS / 2) { app_toast(a, "LOOP IS TOO LONG"); return; }
        if (t < BM_TR_TRACKS) { grid_scale(a, true); return; }
        mach_undo_save(a);
        a->scratch.nt = a->lp_undo.nt;
        memcpy(a->scratch.nt.ev[L], a->lp_undo.nt.ev[0], sizeof a->lp_undo.nt.ev[0] * (size_t)L);
        app_push_ptr(a, CMD_TRACK_BULK, (uint8_t)t, &a->scratch.nt);
        app_set_track(a, t, TRK(length), L * 2);
        app_edited(a);
        return;
    } else if (b == 2) { mach_keep(a); return; }
    else if (b == 4) {
        if (L < 2) return;
        if (t < BM_TR_TRACKS) { grid_scale(a, false); return; }
        nl = L / 2;
    }
    else if (b == 5) {
        mach_undo_save(a);
        app_push(a, CMD_TRACK_CLEAR, (uint8_t)t, 0, 0);
        app_edited(a);
        app_toast(a, "LOOP CLEARED");
        return;
    } else return;
    if (nl == L && t >= BM_TR_TRACKS) return;
    mach_undo_save(a);
    loop_len_set(a, nl);
}

static void step_key(bm_app *a, int k, int w, int b)
{
    bm_bx7ui *u = &a->bx;
    int t = a->track, L = mach_len(a), np = (L + 15) / 16;
    if (b == 8 || b == 9) {                                   /* el compás de al lado, en el mismo paso */
        int s = u->step % L, to = (s / 16 + (b == 8 ? np - 1 : 1)) % np * 16 + s % 16;
        if (np > 1) mach_cursor(a, (to < L ? to : L - 1) - s);
        return;
    }
    if (b == 10) {
        u->lay = (uint8_t)(mach_boxes(a) ? (u->lay < 3 ? 3 : u->lay == 3 ? 4 : 0) : (u->lay + 1) % 3);
        app_toast(a, u->lay == 1 ? "WHITE KEYS: ACCENT" : u->lay == 2 ? "WHITE KEYS: GLIDE" : u->lay == 3 ? "WHITE KEYS: REPEAT" : u->lay ? "WHITE KEYS: CHANCE" : "WHITE KEYS: STEPS");
        return;
    }
    uint8_t pick[4];
    if (b >= 0) {                                             /* la nota: se oye y queda elegida; con un paso sostenido, entra o sale de él */
        if (mach_chords(a)) u->cp = (uint8_t)(u->cb + b); else u->deg = (uint8_t)b;
        int pn = step_pick(a, pick);
        app_play_notes(a, k, t, pick, pn, 100);
        if (!u->hk) return;
        if (mach_chords(a)) { u->hused = 1; mach_undo_save(a); step_put(a, u->hstep, pick, pn); return; }
        uint8_t n = pick[0];
        int free = -1, at = -1, cnt = 0;
        for (int e = 0; e < BM_EVENTS; e++) {
            const bm_event *ev = bm_evc(&a->pat, t, u->hstep, e);
            if (bm_event_empty(ev)) { if (free < 0) free = e; } else { cnt++; if (ev->note == n) at = e; }
        }
        u->hused = 1;
        bm_event ev;
        bm_event_clear(&ev);
        if (at >= 0) { if (cnt < 2) return; }                 /* la única nota no se quita así: eso es soltar el paso */
        else if (free < 0) { app_toast(a, "STEP IS FULL"); return; }
        else { ev.note = n; ev.len = 1; ev.vel = 100; }
        mach_undo_save(a);
        app_push_ev(a, t, u->hstep, at >= 0 ? at : free, &ev);
        app_edited(a);
        return;
    }
    int s = mach_view_page(a) * 16 + w;
    if (w < 0 || s >= L) return;
    u->step = (uint8_t)s;
    bool has = mach_step_has(a, s);
    if (u->lay == 3 || u->lay == 4) {                         /* REPEAT: X1 a X4; CHANCE: 100, 75, 50, 25 */
        const bxp *p = &BOX[u->lay == 3];
        int v = mach_get(a, p);
        char m[24];
        if (!has) { snprintf(m, sizeof m, TF("STEP %d: NO NOTE"), s + 1); app_toast(a, m); return; }
        mach_undo_save(a);
        step_apply(a, s, p->kind, u->lay == 3 ? v % 4 + 1 : v > 75 ? 75 : v > 50 ? 50 : v > 25 ? 25 : 100);
        return;
    }
    if (u->lay) { mach_scl_toggle(a, s, u->lay == 2); return; }
    u->hk = (uint8_t)(k + 1); u->hstep = (uint8_t)s; u->hused = (uint8_t)!has;
    if (has) return;                                          /* con notas: al soltar se borra */
    int pn = step_pick(a, pick);
    mach_undo_save(a);
    step_put(a, s, pick, pn);
    if (!a->ctx.st.playing) app_play_notes(a, k, t, pick, pn, 100);
}

static void keyfn(bm_keyfn *K, int k, const char *s, uint8_t led, uint16_t c)
{
    snprintf(K[k].label, sizeof K[k].label, "%s", s);
    K[k].led = led; K[k].color = c;
}

static void step_keys(const bm_app *a, bm_keyfn *K)
{
    const bm_bx7ui *u = &a->bx;
    int t = a->track, L = mach_len(a), pg = mach_view_page(a), ps = a->ctx.st.playing ? bm_app_track_step(a, t, -1) : -1;
    const uint16_t LC[5] = {0, C_ORANGE, C_GREEN, C_ORANGE, C_CYAN};
    static const char *const LN[5] = {"ST", "AC", "GL", "RP", "CH"};
    uint16_t col = bm_track_color(t);
    char b[8];
    for (int w = 0; w < 16 && pg * 16 + w < L; w++) {
        int s = pg * 16 + w, k = bm_white_key(w);
        bool has = false, on = false;
        b[0] = 0;
        for (int e = 0; e < BM_EVENTS; e++) {
            const bm_event *ev = bm_evc(&a->pat, t, s, e);
            if (bm_event_empty(ev)) continue;
            has = true;
            on |= u->lay == 1 ? ev->vel >= BM_VEL_ACC : u->lay == 2 ? (ev->len & BM_LEN_TIE) != 0 : u->lay == 3 ? bm_ev_reps(ev) > 1 : u->lay ? ev->prob < 100 : 1;
            if (e == 0 || !b[0]) snprintf(b, sizeof b, u->lay == 3 ? "X%d" : u->lay == 4 && ev->prob >= 100 ? "--" : "%d", u->lay == 3 ? bm_ev_reps(ev) : ev->prob);
        }
        if (!has || u->lay < 3) snprintf(b, sizeof b, "%d", s + 1);
        keyfn(K, k, b, on ? LED_ON : has ? LED_MID : LED_DIM, LC[u->lay % 5] ? LC[u->lay % 5] : col);
        K[k].live = (uint8_t)(s == ps);
    }
    for (int i = 0; i < 8; i++) {
        uint8_t c[4];
        int n = mach_chords(a) ? bm_chord_id(c, mach_chord(a, u->cb + i, c)) : degree(a, i);
        keyfn(K, bm_black_key(i), bm_note_names[n % 12], i == (mach_chords(a) ? u->cp - u->cb : u->deg) ? LED_ON : LED_DIM, C_CYAN);
    }
    if (L > 16) { keyfn(K, bm_black_key(8), "<", LED_MID, C_WHITE); keyfn(K, bm_black_key(9), ">", LED_MID, C_WHITE); }
    keyfn(K, bm_black_key(10), LN[u->lay % 5], u->lay ? LED_ON : LED_DIM, u->lay ? LC[u->lay % 5] : C_WHITE);
}

int mach_loop_step(const bm_app *a) { return a->ctx.st.playing ? (int)(a->ctx.st.tn[a->track] % (uint32_t)mach_len(a)) : -1; }

void mach_loop_keys(const bm_app *a, bm_keyfn *K)
{
    static const char *const TL[6] = {"UN", "RE", "KP", "X2", "/2", "CL"};
    int L = mach_len(a), bar = (L - 1) / 16, ps = mach_loop_step(a);
    bool some = has_notes(a), ok[6] = {undo_ok(a) && a->lp_undo_ok == 1, undo_ok(a) && a->lp_undo_ok == 2, mach_heard_n(a) > 0, L <= BM_STEPS / 2, L > 1, some};
    char b[8];
    for (int w = 0; w < 16; w++) {
        int s = bar * 16 + w, k = bm_white_key(w);
        snprintf(b, sizeof b, "%d", s + 1);
        keyfn(K, k, b, s == L - 1 ? LED_ON : s < L ? LED_MID : LED_DIM, bm_track_color(a->track));
        K[k].live = (uint8_t)(s == ps);
    }
    for (int i = 0; i < 6; i++) keyfn(K, bm_black_key(i), TL[i], ok[i] ? LED_MID : LED_OFF, i == 5 ? C_RED : C_CYAN);
    for (int i = 0; i < 4; i++) { snprintf(b, sizeof b, "%dB", i + 1); keyfn(K, bm_black_key(6 + i), b, i == bar ? LED_ON : LED_DIM, C_WHITE); }
}

void mach_cursor(bm_app *a, int d)
{
    int L = mach_len(a);
    a->bx.chord = 0;
    a->bx.step = (uint8_t)(((a->bx.step % L) + d % L + L) % L);
}

static int play_n(bm_app *a, int k, const uint8_t *n, int cnt, int vel);

int mach_play(bm_app *a, int k, int vel)
{
    uint8_t n = (uint8_t)bm_clampi(BM_KEY_BASE_NOTE + k + 12 * a->oct, 0, 127);
    return play_n(a, k, &n, 1, vel);
}

static void chord_key(bm_app *a, int k, int w, int b)
{
    uint8_t n[4];
    if (w >= 0) { a->bx.cp = (uint8_t)w; a->bx.cb = (uint8_t)(w & 8); play_n(a, k, n, mach_chord(a, w, n), 105); }
    else if (b >= 8) app_set_track(a, a->track, TRK(chd), (a->pat.trk[a->track].chd & ~0x06) | (b - 8) << 1);
}

static void chord_keys(const bm_app *a, bm_keyfn *K)
{
    static const char *const N[11] = {"3", "7", "9", "S2", "S4", "I1", "I2", "", "DI", "PR", "NS"};
    int set = mach_get(a, &CHORDS[0]), inv = mach_get(a, &CHORDS[1]);
    char b[8];
    for (int w = 0; w < 16; w++) {
        int k = bm_white_key(w);
        snprintf(b, sizeof b, "%d", w + 1);
        keyfn(K, k, b, w == a->bx.cp ? LED_ON : LED_MID, bm_track_color(a->track));
        K[k].live = a->keys_down[k] != 0;
    }
    if (!chord_pads(a)) return;                               /* EDIT de la BX-7: las negras eligen el operador */
    for (int i = 0; i < 11; i++) {
        if (i == 7) continue;
        int k = bm_black_key(i);
        bool on = i >= 8 ? i - 8 == set : a->keys_down[k] || (i >= 5 && i - 4 == inv);
        keyfn(K, k, N[i], on ? LED_ON : LED_DIM, i < 5 ? C_CYAN : i < 7 ? C_GREEN : C_ORANGE);
    }
}

static int play_n(bm_app *a, int k, const uint8_t *n, int cnt, int vel)
{
    int t = a->track;
    if (mach_step_mode(a)) {                                  /* REC parado en el SEQ: escribe en el paso del cursor */
        app_play_notes(a, k, t, n, cnt, vel);
        for (int i = 0; i < cnt; i++) step_write(a, n[i], vel);
        return 1;
    }
    if (a->bx.armed && !a->ctx.st.playing) {                  /* armado: la primera nota arranca y graba */
        a->bx.armed = 0;
        app_push(a, CMD_PLAY, 1, 0, 0);
        app_rec_set(a, 1);
        app_play_notes(a, k, t, n, cnt, vel);
        if (a->pat.trk[t].arp_mode) return 0;
        app_rec_at(a, k, t, n, cnt, 0);
        return 1;
    }
    int early = a->bx.cnt && a->ctx.st.count && a->ctx.st.count <= BM_TICKS_STEP / 2 && !a->pat.trk[t].arp_mode;
    if (early) { a->bx.cnt = 0; app_rec_set(a, 1); }          /* tocada un pelo antes del 1: es el paso 1 */
    app_play_notes(a, k, t, n, cnt, vel);
    if (early) app_rec_at(a, k, t, n, cnt, 0);
    return a->key_rec_step[k] >= 0;
}

uint8_t mach_common_led(const bm_app *a, int i)
{
    if (i == BTN_HOME) return LED_DIM;
    if (i == BTN_REC) return a->rec ? LED_ON : a->bx.armed || a->bx.cnt ? LED_BREATH : LED_DIM;
    if ((i == BTN_OCT_DN || i == BTN_OCT_UP) && mach_steps(a) && mach_chords(a)) return (i == BTN_OCT_UP) == (a->bx.cb != 0) ? LED_ON : LED_DIM;
    if (i == BTN_OCT_DN) return a->oct < 0 ? LED_ON : LED_DIM;
    if (i == BTN_OCT_UP) return a->oct > 0 ? LED_ON : LED_DIM;
    return 0xFF;
}

void mach_head(bm_app *a)
{
    if (a->bx.cnt) app_push(a, CMD_PLAY, 0, 0, 0);            /* salir en plena cuenta la cancela */
    a->bx.hk = 0; a->bx.armed = 0; a->bx.cnt = 0; a->bx.chord = 0;
}

/* ------------------------------------------------------------ el reparto según la máquina del canal */
bool mach_has(int engine) { return engine == ENG_FM || engine == ENG_ACID || bm_panel_eng(engine) || engine == ENG_BREAK; }

int mach_page_of(int engine, int btn)
{
    switch (engine) {
    case ENG_FM: return bx7_page_of(btn);
    case ENG_ACID: return b303_page_of(btn);
    case ENG_BREAK: return slicer_page_of(btn);
    default: return bm_panel_eng(engine) ? panel_page_of(btn) : -1;
    }
}

void mach_enter(bm_app *a, int t, int page)
{
    app_sloop(a, 0);
    a->track = (uint8_t)t;
    a->bx.page = (uint8_t)(page >= 0 && page < BXP_N ? page : BXP_MAIN);
    a->bx.sub[BXP_SEQ] = 0; a->bx.lay = 0;
    a->mach_trk = 0xFF;                                       /* GLO muestra la que suena, no una elegida antes */
    mach_head(a);
    app_set_view(a, V_MACH);
}

int mach_group(const bm_app *a, int *first, int *cnt)
{
    int e = eng_of(a), p = a->bx.page;
    *first = 0; *cnt = 1;
    if (p == BXP_SEQ || p == BXP_SCL || p == BXP_ARP || p == BXP_GLO) return 0;
    if (e == ENG_FM) return bx7_group(a, first, cnt);
    if (bm_panel_eng(e) && p != BXP_FX) return panel_group(a, first, cnt);
    if (p != BXP_LFO) *cnt = 2;                               /* FX, y el panel del BB-303 */
    return 0;
}

int mach_sub(const bm_app *a)
{
    int e = eng_of(a), p = a->bx.page;
    return p == BXP_SEQ || p == BXP_SCL || p == BXP_ARP || p == BXP_GLO ? 0 : e == ENG_FM ? *bx7_sub((bm_app *)a)
           : bm_panel_eng(e) ? panel_sub(a) : a->bx.sub[p] % 2;
}

const bxp *mach_row(const bm_app *a, int row)
{
    const bxp *c = mach_common(a, row);
    return c ? c : eng_of(a) == ENG_FM ? bx7_row(a, row) : eng_of(a) == ENG_ACID ? b303_row(a, row) : panel_row(a, row);
}

int mach_lfo_amt(const bm_app *a)
{
    const uint8_t *p = a->pat.prm[a->track];
    switch (eng_of(a)) {
    case ENG_FM: return a->pat.fmv[139] | a->pat.fmv[140];
    case ENG_ACID: return p[AC_LFO_DEPTH];
    case ENG_BUNO: return p[BN_LFODCO] | a->pat.trk[a->track].macro[3];
    case ENG_BITTAL: return p[BT_LAMT];
    case ENG_STRING: return p[ST_LAMT];
    case ENG_MODAL: return p[MD_LAMT];
    case ENG_PIANO: return p[PN_LAMT];
    default: return p[MN_LAMT];
    }
}

bool mach_button(bm_app *a, int id, bm_gkind k)
{
    switch (id) {
    case BTN_PLAY: case BTN_SAVE: return false;
    case BTN_HOME:                                            /* sale a la consola: la grabación termina */
        if (k == G_TAP) { if (a->rec) app_rec_set(a, 0); mach_head(a); }
        return false;
    default: break;
    }
    if (eng_of(a) == ENG_BREAK) return slicer_button(a, id, k);   /* el Slicer: REC graba pads, OCT nada */
    if (id == BTN_REC) { mach_rec(a, k); return true; }
    if (id == BTN_SEQ) {                                      /* los pasos; otra vez, los cuadros; otra, LOOP; igual en todas */
        if (k != G_TAP && k != G_HOLD) return true;
        int s = a->bx.page == BXP_SEQ ? (a->bx.sub[BXP_SEQ] + 1) % 3 : 0;
        if (s == 1 && (a->rec || a->bx.armed)) s = 2;         /* grabando no hay cuadros */
        a->bx.sub[BXP_SEQ] = (uint8_t)s;
        a->bx.page = BXP_SEQ; a->bx.hk = 0; a->bx.lay = 0; a->ov.on = 0;
        return true;
    }
    if (id == BTN_SCL && eng_of(a) >= ENG_FM) {               /* KEYS o CHORDS, la que está en uso; otra vez, la otra */
        if (k != G_TAP && k != G_HOLD) return true;
        if (a->bx.page == BXP_SCL) app_set_track(a, a->track, TRK(chd), a->pat.trk[a->track].chd ^ 1);
        a->bx.page = BXP_SCL; a->ov.on = 0;
        return true;
    }
    if (mach_oct(a, id, k)) return true;
    switch (eng_of(a)) {
    case ENG_FM: return bx7_button(a, id, k);
    case ENG_ACID: return b303_button(a, id, k);
    default: return panel_button(a, id, k);
    }
}

void mach_key(bm_app *a, int k, int w, int b)
{
    if (mach_is_motion(a)) { mach_motion_key(a, k, w, b); return; }
    if (mach_steps(a)) { step_key(a, k, w, b); return; }
    if (mach_is_loop(a) && !a->rec && !a->bx.armed) { mach_loop_key(a, w, b); return; }
    if (mach_chords(a) && (w >= 0 || a->bx.page != BXP_EDIT)) { chord_key(a, k, w, b); return; }
    switch (eng_of(a)) {
    case ENG_FM: bx7_key(a, k, w, b); return;
    case ENG_ACID: b303_key(a, k, w, b); return;
    case ENG_BREAK: slicer_key(a, k, w, b); return;
    default: panel_key(a, k, w, b); return;
    }
}

void mach_encoder(bm_app *a, int id, int d)
{
    if (eng_of(a) == ENG_BREAK) { slicer_encoder(a, id, d); return; }
    if (mach_is_motion(a) && (id == ENC_SELECT || (id >= ENC_K1 && id <= ENC_K4))) { mach_motion_encoder(a, id, d); return; }
    if (a->bx.page == BXP_SEQ && id == ENC_SELECT) { mach_cursor(a, app_lst(a, d)); return; }   /* SEQ: SELECT mueve el cursor de paso */
    if (id == ENC_SELECT && !(eng_of(a) == ENG_FM && a->bx.page == BXP_FX)) {   /* la fila que mueven las perillas */
        int first, cnt;
        mach_group(a, &first, &cnt);
        if (cnt < 2) return;
        uint8_t *s = eng_of(a) == ENG_FM ? bx7_sub(a) : &a->bx.sub[a->bx.page];
        *s = (uint8_t)(first + ((mach_sub(a) - first + app_lst(a, d)) % cnt + cnt) % cnt);
        a->ov.on = 0;
        return;
    }
    if (id >= ENC_K1 && id <= ENC_K4) {
        mach_dial(a, id - ENC_K1, &mach_row(a, mach_sub(a))[id - ENC_K1], d);
        if (a->bx.page == BXP_SEQ) a->ov.on = 0;             /* abajo van los nombres de las teclas; el valor ya está arriba */
        return;
    }
    switch (eng_of(a)) {
    case ENG_FM: bx7_encoder(a, id, d); return;
    case ENG_ACID: b303_encoder(a, id, d); return;
    default: panel_encoder(a, id, d); return;
    }
}

void mach_legend_view(const bm_app *a, bm_legend L[4])
{
    if (mach_is_motion(a)) { mach_motion_legend(a, L); return; }
    if (eng_of(a) == ENG_BREAK) slicer_legend(a, L); else mach_legend(a, mach_row(a, mach_sub(a)), L);
}

void mach_bigknobs(const bm_app *a, const char **sel, const char **alg, const char **pre)
{
    switch (eng_of(a)) {
    case ENG_FM: bx7_bigknobs(a, sel, alg, pre); break;
    case ENG_ACID: b303_bigknobs(a, sel, alg, pre); break;
    case ENG_BREAK: slicer_bigknobs(a, sel, alg, pre); break;
    default: panel_bigknobs(a, sel, alg, pre); break;
    }
    if (eng_of(a) == ENG_BREAK) return;
    int first, cnt;
    mach_group(a, &first, &cnt);
    *sel = mach_is_motion(a) || (a->bx.page == BXP_SEQ && !mach_is_loop(a)) ? "STEP" : eng_of(a) == ENG_FM && a->bx.page == BXP_FX && !mach_sub(a) ? "SLOT"
           : cnt > 1 ? "ROW" : "-";
}

void mach_keys(const bm_app *a, bm_keyfn K[BM_KEYS])
{
    if (mach_is_motion(a)) { mach_motion_keys(a, K); return; }
    if (mach_steps(a) || (mach_is_loop(a) && !a->rec && !a->bx.armed)) {
        memset(K, 0, sizeof(bm_keyfn) * BM_KEYS);
        if (mach_steps(a)) step_keys(a, K); else mach_loop_keys(a, K);
        return;
    }
    if (eng_of(a) == ENG_BREAK) { slicer_keys(a, K); return; }
    memset(K, 0, sizeof(bm_keyfn) * BM_KEYS);
    if (eng_of(a) == ENG_FM) bx7_keys(a, K); else if (!mach_chords(a)) app_note_keys(a, K, a->track);
    if (!mach_chords(a)) return;
    if (chord_pads(a)) memset(K, 0, sizeof(bm_keyfn) * BM_KEYS);
    chord_keys(a, K);
}

uint8_t mach_btn_led(const bm_app *a, int i)
{
    if (eng_of(a) == ENG_BREAK) return slicer_btn_led(a, i);
    uint8_t c = mach_common_led(a, i);
    if (c != 0xFF) return c;
    switch (eng_of(a)) {
    case ENG_FM: return bx7_btn_led(a, i);
    case ENG_ACID: return b303_btn_led(a, i);
    default: return panel_btn_led(a, i);
    }
}

const char *mach_title(const bm_app *a, char *buf, int cap)
{
    if (eng_of(a) != ENG_BREAK && !mach_is_motion(a)) {
        static const char *const LAY[5] = {"STEPS", "STEPS: ACCENT", "STEPS: GLIDE", "BOXES: REPEAT", "BOXES: CHANCE"};
        const char *s = NULL;
        switch (a->bx.page) {
        case BXP_SEQ: s = mach_is_loop(a) ? "LOOP" : mach_boxes(a) && !a->bx.lay ? "STEP BOXES" : mach_steps(a) ? LAY[a->bx.lay % 5] : LAY[0]; break;
        case BXP_SCL: s = mach_chords(a) ? "CHORDS" : "KEYS"; break;
        case BXP_ARP: s = "ARPEGGIATOR"; break;
        case BXP_GLO: s = "CHANNEL SETUP"; break;
        case BXP_ENV: s = "ENVELOPE"; break;
        case BXP_LFO: if (eng_of(a) != ENG_BITTAL) s = "LFO"; break;
        case BXP_FX: if (eng_of(a) != ENG_FM || mach_sub(a)) s = "EFFECTS"; break;
        default: break;
        }
        if (s && !(eng_of(a) == ENG_BITTAL && a->bx.page == BXP_ENV)) { snprintf(buf, (size_t)cap, "%s", T(s)); return buf; }
    }
    switch (eng_of(a)) {
    case ENG_FM: return bx7_title(a, buf, cap);
    case ENG_ACID: return b303_title(a, buf, cap);
    case ENG_BREAK: return slicer_title(a, buf, cap);
    default: return panel_title(a, buf, cap);
    }
}

/* ¿la pantalla de la máquina ya muestra K1-K4 (su panel, o la lista de GLO, ARP y LFO)? Entonces no va
 * la franja de perillas de abajo: cada perilla se dibuja una sola vez. */
bool mach_is_motion(const bm_app *a)
{
    if (a->view != V_MACH || a->bx.page != BXP_LFO) return false;
    int e = eng_of(a);
    if (e == ENG_FM) return a->bx.sub[BXP_LFO] % 3 == 2;
    if (e == ENG_ACID) return a->bx.sub[BXP_LFO] % 2 == 1;
    if (bm_panel_eng(e)) return panel_sub(a) == panel_lfo_n(a);
    return false;
}

void mach_motion_legend(const bm_app *a, bm_legend L[4])
{
    static const char *const MN[4] = {"MACRO 1", "MACRO 2", "MACRO 3", "MACRO 4"};
    int t = a->track, s = a->mot_step % mach_len(a);
    char b[12];
    for (int k = 0; k < 4; k++) {
        uint8_t v = a->pat.motion[t][k][s];
        if (v == BM_LOCK_NONE) { app_layer_legend(a, L, k, MN[k], "OFF", 0); continue; }
        snprintf(b, sizeof b, "%d%%", (v * 100 + 63) / 127);
        app_layer_legend(a, L, k, MN[k], b, v * 2);
    }
}

void mach_motion_encoder(bm_app *a, int id, int d)
{
    int t = a->track, L = mach_len(a);
    if (id == ENC_SELECT) {
        a->mot_step = (uint8_t)(((int)(a->mot_step % L) + app_lst(a, d) + L * 4) % L);
        return;
    }
    int k = id - ENC_K1;
    if (k < 0 || k > 3) return;
    int s = a->mot_step % L;
    uint8_t cur = a->pat.motion[t][k][s];
    int nv;
    if (cur == BM_LOCK_NONE) {
        if (d < 0) return;
        nv = bm_clampi((int)a->pat.trk[t].macro[k] + d, 0, 127);
    } else {
        int raw = (int)cur + d;
        nv = raw < 0 ? BM_LOCK_NONE : (raw > 127 ? 127 : raw);
    }
    if (nv == cur) return;
    a->learn_slot = (uint8_t)k;
    if (a->set.midi_learn) app_midi_sync(a);
    app_push_i(a, CMD_SET_MOTION, (uint8_t)t, (uint8_t)s, (uint8_t)k, nv);
    app_edited(a);
    char b[12], ti[22];
    if (nv == BM_LOCK_NONE) snprintf(b, sizeof b, "OFF");
    else snprintf(b, sizeof b, "%d%%", (nv * 100 + 63) / 127);
    snprintf(ti, sizeof ti, "S%02d M%d", s + 1, k + 1);
    app_overlay(a, k, ti, b, "", nv == BM_LOCK_NONE ? 0 : nv * 2, -1, bm_knob_color(k));
}

void mach_motion_key(bm_app *a, int k, int w, int b)
{
    (void)k;
    int t = a->track, L = mach_len(a);
    int blk = (a->mot_step % L) / 16, nb = (L + 15) / 16;
    if (w >= 0 && w < 16) {
        int s = blk * 16 + w;
        if (s < L) a->mot_step = (uint8_t)s;
        return;
    }
    if (b == 8 && nb > 1) { blk = (blk + nb - 1) % nb; a->mot_step = (uint8_t)(blk * 16); return; }
    if (b == 9 && nb > 1) { blk = (blk + 1) % nb; a->mot_step = (uint8_t)(blk * 16); return; }
    if (b == 10) {
        app_push_i(a, CMD_SET_MOTION, (uint8_t)t, 0xFF, 0, 0);
        app_edited(a);
        app_toast(a, "MOTION CLEARED");
    }
}

void mach_motion_keys(const bm_app *a, bm_keyfn K[BM_KEYS])
{
    memset(K, 0, sizeof(bm_keyfn) * BM_KEYS);
    int t = a->track, L = mach_len(a);
    int sel = a->mot_step % L, blk = sel / 16, nb = (L + 15) / 16;
    int ps = a->ctx.st.playing ? bm_app_track_step(a, t, -1) : -1;
    for (int w = 0; w < 16; w++) {
        int s = blk * 16 + w;
        if (s >= L) continue;
        bool has = false;
        for (int m = 0; m < 4; m++) if (a->pat.motion[t][m][s] != BM_LOCK_NONE) has = true;
        bm_keyfn *f = &K[bm_white_key(w)];
        snprintf(f->label, sizeof f->label, "%d", s + 1);
        f->led = s == sel ? LED_ON : has ? LED_MID : LED_DIM;
        f->color = has ? C_CYAN : bm_track_color(t);
        f->live = (uint8_t)(ps == s);
    }
    if (nb > 1) {
        bm_keyfn *f8 = &K[bm_black_key(8)], *f9 = &K[bm_black_key(9)];
        snprintf(f8->label, sizeof f8->label, "<"); f8->led = LED_MID; f8->color = C_WHITE;
        snprintf(f9->label, sizeof f9->label, ">"); f9->led = LED_MID; f9->color = C_WHITE;
    }
    bm_keyfn *fc = &K[bm_black_key(10)];
    snprintf(fc->label, sizeof fc->label, "CLR"); fc->led = LED_DIM; fc->color = C_RED;
}

bool mach_knobs_shown(const bm_app *a)
{
    if (mach_is_motion(a)) return false;
    return eng_of(a) != ENG_BREAK || slicer_knobs_shown(a);
}
