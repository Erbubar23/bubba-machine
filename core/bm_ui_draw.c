/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — pantallas (1.0, etapa 1): HOME (el mezclador y su PLAY/REC), su GLO, el secuenciador
 * de la batería, SAVE y SYSTEM. Franjas (2026-10-22: cada perilla se dibuja una sola vez):
 *   y 0..23     cabecera: la máquina, PLAY/REC, patrón, BPM, CPU (anillo de la pulsación de 2 s)
 *   y 24..135   visor: la pantalla de ahora (hasta 193 si la pantalla ya muestra K1-K4)
 *   y 136..193  perillas: K1-K4 con su dial, su valor y su nombre, en su orden físico (si el visor no las muestra)
 *   y 194..225  teclado: las 11 negras y las 16 blancas (= los 16 pasos) con lo que hace cada una
 *   y 226..239  SELECT, ALGORITHM y PRESETS: qué hacen aquí
 * Todo el texto en pantalla va en ASCII (la fuente no tiene acentos). */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "bm_app_int.h"
#include "bm_mach.h"
#include "bm_ui_draw.h"
#include "bm_rom.h"
#include "bm_util.h"
#include "bm_drums.h"
#include "bm_params.h"
#include "bm_snap.h"
#include "bm_fm.h"
#include "bm_wt.h"
#include "bm_wave.h"
#include "bm_acid.h"

#define PY   36    /* primera fila útil de una pantalla de canal */

/* La miga del dibujo (0.7, temporal): qué parte de la pantalla se estaba dibujando. Si el
 * procesador falla, hal/fm1/sdk/wl82_debug.c la guarda en la huella y la consola la muestra.
 * 0 = fuera del dibujo. */
volatile uint8_t bm_ui_paso;
#define PASO(n) (bm_ui_paso = (uint8_t)(n))
#define VB   135   /* última fila del visor (con la franja de perillas) */
#define VT   193   /* última fila del visor sin la franja */
#define C_PANEL RGB565(18, 16, 14)   /* el fondo tibio de los paneles */

static uint16_t dim(uint16_t c) { return (uint16_t)((c >> 1) & 0x7BEF); }
/* ------------------------------------------------------------ cabecera */
static void draw_ring(bm_gfx *g, int cx, int cy, int p, uint16_t c)
{
    static const int8_t CS[24][2] = {{0,-7},{2,-7},{4,-6},{5,-5},{6,-4},{7,-2},{7,0},{7,2},{6,4},{5,5},{4,6},{2,7},
                                     {0,7},{-2,7},{-4,6},{-5,5},{-6,4},{-7,2},{-7,0},{-7,-2},{-6,-4},{-5,-5},{-4,-6},{-2,-7}};
    int n = p * 24 / 255;
    for (int i = 0; i < 24; i++) gfx_fill(g, cx + CS[i][0], cy + CS[i][1], 2, 2, i < n ? c : C_DGREY);
}

static const char *machine_title(const bm_app *a, uint16_t *col)
{
    bool ch = a->view == V_CH || a->view == V_MACH || (a->sloop && a->view == V_HOME);
    *col = ch ? bm_track_color(a->track) : C_WHITE;
    if (ch) return bm_track_name(a, a->track);
    switch (a->view) {
    case V_SYSTEM: return "SYSTEM";
    case V_SAVE: return "SAVE";
    case V_HOME: return a->home_ab == HOME_PATS ? "PATTERNS" : a->home_ab ? "MORPH" : "MIXER";
    default: return "GLOBAL";
    }
}

/* "<": HOME vuelve al mezclador desde aquí: desde todas partes menos el mezclador (y su PLAY/REC, que también sale con HOME). */
static bool home_goes_back(const bm_app *a) { return a->view != V_HOME || a->sloop; }

/* adónde lleva mantener un botón 2 s (lo mismo que decide app_on_gesture) */
static const char *hold_target(const bm_app *a, int id)
{
    static char b[12];
    if (id == BTN_REC && (a->view == V_HOME || a->view == V_CH || a->view == V_MACH)) {   /* REC 2 s: borra el canal */
        snprintf(b, sizeof b, TF("CLEAR T%d"), app_pos(a->track) + 1);
        return b;
    }
    return id == BTN_HOME ? "SYSTEM" : id == BTN_SAVE ? "QUICK SAVE" : NULL;
}

/* el autoguardado no tapa la pantalla con un aviso: es una marca en la cabecera */
static bool toast_autosave(const bm_app *a) { return a->now < a->autosave_until; }

static void draw_status(bm_gfx *g, const bm_app *a)
{
    if (!gfx_strip_hit(g, 0, BM_STATUS_H)) return;
    const bm_status *st = &a->ctx.st;
    char b[16];
    gfx_fill(g, 0, 0, BM_LCD_W, 23, C_BLACK);
    uint16_t mc;
    const char *mt = machine_title(a, &mc);
    gfx_text(g, 5, 5, mt, mc, 2);
    if (home_goes_back(a)) {                                     /* el canal, y que HOME vuelve */
        if (a->view == V_CH || a->view == V_MACH || a->view == V_HOME) { snprintf(b, sizeof b, "T%d", app_pos(a->track) + 1); gfx_text(g, 84, 3, b, C_WHITE, 1); }
        gfx_text(g, 84, 13, "<HOME", C_GREY, 1);
    }
    /* PLAY/REC y el compás; al lado el patrón y lo que está en cola: ">A05" y cuatro pulsos hasta el cambio */
    bool armed = a->view == V_MACH && a->bx.armed;
    if (!(a->rec || armed) || ((a->now / 250) & 1) || !st->playing)
        gfx_text(g, 118, 3, a->rec || armed ? "REC" : st->playing ? "PLAY" : "STOP", a->rec || armed ? C_RED : st->playing ? C_GREEN : C_GREY, 1);
    int x = 146;
    snprintf(b, sizeof b, "A%02d", st->pattern + 1);
    gfx_text(g, x, 3, b, C_WHITE, 1);
    bool queued = st->queued != 0xFF && st->queued != st->pattern;
    if (queued) {
        snprintf(b, sizeof b, ">A%02d", st->queued + 1);
        gfx_small(g, x, 14, b, C_YELLOW);
        if (st->playing) {                                       /* pulsos que faltan para el cambio */
            uint32_t left = BM_BAR_TICKS - st->btick % BM_BAR_TICKS;    /* el patrón en cola entra al final del compás */
            int beats = (int)((left + BM_PPQN - 1) / BM_PPQN);
            for (int i = 0; i < 4; i++) gfx_fill(g, x + i * 5, 11, 4, 2, beats > 4 ? dim(C_YELLOW) : (i < beats ? C_YELLOW : C_DDGREY));
        }
    }
    uint32_t bt = st->playing ? st->btick : 0;
    snprintf(b, sizeof b, "%u.%u", (unsigned)(bt / BM_BAR_TICKS % 99 + 1), (unsigned)((bt / BM_PPQN) % 4 + 1));
    gfx_small(g, 118, 13, b, C_WHITE);
    if (!queued && st->scene_q != 0xFF) { snprintf(b, sizeof b, ">%c", 'A' + st->scene_q); gfx_small(g, x, 13, b, C_CYAN); }
    else if (!queued && st->scene != 0xFF) { snprintf(b, sizeof b, "%c", 'A' + st->scene); gfx_small(g, x, 13, b, C_CYAN); }
    /* los 6 canales: su color = suena, rojo = mute, blanco = golpe, borde = solo */
    for (int n = 0; n < BM_TRACKS; n++) {
        int t = BM_ORDER[n], cx = 118 + n * 7;
        bool mu = a->pat.trk[t].mute;
        gfx_fill(g, cx, 20, 5, 2, mu ? C_RED : (a->now < a->trig_until[t] ? C_WHITE : bm_track_color(t)));
        if (a->solo_on && a->solo_track == t) gfx_rect(g, cx - 1, 19, 7, 4, C_WHITE);
    }
    /* BPM */
    int bpm = a->pat.meta.bpm_x10;
    snprintf(b, sizeof b, "%d", bpm / 10);
    gfx_text_r(g, 211, 5, b, C_TEMPO, 2);
    if (bpm % 10) { snprintf(b, sizeof b, ".%d", bpm % 10); gfx_small(g, 212, 4, b, C_TEMPO); }
    if (a->cpu > 95) gfx_small(g, 212, 14, "CPU!", C_RED);       /* solo si el audio no alcanza */
    else if (a->set.clock) gfx_small(g, 212, 14, st->ext_ok ? "EXT" : "EXT?", st->ext_ok ? C_GREY : C_RED);
    /* la pulsación de 2 s: el anillo y adónde lleva (HOME: SYSTEM, SAVE: guardado rápido, una escena: borrarla) · si no, la CPU */
    int hid = -1, p = bm_gesture_progress(&a->ges, a->now, &hid);
    char kl[22];
    int kp = p < 0 ? bm_app_key_ring(a, kl, sizeof kl) : -1;
    const char *to = p >= 0 ? hold_target(a, hid) : kp >= 0 ? kl : NULL;
    if (p >= 0 && !to) p = -1;                                   /* un botón sin pulsación de 2 s: nada */
    if (p >= 0 || kp >= 0) {
        int w = gfx_text_w(to, 1), x0 = 144;   /* tapa el BPM mientras dura */
        if (198 - w - 3 < x0) x0 = 198 - w - 3;
        gfx_fill(g, x0, 2, 228 - x0, 20, C_BLACK);
        draw_ring(g, 210, 12, p >= 0 ? p : kp, C_YELLOW);
        gfx_text(g, 198 - w - 1, 9, to, C_YELLOW, 1);
    }
    if (toast_autosave(a)) gfx_disc(g, 168, 19, 2, C_GREEN);    /* autoguardado: una marca, sin tapar nada */
    /* batería, vertical */
    int bp = a->battery;
    uint16_t bc = bp > 30 ? C_GREEN : (bp > 15 ? C_YELLOW : C_RED);
    gfx_rect(g, 229, 5, 8, 15, C_DGREY);
    gfx_fill(g, 231, 3, 4, 2, C_DGREY);
    int bh = bp * 11 / 100;
    gfx_fill(g, 231, 18 - bh, 4, bh, bc);
    gfx_hline(g, 0, 23, BM_LCD_W, C_DDGREY);
}

/* ------------------------------------------------------------ perillas: cuatro diales */
/* la perilla de todas las máquinas: once marcas de 7:00 a 5:00, encendidas hasta el valor (pct 0..255) con
 * el color de la perilla del FM-1 que la mueve, y la tapa de aluminio con su raya */
static void knob(bm_gfx *g, int cx, int cy, int r, int pct, uint16_t col, bool on)
{
    static const int8_t S[11] = {-90, -121, -126, -103, -58, 0, 58, 103, 126, 121, 90}, C[11] = {-90, -39, 20, 75, 113, 127, 113, 75, 20, -39, -90};
    if (!gfx_strip_hit(g, cy - r - 5, 2 * r + 10)) return;
    pct = bm_clampi(pct, 0, 255);
    for (int i = 0; i < 11; i++) {
        uint16_t c = i * 255 <= pct * 10 + 12 ? on ? col : C_GREY : C_DGREY;
        gfx_line(g, cx + S[i] * (r + 2) / 127, cy - C[i] * (r + 2) / 127, cx + S[i] * (r + 4) / 127, cy - C[i] * (r + 4) / 127, c);
    }
    gfx_disc(g, cx, cy, r, RGB565(44, 46, 52));
    gfx_disc(g, cx, cy, r - 2, on ? RGB565(150, 152, 160) : RGB565(84, 86, 92));
    gfx_disc(g, cx - 1, cy - 1, r - 5, on ? RGB565(196, 198, 206) : RGB565(108, 110, 116));
    float ang = (-135.0f + 270.0f * (float)pct / 255.0f) * 0.0174533f, sx = sinf(ang), sy = -cosf(ang);
    gfx_line(g, cx, cy, cx + (int)(sx * (float)(r - 1)), cy + (int)(sy * (float)(r - 1)), C_BLACK);
    gfx_line(g, cx + (int)(sx * (float)(r - 4)), cy + (int)(sy * (float)(r - 4)), cx + (int)(sx * (float)r), cy + (int)(sy * (float)r), on ? C_WHITE : C_GREY);
}

static void sys_val(const bm_app *a, int i, char *v, int cap);

static void draw_legend(bm_gfx *g, const bm_app *a)
{
    if (!gfx_strip_hit(g, BM_LEGEND_Y, BM_LEGEND_H)) return;
    static bm_legend L[4];                                       /* una vez por cuadro, no por franja */
    static uint32_t lf;
    if (lf != g->frame) {
        lf = g->frame;
        PASO(30);
        bm_app_legend(a, L);
        PASO(29);
        /* SYSTEM: K1 muestra el valor de la fila, no el nombre de otra perilla */
        if (a->view == V_SYSTEM && !a->layer && L[0].name[0]) sys_val(a, BM_SYS_ROWS[a->menu_row % BM_SYS_VIS], L[0].val, sizeof L[0].val);
    }
    gfx_fill(g, 0, BM_LEGEND_Y, BM_LCD_W, BM_LEGEND_H, C_BLACK);
    gfx_hline(g, 0, BM_LEGEND_Y, BM_LCD_W, C_DDGREY);
    for (int i = 0; i < 4; i++) {
        int x = i * 60, cx = x + 30;
        uint16_t kc = bm_knob_color(i);
        bool hi = a->ov.on && a->ov.enc == i;
        if (i) gfx_vline(g, x, BM_LEGEND_Y + 4, 50, C_DDGREY);
        if (!L[i].name[0]) { gfx_text_c(g, cx, BM_LEGEND_Y + 25, "-", C_DGREY, 1); continue; }
        if (hi) gfx_rect(g, x + 2, BM_LEGEND_Y + 2, 56, 55, kc);
        knob(g, cx, BM_LEGEND_Y + 28, 9, L[i].pct, kc, true);
        gfx_text_c(g, cx, BM_LEGEND_Y + 46, L[i].val, kc, 1);
        if (L[i].locked) gfx_fill(g, x + 53, BM_LEGEND_Y + 47, 4, 4, kc);
        char nm[11]; snprintf(nm, sizeof nm, "%.9s", T(L[i].name));
        gfx_text_c(g, cx, BM_LEGEND_Y + 5, nm, C_WHITE, 1);
    }
}

/* Las tres perillas grandes, en su orden del panel (SELECT, ALGORITHM, PRESETS): qué hacen aquí,
 * o "-" si aquí no hacen nada. La fila de abajo, con letra grande (2026-10-22: antes casi no se
 * leía): el nombre de la perilla en una etiqueta y lo que hace al lado. */
static void draw_bigknobs(bm_gfx *g, const bm_app *a)
{
    if (!gfx_strip_hit(g, BM_FOOT_Y, BM_FOOT_H)) return;
    const char *v[3];
    static const char *const N[3] = {"SEL", "ALG", "PRE"};
    bm_app_bigknobs(a, &v[0], &v[1], &v[2]);
    gfx_fill(g, 0, BM_FOOT_Y, BM_LCD_W, BM_FOOT_H, C_BLACK);
    for (int i = 0; i < 3; i++) {
        int x = 1 + i * 80, y = BM_FOOT_Y + 3;
        bool dead = !v[i][0] || (v[i][0] == '-' && !v[i][1]);
        bool hi = a->ov.on && a->ov.knob == (i == 0 ? ENC_SELECT : i == 1 ? ENC_ALGO : ENC_PRESETS) + 1;
        int w = gfx_small_w(N[i]) + 4;
        gfx_fill(g, x, y - 1, w, 9, dead ? C_DDGREY : C_DGREY);
        gfx_small(g, x + 2, y + 1, N[i], dead ? C_DGREY : C_WHITE);
        char b[12];
        snprintf(b, sizeof b, "%.10s", dead ? "-" : T(v[i]));
        if (gfx_text_w(b, 1) > 78 - w - 3) b[(78 - w - 3) / 6] = 0;        /* que no pise a la siguiente */
        gfx_text(g, x + w + 3, y, b, hi ? a->ov.color : dead ? C_DGREY : C_WHITE, 1);
    }
}

/* ------------------------------------------------------------ helpers */
static void header(bm_gfx *g, const char *title, const char *sub, uint16_t col)
{
    gfx_text(g, 6, 28, title, col, 2);
    if (sub) gfx_text_r(g, 234, 32, sub, C_GREY, 1);
    gfx_hline(g, 4, 44, 232, C_DDGREY);
}

static void row(bm_gfx *g, int y, bool sel, const char *l, const char *r)
{
    if (!gfx_strip_hit(g, y, 12)) return;
    if (sel) { gfx_fill(g, 0, y, BM_LCD_W, 11, C_DDGREY); gfx_fill(g, 0, y, 2, 11, C_CYAN); }
    gfx_text(g, 6, y + 2, l, sel ? C_WHITE : C_GREY, 1);
    if (r) gfx_text_r(g, 234, y + 2, r, sel ? C_CYAN : C_WHITE, 1);
}

/* la rejilla sutil del fondo (#161925) */
static void grid(bm_gfx *g, int x0, int y0, int w, int h, int step)
{
    for (int y = y0; y < y0 + h; y += step)
        if (gfx_strip_hit(g, y, 1)) for (int x = x0; x < x0 + w; x += step) gfx_fill(g, x, y, 1, 1, C_DDGREY);
}

/* ¿el canal tiene golpe/nota en el paso absoluto s? (0 nada, 1 golpe o comienzo, 2 nota que sigue) */
static int track_has(const bm_app *a, int t, int s)
{
    if (bm_is_grid(&a->pat, t)) {
        const bm_tr *tr = bm_trk_trc(&a->pat, t);
        for (int l = 0; l < BM_LANES; l++) {
            int len = tr->lane[l].len ? tr->lane[l].len : 16;
            if (tr->st[l][s % len] & ST_ON) return 1;
        }
        return 0;
    }
    int len = a->pat.trk[t].length ? a->pat.trk[t].length : 16, r = 0;
    for (int back = 0; back < 64 && back < len; back++) {
        int ss = ((s - back) % len + len) % len;
        for (int k = 0; k < BM_EVENTS; k++) {
            const bm_event *e = bm_evc(&a->pat, t, ss, k);
            if (bm_event_empty(e)) continue;
            int l = (e->len & BM_LEN_MASK) + ((e->len & BM_LEN_TIE) ? 1 : 0);
            if (back == 0) return 1;
            if (back < l) r = 2;
        }
        if (r) return r;
    }
    return 0;
}

/* ------------------------------------------------------------ teclado (las 11 negras y las 16 blancas)
 * Las luces de las teclas son blancas: dicen si una tecla está activa, no qué hace. La franja dibuja
 * cada tecla con su nombre corto y el mismo estado que su luz: relleno = encendida, borde claro y
 * nombre blanco = media, borde oscuro y nombre gris = tenue, nombre gris oscuro = apagada. El color
 * de la función va como un subrayado. Las blancas son los 16 pasos. */
static void key_cell(bm_gfx *g, const bm_app *a, int x, int y, int w, int h, const bm_keyfn *f, int down, int big)
{
    uint8_t st = down ? LED_ON : f->led;
    if (st == LED_BLINK) st = ((a->now / 250u) & 1u) ? LED_ON : LED_MID;
    uint16_t bg = 0, fg = C_DGREY, edge = 0;               /* apagada: el nombre en gris oscuro */
    switch (st) {
    case LED_ON: bg = C_WHITE; fg = C_BLACK; break;
    case LED_BREATH: bg = C_GREY; fg = C_BLACK; break;
    case LED_MID: edge = C_GREY; fg = C_WHITE; break;
    case LED_DIM: edge = C_DGREY; fg = C_GREY; break;
    default: break;
    }
    if (bg) gfx_fill(g, x, y, w, h, bg);
    else if (edge) gfx_rect(g, x, y, w, h, edge);
    if (!f->label[0]) return;
    /* el color de la función (no el de la luz: las luces son blancas), como un subrayado */
    if (f->color && f->color != C_WHITE) gfx_fill(g, x + 2, y + h - 3, w - 4, 2, st == LED_OFF ? dim(f->color) : f->color);
    char l[6];
    int maxc = big ? (w - 2) / 6 : (w - 1) / 4;
    snprintf(l, sizeof l, "%.*s", maxc < 1 ? 1 : maxc > 5 ? 5 : maxc, T(f->label));   /* traducida y después recortada */
    if (big) gfx_text_c(g, x + w / 2, y + (h - 7) / 2, l, fg, 1);
    else gfx_small(g, x + (w - gfx_small_w(l)) / 2 + 1, y + (h - 5) / 2, l, fg);
}

/* con el teclado tocando notas no hacen falta los nombres de las teclas: va la perilla que se gira, en
 * grande, o el loop del canal con lo que tiene grabado */
static bool notes_view(const bm_app *a)
{
    return a->view == V_MACH && !a->layer && !a->box_on && a->pat.trk[a->track].engine != ENG_BREAK &&
           !mach_steps(a) && !mach_is_loop(a) && !mach_is_motion(a) &&
           (!mach_chords(a) || a->rec || a->ov.on);           /* con acordes, qué hace cada tecla */
}

static void draw_tape(bm_gfx *g, const bm_app *a)
{
    int t = a->track, L = mach_len(a), y = BM_KEYS_Y;
    char b[20];
    if (a->ov.on) {
        const bm_overlay *o = &a->ov;
        gfx_text(g, 5, y + 5, o->title, C_GREY, 1);
        if (o->knob >= ENC_K1 + 1 && o->knob <= ENC_K4 + 1) snprintf(b, sizeof b, "KNOB %d", o->knob - ENC_K1);
        else snprintf(b, sizeof b, "%s", o->knob == ENC_SELECT + 1 ? "SELECT" : o->knob == ENC_ALGO + 1 ? "ALGORITHM" : o->knob == ENC_PRESETS + 1 ? "PRESETS" : "");
        gfx_text(g, 5, y + 16, b, o->color, 1);
        int w = o->unit[0] ? gfx_text_w(o->unit, 1) + 3 : 0, s = gfx_text_w(o->val, 2) + w > 232 - gfx_text_w(b, 1) - 12 ? 1 : 2;
        if (w) gfx_text_r(g, 235, y + 17, o->unit, C_GREY, 1);
        gfx_text_r(g, 235 - w, y + (s == 2 ? 11 : 17), o->val, C_WHITE, s);
        gfx_fill(g, 5, y + 28, 230, 2, C_DGREY);
        gfx_fill(g, 5, y + 28, o->pct * 230 / 255, 2, o->color);
        return;
    }
    bool any = false;
    int ps = a->ctx.st.playing ? bm_app_track_step(a, t, -1) : -1, base, gl = mach_grow_len(a, &base), LM = L;
    if (gl) L = gl;
    for (int i = 0; i < L; i++) {                                /* un cuadro por paso, del comienzo al final del loop */
        int s = (base + i) % LM;
        bool has = false;
        for (int e = 0; e < BM_EVENTS; e++) has |= !bm_event_empty(bm_evc(&a->pat, t, s, e));
        any |= has;
        int x0 = 5 + i * 230 / L, x1 = 5 + (i + 1) * 230 / L - (L <= 40);
        gfx_fill(g, x0, y + 17, x1 > x0 ? x1 - x0 : 1, 11, s == ps ? C_WHITE : has ? a->rec ? C_RED : bm_track_color(t) : s % 16 ? C_DDGREY : C_DGREY);
    }
    if (L % 16) snprintf(b, sizeof b, TF("LOOP %d STEPS"), L);
    else snprintf(b, sizeof b, L > 16 ? TF("LOOP %d BARS") : TF("LOOP %d BAR"), L / 16);
    gfx_text(g, 5, y + 5, b, C_WHITE, 1);
    const char *r = a->bx.armed || (gl && !a->grow.based) ? "PLAY A NOTE" : gl ? "GROWING: REC CLOSES" : a->rec ? "RECORDING" : any ? "" : "EMPTY";
    gfx_text_r(g, 235, y + 5, T(r), a->bx.armed || a->rec ? C_RED : C_GREY, 1);
}

static void draw_keys(bm_gfx *g, const bm_app *a)
{
    if (!gfx_strip_hit(g, BM_KEYS_Y, BM_KEYS_H)) return;
    if (notes_view(a)) {
        gfx_fill(g, 0, BM_KEYS_Y, BM_LCD_W, BM_KEYS_H, C_BLACK);
        gfx_hline(g, 0, BM_KEYS_Y, BM_LCD_W, C_DDGREY);
        draw_tape(g, a);
        return;
    }
    static bm_keyfn K[BM_KEYS];                                  /* una vez por cuadro, no por franja */
    static uint32_t kf;
    if (kf != g->frame) {
        kf = g->frame;
        PASO(31);
        bm_app_keys(a, K);
        PASO(28);
    }
    gfx_fill(g, 0, BM_KEYS_Y, BM_LCD_W, BM_KEYS_H, C_BLACK);
    gfx_hline(g, 0, BM_KEYS_Y, BM_LCD_W, C_DDGREY);
    int wy = BM_KEYS_Y + 15;
    for (int i = 0; i < BM_WHITES; i++) {
        int k = bm_white_key(i);
        key_cell(g, a, i * 15, wy, 14, 15, &K[k], a->keys_down[k], 0);
    }
    for (int i = 0; i < BM_BLACKS; i++) {
        int k = bm_black_key(i), wi = bm_key_white_index(k - 1);
        key_cell(g, a, (wi + 1) * 15 - 8, BM_KEYS_Y + 2, 16, 12, &K[k], a->keys_down[k], 0);
    }
}

static void lane_pads(bm_gfx *g, const bm_app *a, int t, int y0, int rowh)
{
    for (int i = 0; i < 16; i++) {
        int x = (i % 4) * 59 + 2, y = y0 + (i / 4) * rowh;
        if (!gfx_strip_hit(g, y, rowh - 2)) continue;
        bool muted = (bm_trk_trc(&a->pat, t)->mute >> i) & 1;
        bool sel = i == a->sel_lane[t];
        bool fl = a->now < a->lane_flash[t][i];
        uint16_t bg = fl ? bm_track_color(t) : (sel ? dim(bm_track_color(t)) : C_DDGREY);
        gfx_fill(g, x, y, 56, rowh - 2, bg);
        uint16_t fg = fl ? C_BLACK : (muted ? C_GREY : C_WHITE);
        char b[12];
        if (rowh < 20) {                                         /* compacta (capas): número y nombre en una línea */
            snprintf(b, sizeof b, "%d", i + 1);
            gfx_small(g, x + 3, y + (rowh - 7) / 2 + 1, b, fl ? C_BLACK : C_GREY);
            snprintf(b, sizeof b, "%.5s", T(bm_lane_name(a, t, i)));
            gfx_text(g, x + 12, y + (rowh - 9) / 2, b, fg, 1);
        } else {
            gfx_text(g, x + 3, y + 3, bm_lane_name(a, t, i), fg, 1);
            snprintf(b, sizeof b, "%d %s", i + 1, T(bm_drm_short[bm_trk_trc(&a->pat, t)->lane[i].model % DRM_COUNT]));
            gfx_small(g, x + 3, y + rowh - 9, b, fg);
        }
        if (muted) gfx_text(g, x + 48, y + (rowh < 20 ? (rowh - 9) / 2 : 3), "M", C_RED, 1);
    }
}

/* ------------------------------------------------------------ HOME: BX-1, el mezclador */
static void draw_sloop(bm_gfx *g, const bm_app *a);

/* HOME > PATTERNS: las mismas teclas que el mezclador, en grande: los 9 patrones (el que suena con sus
 * canales y su avance, el que espera en NEXT) y las 4 escenas del patrón */
static void draw_patterns(bm_gfx *g, const bm_app *a)
{
    const bm_status *st = &a->ctx.st;
    bool blink = (a->now / 250) & 1;
    char b[8];
    for (int i = 0; i < BM_PATTERNS; i++) {
        int x = 3 + (i % 3) * 58, y = 36 + (i / 3) * 33;
        if (!gfx_strip_hit(g, y, 31)) continue;
        bool cur = i == st->pattern, next = i == st->queued && !cur;
        bool has = cur || a->pend_len[i] || bm_store_has(&a->store, (uint8_t)i);
        uint8_t busy = a->pat_busy[i];                        /* las máquinas con algo grabado (bit 7: no se sabe) */
        gfx_fill(g, x, y, 56, 31, cur ? C_DDGREY : C_BLACK);
        gfx_rect(g, x, y, 56, 31, cur ? C_CYAN : next && blink ? C_ORANGE : has ? C_GREY : C_DDGREY);
        snprintf(b, sizeof b, "%02d", i + 1);
        gfx_text(g, x + 4, y + 4, b, has ? C_WHITE : C_DGREY, 2);
        const char *s = cur ? T(st->playing ? "PLAY" : "HERE") : next ? T("NEXT") : has ? "" : T("EMPTY");   /* guardado: lo dicen sus colores */
        gfx_small(g, x + 53 - gfx_small_w(s), y + 5, s, cur ? C_CYAN : next ? C_ORANGE : has ? C_GREY : C_DGREY);
        if (!has) continue;
        for (int n = 0; n < BM_TRACKS && !(busy & 0x80); n++) {
            int t = BM_ORDER[n];
            if ((busy >> t) & 1) gfx_fill(g, x + 4 + n * 8, y + 21, 6, 4, cur && a->pat.trk[t].mute ? C_DGREY : bm_track_color(t));
            else gfx_rect(g, x + 4 + n * 8, y + 21, 6, 4, C_DDGREY);
        }
        if (cur && st->playing) gfx_fill(g, x + 1, y + 28, (int)((st->btick % BM_BAR_TICKS) * 54u / BM_BAR_TICKS), 2, C_CYAN);
    }
    for (int s = 0; s < BM_SCENES; s++) {
        int y = 36 + s * 25;
        if (!gfx_strip_hit(g, y, 23)) continue;
        const bm_scene *sc = &a->song.scene[st->pattern % BM_PATTERNS][s];
        bool has = sc->flags & SCN_STORED, cur = st->scene == s, next = st->scene_q == s;
        gfx_fill(g, 179, y, 58, 23, cur ? C_DDGREY : C_BLACK);
        gfx_rect(g, 179, y, 58, 23, cur ? C_CYAN : next && blink ? C_ORANGE : has ? C_GREY : C_DDGREY);
        snprintf(b, sizeof b, "%c", 'A' + s);
        gfx_text(g, 183, y + 5, b, has ? C_WHITE : C_DGREY, 2);
        if (!has) { gfx_small(g, 200, y + 9, T("SAVE"), C_GREY); continue; }
        for (int n = 0; n < BM_TRACKS; n++) {
            int t = BM_ORDER[n];
            bool mu = (sc->trk_mute >> t) & 1;
            gfx_fill(g, 199 + n * 6, y + (mu ? 13 : 7), 4, mu ? 2 : 8, mu ? C_RED : bm_track_color(t));
        }
    }
}

static bool track_empty(const bm_app *a, int t)
{
    int L = a->pat.trk[t].length ? a->pat.trk[t].length : 16;
    if (bm_is_grid(&a->pat, t)) {
        const bm_tr *tr = bm_trk_trc(&a->pat, t);
        for (int l = 0; l < BM_LANES; l++)
            for (int s = 0; s < (tr->lane[l].len ? tr->lane[l].len : 16); s++) if (tr->st[l][s] & ST_ON) return false;
        return true;
    }
    for (int s = 0; s < L; s++)
        for (int e = 0; e < BM_EVENTS; e++) if (!bm_event_empty(bm_evc(&a->pat, t, s, e))) return false;
    return true;
}

/* El mezclador: una tira por canal con su máquina, los 16 pasos, el fader (VOLUME), lo que suena y si está
 * callado. SELECT o sostener una negra elige la tira que mueven las perillas; la negra entra a la máquina y la
 * blanca la apaga. HOME otra vez: los patrones y las escenas (draw_patterns). En PLAY/REC, el canal del
 * cursor en PIANO ROLL. */
static void draw_home(bm_gfx *g, const bm_app *a)
{
    const bm_status *st = &a->ctx.st;
    char b[16];
    if (a->sloop) { draw_sloop(g, a); return; }
    if (a->home_ab != HOME_PATS) for (int n = 0; n < BM_TRACKS; n++) {
        int t = BM_ORDER[n], x = n * 40;
        const bm_track *tr = &a->pat.trk[t];
        bool sel = t == a->track, solo = a->solo_on && a->solo_track == t, quiet = tr->mute || (a->solo_on && !solo);
        uint16_t mc = bm_track_color(t), col = quiet ? dim(mc) : mc;
        if (sel) { gfx_fill(g, x, 25, 40, 110, C_DDGREY); gfx_rect(g, x, 25, 40, 110, mc); }
        snprintf(b, sizeof b, "T%d", n + 1);
        gfx_text_c(g, x + 20, 28, b, sel ? C_WHITE : C_GREY, 1);
        gfx_text_c(g, x + 20, 38, bm_track_name(a, t), col, 1);
        if (gfx_strip_hit(g, 49, 5)) {                           /* los 16 pasos del compás que suena */
            uint32_t s0 = st->playing ? st->tn[t] : 0;
            for (int s = 0; s < 16; s++)
                gfx_fill(g, x + 4 + s * 2, 49, 1, 5, st->playing && (int)(s0 % 16) == s ? C_WHITE : track_has(a, t, (int)(s0 / 16 * 16) + s) ? col : C_DGREY);
        }
        int fy = 115 - tr->level * 54 / 127, pk = quiet ? 0 : st->peak[t] * 60 / 255;
        gfx_fill(g, x + 12, 59, 3, 60, C_BLACK); gfx_vline(g, x + 13, 59, 60, C_DGREY);   /* la ranura, la tapa y el nivel */
        gfx_fill(g, x + 6, fy - 3, 15, 7, sel ? C_WHITE : C_GREY); gfx_hline(g, x + 6, fy, 15, C_BLACK);
        gfx_fill(g, x + 27, 59, 5, 60, sel ? C_BLACK : C_DDGREY); gfx_fill(g, x + 27, 119 - pk, 5, pk, C_GREEN);
        if (!gfx_strip_hit(g, 124, 8)) continue;
        const char *s = solo ? "SOLO" : tr->mute ? "MUTE" : tr->djf && tr->djf != 64 ? tr->djf < 64 ? "LP" : "HP" : track_empty(a, t) ? "EMPTY" : "ON";
        snprintf(b, sizeof b, "%.6s", T(s));
        gfx_text_c(g, x + 20, 124, b, solo ? C_YELLOW : tr->mute ? C_RED : tr->djf && tr->djf != 64 ? C_ORANGE : C_GREY, 1);
    }
    if (a->home_ab == HOME_MORPH) gfx_fill(g, 0, 25, BM_LCD_W, 11, C_BLACK);
    if (gfx_strip_hit(g, 25, 10)) {
        if (a->home_ab == HOME_PATS) {
            gfx_fill(g, 2, 25, gfx_small_w("PATTERNS") + 4, 9, C_CYAN);
            gfx_small(g, 4, 27, "PATTERNS", C_BLACK);
            gfx_small(g, 179, 27, T("SCENES"), C_GREY);
        } else if (a->home_ab) {
            int w = gfx_small_w("MORPH A-B") + 4;
            gfx_fill(g, 2, 25, w, 9, C_ORANGE);
            gfx_small(g, 4, 27, "MORPH A-B", C_BLACK);
            gfx_small(g, w + 8, 27, "A", (a->pat.morph_has & 1) ? C_CYAN : C_DGREY);
            int bx = w + 16, bw = 136;
            gfx_fill(g, bx, 27, bw, 5, C_DDGREY);
            int pos = a->pat.meta.morph * (bw - 4) / 127;
            gfx_fill(g, bx, 27, pos + 2, 5, C_ORANGE);
            gfx_fill(g, bx + pos, 26, 4, 7, C_WHITE);
            gfx_small(g, bx + bw + 4, 27, "B", (a->pat.morph_has & 2) ? C_PINK : C_DGREY);
        }
    }
    if (a->home_ab == HOME_PATS) draw_patterns(g, a);
}

/* ------------------------------------------------------------ SEQ: rejilla TR */
/* OCT -/+ cambian la página de sonidos de la batería: la página va como una tecla (borde y nombre)
 * para que se vea que la cambian ellos. Devuelve el ancho. */
static int page_tag(bm_gfx *g, const bm_app *a, int xr, int y, int h, uint16_t c)
{
    const char *s = (a->sel_lane[a->track] & 15) >= 8 ? "OCT 9-16" : "OCT 1-8";
    int w = gfx_small_w(s) + 6;
    gfx_rect(g, xr - w, y, w, h, c);
    gfx_small(g, xr - w + 3, y + (h - 5) / 2, s, c);
    return w;
}

/* Batería: 8 instrumentos por página de sonidos (1-8 o 9-16; OCT -/+ cambia) y los 16 pasos del compás
 * que ves (las negras 9 y 10 cambian el compás). */
static void draw_seq_tr(bm_gfx *g, const bm_app *a)
{
    int t = a->track, sel = a->sel_lane[t], base = (sel / 8) * 8;
    const bm_tr *tr = bm_trk_trc(&a->pat, t);
    uint16_t col = bm_track_color(t);
    char b[30];
    if (gfx_strip_hit(g, PY, 9)) {
        if (a->held_step >= 0 && a->held_long) {                 /* paso sostenido: cómo está */
            uint8_t v = tr->st[sel][a->held_step];
            int rat = (v & ST_FLAM) ? 4 : ((v & ST_RAT_MASK) >> ST_RAT_SH);
            static const char *const R[5] = {"X1", "X2", "X3", "X4", "FLAM"};
            static const char *const C[3] = {"ALWAYS", "FILL", "NO FILL"};
            snprintf(b, sizeof b, "%02d %s %s %s", a->held_step + 1, T((v & ST_ACC) ? "ACCENT" : "NORMAL"), R[rat], T(C[(v & ST_COND_MASK) >> ST_COND_SH]));
            gfx_fill(g, 0, PY - 1, 240, 9, C_DGREY);
            gfx_text(g, 4, PY, b, C_YELLOW, 1);
        } else {
            gfx_text(g, 4, PY, bm_lane_name(a, t, sel), C_WHITE, 1);
            int len = tr->lane[sel].len;
            snprintf(b, sizeof b, TF("BAR %d/%d  %d STEPS"), a->step_page + 1, (len + 15) / 16, len);
            page_tag(g, a, 236 - gfx_text_r(g, 236, PY, b, C_GREY, 1) - 5, PY - 1, 9, C_WHITE);
        }
    }
    for (int i = 0; i < 8; i++) {
        int l = base + i, y = PY + 10 + i * 11;
        if (!gfx_strip_hit(g, y, 11)) continue;
        bool muted = (tr->mute >> l) & 1;
        int len = tr->lane[l].len ? tr->lane[l].len : 16;
        int ps = bm_app_track_step(a, t, l);
        if (l == sel) gfx_fill(g, 0, y, 240, 10, C_DDGREY);
        char nm[5]; snprintf(nm, sizeof nm, "%s", T(bm_lane_name(a, t, l)));
        gfx_small(g, 1, y + 3, nm, a->now < a->lane_flash[t][l] ? col : (muted ? C_RED : (l == sel ? C_WHITE : C_GREY)));
        for (int s2 = 0; s2 < 16; s2++) {
            int ab = a->step_page * 16 + s2, x = 24 + s2 * 13 + (s2 / 4);
            if (ab >= len) { gfx_fill(g, x + 5, y + 4, 2, 2, C_DDGREY); continue; }
            uint8_t v = tr->st[l][ab];
            uint16_t c = muted ? C_DGREY : (l == sel ? col : dim(col));
            if (v & ST_ON) {
                int cond = (v & ST_COND_MASK) >> ST_COND_SH;
                if (cond) gfx_rect(g, x, y + 1, 12, 9, cond == 1 ? C_ORANGE : C_GREY);
                else gfx_fill(g, x, y + 1, 12, 9, (v & ST_ACC) ? C_WHITE : c);
                if (cond && (v & ST_ACC)) gfx_fill(g, x + 2, y + 3, 8, 5, C_WHITE);
                int rat = (v & ST_RAT_MASK) >> ST_RAT_SH;
                for (int r = 0; r < rat; r++) gfx_fill(g, x + 2 + r * 3, y + 7, 2, 2, C_BLACK);
                if (v & ST_FLAM) gfx_fill(g, x + 9, y + 2, 2, 2, C_BLACK);
                if (v & ST_LOCK) gfx_fill(g, x + 1, y + 2, 2, 2, C_BLACK);
            } else {
                gfx_fill(g, x, y + 1, 12, 9, l == sel ? C_DGREY : C_BLACK);
                if (s2 % 4 == 0) gfx_fill(g, x + 5, y + 5, 2, 2, C_DGREY);
            }
            if (ab == ps) gfx_fill(g, x, y + 9, 12, 2, (v & ST_ON) && !muted ? C_ORANGE : C_GREY);
            if (l == sel && ab == a->held_step && a->held_long) gfx_rect(g, x - 1, y, 14, 11, C_YELLOW);
        }
    }
}

/* ------------------------------------------------------------ PIANO ROLL (0.9)
 * El loop entero del canal (1-4 compases) con las filas de alturas ajustadas a lo que hay (hasta 3
 * octavas); a la izquierda un teclado vertical que destella con lo que suena. En la batería y los pads,
 * una fila por instrumento con golpes. Las notas grabadas en esta pasada, en rojo mientras REC está
 * puesto. win: el corchete de las 16 blancas (SEQ). El reparto de filas se calcula al cambiar el
 * patrón (o al editarlo) y cada franja dibuja solo lo que la toca. */
static struct {
    uint32_t t_edit;
    uint8_t ok, trk, pat, eng, len, sel, lo, hi, n;
    uint8_t lane[BM_LANES];                       /* rejillas: los instrumentos que tienen fila */
} rl;

static void roll_layout(const bm_app *a, int t)
{
    bool grid = bm_is_grid(&a->pat, t);
    uint8_t len = (uint8_t)(grid ? 0 : bm_trk_len(&a->pat, t, -1)), sel = (uint8_t)(a->sel_lane[t] & 15);
    bool fresh = rl.ok && rl.t_edit == a->t_edit && rl.trk == t && rl.pat == a->ctx.st.pattern && rl.eng == a->pat.trk[t].engine
                 && rl.sel == sel && (grid || rl.len == len) && a->now - a->t_edit > 150;   /* recién editado: el audio quizá no lo aplicó */
    if (fresh) return;
    rl.ok = 1; rl.t_edit = a->t_edit; rl.trk = (uint8_t)t; rl.pat = a->ctx.st.pattern; rl.eng = a->pat.trk[t].engine; rl.sel = sel; rl.n = 0;
    if (grid) {
        const bm_tr *tr = bm_trk_trc(&a->pat, t);
        int maxl = 1;
        for (int l = 0; l < BM_LANES; l++) {
            int ll = tr->lane[l].len ? tr->lane[l].len : 16, any = l == sel;
            for (int s = 0; s < ll && !any; s++) any = (tr->st[l][s] & ST_ON) != 0;
            if (!any) continue;
            rl.lane[rl.n++] = (uint8_t)l;
            if (ll > maxl) maxl = ll;
        }
        rl.len = (uint8_t)maxl;
        return;
    }
    rl.len = len;
    int lo = 127, hi = 0;
    for (int s = 0; s < len; s++)
        for (int k = 0; k < BM_EVENTS; k++) {
            const bm_event *e = bm_evc(&a->pat, t, s, k);
            if (bm_event_empty(e)) continue;
            if (e->note < lo) lo = e->note;
            if (e->note > hi) hi = e->note;
        }
    if (lo > hi) { lo = a->last_note[t] - 6; hi = a->last_note[t] + 6; }
    while (hi - lo < 11) { hi++; if (hi - lo < 11) lo--; }       /* una octava como mínimo */
    if (hi - lo > 35) lo = hi - 35;                              /* tres como mucho */
    rl.lo = (uint8_t)bm_clampi(lo, 0, 127); rl.hi = (uint8_t)bm_clampi(hi, 0, 127);
}

/* ¿esta altura suena ahora en el canal (desde sus pasos o una tecla)? */
static bool roll_sounding(const bm_app *a, int t, int note)
{
    if (t >= BM_TR_TRACKS)
        for (int k = 0; k < BM_GATES; k++) if (a->ctx.gate[t - BM_TR_TRACKS][k].ticks && a->ctx.gate[t - BM_TR_TRACKS][k].note == note) return true;
    for (int k = 0; k < BM_KEYS; k++)
        if (a->keys_down[k] && a->key_trk[k] == t)
            for (int i = 0; i < a->key_nn[k]; i++) if (a->key_notes[k][i] == note) return true;
    return false;
}

/* page >= 0: solo esa página de 16 pasos (las máquinas: cada 16 pasos, una página); -1: el loop entero */
static void draw_seq_roll(bm_gfx *g, const bm_app *a, int t, int y0, int y1, bool win, int page)
{
    if (!gfx_strip_hit(g, y0 - 2, y1 - y0 + 2)) return;          /* el corchete va 2 filas arriba */
    static uint32_t lf;                                          /* el reparto, una vez por cuadro */
    if (lf != g->frame) { lf = g->frame; roll_layout(a, t); }
    bool grid = bm_is_grid(&a->pat, t);
    uint16_t col = bm_track_color(t);
    int lo = rl.lo, hi = rl.hi;
    int R = grid ? rl.n : hi - lo + 1, L = rl.len ? rl.len : 16, H = y1 - y0;
    if (R < 1) R = 1;
    int rh = bm_clampi(H / R, 2, 12), top = y0 + (H - R * rh) / 2, x0 = 15, W = 239 - x0;
    int spb = BM_BAR_TICKS / bm_speed_tps[a->pat.trk[t].speed % SPD_COUNT];
    int ps = bm_app_track_step(a, t, grid ? (rl.n ? rl.lane[0] : 0) : -1);
    bool red = a->rec && a->rec_steps;
    int v0 = 0, VL = L;                                          /* los pasos que se ven */
    if (page >= 0) { v0 = page * 16; VL = 16; win = false; }
    int v1 = v0 + VL < L ? v0 + VL : L;
#define RX(s) (x0 + ((s) - v0) * W / VL)
    /* el fondo: los 16 pasos de las blancas en gris (con su corchete), compases y tiempos */
    if (win) {
        int p0 = a->step_page * 16, p1 = p0 + 16 > L ? L : p0 + 16;
        gfx_fill(g, RX(p0), top, RX(p1) - RX(p0), R * rh, C_DDGREY);
        gfx_hline(g, RX(p0), top - 2, RX(p1) - RX(p0) + 1, C_WHITE);
        gfx_hline(g, RX(p0), top + R * rh + 1, RX(p1) - RX(p0) + 1, C_WHITE);
        gfx_vline(g, RX(p0), top - 2, 2, C_WHITE); gfx_vline(g, RX(p1), top - 2, 2, C_WHITE);
    }
    if (v1 < v0 + VL) gfx_fill(g, RX(v1), top, RX(v0 + VL) - RX(v1), R * rh, C_DDGREY);   /* después del largo */
    for (int s = v0; s <= v1; s++) {
        uint16_t c = s % spb == 0 ? C_DGREY : s % 4 == 0 ? C_DDGREY : 0;
        if (c) gfx_vline(g, RX(s), top, R * rh, c);
    }
    if (ps >= v0 && ps < v1) gfx_vline(g, RX(ps), top, R * rh, C_ORANGE);   /* el cabezal */
    for (int r = 0; r < R; r++) {
        int y = top + r * rh;
        if (!gfx_strip_hit(g, y, rh)) continue;
        if (grid) {                                              /* el teclado: el nombre del instrumento, destella al sonar */
            int l = rl.lane[r];
            bool fl = a->now < a->lane_flash[t][l], mu = (bm_trk_trc(&a->pat, t)->mute >> l) & 1;
            if (fl) gfx_fill(g, 0, y, 14, rh - 1, col);
            if (rh >= 6) {
                char nm[5]; snprintf(nm, sizeof nm, "%.3s", T(bm_lane_name(a, t, l)));
                gfx_small(g, 1, y + (rh - 5) / 2, nm, fl ? C_BLACK : mu ? C_RED : l == rl.sel ? C_WHITE : C_GREY);
            }
            const bm_tr *tr = bm_trk_trc(&a->pat, t);
            int ll = tr->lane[l].len ? tr->lane[l].len : 16;
            for (int s = v0; s < v1; s++) {
                int sp = s % ll;
                uint8_t v = tr->st[l][sp];
                if (!(v & ST_ON)) continue;
                bool mine = red && ((a->rec_steps >> (s % 64)) & 1) && ((a->rec_lanes >> l) & 1);
                bool gh = t == 0 && !(v & ST_ACC) && bm_tr_ghost(tr, l, sp);
                uint16_t c = mine ? C_RED : mu ? C_DGREY : (v & ST_ACC) ? C_WHITE : gh ? dim(col) : s >= ll ? dim(col) : col;
                int xa = RX(s) + 1, xb = RX(s + 1) - 1;
                int bh = rh > 3 ? rh - 2 : rh - 1;
                if (gh && bh > 2) gfx_fill(g, xa, y + 1 + bh / 2, xb > xa ? xb - xa : 1, bh - bh / 2, c);
                else gfx_fill(g, xa, y + 1, xb > xa ? xb - xa : 1, bh, c);
            }
            continue;
        }
        int note = hi - r;                                       /* el teclado vertical */
        int pc = note % 12;
        bool blk = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10, on = roll_sounding(a, t, note);
        gfx_fill(g, 0, y, blk ? 9 : 14, rh - (rh > 2), on ? col : page >= 0 && mach_steps(a) && !mach_chords(a) && note == mach_step_note(a) ? C_CYAN : blk ? C_DGREY : C_GREY);
        if (pc == 0 && rh >= 5) gfx_hline(g, x0, y + rh - 1, W, C_DDGREY);   /* cada Do */
    }
    if (!grid) {                                                 /* las notas */
        for (int s = 0; s < L; s++)
            for (int k = 0; k < BM_EVENTS; k++) {
                const bm_event *e = bm_evc(&a->pat, t, s, k);
                if (bm_event_empty(e) || e->note > hi || e->note < lo) continue;
                int y = top + (hi - e->note) * rh;
                if (!gfx_strip_hit(g, y, rh)) continue;
                int l = e->len & BM_LEN_MASK;
                if (l < 1) l = 1;
                if (s >= v0 + VL || s + l <= v0) continue;       /* fuera de la página */
                int xa = RX(s) + e->micro * (W / VL) / 24, xb = RX(s + l) - 1;
                if (e->len & BM_LEN_TIE) xb += 2;
                else if (e->gate && e->gate < BM_GATE_REP) xb = RX(s + l - 1) + (RX(s + l) - RX(s + l - 1)) * e->gate / 100 - 1;
                if (xb > 239) xb = 239;
                if (xa < x0) xa = x0;
                bool mine = red && ((a->rec_steps >> s) & 1);
                uint16_t c = mine ? C_RED : e->vel >= BM_VEL_ACC ? C_WHITE : ((e->len & BM_LEN_TIE) || l > 1) ? C_GREEN : col;
                if (e->vel <= BM_VEL_GHOST) gfx_rect(g, xa, y, xb > xa ? xb - xa : 1, rh, c);
                else gfx_fill(g, xa, y, xb > xa ? xb - xa : 1, rh - (rh > 3), c);
                for (int r = 1, nr = bm_ev_reps(e); r < nr; r++) gfx_vline(g, xa + r * (W / VL) / nr, y, rh, C_BLACK);   /* REPEAT */
            }
        if (page < 0 && a->held_step >= 0 && a->held_long && a->held_step < L) gfx_rect(g, RX(a->held_step) - 1, top, RX(a->held_step + 1) - RX(a->held_step) + 2, R * rh, C_YELLOW);
    }
    if (page >= 0 && (mach_step_mode(a) || mach_steps(a))) {     /* el paso del cursor: el que se escribe o se eligió */
        int cs = a->bx.step % L;
        if (cs >= v0 && cs < v1) {
            gfx_rect(g, RX(cs), top - 2, RX(cs + 1) - RX(cs) + 1, R * rh + 4, C_YELLOW);
            gfx_rect(g, RX(cs) + 1, top - 1, RX(cs + 1) - RX(cs) - 1, R * rh + 2, C_YELLOW);
        }
    }
#undef RX
}

/* V_MACH SEQ: la página de 16 pasos que se ve: la del cabezal sonando, la del cursor parado */
static int mach_roll_page(const bm_app *a, int t) { (void)t; return mach_view_page(a); }

/* PLAY/REC: el canal del cursor en PIANO ROLL; el teclado lo toca (y, con REC, lo sobregraba) */
static void draw_sloop(bm_gfx *g, const bm_app *a)
{
    int t = a->track;
    if (gfx_strip_hit(g, 25, 10)) {
        char b[32];
        gfx_fill(g, 0, 25, BM_LCD_W, 10, a->rec ? C_RED : C_DGREY);
        snprintf(b, sizeof b, TF("%s T%d %s"), a->rec ? "REC" : "PLAY", app_pos(t) + 1, bm_track_name(a, t));
        gfx_text(g, 4, 26, b, C_BLACK, 1);
        if (app_kind(a, t) == KIND_NOTE) snprintf(b, sizeof b, a->oct > 0 ? "OCT +%d" : "OCT %d", a->oct);   /* el snprintf del SDK no tiene %+d */
        else if (bm_is_tr(&a->pat, t))                       /* batería: OCT sostenidos = golpes suaves / fuertes */
            snprintf(b, sizeof b, "%s", T(bm_gesture_is_down(&a->ges, BTN_OCT_UP) ? "HARD" : bm_gesture_is_down(&a->ges, BTN_OCT_DN) ? "SOFT" : "OCT- SOFT  OCT+ HARD"));
        else b[0] = 0;
        gfx_text_r(g, 236, 26, b, C_BLACK, 1);
    }
    draw_seq_roll(g, a, t, 39, VB, false, -1);
}

/* GLO del mezclador > SELECT MACHINE: T1 y T2 fijos; en T3-T6, ALGORITHM elige (2 s en una la carga) */
static void mach_list(bm_gfx *g, const bm_app *a, int y0, int rh);

static void draw_glo(bm_gfx *g, const bm_app *a)
{
    char b[30];
    static const char *const PG[BM_GLO_PAGES] = {"SELECT MACHINE", "TEMPO AND SCALE", "MASTER FX", "TAPE AND COMP"};
    if (gfx_strip_hit(g, 25, 10)) {
        gfx_fill(g, 2, 25, gfx_small_w("GLO") + 4, 9, C_CYAN);
        gfx_small(g, 4, 27, "GLO", C_BLACK);
        snprintf(b, sizeof b, "%s %d/%d", T(PG[a->glo_page % BM_GLO_PAGES]), a->glo_page % BM_GLO_PAGES + 1, BM_GLO_PAGES);
        gfx_small(g, 236 - gfx_small_w(b), 27, b, C_WHITE);
    }
    if (a->glo_page) {                                            /* TEMPO / MASTER FX: las cuatro perillas en lista */
        mach_list(g, a, 40, 38);
        return;
    }
    for (int n = 0; n < BM_TRACKS; n++) {
        int t = BM_ORDER[n], y = PY + 2 + n * 13;
        if (!gfx_strip_hit(g, y, 13)) continue;
        bool sel = t == a->track, fixed = app_fixed(t);
        uint16_t col = bm_track_color(t);
        if (sel) { gfx_fill(g, 0, y, BM_LCD_W, 12, C_DDGREY); gfx_fill(g, 0, y, 2, 12, C_CYAN); }
        snprintf(b, sizeof b, "T%d", n + 1);
        gfx_text(g, 6, y + 2, b, fixed ? C_GREY : col, 1);
        int e = sel && a->mach_trk == t ? a->mach_sel : a->pat.trk[t].engine;
        int other = fixed ? -1 : bm_machine_conflict(&a->pat, t, e);
        bool pending = sel && a->mach_trk == t && e != a->pat.trk[t].engine;
        snprintf(b, sizeof b, pending ? "< %s >" : "%s", bm_engine_names[e % ENG_COUNT]);
        gfx_text(g, 28, y + 2, b, fixed ? C_GREY : other >= 0 ? C_DGREY : sel ? C_WHITE : C_GREY, 1);
        if (fixed) gfx_small(g, 236 - gfx_small_w("FIXED"), y + 3, "FIXED", C_DGREY);
        else if (other >= 0) { snprintf(b, sizeof b, TF("ON T%d"), app_pos(other) + 1); gfx_small(g, 236 - gfx_small_w(b), y + 3, b, C_GREY); }
        else if (pending && a->mach_arm == 1) {
            uint32_t dt = a->now - a->mach_t0;
            unsigned left = dt >= BM_MACH_MS ? 0 : (unsigned)(BM_MACH_MS - dt + 99) / 100;
            snprintf(b, sizeof b, TF("LOAD IN %u.%u S"), left / 10, left % 10);
            gfx_small(g, 236 - gfx_small_w(b), y + 3, b, C_YELLOW);
            gfx_fill(g, 2, y + 11, (int)(dt >= BM_MACH_MS ? 236 : dt * 236u / BM_MACH_MS), 1, C_WHITE);
        } else if (!pending) gfx_small(g, 236 - gfx_small_w(bm_machine_origin(e)), y + 3, bm_machine_origin(e), C_DGREY);
    }
}


/* ------------------------------------------------------------ globales */
enum { SYS_ROWS = 15 };
static void sys_val(const bm_app *a, int i, char *v, int cap)
{
    const bm_settings *s = &a->set;
    size_t n = (size_t)cap;
    static const char *const TH[4] = {"NEON", "STUDIO", "AMBER", "DAYLIGHT"};
    switch (i) {
    case 0: snprintf(v, n, "%s", s->clock ? "EXTERNAL" : "INTERNAL"); break;
    case 1: snprintf(v, n, "%s", s->sync_mode ? "SPLIT L/R" : "STEREO"); break;
    case 2: snprintf(v, n, "%d PPQN", s->sync_ppqn); break;
    case 3: snprintf(v, n, "%d MS", s->sync_lat); break;
    case 4: snprintf(v, n, "%s", s->autosave ? "ON" : "OFF"); break;
    case 5: snprintf(v, n, "%s", s->led_dim == 0 ? "OFF" : (s->led_dim == 1 ? "DIM" : "MEDIUM")); break;
    case 6: snprintf(v, n, "%s", s->fast_lcd ? "ON (TEST)" : "OFF"); break;
    case 7: snprintf(v, n, "%s", s->dual_core ? "ON (TEST)" : "OFF"); break;
    case 8: {
        int nt = 0; for (int k = 0; k < BM_TAKES; k++) nt += a->take[k].valid;
        unsigned fs = (unsigned)(bm_takes_free(a->take) * 10u / BM_SMP_RATE);
        snprintf(v, n, TF("%d+%d, FREE %u.%uS"), nt, bm_snaps_user_n(), fs / 10, fs % 10);
        break;
    }
    case 9: snprintf(v, n, "%s", bm_lang_name()); break;
    case 11: snprintf(v, n, "%s", TH[s->theme & 3]); break;
    case 12: snprintf(v, n, "%s", s->clk_320 ? "320 MHZ" : "360 MHZ"); break;
    case 13: snprintf(v, n, "%s", s->midi_pc ? "ON" : "OFF"); break;
    case 14:
        if (s->midi_learn) snprintf(v, n, "WAIT M%d", (a->learn_slot & 3) + 1);
        else snprintf(v, n, "CC %d", s->cc_map[a->learn_slot & 3]);
        break;
    default: snprintf(v, n, "%s", BM_VERSION_STR); break;
    }
}

static void draw_system(bm_gfx *g, const bm_app *a)
{
    enum { NR = SYS_ROWS };
    char v[20];
    static const char *const L[NR] = {"CLOCK", "SYNC OUT", "SYNC PPQN", "SYNC LATENCY", "AUTOSAVE", "IDLE LEDS", "FAST SCREEN", "TWO CORES",
                                      "TAKES+SOUNDS", N_("LANGUAGE"), "VERSION", "THEME", "CPU CLOCK", "MIDI PC", "MIDI LEARN"};
    enum { FIT = 8 };                                            /* las que caben sobre las perillas: la lista sigue a la elegida */
    int top = a->menu_row >= FIT ? a->menu_row - FIT + 1 : 0;
    for (int i = top; i < BM_SYS_VIS && i < top + FIT; i++) {
        int r = BM_SYS_ROWS[i], y = 28 + (i - top) * 13;
        if (!gfx_strip_hit(g, y, 13)) continue;
        sys_val(a, r, v, sizeof v);
        row(g, y, i == a->menu_row, T(L[r]), v);
    }
}

static void draw_save(bm_gfx *g, const bm_app *a)
{
    char r0[24], r1[24], r4[24];
    snprintf(r0, sizeof r0, "A%02d", a->ctx.st.pattern + 1);
    snprintf(r1, sizeof r1, "A%02d", a->save_target + 1);
    snprintf(r4, sizeof r4, "%d", bm_pattern_count_events(&a->pat));
    header(g, "SAVE", a->dirty ? "UNSAVED" : "SAVED", C_WHITE);
    row(g, 50, a->save_row == 0, "SAVE", r0);
    row(g, 66, a->save_row == 1, "SAVE AS", r1);
    row(g, 82, a->save_row == 2, a->clear_armed ? "CLEAR? SAVE AGAIN" : "CLEAR PATTERN", NULL);
    (void)r4;
    gfx_small(g, 4, 122, a->ctx.st.playing ? "ONLY WHEN STOPPED (CUTS AUDIO)" : "ONLY WHEN STOPPED - SAVE 2 S: QUICK SAVE", a->ctx.st.playing ? C_ORANGE : C_GREY);
}

/* ------------------------------------------------------------ el sonido de la batería (ENV y EDIT) */
/* El instrumento elegido y su golpe dibujado (como en 0.9): la onda espejada que dura lo que DECAY y
 * oscila con TUNE sobre el tono del modelo. Se calcula solo cuando cambia (expf y sinf por x). */
#define HIT_W 228
static int16_t hit_y[HIT_W];
static uint8_t hit_key[4];
static int hit_hz;

static void hit_seg(bm_gfx *g, int xa, int ya, int xb, int yb, uint16_t c)
{
    if ((ya > yb ? ya : yb) < g->cy0 || (ya < yb ? ya : yb) >= g->cy1) return;
    gfx_line(g, xa, ya, xb, yb, c);
}

static void draw_hit(bm_gfx *g, const bm_app *a, int y0, int h)
{
    int t = a->track, lane = a->sel_lane[t] & 15;
    const bm_lane *ln = &bm_trk_trc(&a->pat, t)->lane[lane];
    int model = ln->model % DRM_COUNT;
    uint16_t col = bm_track_color(t);
    char b[32];
    if (gfx_strip_hit(g, y0, 9)) {
        snprintf(b, sizeof b, "%d %s - %s", lane + 1, T(bm_lane_name(a, t, lane)), T(bm_drm_names[model]));
        gfx_text(g, 4, y0, b, C_WHITE, 1);
    }
    int x0 = 6, wy = y0 + 13, wh = h - 13, mid = wy + wh / 2;
    if (!gfx_strip_hit(g, wy - 2, wh + 4)) return;
    gfx_rect(g, x0 - 2, wy - 2, HIT_W + 4, wh + 4, C_DDGREY);
    gfx_hline(g, x0, mid, HIT_W, C_DDGREY);
    int dec = 6 + ln->decay * (HIT_W - 12) / 127, n = dec < HIT_W ? dec : HIT_W;
    const uint8_t key[4] = {(uint8_t)model, ln->tune, (uint8_t)dec, (uint8_t)wh};
    if (memcmp(key, hit_key, sizeof key)) {
        memcpy(hit_key, key, sizeof key);
        float hz = (float)bm_drm_base_hz[model] * exp2f((float)(ln->tune - 64) * 0.375f / 12.0f);
        for (int x = 0; x < n; x++)
            hit_y[x] = (int16_t)(sinf((float)x * 0.12f * hz / 300.0f) * expf(-4.0f * (float)x / (float)dec) * (float)(wh / 2 - 3));
        hit_hz = (int)(hz + 0.5f);
    }
    for (int x = 1; x < n; x++) {
        hit_seg(g, x0 + x - 1, mid - hit_y[x - 1], x0 + x, mid - hit_y[x], col);
        hit_seg(g, x0 + x - 1, mid + hit_y[x - 1], x0 + x, mid + hit_y[x], dim(col));
    }
    snprintf(b, sizeof b, "%d HZ", hit_hz);
    gfx_small(g, x0 + HIT_W - gfx_small_w(b) - 2, wy + 2, b, C_GREY);
}

/* ------------------------------------------------------------ capas: lo que hace cada tecla */
/* ACENTOS y REPETIR: los pasos del compás del instrumento elegido, cada uno encima de su blanca
 * (mismo ancho que la franja de teclas), para ver qué paso estás tocando. Con golpe: el color del
 * canal; con acento (o repetición): blanco (o amarillo) y su marca; el que suena, subrayado. */
static void draw_steps_ref(bm_gfx *g, const bm_app *a, int y0)
{
    int t = a->track, lane = a->sel_lane[t] & 15;
    const bm_tr *tr = bm_trk_trc(&a->pat, t);
    uint16_t col = bm_track_color(t);
    int len = tr->lane[lane].len, rep = a->layer == L_REP;
    char b[24];
    if (gfx_strip_hit(g, y0, 9)) {
        snprintf(b, sizeof b, "%d %s", lane + 1, T(bm_lane_name(a, t, lane)));
        gfx_text(g, 9, y0, b, col, 1);
        snprintf(b, sizeof b, TF("BAR %d/%d"), a->step_page + 1, (len + 15) / 16);
        gfx_text_r(g, 231, y0, b, C_GREY, 1);
    }
    /* los otros instrumentos de la página en gris, una línea fina cada uno: para acentuar sabiendo
     * dónde caen el bombo o la caja (pedido del usuario 2026-10-21) */
    int base = (lane / 8) * 8, gy = y0 + 11;
    for (int i = 0; i < 8; i++) {
        int l = base + i, ry = gy + i * 3;
        if (l == lane || !gfx_strip_hit(g, ry, 2)) continue;
        int ll = tr->lane[l].len ? tr->lane[l].len : 16;
        for (int w = 0; w < 16; w++) {
            int s = a->step_page * 16 + w;
            if (s < ll && (tr->st[l][s] & ST_ON)) gfx_fill(g, 9 + w * 14, ry, 11, 2, C_DGREY);
        }
    }
    int y = gy + 26, h = 22;
    if (!gfx_strip_hit(g, y, h + 3)) return;
    int ps = bm_app_track_step(a, t, lane);
    for (int w = 0; w < 16; w++) {
        int s = a->step_page * 16 + w, x = 8 + w * 14;
        if (s >= len) { gfx_fill(g, x + 6, y + h / 2, 2, 2, C_DDGREY); continue; }
        uint8_t v = tr->st[lane][s];
        int rat = (v & ST_FLAM) ? 4 : (v & ST_RAT_MASK) >> ST_RAT_SH;
        bool on = (v & ST_ON) != 0, mark = on && (rep ? rat != 0 : (v & ST_ACC) != 0);
        if (on) gfx_fill(g, x, y, 13, h, mark ? (rep ? C_YELLOW : C_WHITE) : dim(col));
        else gfx_rect(g, x, y, 13, h, w % 4 == 0 ? C_DGREY : C_DDGREY);
        snprintf(b, sizeof b, "%d", s + 1);
        gfx_small(g, x + (13 - gfx_small_w(b)) / 2 + 1, y + 3, b, mark ? C_BLACK : on ? C_WHITE : C_DGREY);
        if (mark) {
            static const char *const R[5] = {"", "X2", "X3", "X4", "FL"};
            const char *m = rep ? R[rat] : "A";
            gfx_small(g, x + (13 - gfx_small_w(m)) / 2 + 1, y + 13, m, C_BLACK);
        }
        if (s == ps) gfx_fill(g, x, y + h + 1, 13, 2, C_ORANGE);
    }
}

/* LENGTH AND SPEED (Slicer): los 8 pads de la página, cada uno con su largo (una barra de 1 a 64
 * pasos, con los compases marcados); el elegido encendido */
static void lane_lengths(bm_gfx *g, const bm_app *a, int y0)
{
    int t = a->track, sel = a->sel_lane[t] & 15, base = (sel / 8) * 8;
    const bm_tr *tr = bm_trk_trc(&a->pat, t);
    uint16_t col = bm_track_color(t);
    int spb = BM_BAR_TICKS / bm_speed_tps[a->pat.trk[t].speed % SPD_COUNT];
    char b[12];
    for (int i = 0; i < 8; i++) {
        int l = base + i, y = y0 + i * 11, len = tr->lane[l].len ? tr->lane[l].len : 16;
        if (!gfx_strip_hit(g, y, 10)) continue;
        bool s = l == sel;
        if (s) gfx_fill(g, 4, y, 232, 10, C_DDGREY);
        if (bm_is_pads(t)) snprintf(b, sizeof b, "P%d", l + 1);
        else snprintf(b, 5, "%s", T(bm_lane_name(a, t, l)));      /* cuatro letras, como en la rejilla */
        gfx_small(g, 6, y + 3, b, s ? C_WHITE : C_GREY);
        gfx_fill(g, 27, y + 2, len * 3, 6, s ? col : dim(col));   /* 64 pasos = 192 px */
        for (int c = spb; c < BM_STEPS; c += spb) gfx_vline(g, 27 + c * 3, y + 1, 8, C_DGREY);
        snprintf(b, sizeof b, "%d", len);
        gfx_small(g, 234 - gfx_small_w(b), y + 3, b, s ? C_WHITE : C_GREY);
    }
}

/* La franja del teclado ya muestra cada tecla con su luz; el visor dice qué capa es y cómo se usa. */
static void fx_picture(bm_gfx *g, const bm_app *a, int eng, int y0, int h);
static void setup_picture(bm_gfx *g, const bm_app *a, int y0, int h);
static void draw_loop(bm_gfx *g, const bm_app *a);

/* los costados del BP-1: las rayas de un estuche de discos */
static void pad_sides(bm_gfx *g)
{
    for (int y = 24; y < BM_KEYS_Y; y++) {
        uint16_t c = (y / 8) & 1 ? bm_track_color(1) : C_WHITE;
        gfx_fill(g, 0, y, 5, 1, c); gfx_fill(g, BM_LCD_W - 5, y, 5, 1, c);
    }
}

static void draw_layer(bm_gfx *g, const bm_app *a)
{
    static char title[24];                                       /* el mapa de la capa: una vez por cuadro */
    static uint16_t col;
    static const char *h1, *h2;
    static uint32_t mf;
    if (mf != g->frame) {
        bm_keyfn K[BM_KEYS];                                     /* aquí solo hace falta el título y las ayudas */
        mf = g->frame;
        bm_app_keymap(a, K, title, sizeof title, &col, &h1, &h2);
    }
    /* el mismo aparato que las demás: fondo tibio, costados del color del canal, la barra con el nombre
     * y las filas de perillas; la de SELECT, encendida (pedido del usuario, 2026-12-24) */
    int t = a->track, sel, n = app_layer_rows(a, &sel), y = 50;
    char b[24];
    gfx_fill(g, 0, 36, BM_LCD_W, BM_KEYS_Y - 36, C_PANEL);
    if (bm_is_pads(t)) pad_sides(g);
    else {
        gfx_fill(g, 0, 24, 3, BM_KEYS_Y - 24, bm_track_color(t));
        gfx_fill(g, BM_LCD_W - 3, 24, 3, BM_KEYS_Y - 24, bm_track_color(t));
    }
    if (gfx_strip_hit(g, 25, 23)) {
        snprintf(b, sizeof b, "%d %s", (a->sel_lane[t] & 15) + 1, T(bm_lane_name(a, t, a->sel_lane[t] & 15)));
        gfx_text(g, 9, 27, b, C_WHITE, 1);
        page_tag(g, a, 232, 26, 9, C_GREY);
        gfx_fill(g, 8, 37, 224, 11, col == C_YELLOW ? C_YELLOW : C_CYAN);
        gfx_text_c(g, 120, 39, T(title), C_BLACK, 1);
    }
    static bm_legend L[3][4];                                    /* una vez por cuadro */
    static uint32_t lf;
    if (lf != g->frame) { lf = g->frame; for (int j = 0; j < n; j++) app_layer_row_legend(a, j, L[j]); }
    for (int j = 0; j < n; j++, y += 47) {
        bool on = j == sel;
        if (!gfx_strip_hit(g, y - 2, 47)) continue;
        if (j) gfx_hline(g, 10, y - 1, 220, C_DGREY);
        if (n > 1) {
            if (on) gfx_fill(g, 7, y + 16, 9, 11, C_CYAN);
            snprintf(b, sizeof b, "%s", a->layer == L_INST ? j ? "2" : "1" : j == 0 ? "A" : j == 1 ? "B" : "M");
            gfx_text(g, 9, y + 18, b, on ? C_BLACK : C_DGREY, 1);
        }
        for (int k = 0; k < 4; k++) {
            int cx = 36 + k * 56;
            const char *nm = T(L[j][k].name), *v = T(L[j][k].val);
            uint16_t nc = on ? C_WHITE : C_GREY, vc = on ? bm_knob_color(k) : C_GREY;
            if (gfx_text_w(nm, 1) <= 55) gfx_text_c(g, cx, y + 1, nm, nc, 1); else gfx_small(g, cx - gfx_small_w(nm) / 2, y + 2, nm, nc);
            knob(g, cx, y + 21, 10, L[j][k].pct, bm_knob_color(k), on);
            if (gfx_text_w(v, 1) <= 55) gfx_text_c(g, cx, y + 37, v, vc, 1); else gfx_small(g, cx - gfx_small_w(v) / 2, y + 38, v, vc);
        }
    }
    /* debajo, lo que la página toca */
    if (a->layer == L_LEN) lane_lengths(g, a, 101);
    else if (a->layer == L_LOOP) draw_loop(g, a);
    else if (a->layer == L_MUTE) lane_pads(g, a, t, 101, 22);
    else if (a->layer == L_INST) draw_hit(g, a, 147, 43);
    else if (a->layer == L_ACC || a->layer == L_REP || a->layer == L_EUC) draw_steps_ref(g, a, 113);
    else if (a->layer == L_FX) fx_picture(g, a, a->pat.trk[t].engine, 120, 44);
    else if (a->layer == L_GLO) setup_picture(g, a, 100, 90);
}

/* ------------------------------------------------------------ recuadro, pregunta, overlay, toast */
/* ALGORITHM en INSTR (batería): el instrumento al que vas */
static void draw_box(bm_gfx *g, const bm_app *a)
{
    int t = a->track;
    if (!gfx_strip_hit(g, 50, 70)) return;
    gfx_fill(g, 40, 50, 160, 68, C_BLACK);
    gfx_rect(g, 40, 50, 160, 68, bm_track_color(t));
    gfx_rect(g, 41, 51, 158, 66, bm_track_color(t));
    char b[24];
    snprintf(b, sizeof b, "%d", a->box_lane + 1);
    gfx_text_c(g, 120, 58, b, bm_track_color(t), 4);
    const bm_lane *ln = &bm_trk_trc(&a->pat, t)->lane[a->box_lane & 15];
    if (bm_is_pads(t)) {                                         /* un pad del Slicer: su toma */
        char tk[16];
        if (bm_pad_ok(&a->pat.pad[a->box_lane & 15])) bm_app_src_name(a, a->pat.pad[a->box_lane & 15].src, tk, sizeof tk);
        else snprintf(tk, sizeof tk, "%s", T("EMPTY"));
        snprintf(b, sizeof b, "%s - %s", T(bm_lane_name(a, t, a->box_lane)), tk);
    } else snprintf(b, sizeof b, "%s - %s", T(bm_lane_name(a, t, a->box_lane)), T(bm_drm_short[ln->model % DRM_COUNT]));
    gfx_text_c(g, 120, 92, b, C_WHITE, 1);
    int left = (int)(a->box_until - a->now);
    int w = bm_clampi(left * 140 / 400, 0, 140);
    gfx_fill(g, 50, 108, 140, 3, C_DGREY);
    gfx_fill(g, 50, 108, 140 - w, 3, bm_track_color(t));
}

/* K1-K4: una línea con el nombre y el valor en la fila de arriba (pestañas o título), sin tapar la
 * rejilla ni el paso sostenido; el dial de abajo ya marca cuál giró. */
static void draw_overlay_line(bm_gfx *g, const bm_app *a)
{
    const bm_overlay *o = &a->ov;
    bool tall = a->view == V_SAVE;
    int h = tall ? 21 : 11;                                      /* también tapa el título grande de esas pantallas */
    if (!gfx_strip_hit(g, 24, h)) return;
    gfx_fill(g, 0, 24, BM_LCD_W, h, C_BLACK);
    int y = 24 + (h - 7) / 2;
    gfx_text(g, 4, y, o->title, o->color, 1);
    int x = 236;
    if (o->unit[0]) x -= gfx_text_r(g, x, y, o->unit, C_GREY, 1) + 4;
    gfx_text_r(g, x, y, o->val, C_WHITE, 1);
    gfx_fill(g, 0, 24 + h - 1, BM_LCD_W, 1, C_DDGREY);
    gfx_fill(g, 0, 24 + h - 1, o->pct * BM_LCD_W / 255, 1, o->color);
}

static void draw_overlay(bm_gfx *g, const bm_app *a)
{
    const bm_overlay *o = &a->ov;
    if (o->knob >= ENC_K1 + 1 && o->knob <= ENC_K4 + 1 && !o->beat) { draw_overlay_line(g, a); return; }
    if (!gfx_strip_hit(g, 46, 84)) return;
    gfx_fill(g, 12, 46, 216, 84, C_BLACK);
    gfx_rect(g, 12, 46, 216, 84, o->color);
    gfx_rect(g, 13, 47, 214, 82, o->color);
    grid(g, 16, 50, 208, 76, 6);
    gfx_text(g, 20, 52, o->title, C_GREY, 1);
    if (o->knob) {                                               /* la perilla grande que se giró, en la esquina */
        static const char *const KN[ENC_COUNT] = {"SELECT", "ALGORITHM", "K1", "K2", "K3", "K4", "PRESETS"};
        gfx_small(g, 222 - gfx_small_w(KN[(o->knob - 1) % ENC_COUNT]), 53, KN[(o->knob - 1) % ENC_COUNT], o->color);
    }
    int w = gfx_text(g, 20, 68, o->val, C_WHITE, gfx_text_w(o->val, 3) > 196 ? 2 : 3);
    if (o->unit[0]) gfx_text(g, 26 + w, 78, o->unit, C_GREY, 2);
    if (o->beat) {                                               /* el beat, en el color del tempo */
        const bm_status *st = &a->ctx.st;
        int cur = st->playing ? (int)((st->btick / BM_PPQN) % 4) : -1;
        for (int i = 0; i < 4; i++) gfx_fill(g, 20 + i * 51, 108, 47, 12, i == cur ? o->color : dim(dim(o->color)));
        return;
    }
    gfx_fill(g, 20, 110, 200, 8, C_DGREY);
    gfx_fill(g, 20, 110, o->pct * 200 / 255, 8, o->color);
    if (o->ghost != 255) gfx_fill(g, 19 + o->ghost * 200 / 255, 106, 2, 16, C_WHITE);
}

static void draw_toast(bm_gfx *g, const bm_app *a)
{
    if (!gfx_strip_hit(g, 118, 16)) return;
    gfx_fill(g, 0, 118, BM_LCD_W, 16, C_DGREY);
    gfx_hline(g, 0, 118, BM_LCD_W, C_CYAN);
    gfx_text_c(g, 120, 122, a->toast, C_WHITE, 1);
}

/* ------------------------------------------------------------ BX-7 (V_MACH): el FM-1 de fábrica, con nuestra cara */

/* La topología del algoritmo como en una DX7: portadoras abajo, moduladores encima, la realimentación
 * como un lazo; cada operador con su nivel (la barra blanca) y abajo las relaciones de frecuencia. */
static void draw_fm(bm_gfx *g, const bm_app *a, int t, int x0, int y0, int w, int h, int sel)
{
    if (!gfx_strip_hit(g, y0, h + 1)) return;
    static struct { uint32_t frame; int t, alg, bx[6], by[6]; uint8_t p[BM_FM_PATCH], car, mods[6]; int8_t fb[2]; } L;
    if (L.frame != g->frame || L.t != t) {
        L.frame = g->frame; L.t = t;
        uint8_t *p = L.p, *mods = L.mods;
        bm_fm_patch_of(&a->pat, t, NULL, p);
        int alg = L.alg = p[BM_FM_ALG] & 31;
        uint8_t car = L.car = bm_fm_carriers(alg);
        bm_fm_alg_graph(alg, mods, L.fb);
        int depth[6] = {0, 0, 0, 0, 0, 0}, maxd = 0;
        for (int it = 0; it < 6; it++)
            for (int i = 0; i < 6; i++)
                for (int j = 0; j < 6; j++)
                    if (mods[j] & (1u << i)) if (depth[i] < depth[j] + 1) depth[i] = depth[j] + 1;
        for (int i = 0; i < 6; i++) if (depth[i] > maxd) maxd = depth[i];
        float cx[6]; int placed[6] = {0, 0, 0, 0, 0, 0}, col = 0;
        for (int pass = 0; pass < 2; pass++)
            for (int op = 1; op <= 6; op++) {
                int i = 6 - op;
                if (placed[i]) continue;
                bool carrier = (car >> i) & 1;
                if (pass == 0 && !carrier) continue;
                int tgt = -1;
                for (int j = 0; j < 6; j++) if (mods[j] & (1u << i)) { tgt = j; break; }
                if (tgt >= 0 && placed[tgt]) {
                    int sib = 0;
                    for (int k = 0; k < 6; k++) if (k != i && placed[k] && (mods[tgt] & (1u << k))) sib++;
                    cx[i] = cx[tgt] + (float)sib;
                    if (sib) { cx[i] = (float)col; col++; }
                } else { cx[i] = (float)col; col++; }
                placed[i] = 1;
            }
        int ncol = col > 0 ? col : 1;
        float cw = (float)(w - 8) / (float)ncol;
        int rh = (h - 18) / (maxd + 1);
        if (rh > 22) rh = 22;
        for (int i = 0; i < 6; i++) {
            L.bx[i] = x0 + 4 + (int)(cx[i] * cw + cw / 2.0f) - 9;
            L.by[i] = y0 + h - 18 - depth[i] * rh - 12;
        }
    }
    const uint8_t *p = L.p, *mods = L.mods, car = L.car;
    const int8_t *fb = L.fb;
    const int *bx = L.bx, *by = L.by, alg = L.alg;
    gfx_rect(g, x0, y0, w, h, C_DDGREY);
    grid(g, x0 + 2, y0 + 2, w - 4, h - 4, 8);
    uint16_t tc = bm_track_color(t);
    for (int j = 0; j < 6; j++)
        for (int i = 0; i < 6; i++)
            if (mods[j] & (1u << i)) gfx_line(g, bx[i] + 9, by[i] + 12, bx[j] + 9, by[j], C_GREY);
    for (int i = 0; i < 6; i++) if ((car >> i) & 1) gfx_vline(g, bx[i] + 9, by[i] + 12, y0 + h - 14 - by[i] - 12, C_GREY);
    gfx_hline(g, x0 + 4, y0 + h - 14, w - 8, C_DGREY);
    if (fb[0] >= 0 && fb[1] >= 0) {
        int a0 = fb[0], a1 = fb[1];
        int xr = bx[a0] + 20;
        gfx_hline(g, bx[a0] + 18, by[a0] + 6, 4, C_ORANGE);
        gfx_vline(g, xr, by[a1] - 3, by[a0] + 6 - (by[a1] - 3) + 1, C_ORANGE);
        gfx_hline(g, bx[a1] + 9, by[a1] - 3, xr - bx[a1] - 9, C_ORANGE);
        gfx_vline(g, bx[a1] + 9, by[a1] - 3, 3, C_ORANGE);
    }
    char b[12];
    for (int i = 0; i < 6; i++) {
        const uint8_t *o = p + i * BM_FM_OP;
        bool c = (car >> i) & 1;
        int lv = o[FMO_OL] * 16 / 99;
        gfx_fill(g, bx[i], by[i], 18, 12, c ? tc : C_DGREY);
        gfx_fill(g, bx[i], by[i] + 12 - lv * 12 / 16, 2, lv * 12 / 16, C_WHITE);
        if (sel == 5 - i) gfx_rect(g, bx[i] - 2, by[i] - 2, 22, 16, C_WHITE);      /* el operador que se edita */
        snprintf(b, sizeof b, "%d", 6 - i);
        gfx_text(g, bx[i] + 7, by[i] + 3, b, c ? C_BLACK : C_WHITE, 1);
    }
    snprintf(b, sizeof b, "ALG %d", alg + 1);
    gfx_text(g, x0 + 4, y0 + h - 10, b, C_ORANGE, 1);
    snprintf(b, sizeof b, "FB %d", p[BM_FM_FB]);
    gfx_small(g, x0 + 56, y0 + h - 9, b, C_ORANGE);
    for (int i = 0; i < 6; i++) {
        const uint8_t *o = p + (5 - i) * BM_FM_OP;
        int fc = o[FMO_FC], ff = o[FMO_FF];
        if (o[FMO_MODE]) snprintf(b, sizeof b, "FX");
        else { int r100 = (fc ? fc * 100 : 50) * (100 + ff) / 100; if (r100 % 100) snprintf(b, sizeof b, "%d.%d", r100 / 100, r100 % 100 / 10); else snprintf(b, sizeof b, "%d", r100 / 100); }
        gfx_small(g, x0 + 86 + i * 24, y0 + h - 9, b, i == sel ? C_WHITE : C_GREY);
    }
}

/* una envolvente de 4 tramos (tiempos 0..1 de ancho relativo, niveles 0..1) en un recuadro */
static void env_shape(bm_gfx *g, int x0, int y0, int w, int h, const float tm[4], const float lv[4], float start, uint16_t c)
{
    if (!gfx_strip_hit(g, y0, h + 1)) return;
    gfx_rect(g, x0, y0, w, h, C_DDGREY);
    float sum = tm[0] + tm[1] + tm[2] + tm[3];
    if (sum <= 0.0f) sum = 1.0f;
    int x = x0 + 2, y = y0 + h - 2 - (int)(start * (float)(h - 4));
    for (int i = 0; i < 4; i++) {
        int nx = x + (int)(tm[i] / sum * (float)(w - 4)), ny = y0 + h - 2 - (int)(lv[i] * (float)(h - 4));
        gfx_line(g, x, y, nx, ny, c);
        x = nx; y = ny;
    }
}

/* Las cuatro perillas como una lista (GLO, ARP, LFO...): una fila por perilla, en su orden, con su
 * dial en su color, el nombre y el valor grande. Es la única vez que se dibujan (sin la franja). */
static void mach_list(bm_gfx *g, const bm_app *a, int y0, int rh)
{
    static bm_legend L[4];                                       /* una vez por cuadro, no por franja */
    static uint32_t lf;
    if (lf != g->frame) { lf = g->frame; bm_app_legend(a, L); }
    for (int k = 0; k < 4; k++) {
        int y = y0 + k * rh, h = rh - 3, cy = y + h / 2;
        if (!L[k].name[0] || !gfx_strip_hit(g, y, h)) continue;
        uint16_t kc = bm_knob_color(k);
        bool hi = a->ov.on && a->ov.enc == k;
        gfx_fill(g, 2, y, 236, h, C_DDGREY);
        if (hi) gfx_rect(g, 2, y, 236, h, kc);
        knob(g, 19, cy, 8, L[k].pct, kc, true);
        gfx_text(g, 40, cy - 3, T(L[k].name), kc, 1);
        int s = gfx_text_w(L[k].val, 2) > 236 - 110 ? 1 : 2;
        gfx_text_r(g, 233, cy - (s == 2 ? 7 : 3), L[k].val, C_WHITE, s);
    }
}

/* ------------------------------------------------------------ el dibujo de lo que se mueve
 * (2026-10-22) Debajo del panel, en el lugar que dejó la franja de perillas: la curva del filtro, la
 * forma de la onda o el contorno de la sección que se edita. */
#define PIC_X 10
#define PIC_W 220
enum { FC_LP4, FC_LP2, FC_BP, FC_HP, FC_FLAT };

/* La respuesta del filtro de 20 Hz a 20 kHz (eje logarítmico): el corte en Hz y RESO de 0 a 127. La curva se
 * calcula solo cuando cambia (powf por columna). */
static void filter_curve(bm_gfx *g, int y0, int h, float fc, int res, int type, uint16_t col)
{
    if (!gfx_strip_hit(g, y0, h + 1)) return;
    static int16_t ys[PIC_W];
    static int key[5] = {-1, -1, -1, -1, -1};
    int k[5] = {(int)fc, res, type, y0, h};
    if (memcmp(k, key, sizeof k)) {
        memcpy(key, k, sizeof k);
        float q = 0.6f + (float)res / 127.0f * 7.0f;
        for (int x = 0; x < PIC_W; x++) {
            float r = 20.0f * powf(1000.0f, (float)x / (float)(PIC_W - 1)) / fc;
            float d = sqrtf((1.0f - r * r) * (1.0f - r * r) + (r / q) * (r / q));
            float m = type == FC_HP ? r * r / d : type == FC_BP ? (r / q) / d : type == FC_FLAT ? 1.0f : 1.0f / d;
            if (type == FC_LP4) m /= sqrtf((1.0f - r * r) * (1.0f - r * r) + 2.0f * r * r);   /* y dos polos más */
            float db = 20.0f * log10f(m > 1e-6f ? m : 1e-6f);
            if (db > 18.0f) db = 18.0f;
            if (db < -42.0f) db = -42.0f;
            ys[x] = (int16_t)(y0 + 2 + (int)((18.0f - db) / 60.0f * (float)(h - 4)));
        }
    }
    int base = y0 + h - 2;
    gfx_rect(g, PIC_X - 2, y0, PIC_W + 4, h, C_DDGREY);
    for (int f = 100; f <= 10000; f *= 10) gfx_vline(g, PIC_X + (int)(log10f((float)f / 20.0f) / 3.0f * (float)(PIC_W - 1)), y0 + 1, h - 2, C_DDGREY);
    gfx_hline(g, PIC_X, y0 + 2 + (h - 4) * 18 / 60, PIC_W, C_DDGREY);   /* 0 dB */
    uint16_t fill = dim(dim(col));
    for (int x = 0; x < PIC_W; x++) {
        int y = ys[x];
        if (y < base) gfx_vline(g, PIC_X + x, y, base - y, fill);
        if (x) hit_seg(g, PIC_X + x - 1, ys[x - 1], PIC_X + x, y, col);
    }
}

/* Dos ciclos de una forma de onda (fn devuelve -1..1 para una fase 0..2: dos ciclos, para que el
 * sub de una octava abajo haga uno) */
typedef float (*wave_fn)(const bm_app *a, float ph2);
static void osc_shape(bm_gfx *g, const bm_app *a, int y0, int h, wave_fn fn, uint16_t col)
{
    if (!gfx_strip_hit(g, y0, h + 1)) return;
    int mid = y0 + h / 2, amp = h / 2 - 4, py = mid;
    gfx_rect(g, PIC_X - 2, y0, PIC_W + 4, h, C_DDGREY);
    gfx_hline(g, PIC_X, mid, PIC_W, C_DDGREY);
    for (int x = 0; x < PIC_W; x++) {
        float v = fn(a, (float)x * 2.0f / (float)PIC_W);
        int y = mid - (int)((v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v) * (float)amp);
        if (x) hit_seg(g, PIC_X + x - 1, py, PIC_X + x, y, col);
        py = y;
    }
}

static float frac1(float x) { return x - (float)(int)x; }

static float wv_303(const bm_app *a, float ph2)                 /* SAW o SQR, como el interruptor */
{
    float p = frac1(ph2);
    return (a->pat.prm[a->track][AC_WAVE] & 1) ? (p < 0.5f ? 1.0f : -1.0f) : 1.0f - 2.0f * p;
}

/* ------------------------------------------------------------ las de panel: B-MINI, BUNO-6, BITTAL */
/* un contorno (ATTACK, DECAY, SUSTAIN, RELEASE) desde sus cuatro bytes de prm */
static void env_contour(bm_gfx *g, const uint8_t *q, int y0, int h, uint16_t c)
{
    float sus = (float)q[2] / 127.0f;
    float tm[4] = {0.05f + (float)q[0] / 127.0f, 0.1f + (float)q[1] / 127.0f, 0.5f, 0.1f + (float)q[3] / 127.0f};
    float lv[4] = {1.0f, sus, sus, 0.0f};
    env_shape(g, 8, y0, 224, h, tm, lv, 0.0f, c);
}

/* lo que sale del LFO (y de la modulación) en el recuadro de abajo, x 0..1 */
float ui_lfo_at(const bm_app *a, int eng, const uint8_t *p, float x)
{
    float ph = x * 2.0f, f = ph - (float)(int)ph;
    float tri = 4.0f * fabsf(f - 0.5f) - 1.0f, sqr = f < 0.5f ? 1.0f : -1.0f;
    if (eng == ENG_BUNO) {                                         /* el Juno: triángulo, entra con su DELAY */
        float d = (float)p[BN_LDELAY] / 127.0f, r = d > 0.0f ? x / d : 1.0f;
        return tri * (r < 1.0f ? r : 1.0f);
    }
    if (eng == ENG_BITTAL) {
        switch (p[BT_LSHAPE] % BT_LSHAPES) {
        case BT_L_SIN: return sinf(ph * 6.2831853f);
        case BT_L_SAW: return 2.0f * f - 1.0f;
        case BT_L_SQR: return sqr;
        case BT_L_SH: { uint32_t r = (uint32_t)(ph * 4.0f) * 2654435761u; return (float)((r >> 24) & 255) / 127.5f - 1.0f; }
        default: return tri;
        }
    }
    if (eng == ENG_STRING || eng == ENG_MODAL || eng == ENG_PIANO) return sinf(ph * 6.2831853f);
    if (eng == ENG_ACID) return 2.0f * bm_acid_lfo_shape(p[AC_LFO_WAVE] % ACW_N, f, (uint32_t)ph) - 1.0f;
    if (eng == ENG_FM) {
        switch (a->pat.fmv[142] % 6) {
        case 0: return -tri;
        case 1: return 1.0f - 2.0f * f;
        case 2: return 2.0f * f - 1.0f;
        case 3: return sqr;
        case 4: return sinf(ph * 6.2831853f);
        default: { uint32_t r = (uint32_t)(ph * 4.0f + 1.0f) * 2654435761u; return (float)((r >> 24) & 255) / 127.5f - 1.0f; }
        }
    }
    float s3 = (float)p[MN_MIX] / 127.0f, o3p = ph * 4.0f - (float)(int)(ph * 4.0f), o3;   /* B-MINI: MOD MIX, OSC 3 y LFO */
    switch (p[MN_W3] % MN_WAVES) {
    case MN_WAVE_TRI: o3 = 4.0f * fabsf(o3p - 0.5f) - 1.0f; break;
    case MN_WAVE_SQR: o3 = o3p < 0.5f ? 1.0f : -1.0f; break;
    case MN_WAVE_WIDE: o3 = o3p < 0.3f ? 1.0f : -1.0f; break;
    case MN_WAVE_NARROW: o3 = o3p < 0.12f ? 1.0f : -1.0f; break;
    default: o3 = 2.0f * o3p - 1.0f; break;
    }
    return (1.0f - s3) * (p[MN_LWAVE] ? sqr : tri) + s3 * o3;
}

/* BITTAL: dónde va la tabla o (0..1): lo que está sonando (con el LFO, las macros y ENV 2) o, callado, FRAME */
static float bt_pos(bm_gfx *g, const bm_app *a, int o)
{
    static uint32_t seen, still, last_frame;
    if (g->frame != last_frame) {
        last_frame = g->frame;
        uint32_t sq = bm_wv_btseq;
        if (sq != seen) { seen = sq; still = 0; } else if (still < 100) still++;
    }
    return still < 8 ? bm_wv_btpos[o] : (float)a->pat.prm[a->track][o ? BT_P2 : BT_P1] / 127.0f;
}

/* La tabla o en relieve: un cuadro detrás de otro y, en blanco, el que suena. Se dibuja de adelante hacia
 * atrás guardando el horizonte de cada columna, así no hay que rellenar para tapar. */
static void bt_relief(bm_gfx *g, const bm_app *a, int o, int y0, int h, uint16_t col)
{
    if (!gfx_strip_hit(g, y0, h + 1)) return;
    gfx_rect(g, PIC_X - 2, y0, PIC_W + 4, h, C_DDGREY);
    char b[24];
    bool on = a->pat.prm[a->track][o ? BT_L2 : BT_L1] > 0;
    if (!bm_wt_ready(o)) { gfx_text(g, PIC_X + 2, y0 + 4, T("LOADING"), C_GREY, 1); return; }
    int nf = bm_wt_frames(o), n = 0, nb = 0;
    float at = bt_pos(g, a, o) * (float)(nf - 1);
    int dx = nf > 1 ? 6 : 0, dy = nf > 1 ? 4 : 0, w = PIC_W - 8 - dx * (nf - 1), amp = (h - 18 - dy * (nf - 1)) / 2, yc = y0 + h - 4 - amp;
    int16_t hz[PIC_W];
    for (int x = 0; x < PIC_W; x++) hz[x] = (int16_t)(y0 + h - 1);
    bool done = false;
    for (int f = 0; f < nf || !done; ) {
        bool me = !done && (f >= nf || at <= (float)f);      /* le toca al que suena, entre dos cuadros */
        float z = me ? at : (float)f;
        int fa = me ? (int)at : f, fb = me && fa + 1 < nf ? fa + 1 : fa;
        const int16_t *ta = bm_wt_data(o, fa, 0, &n), *tb = bm_wt_data(o, fb, 0, &nb);
        if (!ta || !tb || n <= 0 || nb != n) return;
        float ff = me ? at - (float)fa : 0.0f;
        int xs = 4 + (int)(z * (float)dx), yb = yc - (int)(z * (float)dy), py = 0;
        uint16_t c = me ? (on ? C_WHITE : C_GREY) : on ? (f < nf / 2 ? col : dim(col)) : C_DDGREY;
        if (me || (float)f != at)
            for (int x = 0; x < w; x++) {
                int i = x * n / w;
                int y = yb - (int)(((float)ta[i] + ff * (float)(tb[i] - ta[i])) * (1.0f / 32768.0f) * (float)amp);
                int ya = x && py < y ? py : y, yz = x && py > y ? py : y, X = xs + x;
                py = y;
                if (X >= PIC_W) break;
                if (yz >= hz[X]) yz = hz[X] - 1;
                if (ya <= yz) gfx_vline(g, PIC_X + X, ya, yz - ya + 1, c);
                if (y < hz[X]) hz[X] = (int16_t)y;
            }
        if (me) done = true; else f++;
    }
    int p10 = (int)((at + 1.0f) * 10.0f + 0.5f);
    if (!on) snprintf(b, sizeof b, "%s", T("OFF: RAISE LEVEL"));
    else if (nf > 1) snprintf(b, sizeof b, TF("FRAME %d.%d/%d"), p10 / 10, p10 % 10, nf);
    else snprintf(b, sizeof b, "%s", T("ONE WAVE"));
    gfx_text(g, PIC_X + 2, y0 + 3, b, on ? C_WHITE : C_ORANGE, 1);
}

/* las formas del B-MINI: un ciclo, p de 0 a 1 */
static float mini_wave(int w, float p)
{
    float saw = 1.0f - 2.0f * p, tri = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
    switch (w % MN_WAVES) {
    case MN_WAVE_TRI: return tri;
    case MN_WAVE_SHARK: return 0.5f * (tri + saw);
    case MN_WAVE_SQR: return p < 0.5f ? 1.0f : -1.0f;
    case MN_WAVE_WIDE: return p < 0.3f ? 1.0f : -1.0f;
    case MN_WAVE_NARROW: return p < 0.12f ? 1.0f : -1.0f;
    default: return saw;
    }
}

/* MIXER: los tres osciladores sumados, cada uno en su octava */
static float wv_mini(const bm_app *a, float ph2)
{
    static const uint8_t W[3] = {MN_W1, MN_W2, MN_W3}, L[3] = {MN_L1, MN_L2, MN_L3}, R[3] = {MN_R1, MN_R2, MN_R3};
    const uint8_t *q = a->pat.prm[a->track];
    float v = 0.0f, n = 0.0f;
    for (int i = 0; i < 3; i++) {
        if (!q[L[i]]) continue;
        float l = (float)q[L[i]] / 127.0f, m = q[R[i]] < 5 ? (float)(1 << q[R[i]]) * 0.5f : 0.25f;   /* LO, casi quieto */
        v += l * mini_wave(q[W[i]], frac1(ph2 * m)); n += l;
    }
    return n > 0.0f ? v / n : 0.0f;
}

/* el DCO del Juno: el pulso (con su ancho), el diente de sierra y el sub de una octava abajo, sumados */
static float wv_buno(const bm_app *a, float ph2)
{
    const uint8_t *q = a->pat.prm[a->track];
    float p = frac1(ph2), v = 0.0f, n = 0.0f;
    if (q[BN_PULSE]) { v += p < 0.5f - (float)q[BN_PWM] / 127.0f * 0.45f ? 1.0f : -1.0f; n += 1.0f; }
    if (q[BN_SAW]) { v += 1.0f - 2.0f * p; n += 1.0f; }
    if (q[BN_SUB]) { float s = (float)q[BN_SUB] / 127.0f; v += (ph2 < 1.0f ? s : -s); n += s; }
    return n > 0.0f ? v / n : 0.0f;
}

static float wv_blfo(const bm_app *a, float ph2) { return ui_lfo_at(a, ENG_BUNO, a->pat.prm[a->track], ph2 * 0.5f); }

/* el LFO: su forma y qué mueve; con AMOUNT en 0 lo dice, porque así RATE no se oye */
/* por dónde va el LFO en su dibujo (0..1: dos ciclos), a su velocidad real. Es el reloj de la pantalla: la
 * fase no es la misma que se oye (cada voz lleva la suya), salvo en la BB-303, que va con el compás. */
float ui_lfo_now(const bm_gfx *g, const bm_app *a, int eng)
{
    static float ph; static uint32_t last, lf;
    const uint8_t *p = a->pat.prm[a->track];
    if (eng == ENG_ACID) {
        uint32_t c = bm_acid_lfo_ticks[p[AC_LFO_RATE] % AC_LFO_RATES] * 2u, tk = a->ctx.st.playing ? a->ctx.st.btick : a->ctx.st.free_ticks;
        return c ? (float)(tk % c) / (float)c : 0.0f;
    }
    if (lf == g->frame) return ph;
    lf = g->frame;
    uint32_t dt = a->now - last;
    last = a->now;
    float hz;
    if (eng == ENG_FM) {                                          /* como el DX7 (third_party/msfa/lfo.cpp) */
        int r = a->pat.fmv[137], sr = r ? (165 * r) >> 6 : 1;
        hz = (float)(sr * (sr < 160 ? 11 : 11 + ((sr - 160) >> 4))) * 0.005865f;
    } else hz = bm_lfo_hz(p[eng == ENG_BUNO ? BN_LRATE : eng == ENG_BITTAL ? BT_LRATE : eng == ENG_STRING ? ST_LRATE : eng == ENG_MODAL ? MD_LRATE : eng == ENG_PIANO ? PN_LRATE : MN_LRATE]);
    if (dt < 500) ph += hz * 0.0005f * (float)dt;
    ph -= (float)(int)ph;
    return ph;
}

static void lfo_picture(bm_gfx *g, const bm_app *a, int eng, int y0, int h)
{
    if (!gfx_strip_hit(g, y0, h + 1)) return;
    static const char *const MD[MN_LDESTS] = {"PITCH", "FILTER", "BOTH"}, *const BD[BT_LDESTS] = {"PITCH", "CUTOFF", "POSITION", "LEVEL"},
        *const SD[3] = {"PITCH", "BRIGHT", "BOW"}, *const OD[3] = {"PITCH", "BRIGHT", "STRUCT"}, *const ND[PNL_N] = {"VOLUME", "PITCH", "BRIGHT"};
    const uint8_t *p = a->pat.prm[a->track];
    int amt = mach_lfo_amt(a), py = 0, mid = y0 + 12 + (h - 14) / 2, am = (h - 18) / 2;
    char b[24];
    gfx_rect(g, PIC_X - 2, y0, PIC_W + 4, h, C_DDGREY);
    for (int x = 0; x < PIC_W; x++) {
        int y = mid - (int)(ui_lfo_at(a, eng, p, (float)x / (float)PIC_W) * (float)am);
        if (x) hit_seg(g, PIC_X + x - 1, py, PIC_X + x, y, amt ? bm_track_color(a->track) : C_DDGREY);
        py = y;
    }
    if (amt) {
        float x = ui_lfo_now(g, a, eng);
        gfx_fill(g, PIC_X + (int)(x * (float)PIC_W) - 2, mid - (int)(ui_lfo_at(a, eng, p, x) * (float)am) - 2, 5, 5, C_WHITE);
        const char *to = eng == ENG_MINI ? MD[p[MN_LDEST] % MN_LDESTS] : eng == ENG_BITTAL ? BD[p[BT_LDEST] % BT_LDESTS] : eng == ENG_ACID ? bm_acid_lfo_dests[p[AC_LFO_DEST] % ACL_DESTS]
            : eng == ENG_STRING ? SD[p[ST_LDEST] % 3] : eng == ENG_MODAL ? OD[p[MD_LDEST] % 3] : eng == ENG_PIANO ? ND[p[PN_LDEST] % PNL_N] : NULL;
        if (!to) return;
        snprintf(b, sizeof b, TF("MOVES %s"), to);
    } else snprintf(b, sizeof b, "%s", T(eng == ENG_BUNO ? "OFF: RAISE TO VCF" : eng == ENG_FM ? "OFF: RAISE PMD" : "OFF: RAISE AMOUNT"));
    gfx_text(g, PIC_X + 2, y0 + 3, b, amt ? C_WHITE : C_ORANGE, 1);
}

/* FX: qué está sonando, en el orden de la cadena */
static void fx_picture(bm_gfx *g, const bm_app *a, int eng, int y0, int h)
{
    int t = a->track, w = PIC_W / (!t ? 2 : eng == ENG_ACID ? 3 : 4), x = PIC_X;
    const uint8_t *p = a->pat.prm[t];
    const char *const N[4] = {"DIST", "CHORUS", "DELAY", "REVERB"};
    const bool on[4] = {!t ? false : eng == ENG_ACID ? bm_acid_fx_on(p, ACF_OD) : bm_px_fx_on(p, eng, PXF_DIST), t && eng != ENG_ACID && bm_px_chorus(p, eng) != 0,
                        mach_send(a, t, 0) > 0, mach_send(a, t, 1) > 0};
    if (h > 40) { y0 += (h - 40) / 2; h = 40; }
    if (!gfx_strip_hit(g, y0, h)) return;
    for (int i = 0; i < 4; i++) {
        if (!t && i < 2) continue;                               /* la batería: solo los envíos */
        if (i == 1 && eng == ENG_ACID) continue;                 /* el TB-03 no tiene */
        if (on[i]) gfx_fill(g, x, y0 + 2, w - 3, h - 4, dim(bm_track_color(t)));
        gfx_rect(g, x, y0 + 2, w - 3, h - 4, on[i] ? bm_track_color(t) : C_DGREY);
        gfx_text_c(g, x + (w - 3) / 2, y0 + h / 2 - 3, T(N[i]), on[i] ? C_WHITE : C_GREY, 1);
        x += w;
    }
}

/* KEYS: las doce notas, con las de la escala encendidas y la raíz en naranja */
static void scale_picture(bm_gfx *g, const bm_app *a, int y0, int h)
{
    int root, sc = app_scale(a, a->track, &root), n = bm_scale_len(sc);
    uint16_t in = 0;
    for (int i = 0; i < n; i++) in |= (uint16_t)(1u << (bm_scale_note(root, sc, i, 0) % 12));
    if (h > 56) { y0 += (h - 56) / 2; h = 56; }
    if (!gfx_strip_hit(g, y0, h)) return;
    for (int i = 0; i < 12; i++) {
        int x = PIC_X + 3 + i * 18, blk = i == 1 || i == 3 || i == 6 || i == 8 || i == 10;
        bool on = (in >> i) & 1;
        uint16_t c = i == root % 12 ? C_ORANGE : on ? C_CYAN : C_DDGREY;
        if (on) gfx_fill(g, x, y0 + 4 + (blk ? 0 : 6), 16, h - 14, i == root % 12 ? c : dim(c));
        gfx_rect(g, x, y0 + 4 + (blk ? 0 : 6), 16, h - 14, c);
        gfx_text_c(g, x + 8, y0 + (blk ? 0 : 6) + h / 2 - 6, bm_note_names[i], !on ? C_DGREY : i == root % 12 ? C_BLACK : C_WHITE, 1);
    }
}

/* CHORDS: lo que toca cada blanca, con lo que cambian las negras sostenidas */
static void chords_picture(bm_gfx *g, const bm_app *a, int y0, int h)
{
    uint16_t col = bm_track_color(a->track);
    int bh = h / 2 - 1 > 38 ? 38 : h / 2 - 1;
    y0 += (h - 2 * bh - 2) / 2;
    for (int i = 0; i < 16; i++) {
        int x = PIC_X + 1 + i % 8 * 27, y = y0 + i / 8 * (bh + 2);
        if (!gfx_strip_hit(g, y, bh)) continue;
        uint8_t n[4];
        int id = bm_chord_id(n, mach_chord(a, i, n));
        bool dn = a->keys_down[bm_white_key(i)] != 0, on = dn || i == a->bx.cp;
        gfx_fill(g, x, y, 26, bh, dn ? col : on ? dim(C_CYAN) : C_DDGREY);
        gfx_rect(g, x, y, 26, bh, on ? C_CYAN : C_DGREY);
        gfx_text_c(g, x + 13, y + bh / 2 - 9, bm_note_names[id % 12], dn ? C_BLACK : C_WHITE, 1);
        gfx_text_c(g, x + 13, y + bh / 2 + 3, bm_chord_q[id / 12], dn ? C_BLACK : col, 1);
    }
}

/* ARP: el orden en que toca cuatro notas sostenidas, con su GATE */
static void arp_picture(bm_gfx *g, const bm_app *a, int y0, int h)
{
    static const char *const O[ARP_MODES] = {NULL, "0123", "3210", "01233210", "012321", "20313021", "0213", "0000"};
    const bm_track *tr = &a->pat.trk[a->track];
    const char *o = O[tr->arp_mode % ARP_MODES];
    gfx_rect(g, PIC_X - 2, y0, PIC_W + 4, h, C_DDGREY);
    if (!o) { gfx_text_c(g, 120, y0 + h / 2 - 3, T("ARP IS OFF: TURN MODE"), C_ORANGE, 1); return; }
    int n = (int)strlen(o);
    for (int i = 0; i < 16; i++) {
        int w = 12 * tr->arp_gate / 100;
        gfx_fill(g, PIC_X + 6 + i * 13, y0 + h - 14 - (o[i % n] - '0') * (h - 24) / 4, w < 3 ? 3 : w, 6, C_CYAN);
    }
}

/* GLO: el canal y su máquina */
static void setup_picture(bm_gfx *g, const bm_app *a, int y0, int h)
{
    char b[28];
    int t = a->track, e = app_mach_shown(a);
    snprintf(b, sizeof b, "T%d", app_pos(t) + 1);
    gfx_text_c(g, 120, y0 + h / 2 - 24, b, C_GREY, 1);
    gfx_text_c(g, 120, y0 + h / 2 - 10, bm_engine_names[a->pat.trk[t].engine % ENG_COUNT], bm_track_color(t), 2);
    if (e == a->pat.trk[t].engine) return;
    snprintf(b, sizeof b, TF("WAIT 2 S: %s"), bm_engine_names[e % ENG_COUNT]);
    gfx_text_c(g, 120, y0 + h / 2 + 14, b, C_ORANGE, 1);
}

void ui_picture(bm_gfx *g, const bm_app *a, int y0, int h)
{
    int t = a->track, eng = a->pat.trk[t].engine, s = mach_sub(a);
    const uint8_t *p = a->pat.prm[t];
    const bm_track *tr = &a->pat.trk[t];
    uint16_t col = bm_track_color(t);
    switch (a->bx.page) {
    case BXP_SCL: if (mach_chords(a)) chords_picture(g, a, y0, h); else scale_picture(g, a, y0, h); return;
    case BXP_ARP: arp_picture(g, a, y0, h); return;
    case BXP_GLO: setup_picture(g, a, y0, h); return;
    case BXP_FX: if (eng != ENG_FM) fx_picture(g, a, eng, y0, h); return;
    case BXP_ENV:
        if (eng == ENG_PIANO) { const uint8_t q[4] = {p[PN_ATK], tr->macro[1], p[PN_SUS], p[PN_DAMPER]}; env_contour(g, q, y0, h, col); }
        else if (eng != ENG_FM) env_contour(g, p + panel_row(a, s)[0].idx, y0, h, col);
        else {
            float sus = 0.25f + 0.6f * (float)tr->sustain / 127.0f, lv[4] = {1.0f, sus, sus, 0.0f};
            float tm[4] = {0.05f + (float)tr->attack / 127.0f, 0.25f + (float)tr->macro[2] / 127.0f * 0.6f, 0.6f, 0.15f + (float)tr->macro[3] / 127.0f * 0.6f};
            env_shape(g, 8, y0, 224, h, tm, lv, 0.0f, col);
        }
        return;
    default: break;
    }
    if (a->bx.page == BXP_LFO) {
        if (eng != ENG_BITTAL || !s) { lfo_picture(g, a, eng, y0, h); return; }
        static const uint8_t D[4] = {BT_M1D, BT_M2D, BT_M3D, BT_M4D}, A[4] = {BT_M1A, BT_M2A, BT_M3A, BT_M4A};
        for (int i = 0; i < 4; i++) {                         /* adónde va cada macro */
            int y = y0 + 3 + i * (h - 4) / 4, d = p[D[i]] % BTM_TARGETS, v = p[A[i]] - 64;
            char b[12];
            uint16_t c = d && v ? C_WHITE : C_DGREY;
            if (!gfx_strip_hit(g, y, 9)) continue;
            snprintf(b, sizeof b, "M%d", i + 1);
            gfx_text(g, PIC_X, y, b, bm_knob_color(i), 1);
            gfx_fill(g, PIC_X + 18, y, 64, 7, C_DDGREY);
            gfx_fill(g, PIC_X + 18, y, tr->macro[i] / 2, 7, bm_knob_color(i));
            gfx_text(g, PIC_X + 92, y, bm_btm_names[d], c, 1);
            snprintf(b, sizeof b, v > 0 ? "+%d" : "%d", v);
            gfx_text_r(g, PIC_X + PIC_W, y, b, c, 1);
        }
        return;
    }
    switch (eng) {
    case ENG_ACID: {
        char b[16];
        if (s) osc_shape(g, a, y0, h, wv_303, col);
        else filter_curve(g, y0, h, bm_acid_cut_hz(tr->macro[0]), tr->macro[1], FC_LP4, col);
        snprintf(b, sizeof b, "%s %d%%", T("ACCENT"), (tr->accent * 100 + 63) / 127);
        gfx_fill(g, 226 - gfx_text_w(b, 1), y0 + 2, gfx_text_w(b, 1) + 4, 11, C_BLACK);
        gfx_text_r(g, 228, y0 + 4, b, C_ORANGE, 1);
        return;
    }
    case ENG_FM:
        if (a->bx.page == BXP_EDIT && a->bx.edit == BXE_PIT) {    /* el pitch EG: 4 tiempos y 4 niveles */
            const uint8_t *v = a->pat.fmv + 126;
            float tm[4], lv[4];
            for (int i = 0; i < 4; i++) { tm[i] = 0.1f + (float)(99 - v[i]) / 99.0f; lv[i] = (float)v[4 + i] / 99.0f; }
            env_shape(g, 8, y0, 224, h, tm, lv, (float)v[7] / 99.0f, C_ORANGE);
        } else draw_fm(g, a, t, 8, y0, 224, h, a->bx.page == BXP_EDIT && a->bx.edit <= BXE_OP6 ? a->bx.edit : -1);
        return;
    case ENG_MINI:
        if (s <= 4) osc_shape(g, a, y0, h, wv_mini, col);
        else if (s == 5) filter_curve(g, y0, h, bm_cut_hz(tr->macro[0]), tr->macro[1], FC_LP4, col);
        else env_contour(g, p + (s == 6 ? MN_FA : MN_AA), y0, h, col);
        return;
    case ENG_BUNO:
        if (s == 0) osc_shape(g, a, y0, h, wv_buno, col);
        else if (s == 1) osc_shape(g, a, y0, h, wv_blfo, p[BN_LFODCO] ? col : C_DGREY);
        else if (s <= 3) filter_curve(g, y0, h, bm_cut_hz(tr->macro[0]), tr->macro[1], FC_LP4, col);
        else env_contour(g, p + BN_A, y0, h, col);
        return;
    case ENG_STRING:
        if (s == 0) filter_curve(g, y0, h, bm_cut_hz(tr->macro[0]), tr->macro[2], FC_LP2, col);
        else if (s == 1) filter_curve(g, y0, h, bm_cut_hz(p[ST_POS]), p[ST_BODY], FC_BP, col);
        else env_contour(g, p + ST_AA, y0, h, col);
        return;
    case ENG_MODAL:
        if (s == 0) {
            if (!gfx_strip_hit(g, y0, h + 1)) return;
            gfx_rect(g, PIC_X - 2, y0, PIC_W + 4, h, C_DDGREY);
            int nm = 4 + (int)p[MD_MODES] * 12 / 127;
            float br = (float)tr->macro[0] / 127.0f, st = (float)tr->macro[2] / 127.0f, po = 0.08f + 0.42f * (float)tr->macro[3] / 127.0f;
            for (int k = 0; k < nm; k++) {
                float xk = ((float)k + 0.5f + st * 0.35f * (float)(k % 3)) / (float)(nm + 1);
                int x = PIC_X + (int)(xk * (float)(PIC_W - 6));
                float a0 = fabsf(sinf(3.1415926f * (float)(k + 1) * po)) * powf(0.35f + 0.65f * br, (float)k * 0.5f);
                int bh = (int)(a0 * (float)(h - 8));
                if (bh < 2) bh = 2;
                gfx_fill(g, x, y0 + h - 3 - bh, 5, bh, k == 0 ? C_WHITE : col);
            }
        } else if (s == 1) filter_curve(g, y0, h, bm_cut_hz(p[MD_DENS]), p[MD_STIFF], FC_BP, col);
        else env_contour(g, p + MD_AA, y0, h, col);
        return;
    default: {                                                    /* BITTAL */
        static const uint8_t FT[BT_FILTERS] = {FC_LP4, FC_LP2, FC_BP, FC_HP, FC_LP4, FC_FLAT};
        if (s <= 3) bt_relief(g, a, s / 2, y0, h, col);
        else if (s <= 5) filter_curve(g, y0, h, bm_cut_hz(p[BT_CUT]), p[BT_RES], FT[p[BT_FT] % BT_FILTERS], col);
        else env_contour(g, p + BT_AA, y0, h, col);
        return;
    }
    }
}

/* los costados de cada aparato: la madera del B-MINI, las rayas del BUNO-6, el filo de BITTAL */
static void panel_sides(bm_gfx *g, int eng, int y0, int y1)
{
    static const uint16_t WOOD[6] = {RGB565(92, 46, 22), RGB565(136, 74, 38), RGB565(116, 60, 30), RGB565(148, 82, 42), RGB565(108, 56, 28), RGB565(74, 38, 18)};
    for (int x = 0; x < 6; x++) {
        uint16_t c = eng == ENG_MINI ? WOOD[x] : eng == ENG_BUNO ? (x < 2 ? RGB565(200, 50, 50) : x < 4 ? RGB565(60, 110, 220) : RGB565(24, 24, 28))
                     : eng == ENG_ACID ? RGB565(150 + x * 12, 150 + x * 12, 156 + x * 12)
                     : eng == ENG_BITTAL && x < 2 ? RGB565(120, 70, 190) : 0;
        if (!c) continue;
        gfx_vline(g, x, y0, y1 - y0, c);
        gfx_vline(g, BM_LCD_W - 1 - x, y0, y1 - y0, c);
    }
}

/* una perilla de la fila: el nombre, su control y el valor. Las listas cortas se ven enteras, las ondas
 * del B-MINI se dibujan, el BUNO-6 lleva faders y BITTAL, celdas de texto con su barra. */
void ui_control(bm_gfx *g, const bm_app *a, int eng, const bxp *P, int k, int y, bool on)
{
    int v = mach_get(a, P), cx = 36 + k * 56, cy = y + 21, n = v - P->lo, max = P->max > P->lo ? P->max - P->lo : 1;
    uint16_t kc = bm_knob_color(k), c = on ? kc : C_DGREY, nc = on ? C_WHITE : C_GREY;
    const char *nm = T(P->name);
    char b[12];
    if (P->kind == K_RST) snprintf(b, sizeof b, "%s", T("TURN")); else mach_fmt(P, v, b, sizeof b);
    if (eng == ENG_FM) { face_key(g, nm, b, n * 255 / max, k, y + 5, 20, on, on && a->ov.on && a->ov.enc == k); return; }
    if (eng == ENG_BITTAL) {
        int x = cx - 27, bip = P->fmt == F_BIP || P->fmt == F_TRSP || P->fmt == F_DJF || P->fmt == F_SEMI || P->fmt == F_CENT, w = n * 48 / max;
        gfx_fill(g, x, y, 54, 25, on ? C_DDGREY : C_BLACK);
        if (!on) gfx_rect(g, x, y, 54, 25, C_DDGREY);
        if (gfx_text_w(nm, 1) <= 54) gfx_text_c(g, cx, y + 2, nm, nc, 1); else gfx_small(g, cx - gfx_small_w(nm) / 2, y + 3, nm, nc);
        if (gfx_text_w(b, 1) <= 54) gfx_text_c(g, cx, y + 12, b, on ? kc : C_GREY, 1); else gfx_small(g, cx - gfx_small_w(b) / 2, y + 13, b, on ? kc : C_GREY);
        gfx_hline(g, x + 3, y + 22, 48, C_DGREY);
        if (bip) gfx_fill(g, x + 3 + (w < 24 ? w : 24), y + 21, w < 24 ? 24 - w : w - 24 ? w - 24 : 1, 2, c);
        else gfx_fill(g, x + 3, y + 21, w, 2, c);
        if (P->kind == K_PRM && (P->idx == BT_P1 || P->idx == BT_P2))    /* dónde va de verdad, con lo que la mueve */
            gfx_fill(g, x + 3 + (int)(bt_pos(g, a, P->idx == BT_P2) * 46.0f), y + 20, 2, 4, C_WHITE);
        return;
    }
    if (gfx_text_w(nm, 1) <= 55) gfx_text_c(g, cx, y + 1, nm, nc, 1); else gfx_small(g, cx - gfx_small_w(nm) / 2, y + 2, nm, nc);
    if (P->fmt == F_ONOFF || (P->fmt == F_LIST && max <= 2 && !(eng == ENG_MINI && P->idx == MN_LWAVE))) {
        for (int i = 0; i <= max; i++) {                      /* todas las opciones, la elegida encendida */
            int oy = cy - 9 + i * 10;
            const char *s = P->fmt == F_ONOFF ? (i ? "ON" : "OFF") : P->list[P->lo + i];
            gfx_fill(g, cx - 17, oy + 1, 6, 6, i == n ? c : C_DDGREY);
            if (gfx_text_w(s, 1) > 36) gfx_small(g, cx - 8, oy + 1, s, i == n ? nc : on ? C_GREY : C_DGREY);
            else gfx_text(g, cx - 8, oy, s, i == n ? nc : on ? C_GREY : C_DGREY, 1);
        }
        return;
    }
    if (eng == ENG_MINI && P->kind == K_PRM && (P->idx == MN_W1 || P->idx == MN_W2 || P->idx == MN_W3 || P->idx == MN_LWAVE)) {
        int w = P->idx == MN_LWAVE ? (v ? MN_WAVE_SQR : MN_WAVE_TRI) : v, py = 0;
        gfx_rect(g, cx - 19, cy - 11, 38, 23, c);
        for (int x = 0; x < 32; x++) {
            int wy = cy - (int)(mini_wave(w, frac1((float)x / 16.0f)) * 7.0f);
            if (x) hit_seg(g, cx - 17 + x, py, cx - 16 + x, wy, on ? C_WHITE : C_GREY);
            py = wy;
        }
    } else if (eng == ENG_BUNO) {
        gfx_rect(g, cx - 2, cy - 12, 4, 25, C_DGREY);
        for (int i = 0; i < 5; i++) gfx_hline(g, cx - 12, cy - 11 + i * 5, 5, C_DGREY);
        int fy = cy + 9 - n * 19 / max;
        gfx_fill(g, cx - 7, fy - 3, 14, 7, on ? C_WHITE : C_GREY);
        gfx_hline(g, cx - 7, fy, 14, on ? kc : C_DGREY);
    } else {
        knob(g, cx, cy, 10, n * 255 / max, kc, on);
    }
    if (gfx_text_w(b, 1) <= 55) gfx_text_c(g, cx, y + 37, b, on ? kc : C_GREY, 1); else gfx_small(g, cx - gfx_small_w(b) / 2, y + 38, b, on ? kc : C_GREY);
}

/* las filas de un panel, con sus costados y el fondo tibio: la s es la que mueven las perillas */
static void panel_rows(bm_gfx *g, const bm_app *a, int eng, int first, int cnt, int s, int y)
{
    int rh = eng == ENG_BITTAL ? 27 : 47;
    for (int j = 0; j < cnt; j++, y += rh) {
        if (!gfx_strip_hit(g, y - 2, rh)) continue;
        bool on = first + j == s;
        const bxp *P = eng != ENG_BREAK ? mach_row(a, first + j) : j ? mach_common(a, 1) : PX_FX_STD;
        if (j && eng != ENG_BITTAL) gfx_hline(g, 10, y - 1, 220, C_DGREY);
        if (eng == ENG_FM) { if (on && cnt > 1) gfx_fill(g, 0, y + 5, 2, 28, bm_track_color(a->track)); }
        else if (cnt > 1 && eng != ENG_BITTAL) {
            char d[2] = {(char)('1' + j), 0};
            if (on) gfx_fill(g, 7, y + 16, 9, 11, C_CYAN);
            gfx_text(g, 9, y + 18, d, on ? C_BLACK : C_DGREY, 1);
        }
        for (int k = 0; k < 4; k++) if (P[k].kind != K_NONE) ui_control(g, a, eng, &P[k], k, y, on);
    }
}

/* LOOP (SEQ otra vez), igual en todas las de notas: los cuatro compases y las herramientas de las negras */
static void draw_loop(bm_gfx *g, const bm_app *a)
{
    static const char *const TK[6] = {"UN", "RE", "KP", "X2", "/2", "CL"}, *const TN[6] = {"UNDO", "REDO", "KEEP", "DOUBLE", "HALF", "CLEAR"};
    int t = a->track, base, L = mach_len(a), gl = mach_grow_len(a, &base), ps = mach_loop_step(a);
    uint16_t col = bm_track_color(t);
    char b[12];
    for (int i = 0; i < 4 && gfx_strip_hit(g, 101, 31); i++) {
        int x = 10 + i * 55, y = 101;
        bool on = i * 16 < (gl ? gl : L);
        gfx_fill(g, x, y, 53, 31, on ? C_DDGREY : C_BLACK);
        gfx_rect(g, x, y, 53, 31, on ? col : C_DDGREY);
        snprintf(b, sizeof b, "%d", i + 1);
        gfx_text(g, x + 3, y + 3, b, on ? C_WHITE : C_DGREY, 1);
        for (int j = 0; j < 16 && on && i * 16 + j < L; j++) {
            int s = (base + i * 16 + j) % L;
            bool has = mach_step_has(a, s);
            gfx_fill(g, x + 3 + j * 3, y + 15, 2, 12, s == ps ? C_WHITE : has ? a->rec ? C_RED : col : C_DGREY);
        }
    }
    static bm_keyfn K[BM_KEYS];                                   /* lo que se puede hacer ahora: las mismas luces de las negras */
    static uint32_t lf;
    if (lf != g->frame) { lf = g->frame; bm_app_keys(a, K); }
    bool keys = !a->rec && !a->bx.armed;                          /* grabando, el teclado toca */
    for (int i = 0; i < 6; i++) {
        int x = 10 + i % 3 * 73, y = 137 + i / 3 * 19;
        bool ok = keys && K[bm_black_key(i)].led != LED_OFF;
        if (!gfx_strip_hit(g, y, 17)) continue;
        gfx_fill(g, x, y, 71, 17, C_DDGREY);
        gfx_text(g, x + 4, y + 5, TK[i], ok ? C_CYAN : C_DGREY, 1);
        gfx_text(g, x + 22, y + 5, T(TN[i]), ok ? C_WHITE : C_DGREY, 1);
    }
    gfx_small(g, 10, 179, T("WHITE KEYS: LENGTH"), C_GREY);
    const char *r = T("BLACK KEYS: TOOLS, BARS");
    gfx_small(g, 229 - gfx_small_w(r), 179, r, C_GREY);
}

/* STEP BOXES: los 16 pasos en cuadros: qué suena, REPEAT, NUDGE y CHANCE; blanco = acento, verde = glide */
static void draw_boxes(bm_gfx *g, const bm_app *a)
{
    int t = a->track, L = mach_len(a), pg = mach_view_page(a) * 16, cur = a->bx.step % L, ps = mach_loop_step(a), held = 0;
    uint16_t col = bm_track_color(t);
    char b[12];
    for (int s = 0; s < pg + 16 && s < L; s++) {              /* desde el 1: una nota larga puede venir de otra página */
        const bm_event *ev = NULL;
        for (int e = 0; e < BM_EVENTS; e++) {
            const bm_event *v = bm_evc(&a->pat, t, s, e);
            if (bm_event_empty(v)) continue;
            if (!ev) ev = v;
            int to = s + (int)(v->len & BM_LEN_MASK);
            if (to > held) held = to;
        }
        int i = s - pg, x = 8 + i % 8 * 28, y = 76 + i / 8 * 57;
        if (i < 0 || !gfx_strip_hit(g, y, 55)) continue;
        bool acc = ev && ev->vel >= BM_VEL_ACC;
        gfx_fill(g, x, y, 26, 55, ev ? dim(col) : C_DDGREY);
        gfx_rect(g, x, y, 26, 55, s == cur ? C_YELLOW : acc ? C_WHITE : s == ps ? C_ORANGE : C_DGREY);
        if (s == cur) gfx_rect(g, x + 1, y + 1, 24, 53, acc ? C_WHITE : C_YELLOW);
        snprintf(b, sizeof b, "%d", s + 1);
        gfx_small(g, x + 3, y + 3, b, s == ps ? C_ORANGE : C_GREY);
        if (!ev) { if (s < held) gfx_fill(g, x, y + 27, 26, 2, col); continue; }
        int id = mach_step_chord(a, s), nr = bm_ev_reps(ev), one = 0;
        for (int e = 0; e < BM_EVENTS; e++) one += !bm_event_empty(bm_evc(&a->pat, t, s, e));
        gfx_text_c(g, x + 13, y + 12, bm_note_names[id % 12], C_WHITE, 1);
        if (one == 1) snprintf(b, sizeof b, "%d", ev->note / 12 - 1); else snprintf(b, sizeof b, "%s", bm_chord_q[id / 12]);
        gfx_text_c(g, x + 13, y + 21, b, C_WHITE, 1);
        for (int r = 0; r < nr; r++) gfx_fill(g, x + 4 + r * 19 / nr, y + 32, 19 / nr - (nr > 1), 5, C_ORANGE);   /* REPEAT */
        gfx_vline(g, x + 13, y + 40, 4, C_GREY);              /* NUDGE: dónde cae respecto del paso */
        gfx_fill(g, x + 13 + ev->micro * 9 / 11 - (ev->micro < 0), y + 40, 2, 4, ev->micro ? C_YELLOW : C_GREY);
        gfx_fill(g, x + 4, y + 48, 18, 3, C_BLACK);
        gfx_fill(g, x + 4, y + 48, (ev->prob > 100 ? 100 : ev->prob) * 18 / 100, 3, C_CYAN);   /* CHANCE */
        if (ev->len & BM_LEN_TIE) gfx_fill(g, x + 23, y + 12, 2, 16, C_GREEN);
    }
}

/* STEPS con acordes: el nombre de cada uno sobre su paso (si no cabe, solo la raíz) */
static void chord_names(bm_gfx *g, const bm_app *a, int y)
{
    int L = mach_len(a), pg = mach_view_page(a) * 16, end = pg + 16 < L ? pg + 16 : L;
    char b[12];
    if (!gfx_strip_hit(g, y, 8)) return;
    for (int s = pg; s < end; s++) {
        int id = mach_step_chord(a, s), nx = s + 1;
        if (id < 0) continue;
        while (nx < end && mach_step_chord(a, nx) < 0) nx++;
        snprintf(b, sizeof b, "%s%s", bm_note_names[id % 12], bm_chord_q[id / 12]);
        if (gfx_text_w(b, 1) > (nx - s) * 14) snprintf(b, sizeof b, "%s", bm_note_names[id % 12]);
        gfx_text(g, 16 + (s - pg) * 14, y, b, s == a->bx.step % L ? C_YELLOW : C_WHITE, 1);
    }
}

/* SEQ: las cuatro perillas del paso del cursor en una línea, y el piano roll o los cuadros */
static void draw_steps(bm_gfx *g, const bm_app *a)
{
    const bxp *P = mach_row(a, 0);
    char b[12];
    for (int k = 0; k < 4 && gfx_strip_hit(g, 50, 23); k++) {
        int x = 8 + k * 56;
        mach_fmt(&P[k], mach_get(a, &P[k]), b, sizeof b);
        gfx_fill(g, x, 50, 54, 22, C_DDGREY);
        gfx_small(g, x + 27 - gfx_small_w(T(P[k].name)) / 2, 52, T(P[k].name), C_WHITE);
        gfx_text_c(g, x + 27, 61, b, bm_knob_color(k), 1);
    }
    if (mach_boxes(a)) { draw_boxes(g, a); return; }
    bool ch = mach_chords(a);
    if (ch) chord_names(g, a, 74);
    draw_seq_roll(g, a, a->track, ch ? 84 : 77, BM_KEYS_Y - 4, false, mach_view_page(a));
}

/* FX de la BX-7: las seis casillas en el orden de la cadena; la elegida es la que mueven las perillas */
static void fm_slots(bm_gfx *g, const bm_app *a, int y)
{
    int t = a->track;
    bool mv = bm_gesture_is_down(&a->ges, BTN_OCT_DN) || bm_gesture_is_down(&a->ges, BTN_OCT_UP);   /* OCT + SELECT la mueve */
    for (int i = 0; i < BXF_N && gfx_strip_hit(g, y, 26); i++) {
        int x = 8 + i * 37, f = a->pat.prm[t][BX_ORD0 + i] % BXF_N;
        bool on = (a->pat.prm[t][BX_FXON] >> f) & 1, sel = i == a->bx.fxpos;
        if (on) gfx_fill(g, x, y, 36, 24, dim(bm_track_color(t)));
        gfx_rect(g, x, y, 36, 24, sel ? mv ? C_YELLOW : C_WHITE : C_DGREY);
        gfx_small(g, x + 18 - gfx_small_w(T(bx7_fx_names[f])) / 2, y + 5, T(bx7_fx_names[f]), on ? C_WHITE : C_GREY);
        gfx_small(g, x + 18 - gfx_small_w(on ? "ON" : "OFF") / 2, y + 14, on ? "ON" : "OFF", on ? C_ORANGE : C_DGREY);
    }
}

/* Una página de una máquina de notas, igual en todas: su nombre (o las pestañas de EDIT), las filas de
 * perillas (la que mueve SELECT, encendida) y, si queda lugar, el dibujo de lo que se mueve. */
static void draw_notes(bm_gfx *g, const bm_app *a)
{
    int eng = a->pat.trk[a->track].engine, first, cnt, page = mach_group(a, &first, &cnt), s = mach_sub(a), y = 50;
    bool seq = a->bx.page == BXP_SEQ, tabs = a->bx.page == BXP_MAIN && bm_panel_eng(eng);
    char ti[24];
    uint16_t hi = eng == ENG_FM ? RGB565(0, 150, 160) : C_CYAN;
    if (face_draw(g, a)) return;
    if (eng != ENG_BITTAL) gfx_fill(g, 0, 36, BM_LCD_W, BM_KEYS_Y - 36, eng == ENG_FM ? RGB565(36, 32, 31) : C_PANEL);
    panel_sides(g, eng, 24, BM_KEYS_Y);
    int nt = 1;
    if (tabs) for (nt = 0; panel_tab(a, nt); nt++) { }
    if (eng == ENG_BITTAL && (tabs || a->bx.page == BXP_ENV || a->bx.page == BXP_LFO)) {   /* BITTAL: sus secciones, siempre a la vista */
        int ne = 0, sel = a->bx.page == BXP_ENV ? -1 : a->bx.page == BXP_LFO ? -2 : page;
        while (ne < 8 && panel_tab(a, ne)) ne++;
        y = 41;
        gfx_fill(g, 8, 24, 224, 14, C_BLACK);                 /* el nombre del sonido va en el dibujo */
        for (int i = 0, w = 226 / (ne + 2); i < ne + 2 && gfx_strip_hit(g, 27, 11); i++) {
            int x = 8 + i * w;
            bool on = i < ne ? i == sel : i == ne ? sel == -1 : sel == -2;
            const char *n = i < ne ? T(panel_tab(a, i)) : i == ne ? (sel == -1 && s ? "ENV 2" : "ENV") : sel == -2 && s ? T("MACRO") : "LFO";
            if (on) gfx_fill(g, x, 27, w - 1, 11, C_CYAN); else gfx_rect(g, x, 27, w - 1, 11, C_DGREY);
            if (gfx_text_w(n, 1) <= w - 1) gfx_text_c(g, x + w / 2, 29, n, on ? C_BLACK : C_GREY, 1); else gfx_small(g, x + (w - 2) / 2 - gfx_small_w(n) / 2, 30, n, on ? C_BLACK : C_GREY);
        }
        nt = 0;
    }
    for (int i = 0, w = nt ? 224 / nt : 0; i < nt && gfx_strip_hit(g, 37, 11); i++) {
        int x = 8 + i * w;
        bool on = !tabs || i == page;
        if (on) gfx_fill(g, x, 37, w - 2, 11, hi); else gfx_rect(g, x, 37, w - 2, 11, C_DGREY);
        gfx_text_c(g, x + w / 2 - 1, 39, tabs ? T(panel_tab(a, i)) : mach_title(a, ti, sizeof ti), on ? C_BLACK : C_GREY, 1);
    }
    if (seq && !mach_is_loop(a)) { draw_steps(g, a); return; }
    if (eng == ENG_FM && a->bx.page == BXP_FX) { fm_slots(g, a, 51); y = 79; }
    panel_rows(g, a, eng, first, cnt, s, y);
    if (seq) { draw_loop(g, a); return; }
    y += cnt * (eng == ENG_BITTAL ? 27 : 47);
    if (BM_KEYS_Y - 3 - y < 36) return;
    if (eng != ENG_BITTAL) gfx_fill(g, PIC_X - 2, y + 1, PIC_W + 4, BM_KEYS_Y - 4 - y, C_BLACK);
    ui_picture(g, a, y + 1, BM_KEYS_Y - 4 - y);
    if (eng == ENG_BITTAL && cnt < 3 && a->bx.page != BXP_SCL && a->bx.page != BXP_ARP && a->bx.page != BXP_GLO && a->bx.page != BXP_FX)
        gfx_text_r(g, 228, BM_KEYS_Y - 13, bm_sound_name(a, a->track), bm_track_color(a->track), 1);
}

/* ------------------------------------------------------------ el Slicer (V_MACH): PAD, SAMPLE, ENV, FX, TAKES */
/* La onda de una toma en columnas (pico y RMS, 0..255) de la muestra v0 a la v1, como en un sampler:
 * se calcula solo cuando cambia lo que se ve (la toma se lee directo de la flash) */
#define WV_W 232
typedef struct { const int8_t *d; uint32_t v0, v1; uint8_t rev, pk[WV_W], rms[WV_W]; } wave_cols;

static void wave_fill(wave_cols *w, const bm_smp_src *m, uint32_t v0, uint32_t v1, bool rev)
{
    if (v1 > m->len) v1 = m->len;
    if (w->d == m->data && w->v0 == v0 && w->v1 == v1 && w->rev == rev) return;
    w->d = m->data; w->v0 = v0; w->v1 = v1; w->rev = rev;
    uint32_t span = v1 > v0 ? v1 - v0 : 1, top = 16;
    static uint8_t pk[WV_W]; static uint32_t sq[WV_W];
    bm_adpcm_dec dec;
    bm_adpcm_dec_init(&dec);
    for (int c = 0; c < WV_W; c++) {
        uint32_t a0 = v0 + (uint32_t)((uint64_t)span * (uint32_t)c / WV_W), a1 = v0 + (uint32_t)((uint64_t)span * (uint32_t)(c + 1) / WV_W);
        if (a1 <= a0) a1 = a0 + 1;
        uint32_t p = 0, s = 0, n = 0;
        for (uint32_t i = a0; i < a1 && i < v1; i += (a1 - a0) > 64 ? (a1 - a0) / 64 : 1, n++) {   /* hasta 64 muestras por columna */
            int x = (m->flags & BM_TAKE_F_ADPCM) ? (bm_adpcm_at((const uint8_t *)m->data, m->len, m->flags, i, &dec) >> 8) : m->data[i];
            int ax = x < 0 ? -x : x;
            if ((uint32_t)ax > p) p = (uint32_t)ax;
            s += (uint32_t)(x * x);
        }
        pk[c] = (uint8_t)(p > 127 ? 127 : p);
        sq[c] = n ? s / n : 0;
        if (p > top) top = p;
    }
    for (int c = 0; c < WV_W; c++) {
        int o = rev ? WV_W - 1 - c : c, r = 0;
        while ((uint32_t)((r + 1) * (r + 1)) <= sq[c]) r++;                   /* raíz entera */
        w->pk[o] = (uint8_t)(pk[c] * 255u / top);
        w->rms[o] = (uint8_t)bm_clampi(r * 255 / (int)top, 0, 255);
    }
}

/* la onda espejada: el pico en el tono oscuro y el RMS encima; las columnas [hl0, hl1) en hcol */
static void wave_draw(bm_gfx *g, const wave_cols *w, int y, int h, int hl0, int hl1, uint16_t col, uint16_t hcol)
{
    if (!gfx_strip_hit(g, y, h)) return;
    int mid = y + h / 2, half = h / 2 - 1;
    for (int c = 0; c < WV_W; c++) {
        bool hi = c >= hl0 && c < hl1;
        uint16_t k = hi ? hcol : col;
        int p = w->pk[c] * half / 255, r = w->rms[c] * half / 255;
        if (p > 0) gfx_vline(g, 4 + c, mid - p, 2 * p + 1, dim(k));
        if (r > 0) gfx_vline(g, 4 + c, mid - r, 2 * r + 1, k);
        else gfx_vline(g, 4 + c, mid, 1, dim(k));
    }
}

static wave_cols w_ov, w_main;

/* una fila de valores en celdas: nombre y barra del color de su perilla; la fila que no mueve SELECT, apagada */
static void slicer_cells(bm_gfx *g, const bm_app *a, const bxp *P, int y, bool on)
{
    char b[12];
    if (!gfx_strip_hit(g, y, 33)) return;
    for (int k = 0; k < 4; k++) {
        int x = 4 + k * 58;
        bool live = slicer_live(a, &P[k]);
        uint16_t c = bm_knob_color(k);
        gfx_fill(g, x, y, 57, 33, on ? C_DDGREY : C_BLACK);
        if (!on) gfx_rect(g, x, y, 57, 33, C_DDGREY);
        const char *nm = T(P[k].name);
        uint16_t nc = !live ? C_DGREY : on ? C_WHITE : C_GREY;
        if (gfx_text_w(nm, 1) <= 55) gfx_text_c(g, x + 28, y + 3, nm, nc, 1); else gfx_small(g, x + 28 - gfx_small_w(nm) / 2, y + 4, nm, nc);
        if (!live) { gfx_text_c(g, x + 28, y + 14, "-", C_DGREY, 1); continue; }
        int v = slicer_get(a, &P[k]);
        slicer_fmt(a, &P[k], v, b, sizeof b);
        gfx_text_c(g, x + 28, y + 14, T(b), on ? c : C_GREY, 1);
        gfx_fill(g, x + 4, y + 26, 49, 3, on ? C_DGREY : C_DDGREY);
        gfx_fill(g, x + 4, y + 26, bm_clampi(slicer_pct(a, &P[k], v), 0, 255) * 49 / 255, 3, on ? c : C_DGREY);
    }
}

/* una raya de borde con su banderita hacia adentro (dir 1 derecha, -1 izquierda), del color de su perilla */
static void edge_mark(bm_gfx *g, int x, int y, int h, uint16_t c, int dir)
{
    gfx_vline(g, x, y, h, c);
    for (int j = 0; j < 5; j++) gfx_hline(g, dir > 0 ? x : x - 4 + j, y + j, 5 - j, c);
}

static void slicer_empty(bm_gfx *g, int y, const char *what)
{
    if (!gfx_strip_hit(g, y, 40)) return;
    gfx_text_c(g, 120, y, T(what), C_WHITE, 1);
    gfx_text_c(g, 120, y + 14, T("PRESETS: PICK A TAKE"), C_GREY, 1);
    gfx_text_c(g, 120, y + 28, T("SAMPLE: BLACK 11"), C_GREY, 1);
}

/* PAD: la toma entera con sus pads, la ventana con START (celeste) y LENGTH (naranja), cómo suena
 * (el trazo de MODE, rosa) y las dos filas de perillas */
static void slicer_pad(bm_gfx *g, const bm_app *a)
{
    int sel = a->sel_lane[1] & 15;
    const bm_pad *p = &a->pat.pad[sel];
    const bm_status *st = &a->ctx.st;
    uint16_t col = bm_track_color(1);
    bm_smp_src m;
    for (int r = 0; r < 2; r++) slicer_cells(g, a, slicer_pad_row(r), 125 + r * 34, r == (a->bx.row & 1));
    if (!slicer_take(a, sel, &m)) { slicer_empty(g, 60, "EMPTY PAD"); return; }
    uint32_t v0, v1;
    slicer_view(a, &v0, &v1);
    uint32_t span = v1 > v0 ? v1 - v0 : 1, a0 = bm_pad_start(p), a1 = a0 + bm_pad_len(p);
    if (gfx_strip_hit(g, 38, 9)) {                              /* la toma entera: los otros pads y este */
        gfx_fill(g, 4, 39, WV_W, 6, C_DDGREY);
        for (int i = 0; i < BM_LANES; i++) {
            const bm_pad *o = &a->pat.pad[i];
            if (i == sel || !bm_pad_ok(o) || o->src != p->src) continue;
            int x0 = (int)((uint64_t)bm_pad_start(o) * WV_W / m.len), w = (int)((uint64_t)bm_pad_len(o) * WV_W / m.len) - 1;
            gfx_fill(g, 4 + x0, 40, w > 0 ? w : 1, 4, C_DGREY);
        }
        int s0 = (int)((uint64_t)a0 * WV_W / m.len), s1 = (int)((uint64_t)a1 * WV_W / m.len);
        gfx_fill(g, 4 + s0, 39, s1 - s0 > 2 ? s1 - s0 : 2, 6, col);
        if (v1 - v0 < m.len) gfx_rect(g, 4 + (int)((uint64_t)v0 * WV_W / m.len), 38, (int)((uint64_t)span * WV_W / m.len), 8, C_WHITE);   /* la ventana de abajo */
    }
    int wy = 50, wh = 58;
#define VX(q) (4 + (int)(((int64_t)(q) - (int64_t)v0) * WV_W / (int64_t)span))
    int bx0 = bm_clampi(VX(a0), 4, 235), bx1 = bm_clampi(VX(a1), 4, 235);
    if (gfx_strip_hit(g, wy, wh)) {
        wave_fill(&w_main, &m, v0, v1, false);
        wave_draw(g, &w_main, wy, wh, bx0 - 4, bx1 - 4, C_DGREY, col);
        if (a0 >= v0 && a0 < v1) edge_mark(g, bx0, wy, wh, bm_knob_color(0), 1);
        if (a1 > v0 && a1 <= v1) edge_mark(g, bx1, wy, wh, bm_knob_color(1), -1);
        if (st->smp_pos_src == p->src && st->smp_pos >= v0 && st->smp_pos < v1) gfx_fill(g, VX(st->smp_pos), wy, 2, wh, C_WHITE);   /* lo que suena */
    }
    if (gfx_strip_hit(g, 109, 14)) {
        uint16_t c = bm_knob_color(3);
        int y = 113, tip = (p->flags & PAD_REV) ? bx0 : bx1, d = (p->flags & PAD_REV) ? 1 : -1;
        if (p->mode == PAD_KEY) { for (int x = bx0; x < bx1; x += 6) gfx_hline(g, x, y, 4, c); }   /* KEY: mientras se sostiene */
        else gfx_hline(g, bx0, y, bx1 - bx0 + 1, c);
        if (p->mode == PAD_THRU) for (int x = bx1; x < 236; x += 3) gfx_fill(g, x, y, 1, 1, c);     /* THRU: sigue */
        for (int j = 0; j < 4; j++) gfx_vline(g, tip + d * j, y - j, j * 2 + 1, c);
        if (p->mode == PAD_LOOP) {
            int l0 = bm_clampi(VX(a0 + bm_pad_loop_start(p)), 4, 235), l1 = bm_clampi(VX(a0 + bm_pad_loop_end(p)), 4, 235);
            gfx_hline(g, l0, y + 6, l1 - l0 + 1, c); gfx_vline(g, l0, y, 6, c); gfx_vline(g, l1, y, 6, c);
        }
    }
#undef VX
}

/* un carrete: la cinta que le queda (0..255) y sus tres rayos, que giran al avanzar */
static void reel(bm_gfx *g, int x, int y, int full, int turn)
{
    static const int8_t R[12][2] = {{8,0},{7,4},{4,7},{0,8},{-4,7},{-7,4},{-8,0},{-7,-4},{-4,-7},{0,-8},{4,-7},{7,-4}};
    if (!gfx_strip_hit(g, y - 27, 55)) return;
    gfx_disc(g, x, y, 27, C_GREY); gfx_disc(g, x, y, 25, C_BLACK);
    gfx_disc(g, x, y, 11 + 13 * full / 255, dim(bm_track_color(1)));
    gfx_disc(g, x, y, 9, C_BLACK);
    for (int i = 0; i < 3; i++) { const int8_t *r = R[(turn + i * 4) % 12]; gfx_line(g, x + r[0] / 3, y + r[1] / 3, x + r[0], y + r[1], C_WHITE); }
}

static void tenths(char *b, int cap, const char *f, uint32_t samples, uint32_t rate)
{
    unsigned t = (unsigned)((uint64_t)samples * 10u / (rate ? rate : BM_SMP_RATE));
    snprintf(b, (size_t)cap, f, t / 10, t % 10);
}
/* lo que cabe todavía, en muestras de una toma nueva */
static uint32_t takes_room(const bm_app *a) { return bm_takes_free(a->take) / BM_ADPCM_BLK * BM_ADPCM_PER_BLK; }

/* SAMPLE: la cinta (gira al grabar y al escuchar) y la toma con el comienzo de cada pad */
static void slicer_tape_draw(bm_gfx *g, const bm_app *a)
{
    const bm_status *st = &a->ctx.st;
    bm_smp_src m;
    char b[24];
    int src = slicer_src(a), sel = a->sel_lane[1] & 15;
    bool rec = st->smp_rec, has = src >= 0 && bm_app_src_info(a, (uint8_t)src, &m) && m.len, on = a->bx.cplay && st->smp_prev;
    uint32_t pos = rec ? st->smp_len : on ? st->smp_pos : 0, tot = rec ? a->bx.scap : has ? m.len : 1;
    int pr = tot ? (int)((uint64_t)(pos < tot ? pos : tot) * 255u / tot) : 0, turn = (int)(pos / 2400u % 12u);
    slicer_cells(g, a, slicer_knobs(a), 159, true);
    reel(g, 34, 68, 255 - pr, turn);
    reel(g, 206, 68, pr, turn);
    if (gfx_strip_hit(g, 40, 58)) {
        const char *s = rec ? a->bx.hkey ? "RELEASE TO STOP" : "SAMPLING" : st->smp_armed ? st->playing ? "STARTS NEXT BAR" : "PRESS PLAY"
                      : st->smp_unsaved ? "STOP TO SAVE IT" : a->bx.shold ? "HOLD A PAD" : on ? "CUTTING" : "";
        gfx_text_c(g, 120, 42, T(s), rec || st->smp_armed || st->smp_unsaved ? C_RED : C_GREY, 1);
        tenths(b, sizeof b, "%u.%u S", rec || st->smp_unsaved ? st->smp_len : has ? m.len : 0, rec || st->smp_unsaved ? BM_SMP_REC_RATE : has ? m.rate : 0);
        gfx_text_c(g, 120, 56, b, C_WHITE, 2);
        tenths(b, sizeof b, TF("FREE %u.%u S"), takes_room(a), BM_SMP_REC_RATE);
        gfx_text_c(g, 120, 78, b, C_GREY, 1);
        gfx_hline(g, 28, 96, 80, C_GREY); gfx_hline(g, 132, 96, 80, C_GREY);
        gfx_fill(g, 108, 91, 24, 7, C_DGREY); gfx_fill(g, 118, 89, 4, 9, rec ? C_RED : C_GREY);   /* el cabezal */
    }
    int y = 104, h = 50;
    if (!gfx_strip_hit(g, y, h)) return;
    if (rec) {                                                  /* lo que lleva de lo que durará */
        gfx_rect(g, 4, y, WV_W, h, C_DGREY);
        gfx_fill(g, 4, y, pr * WV_W / 255, h, C_RED);
        return;
    }
    if (!has) { gfx_text_c(g, 120, y + 14, T("NO TAKE"), C_WHITE, 1); gfx_text_c(g, 120, y + 28, T("SAMPLE: BLACK 11"), C_GREY, 1); return; }
    wave_fill(&w_ov, &m, 0, m.len, false);
    wave_draw(g, &w_ov, y, h, 0, WV_W, C_GREY, C_GREY);
    for (int i = 0; i < BM_LANES; i++) {
        const bm_pad *o = &a->pat.pad[i];
        if (!bm_pad_ok(o) || o->src != src) continue;
        int x = 4 + (int)((uint64_t)bm_pad_start(o) * (WV_W - 1) / m.len);
        gfx_vline(g, x, y, h, i == sel ? C_CYAN : bm_track_color(1));
        snprintf(b, sizeof b, "%d", i + 1);
        gfx_small(g, x + 2, y + (i & 1 ? h - 6 : 1), b, i == sel ? C_CYAN : C_WHITE);
    }
    if (st->smp_pos_src == src) gfx_fill(g, 4 + (int)((uint64_t)st->smp_pos * (WV_W - 2) / m.len), y, 2, h, C_ORANGE);   /* lo que suena */
}

/* TAKES: las ocho tomas, la memoria y las perillas */
static void slicer_takes(bm_gfx *g, const bm_app *a)
{
    char b[24];
    int sel = slicer_src(a);
    slicer_cells(g, a, slicer_knobs(a), 159, true);
    for (int i = 0; i < BM_TAKES; i++) {
        const bm_take *t = &a->take[i];
        int y = 38 + i * 12;
        if (!gfx_strip_hit(g, y, 12)) continue;
        if (i == sel) { gfx_fill(g, 0, y, 240, 11, C_DDGREY); gfx_fill(g, 0, y, 2, 11, C_CYAN); }
        snprintf(b, sizeof b, "%d", i + 1);
        gfx_text(g, 6, y + 2, b, i == sel ? C_CYAN : C_GREY, 1);
        if (!t->valid) { gfx_text(g, 20, y + 2, "-", C_DGREY, 1); continue; }
        int np = 0;
        for (int l = 0; l < BM_LANES; l++) np += bm_pad_ok(&a->pat.pad[l]) && a->pat.pad[l].src == i;
        snprintf(b, sizeof b, t->bars > 1 ? TF("%d BARS") : TF("%d BAR"), t->bars);
        gfx_text(g, 20, y + 2, b, C_WHITE, 1);
        if (np) { snprintf(b, sizeof b, np == 1 ? TF("%d PAD") : TF("%d PADS"), np); gfx_text(g, 92, y + 2, b, bm_track_color(1), 1); }
        tenths(b, sizeof b, "%u.%u S", t->len, t->rate);
        gfx_text_r(g, 234, y + 2, b, i == sel ? C_WHITE : C_GREY, 1);
    }
    if (gfx_strip_hit(g, 137, 20)) {
        gfx_fill(g, 4, 138, WV_W, 5, C_DDGREY);
        gfx_fill(g, 4, 138, bm_clampi((int)(bm_takes_len(a->take) * WV_W / BM_TAKES_MAX_LEN), 0, WV_W), 5, bm_track_color(1));
        tenths(b, sizeof b, TF("FREE %u.%u S"), takes_room(a), BM_SMP_REC_RATE);
        gfx_text(g, 4, 147, b, C_WHITE, 1);
    }
}

/* el pad entero (su tramo de la toma), al derecho o al revés como suena */
static void slicer_pad_wave(bm_gfx *g, const bm_app *a, int y, int h, uint16_t c)
{
    int sel = a->sel_lane[1] & 15;
    const bm_pad *p = &a->pat.pad[sel];
    bm_smp_src m;
    if (!gfx_strip_hit(g, y, h + 1) || !slicer_take(a, sel, &m)) return;
    gfx_rect(g, 2, y, 236, h, C_DDGREY);
    wave_fill(&w_main, &m, p->start, (uint32_t)p->start + p->len, (p->flags & PAD_REV) != 0);
    wave_draw(g, &w_main, y + 1, h - 2, 0, WV_W, C_DGREY, c);
}

static void draw_slicer(bm_gfx *g, const bm_app *a)
{
    uint16_t col = bm_track_color(1);
    switch (a->bx.page) {
    case BXP_ENV: {                                               /* la envolvente sobre el pad, y su loop */
        int sel = a->sel_lane[1] & 15, y = 52, h = 103;
        const bm_pad *p = &a->pat.pad[sel];
        static const char *const MD[4] = {"ONESHOT", "KEY", "THRU", "LOOP"};
        char nb[12];
        slicer_cells(g, a, slicer_knobs(a), 159, true);
        snprintf(nb, sizeof nb, TF("PAD %d"), sel + 1);
        gfx_text(g, 4, 41, nb, col, 1);
        if (bm_pad_ok(p)) gfx_text_r(g, 235, 41, T(MD[p->mode & 3]), bm_knob_color(3), 1);
        slicer_pad_wave(g, a, y, h, dim(col));
        if (!bm_pad_ok(p) || !gfx_strip_hit(g, y, h + 1)) return;
        uint32_t len = p->len ? p->len : 1;
        int ax = 4 + (int)bm_clampi((int)((uint64_t)bm_attack_ms(p->attack) * BM_SMP_RATE / 1000u * WV_W / len), 0, WV_W);
        int top = y + 6, bot = y + h - 3, end = 4 + WV_W - 1;
        int rx = end - bm_clampi(p->release * 40 / 127, 2, 40);   /* el final se apaga con RELEASE */
        gfx_line(g, 4, bot, ax, top, bm_knob_color(0));       /* cada trazo, del color de su perilla */
        gfx_line(g, ax, top, rx, top, C_WHITE);
        gfx_line(g, rx, top, end, bot, bm_knob_color(1));
        if (p->mode == PAD_LOOP) {
            uint32_t ls = bm_pad_loop_start(p), le = bm_pad_loop_end(p);
            int lx0 = 4 + (int)((uint64_t)ls * WV_W / len), lx1 = 4 + (int)((uint64_t)le * WV_W / len);
            gfx_fill(g, lx0, bot - 2, lx1 - lx0 > 1 ? lx1 - lx0 : 1, 3, C_GREEN);
            edge_mark(g, lx0, y + 1, h - 2, bm_knob_color(2), 1); edge_mark(g, lx1 - 1, y + 1, h - 2, bm_knob_color(3), -1);
        }
        return;
    }
    case BXP_FX:                                                  /* como en las de notas: los efectos y el canal */
        gfx_fill(g, 0, 36, BM_LCD_W, BM_KEYS_Y - 36, C_PANEL);
        pad_sides(g);
        gfx_fill(g, 8, 37, 224, 11, C_CYAN);
        gfx_text_c(g, 120, 39, T("EFFECTS"), C_BLACK, 1);
        panel_rows(g, a, ENG_BREAK, 0, 2, slicer_sub(a), 50);
        fx_picture(g, a, ENG_BREAK, 148, 42);
        return;
    case BXP_GLO: slicer_takes(g, a); return;
    default: break;
    }
    if (slicer_sub(a) == SLE_SAMPLE) { slicer_tape_draw(g, a); return; }
    slicer_pad(g, a);
    char b[30];
    uint16_t c;
    slicer_status(a, b, sizeof b, &c);                           /* la toma del pad, o qué se está haciendo */
    if (c != C_RED) gfx_small(g, 235 - gfx_small_w(b), 52, b, C_GREY);
}

/* LFO > MOTION: secuenciador de modulación de 4 macros x 16 pasos por compás */
static void draw_motion(bm_gfx *g, const bm_app *a)
{
    int t = a->track, L = mach_len(a);
    int sel = a->mot_step % L, blk = sel / 16;
    int ps = a->ctx.st.playing ? bm_app_track_step(a, t, -1) : -1;
    char b[24];
    if (gfx_strip_hit(g, 38, 10)) {
        snprintf(b, sizeof b, "STEP %02d/%02d  BAR %d/%d", sel + 1, L, blk + 1, (L + 15) / 16);
        gfx_small(g, 4, 40, b, C_GREY);
        gfx_small(g, 236 - gfx_small_w("BLK11 CLR"), 40, "BLK11 CLR", C_DGREY);
    }
    for (int m = 0; m < 4; m++) {
        int y = 50 + m * 20, h = 16;
        if (!gfx_strip_hit(g, y, h + 2)) continue;
        uint16_t kc = bm_knob_color(m);
        snprintf(b, sizeof b, "M%d", m + 1);
        gfx_small(g, 3, y + 6, b, kc);
        for (int w = 0; w < 16; w++) {
            int s = blk * 16 + w, x = 18 + w * 13 + (w / 4);
            if (s >= L) { gfx_fill(g, x + 5, y + h / 2, 2, 2, C_DDGREY); continue; }
            uint8_t mv = a->pat.motion[t][m][s];
            gfx_fill(g, x, y, 12, h, s == sel ? C_DGREY : C_DDGREY);
            if (mv != BM_LOCK_NONE) {
                int bh = 2 + mv * (h - 2) / 127;
                gfx_fill(g, x + 1, y + h - bh, 10, bh, s == sel ? C_WHITE : kc);
            }
            if (s == sel) gfx_rect(g, x, y, 12, h, kc);
            if (s == ps) gfx_fill(g, x, y + h, 12, 2, C_ORANGE);
        }
    }
}

/* V_MACH: la máquina del canal; arriba su página y lo que pasa (REC, armado, ACCENT o el sonido) */
static void draw_mach(bm_gfx *g, const bm_app *a)
{
    int t = a->track, eng = a->pat.trk[t].engine;
    uint16_t col = bm_track_color(t);
    char b[30], ti[24];
    if (gfx_strip_hit(g, 25, 11)) {
        mach_title(a, ti, sizeof ti);
        int L = mach_len(a);
        uint16_t bc = a->rec || a->bx.armed || a->bx.cnt ? C_RED : C_WHITE;
        if (eng == ENG_BREAK) {                                  /* el Slicer: SAMPLE, REC o el pad y su toma */
            slicer_status(a, b, sizeof b, &bc);
            if (a->rec && bc == C_WHITE) { snprintf(b, sizeof b, "%s", T("REC")); bc = C_RED; }
        }
        else if (mach_step_mode(a)) snprintf(b, sizeof b, TF("STEP REC %d/%d"), a->bx.step % L + 1, L);
        else if (a->rec) snprintf(b, sizeof b, "%s", T("REC"));
        else if (a->bx.cnt) snprintf(b, sizeof b, TF("COUNT %d"), (a->ctx.st.count + BM_PPQN - 1) / BM_PPQN);
        else if (a->bx.armed) snprintf(b, sizeof b, "%s", T("ARMED"));
        else if (mach_steps(a)) snprintf(b, sizeof b, TF("STEP %d/%d"), a->bx.step % L + 1, L);
        else if (eng != ENG_BREAK && !mach_is_motion(a)) b[0] = 0;   /* el sonido ya va a la izquierda */
        else if (a->bx.page == BXP_SEQ && !mach_is_loop(a) && L > 16) snprintf(b, sizeof b, TF("PAGE %d/%d"), mach_roll_page(a, t) + 1, (L + 15) / 16);
        else snprintf(b, sizeof b, "%s", bm_sound_name(a, t));
        int tab = eng != ENG_BREAK || bc == C_RED || a->bx.page == BXP_FX ? -1 : a->bx.page == BXP_ENV ? 2 : a->bx.page == BXP_GLO ? 3 : slicer_sub(a) == SLE_SAMPLE;
        if (tab >= 0) {                                          /* el BP-1: sus cuatro páginas, siempre a la vista */
            static const char *const N[4] = {"PAD", "SAMPLE", "ENV", "TAKES"};
            for (int i = 0; i < 4; i++) {
                if (i == tab) gfx_fill(g, 3 + i * 59, 25, 57, 11, C_CYAN); else gfx_rect(g, 3 + i * 59, 25, 57, 11, C_DGREY);
                gfx_text_c(g, 31 + i * 59, 27, i == tab && !i ? ti : T(N[i]), i == tab ? C_BLACK : C_GREY, 1);
            }
        } else if ((eng != ENG_BREAK || a->bx.page == BXP_FX) && !mach_is_motion(a)) {      /* el sonido; la página la dice su pestaña */
            gfx_text(g, 9, 27, bm_sound_name(a, t), C_WHITE, 1);
            gfx_text_r(g, 230, 27, b, bc, 1);
        } else {
            int w = gfx_small_w(ti) + 6;
            gfx_fill(g, 8, 25, w, 9, col);
            gfx_small(g, 11, 27, ti, C_BLACK);
            gfx_small(g, 230 - gfx_small_w(b), 27, b, bc);
        }
    }
    if (mach_is_motion(a)) { draw_motion(g, a); return; }
    if (eng == ENG_BREAK) draw_slicer(g, a); else draw_notes(g, a);
}

/* ------------------------------------------------------------ entrada */
/* ¿la pantalla ya muestra K1-K4 (un panel con sus perillas o la lista de las cuatro)? Entonces no va
 * la franja de abajo (cada perilla, una sola vez) y el visor llega hasta el teclado. */
static bool knobs_in_view(const bm_app *a)
{
    if (a->layer) return true;
    if (a->box_on) return false;
    switch (a->view) {
    case V_GLO: return a->glo_page != 0;
    case V_MACH: return mach_knobs_shown(a);
    default: return false;
    }
}

/* Guía rápida contextual al mantener pulsado GLO */
static void draw_guide(bm_gfx *g, const bm_app *a)
{
    if (!gfx_strip_hit(g, 28, 132)) return;
    gfx_fill(g, 8, 28, 224, 132, C_BLACK);
    gfx_rect(g, 8, 28, 224, 132, C_CYAN);
    gfx_rect(g, 9, 29, 222, 130, C_CYAN);
    gfx_fill(g, 10, 30, 220, 12, C_DDGREY);
    const char *title = "QUICK GUIDE";
    const char *lines[6] = {"", "", "", "", "", ""};
    if (a->view == V_HOME) {
        title = a->home_ab == HOME_PATS ? "GUIDE: HOME PATTERNS" : a->home_ab ? "GUIDE: HOME MORPH" : "GUIDE: HOME MIXER";
        lines[0] = "HOME: MIXER > PATTERNS > MORPH";
        lines[1] = "HOME 2S: SYSTEM SETTINGS";
        lines[2] = "W1-9: PATTERNS  W11-16: MUTE";
        lines[3] = "B1-6: ENTER T1-6  B8-11: SCENE";
        lines[4] = "REC: RECORD  SEQ/EDIT: ENTER";
        lines[5] = "GLO TAP: MACHINES / TEMPO / FX";
    } else if (a->view == V_CH) {
        title = bm_is_pads(a->track) ? "GUIDE: BP-1 PADS" : "GUIDE: BR-8 DRUMS";
        lines[0] = "W1-16: STEPS (HOLD: ACC/RPT)";
        lines[1] = "LFO: ACC/GHOST  ENV: A/B/MORPH";
        lines[2] = "ARP: EUCLID/FILL  EDIT: MODEL";
        lines[3] = "SCL: MUTE  OCT-/+: SOUNDS 1-16";
        lines[4] = "B9-10: BAR <>  B11: REPEAT";
        lines[5] = "SEQ: LOOP / LENGTH  HOME: MIXER";
    } else if (a->view == V_MACH) {
        if (mach_is_motion(a)) {
            title = "GUIDE: LFO MOTION";
            lines[0] = "SELECT / W1-16: CHOOSE STEP";
            lines[1] = "K1-K4: EDIT MACRO 1-4 (0=OFF)";
            lines[2] = "B9-10: BAR <>  B11: CLEAR ALL";
            lines[3] = "REC+PLAY: LIVE KNOB MOTION";
            lines[4] = "LFO: NEXT PAGE  HOME: MIXER";
            lines[5] = "";
        } else if (a->pat.trk[a->track].engine == ENG_BREAK) {
            title = "GUIDE: BP-1 SAMPLER";
            lines[0] = "EDIT: PAD / SAMPLE  GLO: TAKES";
            lines[1] = "B1-3: CUT  B4-5: COPY/PASTE";
            lines[2] = "B6: PLAY, THEN TAP WHITES: CUT";
            lines[3] = "B9 / OCT-: UNDO  B11: SAMPLE";
            lines[4] = "REC+PAD: SAMPLE TO THAT PAD";
            lines[5] = "SEQ: STEP GRID  HOME: MIXER";
        } else {
            title = "GUIDE: SYNTH ENGINE";
            lines[0] = "EDIT/ENV/LFO/FX: PAGE  SEL: ROW";
            lines[1] = "SCL: SCALE, LATCH  LFO END: MOTION";
            lines[2] = "SEQ: STEPS / LOOP  REC: RECORD";
            lines[3] = "ALGO: MAIN KNOB  PRE: PRESET";
            lines[4] = "SEQ: B1-8 NOTE  B11 ACC/GLIDE";
            lines[5] = "HOME: BACK TO MIXER";
        }
    } else if (a->view == V_GLO) {
        title = "GUIDE: GLOBAL";
        lines[0] = "GLO TAP: NEXT PAGE (1..4)";
        lines[1] = "P1: TRACK MACHINES (2S LOAD)";
        lines[2] = "P2: SWING / SCALE / ROOT";
        lines[3] = "P3: DELAY / REVERB";
        lines[4] = "P4: TAPE WOW/TONE & COMP";
        lines[5] = "HOME: BACK TO MIXER";
    } else {
        title = "GUIDE: SYSTEM & SAVE";
        lines[0] = "SELECT: MOVE ROW";
        lines[1] = "ALGORITHM: CHANGE VALUE";
        lines[2] = "SAVE 2S: QUICK SAVE ANYWHERE";
        lines[3] = "HOLD GLO: SHOW THIS GUIDE";
        lines[4] = "HOME: BACK TO MIXER";
        lines[5] = "";
    }
    gfx_text(g, 14, 32, title, C_CYAN, 1);
    for (int i = 0; i < 6; i++)
        if (lines[i][0]) gfx_small(g, 14, 48 + i * 16, T(lines[i]), i == 5 ? C_GREY : C_WHITE);
    gfx_small(g, 14, 149, T("RELEASE GLO TO CLOSE"), C_ORANGE);
}

static void draw_channel(bm_gfx *g, const bm_app *a)
{
    PASO(8);
    draw_seq_tr(g, a);
}

void bm_app_draw(bm_gfx *g, void *user)
{
    const bm_app *a = (const bm_app *)user;
    if (a->view == V_BOOT) {
        gfx_logo(g);
        gfx_text(g, 4, 231, "V" BM_VERSION_STR, C_DGREY, 1);
        return;
    }
    static uint32_t cf = ~0u;
    if (cf != g->frame) {                                        /* cada canal, del color de su máquina */
        uint8_t e[BM_TRACKS];
        cf = g->frame;
        for (int t = 0; t < BM_TRACKS; t++) e[t] = a->pat.trk[t].engine;
        bm_gfx_machines(e);
    }
    PASO(1);
    draw_status(g, a);
    bool tall = knobs_in_view(a);
    gfx_clip(g, 0, BM_CTX_Y, BM_LCD_W, tall ? BM_CTX_H_TALL : BM_CTX_H);
    PASO(2);
    if (a->layer) draw_layer(g, a);
    else switch (a->view) {
    case V_HOME: PASO(3); draw_home(g, a); break;
    case V_CH: draw_channel(g, a); break;
    case V_GLO: draw_glo(g, a); break;
    case V_SYSTEM: draw_system(g, a); break;
    case V_SAVE: draw_save(g, a); break;
    case V_MACH: draw_mach(g, a); break;
    default: break;
    }
    PASO(24);
    if (a->box_on) draw_box(g, a);
    PASO(25);
    if (a->ov.on && !notes_view(a)) draw_overlay(g, a);
    PASO(27);
    if (a->toast_until) draw_toast(g, a);
    if (a->guide_on) draw_guide(g, a);
    gfx_noclip(g);
    PASO(28);
    draw_keys(g, a);
    PASO(29);
    if (!tall) draw_legend(g, a);
    draw_bigknobs(g, a);
    PASO(0);
    if (a->now < a->clip_until) {
        gfx_fill(g, 0, 0, BM_LCD_W, 2, C_RED); gfx_fill(g, 0, BM_LCD_H - 2, BM_LCD_W, 2, C_RED);
        gfx_fill(g, 0, 0, 2, BM_LCD_H, C_RED); gfx_fill(g, BM_LCD_W - 2, 0, 2, BM_LCD_H, C_RED);
    }
}
