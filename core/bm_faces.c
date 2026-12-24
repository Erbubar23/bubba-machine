/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — la cara de cuatro máquinas (2026-12-24, aprobadas en docs/maquetas/bubba):
 *   CUERDA  una guitarra: la cuerda vibra, y se ve dónde y con qué se toca
 *   MODAL   un vibráfono: cada barra es un modo del resonador; su largo es su tono
 *   PIANO   el arpa de un piano de cola con sus cuerdas, apagadores y martillos
 *   BX-7    el panel de una DX7: los 32 algoritmos, el visor de 2 x 16, DATA ENTRY y teclas planas
 * Lo que se mueve sale de las voces que suenan. Todo se calcula una vez por cuadro. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "bm_ui_draw.h"
#include "bm_mach.h"
#include "bm_util.h"
#include "bm_params.h"
#include "bm_phys.h"
#include "bm_piano.h"
#include "bm_fm.h"
#include "bm_lang.h"

#define X0 24                                                 /* debajo de la cabecera */
#define YB (BM_KEYS_Y - 1)

static const int8_t SN[256] = {                               /* seno, una vuelta en 256 */
    0, 3, 6, 9, 12, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 46, 49, 51, 54, 57, 60, 63, 65, 68, 71, 73, 76, 78, 81, 83, 85, 88,
    90, 92, 94, 96, 98, 100, 102, 104, 106, 107, 109, 111, 112, 113, 115, 116, 117, 118, 120, 121, 122, 122, 123, 124, 125, 125, 126, 126, 126, 127, 127, 127,
    127, 127, 127, 127, 126, 126, 126, 125, 125, 124, 123, 122, 122, 121, 120, 118, 117, 116, 115, 113, 112, 111, 109, 107, 106, 104, 102, 100, 98, 96, 94, 92,
    90, 88, 85, 83, 81, 78, 76, 73, 71, 68, 65, 63, 60, 57, 54, 51, 49, 46, 43, 40, 37, 34, 31, 28, 25, 22, 19, 16, 12, 9, 6, 3,
    0, -3, -6, -9, -12, -16, -19, -22, -25, -28, -31, -34, -37, -40, -43, -46, -49, -51, -54, -57, -60, -63, -65, -68, -71, -73, -76, -78, -81, -83, -85, -88,
    -90, -92, -94, -96, -98, -100, -102, -104, -106, -107, -109, -111, -112, -113, -115, -116, -117, -118, -120, -121, -122, -122, -123, -124, -125, -125, -126, -126, -126, -127, -127, -127,
    -127, -127, -127, -127, -126, -126, -126, -125, -125, -124, -123, -122, -122, -121, -120, -118, -117, -116, -115, -113, -112, -111, -109, -107, -106, -104, -102, -100, -98, -96, -94, -92,
    -90, -88, -85, -83, -81, -78, -76, -73, -71, -68, -65, -63, -60, -57, -54, -51, -49, -46, -43, -40, -37, -34, -31, -28, -25, -22, -19, -16, -12, -9, -6, -3,
};
static int isin(int turn) { return SN[turn & 255]; }

static inline void px(bm_gfx *g, int x, int y, uint16_t c)
{
    if (x >= g->cx0 && x < g->cx1 && y >= g->cy0 && y < g->cy1) g->buf[(y - g->y0) * BM_LCD_W + x] = c;
}
static uint16_t mix(uint16_t a, uint16_t b, int f)            /* f 0..256 */
{
    f = bm_clampi(f, 0, 256);
    int r = (a >> 11) + (((b >> 11) - (a >> 11)) * f) / 256, v = ((a >> 5) & 63) + ((((b >> 5) & 63) - ((a >> 5) & 63)) * f) / 256;
    int l = (a & 31) + (((b & 31) - (a & 31)) * f) / 256;
    return (uint16_t)(r << 11 | v << 5 | l);
}
static uint16_t rgb(int r, int v, int b) { return RGB565(bm_clampi(r, 0, 255), bm_clampi(v, 0, 255), bm_clampi(b, 0, 255)); }
static float u7(int v) { return (float)v / 127.0f; }

/* ------------------------------------------------------------ las voces del canal, vistas desde la pantalla */
static struct { uint32_t frame, age[BM_VOICES], t0[BM_VOICES]; float lv; int ms; } H = {.frame = ~0u};

static void voices(const bm_gfx *g, const bm_app *a)
{
    if (H.frame == g->frame) return;
    H.frame = g->frame;
    H.lv = 0.0f; H.ms = 60000;
    for (int i = BM_V_POOL0; i < BM_VOICES; i++) {
        const bm_voice *v = &a->ctx.voice[i];
        if (!v->active) { H.age[i] = 0; continue; }
        if (H.age[i] != v->age + 1u) { H.age[i] = v->age + 1u; H.t0[i] = a->now; }
        if (v->track != a->track) continue;
        float l = fminf(1.0f, bm_phys_level(i) * 16.0f);      /* las dos físicas suenan entre 0.01 y 0.06 */
        int ms = (int)(a->now - H.t0[i]);
        if (l > H.lv) H.lv = l;
        if (ms < H.ms) H.ms = ms;
    }
}

/* ------------------------------------------------------------ lo que comparten CUERDA, MODAL y PIANO */
typedef struct { uint16_t bg, ln, ac, tab; } skin;

static void tabs(bm_gfx *g, const char *first, int on, const skin *k)
{
    const char *const N[4] = {first, "VOICE", "ENV", "LFO"};
    for (int i = 0; i < 4 && gfx_strip_hit(g, 27, 12); i++) {
        int x = 4 + i * 58;
        if (i == on) gfx_fill(g, x, 27, 55, 12, k->tab); else gfx_rect(g, x, 27, 55, 12, k->ln);
        gfx_text_c(g, x + 27, 30, T(N[i]), i == on ? 0 : C_GREY, 1);
    }
}

static void plate(bm_gfx *g, int x, int y, const char *s, uint16_t c, uint16_t bg)
{
    gfx_fill(g, x - 2, y - 2, gfx_text_w(s, 1) + 3, 11, bg);
    gfx_text(g, x, y, s, c, 1);
}

static void lower(bm_gfx *g, const bm_app *a, int eng, const skin *k)
{
    int first, cnt, s = mach_sub(a), t = a->track;
    mach_group(a, &first, &cnt);
    gfx_fill(g, 0, 100, BM_LCD_W, YB - 100, k->bg);
    gfx_hline(g, 0, 99, BM_LCD_W, k->ln);
    for (int j = 0; j < cnt && j < 2; j++) {
        int y = 102 + j * 46;
        if (!gfx_strip_hit(g, y - 2, 47)) continue;
        if (j) gfx_hline(g, 10, y - 1, 220, k->ln);
        bool on = first + j == s;
        if (on && cnt > 1) gfx_fill(g, 5, y + 11, 3, 24, k->ac);
        const bxp *P = mach_row(a, first + j);
        for (int i = 0; i < 4; i++) if (P[i].kind != K_NONE) ui_control(g, a, eng, &P[i], i, y, on);
    }
    if (cnt > 1) return;
    if (a->bx.page != BXP_MAIN) { ui_picture(g, a, 149, 42); return; }
    if (!gfx_strip_hit(g, 149, 42)) return;
    char b[24];
    int n = bm_sound_count(a, t);
    gfx_fill(g, 8, 149, 224, 41, C_BLACK);
    gfx_rect(g, 8, 149, 224, 41, k->ln);
    gfx_text_c(g, 120, 155, bm_sound_name(a, t), k->ac, 2);
    snprintf(b, sizeof b, TF("SOUND %d OF %d"), a->pat.trk[t].source % (n ? n : 1) + 1, n);
    gfx_text_c(g, 120, 176, b, C_GREY, 1);
}

static int tab_of(const bm_app *a)
{
    int first, cnt;
    return a->bx.page == BXP_ENV ? 2 : a->bx.page == BXP_LFO ? 3 : mach_group(a, &first, &cnt) ? 1 : 0;
}

/* ------------------------------------------------------------ CUERDA */
#define SX0 15
#define SX1 239
static void face_string(bm_gfx *g, const bm_app *a)
{
    static const skin K = {RGB565(40, 24, 16), RGB565(104, 68, 40), RGB565(232, 180, 104), RGB565(232, 180, 104)};
    static struct { uint32_t f; int8_t y[SX1 - SX0 + 1]; uint8_t am; } W = {.f = ~0u};
    const uint8_t *p = a->pat.prm[a->track], *m = a->pat.trk[a->track].macro;
    const int yc = 70;
    int ms, exc = p[ST_EXC] % STE_N, bow = m[3];
    voices(g, a);
    ms = H.ms;
    if (W.f != g->frame) {                                    /* la cuerda: seis modos, con lo que suena de verdad */
        W.f = g->frame;
        float br = u7(m[0]), pos = 0.06f + 0.44f * u7(p[ST_POS]), sum = 0.0f, A[6], lv = sqrtf(H.lv);
        memset(W.y, 0, sizeof W.y);
        for (int k = 0; k < 6; k++) { A[k] = fabsf(sinf(3.14159f * (float)(k + 1) * pos)) / (float)(k + 1) * powf(0.35f + 0.65f * br, (float)k * 0.7f); }
        sum = A[0] + A[1] + 0.05f;
        W.am = (uint8_t)bm_clampi((int)((A[0] * 9.0f + (A[1] + A[2]) * 12.0f) / sum * lv), 0, 17);
        float t = (float)(ms % 60000) * 0.001f, l = lv;
        static float acc[SX1 - SX0 + 1];
        memset(acc, 0, sizeof acc);
        for (int k = 0; k < 6 && lv > 0.01f; k++, l *= 0.55f + 0.4f * lv) {
            float w = 3.14159265f * (float)(k + 1) / (float)(SX1 - SX0), c2 = 2.0f * cosf(w), s0 = 0.0f, s1 = sinf(w);
            float am = A[k] / sum * (k ? 12.0f : 9.0f) * l * cosf(t * (float)(k + 1) * 23.0f);
            for (int i = 0; i <= SX1 - SX0; i++) { acc[i] += am * s0; float n = c2 * s1 - s0; s0 = s1; s1 = n; }
        }
        for (int i = 0; i <= SX1 - SX0; i++) W.y[i] = (int8_t)bm_clampi((int)lroundf(acc[i]), -20, 20);
    }
    gfx_fill(g, 0, X0, BM_LCD_W, 17, RGB565(34, 20, 13));
    tabs(g, "STRING", tab_of(a), &K);
    if (gfx_strip_hit(g, 41, 58)) {
        int hole = 13 + 13 * p[ST_BODY] / 127, hx = 118;
        for (int y = g->cy0 > 41 ? g->cy0 : 41; y < 99 && y < g->cy1; y++) {   /* la tapa de madera, con su veta y la boca */
            uint16_t *row = &g->buf[(y - g->y0) * BM_LCD_W];
            int dy = (y - yc) * (y - yc), kn = (y * 7 % 5) * 2;
            for (int x = 0; x < BM_LCD_W; x += 4) {
                int v = isin(y * 77 + isin((x * 17 >> 5) + y * 8) * 57 / 127) * 8 / 127 + kn;
                uint16_t c = rgb(188 + v, 136 + v * 4 / 5, 76 + v / 2);
                for (int i = 0; i < 4; i++) row[x + i] = c;
            }
            for (int x = -hole - 4; x <= hole + 4; x++) {
                int q = x * x + dy;
                if (q <= hole * hole) row[hx + x] = RGB565(28, 16, 10);
                else if (q <= (hole + 4) * (hole + 4) && q > (hole + 1) * (hole + 1)) row[hx + x] = (x + y) & 2 ? RGB565(92, 44, 24) : RGB565(232, 206, 150);
            }
        }
        gfx_fill(g, 196, 41, 44, 58, RGB565(44, 26, 18));     /* el mástil y el puente */
        for (int i = 0; i < 4; i++) gfx_vline(g, 206 + i * 11, 41, 58, RGB565(190, 184, 170));
        gfx_fill(g, 8, yc - 20, 9, 40, RGB565(58, 30, 18));
        gfx_fill(g, 14, yc - 14, 2, 28, RGB565(236, 226, 200));
        uint16_t mc = mix(RGB565(250, 236, 200), RGB565(206, 222, 240), m[2] * 2), sh = mix(0, mc, 150);
        for (int i = 0; i <= SX1 - SX0 && W.am; i++) {        /* lo que barre al vibrar */
            int h = W.am * isin(128 * i / (SX1 - SX0)) / 127;
            for (int y = yc - h; y <= yc + h; y++) if ((SX0 + i + y) & 1) px(g, SX0 + i, y, mix(rgb(170, 124, 72), mc, 115));
        }
        for (int i = 1; i <= SX1 - SX0; i++) {
            int y0 = yc + W.y[i - 1], y1 = yc + W.y[i];
            gfx_line(g, SX0 + i - 1, y0 + 1, SX0 + i, y1 + 1, sh);
            gfx_line(g, SX0 + i - 1, y0, SX0 + i, y1, mc);
        }
        int xp = SX0 + (int)((0.06f + 0.44f * u7(p[ST_POS])) * (float)(SX1 - SX0)), go = ms < 120 ? 4 : 0;   /* dónde se toca, y con qué */
        if (exc == STE_BOW || bow > 63) {
            int z = H.lv > 0.02f ? isin(ms * 256 / 1257) * 8 / 127 : 0;
            for (int y = 41; y < 99; y++) {
                px(g, xp - 4, y, RGB565(96, 44, 24)); px(g, xp - 3, y, RGB565(120, 58, 30));
                for (int i = 1; i < 4; i++) px(g, xp + i, y, (y + z + i) & 3 ? RGB565(240, 236, 224) : RGB565(196, 190, 176));
            }
        } else if (exc == STE_PLUCK) {                        /* el dedo */
            for (int i = 0; i < 24; i++) {
                int w = i > 21 ? 4 : i > 19 ? 7 : i > 17 ? 9 : 10;
                gfx_hline(g, xp - w / 2, yc - 25 + i + go, w, i % 9 == 3 ? RGB565(196, 140, 108) : RGB565(226, 172, 138));
                if (i > 13 && i < 21) gfx_hline(g, xp - 2, yc - 25 + i + go, 5, RGB565(252, 226, 210));
            }
        } else if (exc == STE_PICK) {                         /* la púa */
            for (int i = 0; i < 14; i++) gfx_hline(g, xp - (14 - i) / 2, yc - 17 + i + go, 14 - i, RGB565(232, 64, 52));
            gfx_fill(g, xp - 3, yc - 15 + go, 5, 2, RGB565(255, 150, 130));
        } else {                                              /* la baqueta */
            for (int i = 0; i < 2; i++) gfx_line(g, xp + 3, yc - 13 + i + go, xp + 24, yc - 28 + i, RGB565(222, 190, 140));
            gfx_disc(g, xp, yc - 8 + go, 5, RGB565(206, 198, 186));
            gfx_disc(g, xp - 1, yc - 10 + go, 3, RGB565(250, 246, 236));
        }
        plate(g, 12, 88, bm_sound_name(a, a->track), RGB565(240, 216, 160), RGB565(44, 26, 18));
    }
    lower(g, a, ENG_STRING, &K);
}

/* ------------------------------------------------------------ MODAL: los modos con las cuentas de bm_phys.cpp */
static void face_modal(bm_gfx *g, const bm_app *a)
{
    static const float BAR[16] = {1.0f, 2.756f, 5.404f, 8.933f, 13.344f, 18.64f, 24.81f, 31.87f, 3.932f, 6.45f, 9.54f, 12.15f, 15.8f, 19.9f, 23.4f, 28.2f};
    static const float BELL[16] = {1.0f, 2.0f, 2.4f, 3.0f, 3.89f, 4.35f, 5.404f, 6.23f, 7.12f, 8.15f, 9.21f, 10.65f, 11.9f, 13.4f, 15.1f, 16.8f};
    static const skin K = {RGB565(26, 28, 38), RGB565(62, 70, 92), RGB565(150, 214, 255), RGB565(150, 214, 255)};
    static struct { uint8_t key[6], n, h[16], v[16]; } M;     /* cuántas barras, su largo y cuánto suenan (0..255) */
    const uint8_t *p = a->pat.prm[a->track], *m = a->pat.trk[a->track].macro;
    const uint8_t key[6] = {m[0], m[2], m[3], p[MD_STIFF], p[MD_MODES], 1};
    const int yc = 69;
    if (memcmp(key, M.key, sizeof key)) {
        memcpy(M.key, key, sizeof key);
        float b = u7(m[0]), s = u7(m[2]), z = u7(p[MD_STIFF]) * u7(p[MD_STIFF]), pos = 0.08f + 0.42f * u7(m[3]), v[16], mx = 0.001f;
        M.n = (uint8_t)(4 + p[MD_MODES] * 12 / 127);
        for (int k = 0; k < M.n; k++) {
            float r = s < 0.5f ? (float)(k + 1) + (BAR[k] - (float)(k + 1)) * s * 2.0f : BAR[k] + (BELL[k] - BAR[k]) * (s - 0.5f) * 2.0f;
            r *= 1.0f + z * (float)(k * k) * 0.012f;
            v[k] = (0.22f + 0.78f * fabsf(sinf(3.14159f * (float)(k + 1) * pos))) * powf(0.28f + 0.72f * b, (float)k * 0.65f) / (1.0f + 0.18f * (float)k);
            if (v[k] > mx) mx = v[k];
            M.h[k] = (uint8_t)bm_clampi((int)(52.0f / powf(r, 0.36f)), 12, 52);
        }
        for (int k = 0; k < M.n; k++) M.v[k] = (uint8_t)(255.0f * v[k] / mx);
    }
    voices(g, a);
    gfx_fill(g, 0, X0, BM_LCD_W, 75, RGB565(20, 20, 28));
    tabs(g, "MODAL", tab_of(a), &K);
    if (gfx_strip_hit(g, 40, 59)) {
        int n = M.n, w = 186 / n > 24 ? 24 : 186 / n, x0 = 48 + (186 - w * n) / 2, exc = p[MD_EXC] % MDE_N;
        uint16_t col = m[2] < 64 ? mix(RGB565(164, 84, 44), RGB565(214, 170, 84), m[2] * 4) : mix(RGB565(214, 170, 84), RGB565(206, 216, 232), (m[2] - 64) * 4);
        for (int q = -1; q < 2; q += 2) gfx_line(g, x0 - 4, yc + q * M.h[0] * 28 / 100, x0 + w * n + 4, yc + q * M.h[n - 1] * 28 / 100, RGB565(120, 110, 96));
        int lv = (int)(256.0f * sqrtf(H.lv)), e = lv;
        for (int k = 0; k < n; k++, e = e * (180 + lv / 5) / 256) {
            int q = e * M.v[k] / 256, dy = isin(H.ms * (60 + k * 9) * 41 / 1000) * q * 24 / (127 * 2560), h = M.h[k], x = x0 + k * w, y = yc - h / 2 + dy;
            uint16_t c = mix(mix(RGB565(30, 28, 34), col, 90 + M.v[k] * 165 / 255), C_WHITE, q * 3 / 4);
            gfx_fill(g, x, y, w - 2, h, c);
            gfx_vline(g, x, y, h, mix(c, 0xFFFF, 100));
            gfx_vline(g, x + w - 3, y, h, mix(c, 0, 128));
            gfx_hline(g, x, y + h - 1, w - 2, mix(c, 0, 128));
            for (int z = -1; z < 2; z += 2) px(g, x + (w - 2) / 2, yc + z * h * 28 / 100 + dy, RGB565(20, 20, 28));
        }
        int by = yc - 26, py = by + (int)(52.0f * (0.08f + 0.42f * u7(m[3]))), go = H.ms < 100 ? 0 : 4;   /* dónde y con qué se golpea */
        gfx_fill(g, 18, by, 14, 52, mix(0, col, 205));
        gfx_rect(g, 18, by, 14, 52, mix(0, col, 115));
        if (exc == MDE_MALLET || exc == MDE_STRIKE) {
            int r = exc == MDE_MALLET ? 5 : 3;
            gfx_line(g, 25 + r, py - go, 44, py - 13 - go, RGB565(222, 190, 140));
            gfx_disc(g, 25, py - go, r, exc == MDE_MALLET ? RGB565(206, 60, 70) : RGB565(186, 192, 206));
            if (exc == MDE_MALLET) gfx_disc(g, 24, py - go - 2, 2, RGB565(255, 120, 120));
        } else {                                              /* DUST y NOISE: los granos caen */
            uint32_t r = 2654435761u * (uint32_t)(1 + (H.lv > 0.01f ? H.ms / 80 : 0));
            for (int i = 0, q = exc == MDE_DUST ? 4 + p[MD_DENS] / 6 : 40; i < q; i++, r = r * 1664525u + 1013904223u)
                px(g, 12 + (int)((r >> 24) % 26), py - 6 + (int)((r >> 16 & 255) % 13), exc == MDE_DUST ? RGB565(255, 214, 120) : RGB565(190, 220, 255));
        }
        const char *nm = bm_sound_name(a, a->track);
        plate(g, 234 - gfx_text_w(nm, 1), 88, nm, K.ac, RGB565(20, 20, 28));
    }
    lower(g, a, ENG_MODAL, &K);
}

/* ------------------------------------------------------------ PIANO */
static int rim(int x)                                         /* la curva de la cola */
{
    int q = bm_clampi((x - 84) * 256 / 140, 0, 256);
    return 43 + 24 * (q * q / 256 * (768 - 2 * q) / 256) / 256;
}

static void face_piano(bm_gfx *g, const bm_app *a)
{
    static const skin K = {RGB565(22, 18, 20), RGB565(92, 76, 48), RGB565(226, 186, 104), RGB565(250, 232, 190)};
    static struct { uint32_t f; uint8_t e[55], hit[55], up[55]; } P = {.f = ~0u};   /* cada grupo de cuerdas: cuánto suena, su martillo y su apagador */
    const uint8_t *p = a->pat.prm[a->track], *m = a->pat.trk[a->track].macro;
    voices(g, a);
    if (P.f != g->frame) {
        P.f = g->frame;
        memset(P.e, 0, sizeof P.e); memset(P.hit, 0, sizeof P.hit); memset(P.up, p[PN_PEDAL] ? 1 : 0, sizeof P.up);
        for (int i = BM_V_POOL0; i < BM_VOICES; i++) {
            const bm_voice *v = &a->ctx.voice[i];
            if (!v->active || v->track != a->track) continue;
            int q = bm_clampi(((int)v->note - 9) * 54 / 87, 0, 54), e = bm_clampi((int)(255.0f * sqrtf(3.0f * bm_piano_level(i))), 0, 255);
            if (e > P.e[q]) P.e[q] = (uint8_t)e;
            if (a->now - H.t0[i] < 120) P.hit[q] = 1;
            if (v->gate) P.up[q] = 1;
        }
    }
    gfx_fill(g, 0, X0, BM_LCD_W, 75, RGB565(15, 13, 15));
    tabs(g, "PIANO", tab_of(a), &K);
    if (gfx_strip_hit(g, 41, 58)) {
        for (int x = 6; x < 234; x++) {                       /* el borde, el fieltro rojo y el arpa dorada */
            int top = rim(x);
            for (int y = g->cy0 > top ? g->cy0 : top; y < 99 && y < g->cy1; y++) {
                int d = y - top, s = (x * 3 + y) % 23 < 2;
                g->buf[(y - g->y0) * BM_LCD_W + x] = d < 1 ? RGB565(120, 104, 88) : d < 3 || x < 8 || x > 231 ? RGB565(40, 28, 24) : d < 6 ? RGB565(150, 40, 36)
                    : s ? RGB565(126, 90, 40) : RGB565(110, 78, 40);
            }
        }
        for (int i = 0; i < 2; i++) for (int j = rim(72 + i * 74) + 6; j < 78; j++) gfx_hline(g, 72 + i * 74 + j / 9, j, 3, RGB565(150, 112, 56));
        uint16_t felt = mix(RGB565(244, 238, 224), RGB565(150, 140, 132), m[2] * 2);
        for (int q = 0; q < 55; q++) {
            int x = 12 + q * 4, y0 = rim(x) + 7, e = P.e[q], up = P.up[q] ? 3 : 0, go = P.hit[q] ? 5 : 0;
            uint16_t c = q < 15 ? RGB565(255, 186, 126) : RGB565(196, 198, 208);
            if (e > 8) {
                int h = 1 + e * 2 / 255;
                for (int y = y0; y < 82; y++) {
                    int w = h * isin(128 * (y - y0) / (82 - y0)) / 127;
                    for (int i = -w; i <= w; i++) px(g, x + i, y, mix(RGB565(112, 84, 40), RGB565(255, 250, 230), (90 + e * 166 / 255) * (i ? 7 : 10) / 10));
                    if (m[3] > 25) px(g, x + w + 1 + m[3] / 85, y, mix(RGB565(112, 84, 40), RGB565(255, 214, 120), e));   /* la segunda cuerda, desafinada */
                }
            } else gfx_vline(g, x, y0, 82 - y0, mix(0, c, 200));
            if (q < 46) { gfx_fill(g, x - 1, 79 - up, 3, 4, RGB565(12, 10, 12)); gfx_hline(g, x - 1, 83 - up, 3, RGB565(236, 230, 216)); }
            gfx_fill(g, x, 93 - go, 1, 6 + go, RGB565(176, 128, 78));
            gfx_fill(g, x - 1, 89 - go, 3, 4, go ? 0xFFFF : felt);
        }
        gfx_text_r(g, 234, 44, bm_sound_name(a, a->track), K.ac, 1);
    }
    lower(g, a, ENG_PIANO, &K);
}

/* ------------------------------------------------------------ BX-7 */
#define DX_BG  RGB565(36, 32, 31)
#define DX_IN  RGB565(24, 19, 18)
#define DX_INK RGB565(178, 172, 164)
#define DX_TEAL RGB565(0, 150, 160)
#define DX_LIT RGB565(60, 214, 216)

/* Los 32 algoritmos ya acomodados: columnas, y de cada operador (el 6 primero) altura, columna y a quién
 * modula (7: a nadie, es portadora). Lo comprueba tests/test_core.c contra bm_fm_alg_graph. */
const bm_alg_map bm_alg_maps[32] = {
    {2, {0x311, 0x212, 0x113, 0x017, 0x105, 0x007}},
    {2, {0x311, 0x212, 0x113, 0x017, 0x105, 0x007}},
    {2, {0x211, 0x112, 0x017, 0x204, 0x105, 0x007}},
    {2, {0x211, 0x112, 0x017, 0x204, 0x105, 0x007}},
    {3, {0x121, 0x027, 0x113, 0x017, 0x105, 0x007}},
    {3, {0x121, 0x027, 0x113, 0x017, 0x105, 0x007}},
    {3, {0x221, 0x123, 0x113, 0x017, 0x105, 0x007}},
    {3, {0x221, 0x123, 0x113, 0x017, 0x105, 0x007}},
    {3, {0x221, 0x123, 0x113, 0x017, 0x105, 0x007}},
    {3, {0x122, 0x112, 0x017, 0x204, 0x105, 0x007}},
    {3, {0x122, 0x112, 0x017, 0x204, 0x105, 0x007}},
    {4, {0x133, 0x123, 0x113, 0x017, 0x105, 0x007}},
    {4, {0x133, 0x123, 0x113, 0x017, 0x105, 0x007}},
    {4, {0x232, 0x222, 0x113, 0x017, 0x105, 0x007}},
    {4, {0x232, 0x222, 0x113, 0x017, 0x105, 0x007}},
    {3, {0x221, 0x125, 0x213, 0x115, 0x105, 0x007}},
    {3, {0x221, 0x125, 0x213, 0x115, 0x105, 0x007}},
    {3, {0x321, 0x222, 0x125, 0x115, 0x105, 0x007}},
    {3, {0x121, 0x027, 0x017, 0x204, 0x105, 0x007}},
    {4, {0x132, 0x122, 0x027, 0x114, 0x017, 0x007}},
    {4, {0x131, 0x037, 0x027, 0x114, 0x017, 0x007}},
    {4, {0x131, 0x037, 0x027, 0x017, 0x105, 0x007}},
    {4, {0x131, 0x037, 0x027, 0x114, 0x017, 0x007}},
    {5, {0x141, 0x047, 0x037, 0x027, 0x017, 0x007}},
    {5, {0x141, 0x047, 0x037, 0x027, 0x017, 0x007}},
    {4, {0x132, 0x122, 0x027, 0x114, 0x017, 0x007}},
    {4, {0x132, 0x122, 0x027, 0x114, 0x017, 0x007}},
    {3, {0x027, 0x212, 0x113, 0x017, 0x105, 0x007}},
    {4, {0x131, 0x037, 0x123, 0x027, 0x017, 0x007}},
    {4, {0x037, 0x222, 0x123, 0x027, 0x017, 0x007}},
    {5, {0x141, 0x047, 0x037, 0x027, 0x017, 0x007}},
    {6, {0x057, 0x047, 0x037, 0x027, 0x017, 0x007}},
};
#define A_DEP(q) ((q) >> 8 & 7)
#define A_COL(q) ((q) >> 4 & 7)
#define A_TO(q)  ((q) & 7)

static void printed(bm_gfx *g, int alg, int y0)               /* impresos en el panel; el que suena, en su tecla */
{
    for (int n = 0; n < 32; n++) {
        const bm_alg_map *m = &bm_alg_maps[n];
        int x = 4 + n % 16 * 29 / 2, y = y0 + n / 16 * 17, p = m->cols > 4 ? 2 : 3, bx = x + 7 - m->cols * p / 2;
        if (!gfx_strip_hit(g, y - 1, 16)) continue;
        uint16_t k = n == alg ? 0 : DX_INK;
        if (n == alg) gfx_fill(g, x - 1, y - 1, 15, 16, DX_LIT);
        for (int i = 0; i < 6; i++) {
            int q = m->op[i], ox = bx + A_COL(q) * p, oy = y + 11 - A_DEP(q) * 3;
            gfx_fill(g, ox, oy, p - 1, 2, k);
            if (A_TO(q) < 6) { int d = m->op[A_TO(q)]; gfx_line(g, ox, oy + 2, bx + A_COL(d) * p, y + 10 - A_DEP(d) * 3, k); }
        }
        gfx_hline(g, bx, y + 13, m->cols * p - 1, k);
    }
}

static void operators(bm_gfx *g, const uint8_t *v, int x0, int y0, int w, int h, int sel, int lv)
{
    if (!gfx_strip_hit(g, y0, h)) return;
    int alg = v[BM_FM_ALG] & 31, car = bm_fm_carriers(alg), mx = 1, bh = h > 50 ? 13 : 9, bx[6], by[6];
    const bm_alg_map *m = &bm_alg_maps[alg];
    uint8_t mods[6]; int8_t fb[2];
    bm_fm_alg_graph(alg, mods, fb);
    for (int i = 0; i < 6; i++) if (A_DEP(m->op[i]) > mx) mx = A_DEP(m->op[i]);
    int cw = w / m->cols, rh = (h - bh - 5) / mx, bw = cw - 5 > 20 ? 20 : cw - 5;
    if (rh > bh + 7) rh = bh + 7;
    for (int i = 0; i < 6; i++) { bx[i] = x0 + A_COL(m->op[i]) * w / m->cols + (cw - bw) / 2; by[i] = y0 + h - bh - 3 - A_DEP(m->op[i]) * rh; }
    for (int j = 0; j < 6; j++) for (int i = 0; i < 6; i++) if (i != j && mods[j] >> i & 1) gfx_line(g, bx[i] + bw / 2, by[i] + bh, bx[j] + bw / 2, by[j] - 1, DX_INK);
    gfx_hline(g, x0, y0 + h - 1, w, DX_INK);
    for (int i = 0; i < 6; i++) if (car >> i & 1) gfx_vline(g, bx[i] + bw / 2, by[i] + bh, y0 + h - 1 - by[i] - bh, DX_INK);
    if (v[BM_FM_FB] && fb[0] >= 0 && fb[1] >= 0) {
        int f = fb[0], t = fb[1], xr = bx[f] + bw + 2;
        gfx_hline(g, bx[f] + bw, by[f] + bh / 2, 3, C_ORANGE);
        gfx_vline(g, xr, by[t] - 2, by[f] - by[t] + bh / 2 + 3, C_ORANGE);
        gfx_hline(g, bx[t] + bw / 2, by[t] - 2, xr - bx[t] - bw / 2, C_ORANGE);
        gfx_vline(g, bx[t] + bw / 2, by[t] - 2, 2, C_ORANGE);
    }
    for (int i = 0; i < 6; i++) {
        int n = 5 - i, ca = car >> i & 1, ol = v[i * BM_FM_OP + FMO_OL], e = lv * ol / 99;
        uint16_t c = mix(ca ? mix(0, RGB565(30, 190, 196), 90 + ol * 166 / 99) : RGB565(58, 50, 48), 0xFFFF, e * 6 / 10);
        char b[2] = {(char)('1' + n), 0};
        gfx_fill(g, bx[i], by[i], bw, bh, c);
        gfx_rect(g, bx[i], by[i], bw, bh, n == sel ? 0xFFFF : ca ? c : DX_INK);
        if (n == sel) gfx_rect(g, bx[i] - 1, by[i] - 1, bw + 2, bh + 2, 0xFFFF);
        gfx_text(g, bx[i] + bw / 2 - 2, by[i] + bh / 2 - 3, b, (c >> 5 & 63) > 30 ? 0 : 0xFFFF, 1);
    }
}

static void led7(bm_gfx *g, int x, int y, int n)
{
    static const uint8_t SEG[10] = {119, 36, 93, 109, 46, 107, 123, 37, 127, 111};
    static const uint8_t R[7][4] = {{2, 0, 7, 2}, {0, 2, 2, 8}, {9, 2, 2, 8}, {2, 10, 7, 2}, {0, 12, 2, 8}, {9, 12, 2, 8}, {2, 20, 7, 2}};
    for (int i = 0; i < 7; i++) gfx_fill(g, x + R[i][0], y + R[i][1], R[i][2], R[i][3], n >= 0 && SEG[n] >> i & 1 ? RGB565(255, 44, 28) : RGB565(46, 8, 8));
}

static void lcd16(bm_gfx *g, int x, int y, const char *s)     /* 5x7 al doble de alto, como el visor de 2 x 16 */
{
    if (!gfx_strip_hit(g, y, 14)) return;
    for (int n = 0; s[n] && n < 16; n++) {
        const uint8_t *f = bm_font5x7[(uint8_t)s[n] < 32 || (uint8_t)s[n] > 127 ? 0 : (uint8_t)s[n] - 32];
        for (int r = 0; r < 7; r++) for (int i = 0; i < 5; i++) if (f[r] >> (4 - i) & 1) gfx_fill(g, x + n * 12 + i * 2, y + r * 2, 2, 2, RGB565(12, 26, 32));
    }
}

static void env4(bm_gfx *g, int x, int y, int w, int h, const uint8_t *r, const uint8_t *l, uint16_t c)
{
    if (!gfx_strip_hit(g, y, h)) return;
    float sum = 0.35f, tm[4], X = (float)x, q = (float)l[3] / 99.0f;
    for (int i = 0; i < 4; i++) { tm[i] = 0.12f + (float)(99 - r[i]) / 99.0f; sum += tm[i]; }
#define EY(v) (y + (int)((float)(h - 1) * (1.0f - (v))))
    for (int i = 0; i < 4; i++) {
        if (i == 3) { float n = X + (float)w * 0.35f / sum; gfx_line(g, (int)X, EY(q), (int)n, EY(q), c); X = n; }
        float n = X + (float)w * tm[i] / sum, v = (float)l[i] / 99.0f;
        gfx_line(g, (int)X, EY(q), (int)n, EY(v), c);
        X = n; q = v;
    }
#undef EY
}

/* una tecla plana: la parte clara es cuánto lleva; el nombre, encima */
void face_key(bm_gfx *g, const char *name, const char *val, int pct, int k, int y, int h, bool on, bool hot)
{
    int x = 4 + k * 58;
    if (!gfx_strip_hit(g, y - 1, h + 11)) return;
    if (gfx_text_w(name, 1) <= 57) gfx_text_c(g, x + 28, y, name, on ? 0xFFFF : DX_INK, 1); else gfx_small(g, x + 28 - gfx_small_w(name) / 2, y + 1, name, on ? 0xFFFF : DX_INK);
    y += 8;
    gfx_fill(g, x, y, 56, h, on ? DX_TEAL : RGB565(16, 56, 60));
    gfx_fill(g, x, y, 56 * bm_clampi(pct, 0, 255) / 255, h, on ? RGB565(52, 196, 202) : RGB565(24, 80, 84));
    if (on) gfx_fill(g, x, y, 3, h, bm_knob_color(k));
    uint16_t c = on ? 0 : RGB565(206, 226, 222);
    if (gfx_text_w(val, 1) <= 52) gfx_text_c(g, x + 29, y + (h - 7) / 2, val, c, 1); else gfx_small(g, x + 29 - gfx_small_w(val) / 2, y + (h - 5) / 2, val, c);
    if (hot) gfx_rect(g, x - 1, y - 1, 58, h + 2, 0xFFFF);
}

static void face_dx(bm_gfx *g, const bm_app *a)
{
    static const char *const TN[4] = {"VOICE", "OPS", "ENV", "LFO"};
    static const uint16_t TC[4] = {DX_TEAL, RGB565(128, 118, 190), DX_TEAL, RGB565(190, 116, 74)};
    static struct { uint32_t f; uint8_t v[BM_FM_PATCH]; char l1[20], l2[24]; int pct, lv; uint16_t c; bool moved; } D = {.f = ~0u};
    int t = a->track, first, cnt, s, pg = a->bx.page, tab = pg == BXP_ENV ? 2 : pg == BXP_LFO ? 3 : pg == BXP_EDIT && a->bx.edit != BXE_GLO;
    int op = pg == BXP_EDIT && a->bx.edit <= BXE_OP6 ? a->bx.edit : -1;
    mach_group(a, &first, &cnt);
    s = mach_sub(a);
    voices(g, a);
    if (D.f != g->frame) {                                    /* lo que dice el visor: lo último que se movió, o lo primero de la fila */
        D.f = g->frame;
        bm_fm_patch_of(&a->pat, t, NULL, D.v);
        D.lv = 0;
        for (int i = BM_V_POOL0; i < BM_VOICES; i++) {
            const bm_voice *v = &a->ctx.voice[i];
            if (v->active && v->track == t) { int e = bm_clampi(255 - (int)(a->now - H.t0[i]) / 6, v->gate ? 60 : 0, 255); if (e > D.lv) D.lv = e; }
        }
        const bxp *P = &mach_row(a, s)[0];
        char v[12];
        D.moved = a->ov.on;
        const char *nm = a->ov.on ? a->ov.title : T(P->name);
        if (a->ov.on) { snprintf(v, sizeof v, "%s", a->ov.val); D.pct = a->ov.pct; D.c = a->ov.color; }
        else { mach_fmt(P, mach_get(a, P), v, sizeof v); D.pct = (mach_get(a, P) - P->lo) * 255 / (P->max > P->lo ? P->max - P->lo : 1); D.c = RGB565(236, 226, 170); }
        if (tab || a->ov.on || pg == BXP_EDIT) {
            char bits[7] = "000000";
            for (int i = 0; i < 6; i++) if (D.v[(5 - i) * BM_FM_OP + FMO_OL]) bits[i] = '1';
            snprintf(D.l1, sizeof D.l1, "ALG%2d %s", (D.v[BM_FM_ALG] & 31) + 1, bits);
            if (op >= 0) snprintf(D.l1 + strlen(D.l1), 5, " OP%d", op + 1);
            snprintf(D.l2, sizeof D.l2, strlen(nm) + strlen(v) > 13 ? "%s=%s" : "%s = %s", nm, v);
        } else {
            snprintf(D.l1, sizeof D.l1, "INTERNAL VOICE");
            snprintf(D.l2, sizeof D.l2, "INT%2d %s", a->pat.trk[t].source + 1, bm_sound_name(a, t));
        }
    }
    gfx_fill(g, 0, X0, BM_LCD_W, YB - X0, DX_BG);
    for (int i = 0; i < 4 && gfx_strip_hit(g, 26, 10); i++) {
        gfx_fill(g, 4 + i * 58, 26, 56, 10, i == tab ? TC[i] : mix(0, TC[i], 82));
        gfx_text_c(g, 32 + i * 58, 28, T(TN[i]), i == tab ? 0 : RGB565(214, 206, 198), 1);
    }
    if (gfx_strip_hit(g, 38, 34)) {
        int n = a->pat.trk[t].source + 1;
        gfx_fill(g, 0, 38, BM_LCD_W, 34, RGB565(10, 8, 8));
        led7(g, 5, 44, n > 9 ? n / 10 % 10 : -1);
        led7(g, 20, 44, n % 10);
        gfx_fill(g, 36, 39, 202, 32, RGB565(132, 164, 160));
        lcd16(g, 41, 41, D.l1);
        lcd16(g, 41, 56, D.l2);
    }
    bool main = !tab;
    int y1 = 192 - cnt * 18, y0 = main ? 111 : 75, h = y1 - y0 - 3;
    if (main) { gfx_fill(g, 0, 72, BM_LCD_W, 35, DX_IN); printed(g, D.v[BM_FM_ALG] & 31, 74); }
    if (gfx_strip_hit(g, y0, h)) {                            /* DATA ENTRY: uno solo, sigue a la perilla que se mueve */
        int hh = h - 10, y = y0 + 10, k = y + 2 + (hh - 11) * (255 - bm_clampi(D.pct, 0, 255)) / 255;
        gfx_text(g, 4, y0, "DATA", 0xFFFF, 1);
        gfx_fill(g, 4, y, 20, hh, RGB565(12, 9, 9)); gfx_rect(g, 4, y, 20, hh, RGB565(74, 66, 62)); gfx_fill(g, 13, y + 3, 2, hh - 6, 0);
        for (int i = 0; i <= 8; i++) gfx_hline(g, 27, y + 3 + i * (hh - 7) / 8, i % 4 ? 3 : 5, DX_INK);
        gfx_fill(g, 5, k, 18, 7, RGB565(66, 60, 58)); gfx_hline(g, 5, k + 3, 18, D.c); gfx_rect(g, 5, k, 18, 7, RGB565(96, 88, 84));
    }
    if (main) operators(g, D.v, 40, y0, 196, h, -1, D.lv);
    else if (op >= 0) {
        const uint8_t *o = &D.v[(5 - op) * BM_FM_OP];
        operators(g, D.v, 38, y0 - 2, 104, h + 2, op, D.lv);
        gfx_vline(g, 148, y0, h, DX_INK);
        gfx_hline(g, 148, y0 + h - 1, 88, DX_INK);
        if (first < 4) env4(g, 150, y0 + 2, 85, h - 5, o + FMO_R1, o + FMO_L1, 0xFFFF);
        else {                                                /* SCALING y CURVES: cuánto sube o baja a cada lado de BREAK */
            int xb = 150 + 85 * o[FMO_BP] / 99, ym = y0 + h / 2;
            gfx_vline(g, xb, y0, h - 1, RGB565(96, 88, 82));
            for (int j = 0; j < 2; j++) {
                int dep = o[j ? FMO_RD : FMO_LD], cv = o[j ? FMO_RC : FMO_LC] & 3, up = cv > 1 ? -1 : 1, ex = cv == 1 || cv == 2, py = ym;
                for (int x = 1; x <= (j ? 235 - xb : xb - 150); x++) {
                    int q = x * 256 / 85, y = ym + up * (ex ? q * q / 256 : q) * dep * (h / 2 - 3) / (99 * 256);
                    y = bm_clampi(y, y0, y0 + h - 3);
                    gfx_line(g, j ? xb + x - 1 : xb - x + 1, py, j ? xb + x : xb - x, y, j ? C_ORANGE : DX_LIT);
                    py = y;
                }
            }
        }
    } else if (gfx_strip_hit(g, y0, h)) {
        gfx_fill(g, 40, y0, 196, h, DX_IN);
        gfx_vline(g, 40, y0, h, DX_INK); gfx_hline(g, 40, y0 + h - 1, 196, DX_INK);
        for (int i = 1; i < 4; i++) for (int x = 44; x < 236; x += 4) px(g, x, y0 + i * h / 4, RGB565(96, 88, 82));
        if (pg == BXP_LFO) {
            int am = mach_lfo_amt(a), ym = y0 + h / 2, A = am ? (h - 8) * 4 / 10 : 0, py = ym;
            for (int x = 0; x < 176; x++) {
                int y = ym - (int)(ui_lfo_at(a, ENG_FM, a->pat.prm[t], (float)x / 176.0f) * (float)A);
                if (x) gfx_line(g, 43 + x, py, 44 + x, y, am ? DX_LIT : C_GREY);
                py = y;
            }
            if (am) {
                float x = ui_lfo_now(g, a, ENG_FM);
                gfx_fill(g, 42 + (int)(x * 176.0f), ym - 3 - (int)(ui_lfo_at(a, ENG_FM, a->pat.prm[t], x) * (float)A), 6, 6, 0xFFFF);
            } else gfx_text_c(g, 138, y0 + 4, T("RAISE PMD OR AMD"), C_ORANGE, 1);
        } else if (pg == BXP_EDIT) {                          /* la envolvente de afinación: la línea del medio es la nota */
            gfx_hline(g, 41, y0 + h / 2, 195, RGB565(128, 118, 190));
            env4(g, 44, y0 + 3, 188, h - 8, D.v + 126, D.v + 130, 0xFFFF);
            gfx_text(g, 44, y0 + 3, T("PITCH ENVELOPE"), DX_INK, 1);
        } else {
            const bm_track *tr = &a->pat.trk[t];
            int b = y0 + h - 2, sy = b - (h - 8) * (52 + tr->sustain * 204 / 127) / 320;
            int X[5] = {42, 44 + tr->attack * 38 / 127};
            X[2] = X[1] + 11 + tr->macro[2] * 34 / 127; X[3] = X[2] + 34; X[4] = X[3] + 11 + tr->macro[3] * 34 / 127;
            int Y[5] = {b, y0 + 6, sy, sy, b};
            for (int i = 0; i < 4; i++) gfx_line(g, X[i], Y[i], X[i + 1], Y[i + 1], 0xFFFF);
            gfx_text_r(g, 234, y0 + 4, T("ALL OPERATORS"), DX_INK, 1);
        }
    }
    for (int j = 0; j < cnt; j++) {
        int y = y1 + j * 18;
        if (!gfx_strip_hit(g, y - 1, 20)) continue;
        bool on = first + j == s;
        const bxp *P = mach_row(a, first + j);
        if (on && cnt > 1) gfx_fill(g, 0, y, 2, 17, DX_LIT);
        for (int k = 0; k < 4; k++) {
            char b[12];
            if (P[k].kind == K_NONE) continue;
            int v = mach_get(a, &P[k]);
            mach_fmt(&P[k], v, b, sizeof b);
            face_key(g, T(P[k].name), b, (v - P[k].lo) * 255 / (P[k].max > P[k].lo ? P[k].max - P[k].lo : 1), k, y, 9, on, on && a->ov.on && a->ov.enc == k);
        }
    }
}

bool face_draw(bm_gfx *g, const bm_app *a)
{
    int p = a->bx.page;
    if (p != BXP_MAIN && p != BXP_EDIT && p != BXP_ENV && p != BXP_LFO) return false;
    switch (a->pat.trk[a->track].engine) {
    case ENG_STRING: face_string(g, a); return true;
    case ENG_MODAL: face_modal(g, a); return true;
    case ENG_PIANO: face_piano(g, a); return true;
    case ENG_FM: face_dx(g, a); return true;
    default: return false;
    }
}
