/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — primitivas gráficas y render por tiles. */
#include <string.h>
#include "bm_gfx.h"
#include "bm_pattern.h"
#include "bm_lang.h"

static uint16_t strip_buf[BM_LCD_W * BM_STRIP_H];
static uint16_t tile_buf[BM_TILE_W * BM_STRIP_H];

static const uint16_t PALETTES[BM_THEMES][15] = {
    /* 0 = NEON (original 0.6) */
    {RGB565(10, 11, 16), RGB565(22, 25, 37), RGB565(44, 50, 71), RGB565(124, 134, 162), RGB565(234, 246, 255),
     RGB565(0, 240, 255), RGB565(255, 138, 0), RGB565(255, 0, 85), RGB565(112, 255, 152), RGB565(255, 210, 63),
     RGB565(255, 43, 214), RGB565(157, 123, 255), RGB565(61, 123, 255), RGB565(255, 210, 63), RGB565(182, 255, 0)},
    /* 1 = STUDIO (pizarra sobria y tonos suaves) */
    {RGB565(14, 17, 23), RGB565(27, 33, 45), RGB565(54, 64, 84), RGB565(138, 148, 168), RGB565(235, 238, 242),
     RGB565(64, 200, 216), RGB565(226, 150, 64), RGB565(220, 76, 98), RGB565(112, 212, 156), RGB565(224, 192, 92),
     RGB565(204, 108, 184), RGB565(155, 142, 228), RGB565(92, 140, 224), RGB565(224, 192, 92), RGB565(168, 214, 78)},
    /* 2 = AMBER (fósforo ámbar retro) */
    {RGB565(12, 9, 5), RGB565(29, 22, 13), RGB565(62, 46, 26), RGB565(158, 126, 82), RGB565(255, 234, 190),
     RGB565(255, 178, 24), RGB565(255, 124, 16), RGB565(255, 64, 32), RGB565(218, 176, 78), RGB565(255, 214, 96),
     RGB565(236, 144, 48), RGB565(206, 142, 64), RGB565(186, 128, 52), RGB565(255, 214, 96), RGB565(232, 196, 62)},
    /* 3 = DAYLIGHT (alto contraste para exterior) */
    {RGB565(0, 0, 0), RGB565(26, 32, 46), RGB565(58, 70, 96), RGB565(172, 184, 210), RGB565(255, 255, 255),
     RGB565(0, 255, 255), RGB565(255, 162, 0), RGB565(255, 36, 96), RGB565(72, 255, 136), RGB565(255, 232, 48),
     RGB565(255, 84, 224), RGB565(178, 148, 255), RGB565(84, 160, 255), RGB565(255, 232, 48), RGB565(204, 255, 0)},
};

/* el color de cada máquina, el de su aparato: BR-8, BP-1, BB-303, B-MINI, BITTAL, BUNO-6, BX-7, CUERDA, MODAL, PIANO */
#define MACH_N 10
static const uint16_t MACH[BM_THEMES][MACH_N] = {
    {RGB565(255, 150, 40), RGB565(255, 110, 150), RGB565(176, 182, 200), RGB565(230, 150, 80), RGB565(190, 120, 255), RGB565(90, 170, 255), RGB565(80, 220, 190), RGB565(236, 186, 110), RGB565(150, 214, 255), RGB565(250, 232, 190)},
    {RGB565(226, 150, 64), RGB565(204, 108, 184), RGB565(168, 174, 190), RGB565(206, 140, 84), RGB565(155, 142, 228), RGB565(92, 140, 224), RGB565(84, 190, 168), RGB565(206, 164, 104), RGB565(136, 186, 220), RGB565(222, 208, 176)},
    {RGB565(255, 124, 16), RGB565(236, 144, 48), RGB565(232, 196, 62), RGB565(255, 178, 24), RGB565(206, 142, 64), RGB565(218, 176, 78), RGB565(214, 188, 96), RGB565(240, 168, 72), RGB565(226, 200, 130), RGB565(255, 224, 160)},
    {RGB565(255, 162, 0), RGB565(255, 84, 224), RGB565(190, 200, 220), RGB565(255, 176, 96), RGB565(178, 148, 255), RGB565(84, 160, 255), RGB565(80, 240, 200), RGB565(255, 200, 110), RGB565(150, 220, 255), RGB565(255, 240, 200)},
};

uint16_t bm_pal[21] = {
    RGB565(10, 11, 16), RGB565(22, 25, 37), RGB565(44, 50, 71), RGB565(124, 134, 162), RGB565(234, 246, 255),
    RGB565(0, 240, 255), RGB565(255, 138, 0), RGB565(255, 0, 85), RGB565(112, 255, 152), RGB565(255, 210, 63),
    RGB565(255, 43, 214), RGB565(157, 123, 255), RGB565(61, 123, 255), RGB565(255, 210, 63), RGB565(182, 255, 0),
    RGB565(255, 150, 40), RGB565(255, 110, 150), RGB565(176, 182, 200), RGB565(230, 150, 80), RGB565(190, 120, 255), RGB565(90, 170, 255)
};

static const uint16_t *mach_col = MACH[0];

void bm_gfx_theme(int theme)
{
    memcpy(bm_pal, PALETTES[theme & 3], sizeof PALETTES[0]);
    mach_col = MACH[theme & 3];
    memcpy(bm_pal + 15, mach_col, 6 * sizeof mach_col[0]);
}

void bm_gfx_machines(const uint8_t eng[6])
{
    static const uint8_t AT[ENG_COUNT] = {[ENG_BREAK] = 1, [ENG_ACID] = 2, [ENG_MINI] = 3, [ENG_BITTAL] = 4, [ENG_BUNO] = 5, [ENG_FM] = 6,
                                          [ENG_STRING] = 7, [ENG_MODAL] = 8, [ENG_PIANO] = 9};
    for (int t = 0; t < 6; t++) bm_pal[15 + t] = mach_col[AT[eng[t] % ENG_COUNT]];
}

void gfx_noclip(bm_gfx *g)
{
    g->cx0 = 0; g->cx1 = BM_LCD_W;
    g->cy0 = g->y0; g->cy1 = g->y0 + BM_STRIP_H;
}

void gfx_clip(bm_gfx *g, int x, int y, int w, int h)
{
    gfx_noclip(g);
    if (x > g->cx0) g->cx0 = x;
    if (y > g->cy0) g->cy0 = y;
    if (x + w < g->cx1) g->cx1 = x + w;
    if (y + h < g->cy1) g->cy1 = y + h;
}

bool gfx_strip_hit(const bm_gfx *g, int y, int h)
{
    return y < g->y0 + BM_STRIP_H && y + h > g->y0;
}

static inline void px(bm_gfx *g, int x, int y, uint16_t c)
{
    if (x >= g->cx0 && x < g->cx1 && y >= g->cy0 && y < g->cy1)
        g->buf[(y - g->y0) * BM_LCD_W + x] = c;
}

void gfx_fill(bm_gfx *g, int x, int y, int w, int h, uint16_t c)
{
    int x0 = x < g->cx0 ? g->cx0 : x, x1 = x + w > g->cx1 ? g->cx1 : x + w;
    int y0 = y < g->cy0 ? g->cy0 : y, y1 = y + h > g->cy1 ? g->cy1 : y + h;
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *row = &g->buf[(yy - g->y0) * BM_LCD_W];
        for (int xx = x0; xx < x1; xx++) row[xx] = c;
    }
}

void gfx_hline(bm_gfx *g, int x, int y, int w, uint16_t c) { gfx_fill(g, x, y, w, 1, c); }
void gfx_vline(bm_gfx *g, int x, int y, int h, uint16_t c) { gfx_fill(g, x, y, 1, h, c); }

void gfx_rect(bm_gfx *g, int x, int y, int w, int h, uint16_t c)
{
    gfx_hline(g, x, y, w, c); gfx_hline(g, x, y + h - 1, w, c);
    gfx_vline(g, x, y, h, c); gfx_vline(g, x + w - 1, y, h, c);
}

/* Bresenham. Sale enseguida si la línea no toca el recorte (lo normal: cada franja recorre todas
 * las líneas de la escena), y deja de avanzar cuando ya pasó del recorte: los píxeles que dibuja
 * son los mismos. */
void gfx_line(bm_gfx *g, int x0, int y0, int x1, int y1, uint16_t c)
{
    int xlo = x0 < x1 ? x0 : x1, xhi = x0 < x1 ? x1 : x0;
    int ylo = y0 < y1 ? y0 : y1, yhi = y0 < y1 ? y1 : y0;
    if (yhi < g->cy0 || ylo >= g->cy1 || xhi < g->cx0 || xlo >= g->cx1) return;
    if (y0 == y1) { gfx_fill(g, xlo, y0, xhi - xlo + 1, 1, c); return; }
    if (x0 == x1) { gfx_fill(g, x0, ylo, 1, yhi - ylo + 1, c); return; }
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    for (;;) {
        if (sy > 0 ? y0 >= g->cy1 : y0 < g->cy0) break;          /* ya pasó del recorte */
        if (sx > 0 ? x0 >= g->cx1 : x0 < g->cx0) break;
        px(g, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

void gfx_disc(bm_gfx *g, int cx, int cy, int r, uint16_t c)
{
    for (int y = -r; y <= r; y++) {
        int yy = cy + y;
        if (yy < g->cy0 || yy >= g->cy1) continue;
        int w = 0;
        while ((w + 1) * (w + 1) + y * y <= r * r) w++;
        gfx_hline(g, cx - w, yy, 2 * w + 1, c);
    }
}

static int glyph(int ch) { return (ch < 32 || ch > 127) ? 0 : ch - 32; }

/* Los textos se traducen al dibujarlos (bm_lang.h): una frase en inglés que tiene traducción en
 * el paquete activo se ve traducida, también la que viene de una tabla o de un búfer. */
static int text_w(const char *s, int scale)
{
    int n = (int)strlen(s);
    return n ? (n * 6 - 1) * scale : 0;
}

int gfx_text_w(const char *s, int scale) { return text_w(bm_txt(s), scale); }

int gfx_text(bm_gfx *g, int x, int y, const char *s, uint16_t c, int scale)
{
    int x0 = x;
    s = bm_txt(s);
    if (y >= g->cy1 || y + 7 * scale <= g->cy0) return text_w(s, scale);
    for (; *s; s++) {
        if (x >= g->cx1 || x + 5 * scale <= g->cx0) { x += 6 * scale; continue; }   /* fuera del recorte */
        const uint8_t *gl = bm_font5x7[glyph((unsigned char)*s)];
        for (int r = 0; r < 7; r++) {
            uint8_t bits = gl[r];
            if (!bits) continue;
            for (int col = 0; col < 5; col++)
                if (bits & (0x10 >> col)) {
                    if (scale == 1) px(g, x + col, y + r, c);
                    else gfx_fill(g, x + col * scale, y + r * scale, scale, scale, c);
                }
        }
        x += 6 * scale;
    }
    return x > x0 ? x - x0 - scale : 0;
}

int gfx_text_r(bm_gfx *g, int xr, int y, const char *s, uint16_t c, int scale)
{
    return gfx_text(g, xr - gfx_text_w(s, scale), y, s, c, scale);
}

int gfx_text_c(bm_gfx *g, int xc, int y, const char *s, uint16_t c, int scale)
{
    return gfx_text(g, xc - gfx_text_w(s, scale) / 2, y, s, c, scale);
}

int gfx_small_w(const char *s)
{
    int n = 0;
    for (s = bm_txt(s); *s; s++) n += *s == '#' ? 5 : 4;   /* el sostenido es más ancho */
    return n ? n - 1 : 0;
}

int gfx_small(bm_gfx *g, int x, int y, const char *s, uint16_t c)
{
    int x0 = x;
    s = bm_txt(s);
    if (y >= g->cy1 || y + 5 <= g->cy0) {                        /* fuera de la franja: solo el ancho */
        for (; *s; s++) x += *s == '#' ? 5 : 4;
        return x > x0 ? x - x0 - 1 : 0;
    }
    for (; *s; s++) {
        if (*s == '#') {
            for (int r = 0; r < 5; r++)
                for (int col = 0; col < 4; col++)
                    if (bm_sharp4x5[r] & (0x8 >> col)) px(g, x + col, y + r, c);
            x += 5;
            continue;
        }
        const uint8_t *gl = bm_font3x5[glyph((unsigned char)*s)];
        for (int r = 0; r < 5; r++)
            for (int col = 0; col < 3; col++)
                if (gl[r] & (0x4 >> col)) px(g, x + col, y + r, c);
        x += 4;
    }
    return x > x0 ? x - x0 - 1 : 0;
}

void gfx_logo(bm_gfx *g)
{
    for (int y = g->cy0; y < g->cy1; y++) {
        const uint8_t *p = &bm_logo_rle[bm_logo_row[y]];
        int x = 0;
        while (x < BM_LCD_W) {
            int n = p[0];
            uint16_t c = bm_logo_pal[p[1]];
            gfx_hline(g, x, y, n, c);
            x += n; p += 2;
        }
    }
}

/* el hash de un tile, leído directo de la franja (fila por fila, como quedaría en tile_buf) */
static uint32_t tile_hash(int tx)
{
    uint32_t h = 2166136261u;
    for (int r = 0; r < BM_STRIP_H; r++) {
        const uint16_t *p = &strip_buf[r * BM_LCD_W + tx * BM_TILE_W];
        for (int i = 0; i < BM_TILE_W; i++) { h ^= p[i]; h *= 16777619u; }
    }
    return h;
}

static uint32_t frame_no;   /* todos los bm_screen: un número distinto para cada cuadro */

void bm_screen_render(bm_screen *s, bm_draw_fn draw, void *user, bm_blit_fn blit, void *blit_user)
{
    enum { NS = BM_LCD_H / BM_STRIP_H, NT = BM_LCD_W / BM_TILE_W, TB = BM_TILE_W * BM_STRIP_H * 2 };
    bm_gfx g;
    g.buf = strip_buf;
    g.frame = ++frame_no;
    if (s->force) { memset(s->stale, (1 << NT) - 1, sizeof s->stale); s->force = 0; }
    s->bytes_last = 0;
    s->pending = 0;
    s->frames++;
    int st = s->next < NS ? s->next : 0;
    for (int k = 0; k < NS; k++, st = st + 1 < NS ? st + 1 : 0) {
        g.y0 = st * BM_STRIP_H;
        gfx_noclip(&g);
        for (int i = 0; i < BM_LCD_W * BM_STRIP_H; i++) strip_buf[i] = C_BLACK;
        draw(&g, user);
        for (int tx = 0; tx < NT; tx++) {
            uint32_t h = tile_hash(tx);
            if (h == s->hash[st][tx] && !((s->stale[st] >> tx) & 1)) continue;
            if (s->budget && s->bytes_last && s->bytes_last + TB > s->budget) {   /* lo demás, en el próximo */
                s->pending = 1;
                s->next = (uint8_t)st;
                return;
            }
            for (int r = 0; r < BM_STRIP_H; r++)
                memcpy(&tile_buf[r * BM_TILE_W], &strip_buf[r * BM_LCD_W + tx * BM_TILE_W], BM_TILE_W * 2);
            s->hash[st][tx] = h;
            s->stale[st] &= (uint8_t)~(1u << tx);
            blit(blit_user, tx * BM_TILE_W, g.y0, BM_TILE_W, BM_STRIP_H, tile_buf);
            s->bytes_last += TB;
        }
        if (s->brk && k + 1 < NS && s->brk(s->brk_user)) {
            s->pending = 1;
            s->next = (uint8_t)(st + 1 < NS ? st + 1 : 0);
            return;
        }
    }
    s->next = 0;
}

bool bm_screen_due(bm_screen *s, uint32_t now)
{
    int32_t late = (int32_t)(now - s->t_next);
    if (!s->force && !s->pending && late < 0) return false;
    /* el ritmo se mantiene aunque el bucle llegue un poco tarde; si llegó muy tarde, empieza de nuevo */
    uint32_t fm = s->frame_ms ? s->frame_ms : BM_SCR_FRAME_MS;
    s->t_next = (late >= 0 && late < (int32_t)fm ? s->t_next : now) + fm;
    return true;
}
