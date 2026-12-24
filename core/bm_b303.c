/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — el BB-303 por dentro: la TB-303 de Roland en el FM-1 (2026-10-22).
 *
 * El panel de la 303 en las perillas, en su orden:
 *   K1-K4      CUTOFF, RESO, ENV MOD, DECAY (la fila del medio del panel)
 *   ALGORITHM  ACCENT (la perilla de la derecha del panel) · OCT sostenido + ALGORITHM: TUNING
 *   EDIT otra vez: la página 2: TUNING, WAVE (SAW / SQUARE), SLIDE (el tiempo), VOLUME
 *   PRESETS    los sonidos de fábrica
 * Tocar ligado (apretar la siguiente antes de soltar) = SLIDE; con REC se graba.
 * Botones: EDIT el panel (ENV también: su envolvente son ENV MOD y DECAY), FX los efectos del TB-03 y el
 * canal, LFO un añadido (la 303 no tiene). SEQ, SCL, ARP y GLO, como en todas (bm_mach.c). */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "bm_mach.h"
#include "bm_util.h"
#include "bm_params.h"
#include "bm_lang.h"

static const char *const WAVES[2] = {"SAW", "SQUARE"};

static const bxp P_MAIN[2][4] = {
    {{"CUTOFF", K_MAC, 0, 0, 127, F_OHZ, NULL}, {"RESO", K_MAC, 1, 0, 127, F_PCT, NULL},
     {"ENV MOD", K_MAC, 2, 0, 127, F_PCT, NULL}, {"DECAY", K_MAC, 3, 0, 127, F_DMS, NULL}},
    {{"TUNING", K_TRK, TRK(transpose), 0, 48, F_TRSP, NULL}, {"WAVE", K_PRM, AC_WAVE, 0, 1, F_LIST, WAVES},
     {"SLIDE", K_TRK, TRK(glide), 0, 127, F_GLIDE, NULL}, {"VOLUME", K_TRK, TRK(level), 0, 127, F_PCT, NULL}}};
static const bxp P_ACCENT = {"ACCENT", K_TRK, TRK(accent), 0, 127, F_PCT, NULL};
static const bxp P_TUNING = {"TUNING", K_TRK, TRK(transpose), 0, 48, F_TRSP, NULL};   /* = el editor (bm_ac_pages) */
static const bxp P_FX[4] = {
    {"DRIVE", K_DRV, AC_OD_G, 0, 127, F_PCT, NULL}, {"TONE", K_PRM, AC_OD_T, 0, 127, F_PCT, NULL},
    {"LEVEL", K_PRM, AC_OD_L, 0, 127, F_PCT, NULL}, {"DIST", K_ON, ACF_OD, 0, 1, F_ONOFF, NULL}};
static const bxp P_LFO[4] = {
    {"AMOUNT", K_PRM, AC_LFO_DEPTH, 0, 127, F_PCT, NULL},
    {"RATE", K_PRM, AC_LFO_RATE, 0, AC_LFO_RATES - 1, F_LIST, bm_acid_lfo_rates},
    {"WAVE", K_PRM, AC_LFO_WAVE, 0, ACW_N - 1, F_LIST, bm_acid_lfo_waves},
    {"DEST", K_PRM, AC_LFO_DEST, 0, ACL_DESTS - 1, F_LIST, bm_acid_lfo_dests}};

int b303_page_of(int btn)
{
    switch (btn) {
    case BTN_EDIT: case BTN_ENV: return BXP_MAIN;           /* ENV MOD y DECAY están en el panel */
    case BTN_SEQ: return BXP_SEQ;
    case BTN_FX: return BXP_FX;
    case BTN_GLO: return BXP_GLO;
    case BTN_ARP: return BXP_ARP;
    case BTN_LFO: return BXP_LFO;
    case BTN_SCL: return BXP_SCL;
    default: return -1;
    }
}

const bxp *b303_row(const bm_app *a, int i)
{
    return a->bx.page == BXP_FX ? P_FX : a->bx.page == BXP_LFO ? P_LFO : P_MAIN[i % 2];
}

bool b303_button(bm_app *a, int id, bm_gkind k)
{
    int p = b303_page_of(id);
    if (p < 0) return true;                                   /* lo demás no hace nada en la 303 */
    if (k != G_TAP && k != G_HOLD) return true;
    bm_bx7ui *u = &a->bx;
    int n = p == BXP_MAIN || p == BXP_FX || p == BXP_LFO ? 2 : 1;   /* sus filas (en LFO, la otra es MOTION) */
    if (id == BTN_ENV) app_toast(a, "ENVELOPE: ENV MOD, DECAY");
    if (u->page != p || id == BTN_ENV) {                                       /* otro menú: entra en su página 1 */
        u->page = (uint8_t)p;
        u->sub[p] = 0;
    } else if (n > 1) u->sub[p] = (uint8_t)((u->sub[p] + 1) % n);   /* con páginas: la siguiente, en círculo */
    else u->page = BXP_MAIN;                                  /* de una página: otra vez, el panel */
    a->ov.on = 0;
    return true;
}

/* prende o apaga el ACCENT (o el GLIDE) del paso s, en todas las de notas; un paso sin nota no */
void mach_scl_toggle(bm_app *a, int s, bool slide)
{
    int t = a->track;
    if (s >= mach_len(a)) return;
    bool has = false, on = false;
    for (int e = 0; e < BM_EVENTS; e++) {
        const bm_event *ev = bm_evc(&a->pat, t, s, e);
        if (bm_event_empty(ev)) continue;
        has = true;
        on |= slide ? (ev->len & BM_LEN_TIE) != 0 : ev->vel >= BM_VEL_ACC;
    }
    char b[24];
    if (!has) { snprintf(b, sizeof b, TF("STEP %d: NO NOTE"), s + 1); app_toast(a, b); return; }
    mach_undo_save(a);
    for (int e = 0; e < BM_EVENTS; e++) {
        bm_event ev = *bm_evc(&a->pat, t, s, e);
        if (bm_event_empty(&ev)) continue;
        if (slide) ev.len = (uint8_t)(on ? ev.len & ~BM_LEN_TIE : ev.len | BM_LEN_TIE);
        else ev.vel = (uint8_t)(on ? 100 : BM_VEL_ACC);
        app_push_ev(a, t, s, e, &ev);
    }
    app_edited(a);
}

void b303_key(bm_app *a, int k, int w, int b)
{
    (void)w; (void)b;
    mach_play(a, k, 100);
}

void b303_encoder(bm_app *a, int id, int d)
{
    if (id == ENC_PRESETS) { app_enc_source(a, a->track, d); return; }
    if (id != ENC_ALGO) return;
    if (bm_gesture_is_down(&a->ges, BTN_OCT_DN) || bm_gesture_is_down(&a->ges, BTN_OCT_UP)) {   /* OCT + ALGORITHM: TUNING */
        a->oct_used = 1;
        mach_dial(a, -1, &P_TUNING, app_lst(a, d));
    } else mach_dial(a, -1, &P_ACCENT, d);
}

void b303_bigknobs(const bm_app *a, const char **sel, const char **alg, const char **pre)
{
    (void)a;
    *sel = "-"; *alg = "ACCENT"; *pre = "PRESET";
}

uint8_t b303_btn_led(const bm_app *a, int i)
{
    int p = b303_page_of(i);
    if (p < 0) return LED_OFF;
    return p == a->bx.page && i != BTN_ENV ? LED_ON : LED_DIM;
}

const char *b303_title(const bm_app *a, char *buf, int cap)
{
    (void)a;
    snprintf(buf, (size_t)cap, "%s", T("PANEL"));             /* las demás páginas, en bm_mach.c */
    return buf;
}
