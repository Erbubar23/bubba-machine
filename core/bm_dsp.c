/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — mezcla, sidechain, delay, reverb, punch-in FX, soft-clipper y salida
 * (SPEC_V3 §3.3, §4.3, §7). Cadena: pistas (BUNO-6 con su chorus) → delay y reverb → punch FX
 * (o el BEAT FX de HOME) → filtro del master → clipper(DRIVE) → MASTER → DAC. El pulso de Split
 * Sync no pasa por clipper ni MASTER.
 *
 * 0.4: el bus es de coma flotante a 44.1 kHz (la FPU del AC791N es 1.5× más rápida que el entero
 * de 64 bits, docs/TRAZA_FM1.md). Se mezcla canal por canal con las ganancias calculadas una vez
 * por bloque; los canales en silencio no cuestan nada. 1.0 = 32768 en la escala de los motores. */
#include <math.h>
#include <string.h>
#include "bm_audio.h"
#include "bm_util.h"
#include "bm_params.h"

enum {
    FX_STUT4, FX_STUT8, FX_STUT16, FX_STUT32, FX_REV8, FX_REV4, FX_TAPESTOP, FX_GATE,
    FX_LPF, FX_HPF, FX_BITCRUSH, FX_SRDOWN, FX_THROW, FX_FREEZE, FX_KILLLO, FX_KILLHI
};

#define K15 (1.0f / 32768.0f)
#define FX_MASK (BM_FXBUF_LEN - 1u)

static inline int16_t to16(float x)                 /* 1.0 -> 32767, con saturación y redondeo */
{
    x *= 32767.0f;
    if (x >= 32767.0f) return 32767;
    if (x <= -32768.0f) return -32768;
    return (int16_t)(int32_t)(x + (x >= 0.0f ? 0.5f : -0.5f));
}

static inline float flush(float x) { return (x > -1e-20f && x < 1e-20f) ? 0.0f : x; }
/* NaN, infinito o un estado que se fue de escala (sin -ffast-math: la comparación con NaN da falso) */
static inline int bad(float x) { return !(x > -1e15f && x < 1e15f); }

#define SC_HOLD_MS 30    /* el ducking se queda abajo mientras pega el bombo, después suelta con SC REL */

/* SVF (Zavalishin/Simper, trapezoidal) en float: devuelve LP (hp=0) o HP (hp=1). */
static inline float svf_run(float *ic1, float *ic2, float x, float a1, float a2, float a3, float k, int hp)
{
    float v3 = x - *ic2;
    float v1 = a1 * *ic1 + a2 * v3;
    float v2 = *ic2 + a2 * *ic1 + a3 * v3;
    *ic1 = 2.0f * v1 - *ic1;
    *ic2 = 2.0f * v2 - *ic2;
    return hp ? x - k * v1 - v2 : v2;
}

/* Pasa-bajos de la grabación del sampler (biquad Butterworth a 9.6 kHz, antes de diezmar a 24 kHz ADPCM). */
static float rb0, rb1, rb2, ra1, ra2;

static void rec_lp_init(void)
{
    if (rb0 != 0.0f) return;
    double w = 2.0 * 3.14159265358979 * 9600.0 / BM_FS, cw = cos(w), al = sin(w) / (2.0 * 0.7071);
    double a0 = 1.0 + al;
    rb0 = (float)((1.0 - cw) / 2.0 / a0); rb1 = (float)((1.0 - cw) / a0); rb2 = rb0;
    ra1 = (float)(-2.0 * cw / a0); ra2 = (float)((1.0 - al) / a0);
}

/* ------------------------------------------------------------ reverb (plato de Dattorro a Fs/2)
 * Cuatro difusores y un tanque de dos ramas, en int16 (33 KiB). Corre a la mitad de la frecuencia,
 * como el delay: las colas no necesitan más de 11 kHz y cuesta la mitad. Largos para 22 059 Hz. */
enum { RV_D1 = 105, RV_D2 = 79, RV_D3 = 281, RV_D4 = 205,
       RV_A1 = 498, RV_L1 = 3300, RV_B1 = 1334, RV_M1 = 2757,
       RV_A2 = 673, RV_L2 = 3125, RV_B2 = 1968, RV_M2 = 2344 };
static int16_t rv_buf[RV_D1 + RV_D2 + RV_D3 + RV_D4 + RV_A1 + RV_L1 + RV_B1 + RV_M1 + RV_A2 + RV_L2 + RV_B2 + RV_M2];
typedef struct { int16_t *b; uint16_t n, i; } rv_line;
static rv_line rl[12];
static float rv_lp1, rv_lp2, rv_bw, rv_fb1, rv_fb2, rv_acc, rv_prevL, rv_prevR, rv_curL, rv_curR;
static uint8_t rv_ph, rv_inited;
static uint16_t rv_quiet;
static int sc_last_rel = -1;
static float sc_top_cache = 1.0f;

static void rv_init(void)
{
    static const uint16_t N[12] = {RV_D1, RV_D2, RV_D3, RV_D4, RV_A1, RV_L1, RV_B1, RV_M1, RV_A2, RV_L2, RV_B2, RV_M2};
    int16_t *b = rv_buf;
    for (int i = 0; i < 12; i++) { rl[i].b = b; rl[i].n = N[i]; rl[i].i = 0; b += N[i]; }
    memset(rv_buf, 0, sizeof rv_buf);
    rv_lp1 = rv_lp2 = rv_bw = rv_fb1 = rv_fb2 = rv_acc = 0.0f;
    rv_prevL = rv_prevR = rv_curL = rv_curR = 0.0f;
    rv_ph = 0;
    rv_quiet = 0;
    rv_inited = 1;
}

static inline float rv_rd(const rv_line *l) { return (float)l->b[l->i] * K15; }
static inline float rv_tap(const rv_line *l, int k) { int j = (int)l->i - k; if (j < 0) j += l->n; return (float)l->b[j] * K15; }
static inline void rv_wr(rv_line *l, float x) { l->b[l->i] = to16(x); if (++l->i >= l->n) l->i = 0; }
static inline float rv_ap(rv_line *l, float x, float g)   /* pasa-todo de Schroeder */
{
    float d = rv_rd(l), v = x + g * d;
    rv_wr(l, v);
    return d - g * v;
}

/* una muestra a Fs/2: entrada mono, salida estéreo */
static void rv_step(float x, float decay, float damp, float *oL, float *oR)
{
    rv_bw += 0.75f * (x - rv_bw);                                   /* ancho de banda de la entrada */
    float d = rv_ap(&rl[0], rv_bw, 0.75f);
    d = rv_ap(&rl[1], d, 0.75f);
    d = rv_ap(&rl[2], d, 0.625f);
    d = rv_ap(&rl[3], d, 0.625f);
    float a = rv_ap(&rl[4], d + rv_fb2 * decay, -0.7f);           /* rama 1 */
    float l1 = rv_rd(&rl[5]); rv_wr(&rl[5], a);
    rv_lp1 += (1.0f - damp) * (l1 - rv_lp1);
    float b1 = rv_ap(&rl[6], rv_lp1 * decay, 0.5f);
    float m1 = rv_rd(&rl[7]); rv_wr(&rl[7], b1);
    float a2 = rv_ap(&rl[8], d + m1 * decay, -0.7f);              /* rama 2 */
    float l2 = rv_rd(&rl[9]); rv_wr(&rl[9], a2);
    rv_lp2 += (1.0f - damp) * (l2 - rv_lp2);
    float b2 = rv_ap(&rl[10], rv_lp2 * decay, 0.5f);
    float m2 = rv_rd(&rl[11]); rv_wr(&rl[11], b2);
    rv_fb1 = m1; rv_fb2 = m2;
    *oL = 0.6f * (rv_tap(&rl[9], 197) + rv_tap(&rl[9], 2200) - rv_tap(&rl[10], 1400) + rv_tap(&rl[11], 1500) - rv_tap(&rl[5], 1500) - rv_tap(&rl[6], 140));
    *oR = 0.6f * (rv_tap(&rl[5], 260) + rv_tap(&rl[5], 2000) - rv_tap(&rl[6], 1240) + rv_tap(&rl[7], 1990) - rv_tap(&rl[9], 1580) - rv_tap(&rl[10], 280));
}

/* ------------------------------------------------------------ chorus del Juno (dos tomas de un BBD)
 * El de BUNO-6 y el CHORUS I / II del B-MINI, uno por canal de notas (el B-MINI puede estar en varios).
 * Mono de entrada, estéreo de salida: el mismo retardo modulado con el LFO en fase opuesta en cada
 * lado. Velocidades y retardos de los citados para el Juno-60 (a confirmar con el manual de servicio). */
#define CH_LEN 512u
typedef struct {
    float buf[CH_LEN], lfo, lpL, lpR;
    uint32_t w;            /* siempre < CH_LEN: como float, un contador libre pierde los decimales a los 6 min (2^24) */
    uint8_t on;
} chorus_st;
static chorus_st CHS[BM_SYN_TRACKS + 1];   /* uno por canal de notas y el del Slicer (T2), al final */
static inline int ch_slot(int t) { return t >= BM_TR_TRACKS ? t - BM_TR_TRACKS : BM_SYN_TRACKS; }
static const float CH_RATE[BN_CHORUSES] = {0.0f, 0.513f, 0.863f, 9.75f};
static const float CH_MIN_MS[BN_CHORUSES] = {0.0f, 1.66f, 1.66f, 3.30f};
static const float CH_MAX_MS[BN_CHORUSES] = {0.0f, 5.35f, 5.35f, 3.70f};

static inline float ch_read(const chorus_st *h, float dly)
{
    float rp = (float)h->w - dly;
    if (rp < 0.0f) rp += (float)CH_LEN;
    uint32_t i0 = (uint32_t)rp;
    float f = rp - (float)i0;
    float a = h->buf[i0 & (CH_LEN - 1u)], b = h->buf[(i0 + 1u) & (CH_LEN - 1u)];
    return a + (b - a) * f;
}

/* la reverb y el chorus viven fuera del contexto: vuelven a cero con el audio */
void bm_dsp_reset(void)
{
    rv_init();
    memset(CHS, 0, sizeof CHS);
    sc_last_rel = -1;
    sc_top_cache = 1.0f;
}

void bm_dsp_tick(bm_ctx *c)
{
    /* punch-in: cuantizado a 1/16 si está sonando. Sin capa de PUNCH, el BEAT FX de HOME. */
    uint8_t want = c->punch_req;
    if (want == 0xFF && c->pat->meta.beatfx) want = (uint8_t)(c->pat->meta.beatfx - 1);
    if (want != c->punch_cur && (!c->playing || (c->btick % BM_TICKS_STEP) == 0)) {
        c->punch_cur = want;
        c->punch_t = 0;
        c->punch_w0 = c->fx_w;
        c->punch_rp = (c->fx_w & (BM_FXBUF_LEN - 1)) << 8;
        if (c->arena_busy && c->punch_cur <= FX_TAPESTOP) c->punch_cur = 0xFF;   /* sin buffer mientras hay sample sin guardar */
        c->pf_ic1[0] = c->pf_ic1[1] = c->pf_ic2[0] = c->pf_ic2[1] = 0.0f;
        c->st.punch = c->punch_cur;
    }
    /* Split Sync: pulsos a ppqn configurable */
    if (c->sync_mode == 1 && c->playing) {
        uint8_t ppqn = c->sync_ppqn ? c->sync_ppqn : 2;
        if (c->btick % (BM_PPQN / ppqn) == 0) {
            c->sync_wait = (uint32_t)c->sync_lat * BM_FS / 1000u;
            c->sync_left = BM_FS * 5u / 1000u;
        }
    }
    /* MIDI clock de salida (24 PPQN) en modo interno */
    if (!c->ext_clock && c->midi_out && (c->st.free_ticks % 4u) == 0)
        c->midi_out(c->midi_user, 0xF8);
}

/* Lo que la saturación del master le quita a la parte lineal (1.5 u). Solo esto pasa por los filtros del
 * 2x: la parte lineal queda intacta, así el DRIVE no apaga los agudos de lo que no satura. */
static inline float clip_res(float u)
{
    if (u >= 1.0f) return 1.0f - 1.5f * u;
    if (u <= -1.0f) return -1.0f - 1.5f * u;
    return -0.5f * u * u * u;
}

static uint32_t fx_len(const bm_ctx *c, uint32_t ticks)
{
    uint32_t n = bm_ticks_to_samples(c, ticks);
    if (n >= BM_FXBUF_LEN) {     /* no cabe: se usa la mitad (1/4 -> 1/8 a tempos lentos) */
        while (n >= BM_FXBUF_LEN) n >>= 1;
    }
    return n ? n : 1;
}

/* Filtro DJ de un canal (K2 de HOME): djf 0 o 64 abierto, 1-63 cierra un pasa-bajos (63 = lo más
 * cerrado), 65-127 abre un pasa-altos. El mismo SVF que el master; el estado vuelve a cero abierto. */
static void dj_filter(bm_ctx *c, int t, uint8_t djf, int32_t *x, uint32_t n)
{
    if (!djf || djf == 64) { c->dj_ic1[t] = flush(c->dj_ic1[t] * 0.5f); c->dj_ic2[t] = flush(c->dj_ic2[t] * 0.5f); return; }
    int hp = djf > 64;
    int ci = hp ? 12 + (djf - 64) * 100 / 63 : 127 - djf * 112 / 63;
    float gq = (float)bm_svf_g[bm_clampi(ci, 0, 127)] * (1.0f / 65536.0f), kq = 1.1f;
    float a1 = 1.0f / (1.0f + gq * (gq + kq)), a2 = gq * a1, a3 = gq * a2;
    for (uint32_t i = 0; i < n; i++) x[i] = (int32_t)svf_run(&c->dj_ic1[t], &c->dj_ic2[t], (float)x[i], a1, a2, a3, kq, hp);
    c->dj_ic1[t] = flush(c->dj_ic1[t]); c->dj_ic2[t] = flush(c->dj_ic2[t]);
}

/* DRIVE de un canal (HOME FX > CHANNEL K1): soft-clip mono antes de la mezcla, con la ganancia
 * compensada (a todo, unos +9 dB de saturación). 0 = no pasa por aquí. */
static void ch_drive(int32_t *x, uint32_t n, uint8_t drive)
{
    float g = 1.0f + (float)drive * (7.0f / 127.0f), kin = g * K15, kout = 32768.0f * sqrtf(g) / (1.5f * g);
    for (uint32_t i = 0; i < n; i++) {
        float u = (float)x[i] * kin;
        u = u >= 1.0f ? 1.0f : u <= -1.0f ? -1.0f : u * (1.5f - 0.5f * u * u);
        x[i] = (int32_t)(u * kout);
    }
}

/* Un canal a la mezcla: L/R (con su chorus si es BUNO-6) si lr, y el envío al delay y su pico si snd.
 * Con el BEAT FX (o el PUNCH) sonando, un canal con BEAT FX OFF pasa dos veces: el envío antes
 * del efecto y L/R después, así el efecto no lo toca (como el BEAT FX por canal de un MX-1). */
static int32_t mix_track(bm_ctx *c, int t, uint32_t n, float *L, float *R, float *S, const float *SC, int lr, int snd)
{
    const bm_track *tr = &c->pat->trk[t];
    const int32_t *x = c->tbuf[t];
    float g = (float)tr->level * (1.0f / 400.0f) * K15;      /* nivel 100 = -12 dB de headroom en el bus */
    float gl = g * (float)bm_pan_l[tr->pan & 127] * K15;
    float gr = g * (float)bm_pan_r[tr->pan & 127] * K15;
    float gs = snd ? g * (float)tr->send * (1.0f / 128.0f) : 0.0f;
    if (!bm_send_on(c->pat, t, 0)) gs = 0.0f;               /* DELAY apagado en el FX de la máquina */
    int32_t pk = 0;
    float dk = t >= 1 ? (float)tr->duck * (1.0f / 127.0f) : 0.0f;
    int chm = bm_px_eng(tr->engine) ? bm_px_chorus(c->pat->prm[t], tr->engine) : 0;   /* BUNO-6 con I+II; los otros OFF, I, II */
    if (t == 0) chm = 0;                                     /* la batería no tiene */
    chorus_st *h = chm ? &CHS[ch_slot(t)] : NULL;
    if (h && lr && !h->on) { memset(h->buf, 0, sizeof h->buf); h->lpL = h->lpR = 0.0f; }   /* recién prendido: sin restos */
    if (t && lr) CHS[ch_slot(t)].on = (uint8_t)(chm != 0);   /* (la pasada de solo envío no cuenta) */
    if (h && lr) {                                           /* BUNO-6 y B-MINI: chorus estéreo (con ducking) */
        float rate = CH_RATE[chm] / (float)BM_FS;
        float mn = CH_MIN_MS[chm] * 0.001f * (float)BM_FS, mx = CH_MAX_MS[chm] * 0.001f * (float)BM_FS;
        float mid = 0.5f * (mn + mx), dep = 0.5f * (mx - mn);
        /* 0.9: the BBD's filter is a 12 dB low-pass before the delay line (two poles at ~9 kHz,
         * ~6 kHz together; ch_lpL and ch_lpR are its two stages), and I+II is mono, as on the
         * Juno-60 (both sides read the same tap): one read less */
        const float kl = 0.73f;
        float cl = gl * 0.75f, cr = gr * 0.75f;
        int mono = chm == BN_CH_BOTH;
        for (uint32_t i = 0; i < n; i++) {
            int32_t xi = x[i], ax = xi < 0 ? -xi : xi;
            if (ax > pk) pk = ax;
            /* ducking a la entrada del chorus: el eco del BBD lo sigue 2-5 ms después (no se
             * oye) y cuesta una multiplicación. dk = 0: sin ducking (SC viejo, no importa) */
            float v = (float)xi * (1.0f - SC[i] * dk);
            h->lpL += kl * (v - h->lpL); h->lpR += kl * (h->lpL - h->lpR);
            h->buf[h->w] = h->lpR;
            h->lfo += rate; if (h->lfo >= 1.0f) h->lfo -= 1.0f;
            float tri = 4.0f * fabsf(h->lfo - 0.5f) - 1.0f;
            float wl = ch_read(h, mid + dep * tri), wr = mono ? wl : ch_read(h, mid - dep * tri);
            h->w = (h->w + 1u) & (CH_LEN - 1u);
            L[i] += (v + wl) * cl; R[i] += (v + wr) * cr; S[i] += v * gs;
        }
    } else if (!lr) {                                        /* solo el envío (BEAT FX OFF, antes del efecto) */
        for (uint32_t i = 0; i < n; i++) {
            int32_t xi = x[i], ax = xi < 0 ? -xi : xi;
            if (ax > pk) pk = ax;
            S[i] += (float)xi * (1.0f - SC[i] * dk) * gs;
        }
    } else if (dk > 0.0f) {
        for (uint32_t i = 0; i < n; i++) {
            int32_t xi = x[i], ax = xi < 0 ? -xi : xi;
            if (ax > pk) pk = ax;
            float v = (float)xi * (1.0f - SC[i] * dk);
            L[i] += v * gl; R[i] += v * gr; S[i] += v * gs;
        }
    } else {
        for (uint32_t i = 0; i < n; i++) {
            int32_t xi = x[i], ax = xi < 0 ? -xi : xi;
            if (ax > pk) pk = ax;
            float v = (float)xi;
            L[i] += v * gl; R[i] += v * gr; S[i] += v * gs;
        }
    }
    return (int32_t)((int64_t)pk * tr->level / 400);
}

/* Un NaN o un infinito en un estado compartido (delay, reverb, chorus, filtros, sidechain) se
 * quedaría para siempre y callaría todo hasta reiniciar: una vez por bloque se mira cada grupo
 * (la suma de un grupo es NaN o enorme si alguno lo es), se pone en cero y se cuenta en st.nan_fix. */
static void dsp_guard(bm_ctx *c)
{
    uint32_t fix = 0;
    if (bad(c->sc_env)) { c->sc_env = 0.0f; fix++; }
    if (bad(c->d_acc + c->d_prev + c->d_cur + c->d_lp + c->d_wow_ph + c->d_flt_ph)) {
        c->d_acc = c->d_prev = c->d_cur = c->d_lp = c->d_wow_ph = c->d_flt_ph = 0.0f; fix++;
    }
    if (bad(c->comp_env + c->comp_gain + c->clip_u[0][0] + c->clip_u[1][0] + c->clip_m[0][0] + c->clip_m[1][0])) {
        c->comp_env = 0.0f; c->comp_gain = 1.0f;
        memset(c->clip_u, 0, sizeof c->clip_u); memset(c->clip_m, 0, sizeof c->clip_m); fix++;
    }
    if (bad(rv_lp1 + rv_lp2 + rv_bw + rv_fb1 + rv_fb2 + rv_acc + rv_prevL + rv_prevR + rv_curL + rv_curR)) { rv_init(); fix++; }
    for (int i = 0; i <= BM_SYN_TRACKS; i++)
        if (bad(CHS[i].lfo + CHS[i].lpL + CHS[i].lpR)) { memset(CHS[i].buf, 0, sizeof CHS[i].buf); CHS[i].lfo = CHS[i].lpL = CHS[i].lpR = 0.0f; fix++; }
    if (bad(c->mf_ic1[0] + c->mf_ic1[1] + c->mf_ic2[0] + c->mf_ic2[1])) { c->mf_ic1[0] = c->mf_ic1[1] = c->mf_ic2[0] = c->mf_ic2[1] = 0.0f; fix++; }
    if (bad(c->pf_ic1[0] + c->pf_ic1[1] + c->pf_ic2[0] + c->pf_ic2[1] + c->gate_g + c->sh_l + c->sh_r)) {
        c->pf_ic1[0] = c->pf_ic1[1] = c->pf_ic2[0] = c->pf_ic2[1] = c->gate_g = c->sh_l = c->sh_r = 0.0f; fix++;
    }
    if (bad(c->smp_z[0] + c->smp_z[1] + c->smp_z[2] + c->smp_z[3])) { memset(c->smp_z, 0, sizeof c->smp_z); fix++; }
    if (bad(c->fade_gain)) { c->fade_gain = 0.0f; fix++; }                   /* vuelve a subir sola */
    for (int t = 0; t < BM_TRACKS; t++)
        if (bad(c->dj_ic1[t] + c->dj_ic2[t])) { c->dj_ic1[t] = c->dj_ic2[t] = 0.0f; fix++; }
    if (fix) c->st.nan_fix += fix;
}

void bm_dsp_mix(bm_ctx *c, int32_t *out, uint32_t n)
{
    static float L[BM_BLOCK], R[BM_BLOCK], S[BM_BLOCK], SC[BM_BLOCK];
    const bm_meta *m = &c->pat->meta;
    int pc = c->punch_cur == 0xFF ? -1 : c->punch_cur;
    int32_t peak[BM_TRACKS] = {0};
    if (n > BM_BLOCK) n = BM_BLOCK;

    /* ---- sidechain: la envolvente del bombo, solo si hace falta. Con HOLD: el golpe la pone en
     * k^-N (> 1) y lo que pasa de 1 no cuenta, así queda abajo N muestras sin un estado más. */
    int duck_any = 0;
    for (int t = 1; t < BM_TRACKS; t++) if (c->pat->trk[t].duck && (c->tact & (1u << t))) duck_any = 1;
    {
        int rel_idx = m->sc_release / 2;
        float e = c->sc_env, k = (float)bm_decay_coef[rel_idx] * (1.0f / 1073741824.0f);
        int trig = c->sc_trig_at;
        if (duck_any || trig >= 0 || e > 0.0f) {
            if (trig >= 0 && rel_idx != sc_last_rel) {
                sc_last_rel = rel_idx;
                sc_top_cache = k > 0.9f ? expf(-logf(k) * (float)(SC_HOLD_MS * BM_FS / 1000)) : 1.0f;
            }
            float top = trig >= 0 ? sc_top_cache : 1.0f;
            for (uint32_t i = 0; i < n; i++) {
                if ((int)i == trig) e = top;
                SC[i] = e < 1.0f ? e : 1.0f;
                e *= k;
            }
            c->sc_env = e < 1e-6f ? 0.0f : e;
        }
    }

    /* ---- canales: ganancias por bloque, un recorrido por canal que sonó */
    static float RV[BM_BLOCK];
    for (uint32_t i = 0; i < n; i++) L[i] = R[i] = S[i] = RV[i] = 0.0f;
    int rv_any = 0;
    uint8_t late = 0;                                            /* BEAT FX OFF: L/R después del efecto */
    for (int t = 0; t < BM_TRACKS; t++) {
        if (!(c->tact & (1u << t))) continue;
        const bm_track *tr = &c->pat->trk[t];
        int32_t *x = c->tbuf[t];
        if (tr->engine == ENG_FM) bm_bx7_fx(c, t, x, n);             /* BX-7: su cadena de efectos (lo que esté prendido) */
        else if (tr->engine == ENG_ACID) bm_acid_fx(c, t, x, n);     /* BB-303: su OVERDRIVE */
        else if (bm_px_eng(tr->engine)) bm_px_fx(c, t, x, n);      /* B-MINI, BUNO-6, BITTAL y el Slicer: su DISTORTION (el CHORUS, en la mezcla) */
        dj_filter(c, t, tr->djf, x, n);
        if (tr->drive) ch_drive(x, n, tr->drive);
        float g = (float)tr->level * (1.0f / 400.0f) * K15;
        float rs = (float)tr->rsend * (1.0f / 128.0f);
        if (!bm_send_on(c->pat, t, 1)) rs = 0.0f;                    /* REVERB apagada en el FX de la máquina */
        if (tr->engine == ENG_BITTAL) rs += bm_bt_macro(c->pat->prm[t], tr->macro, BTM_SPACE) * 0.8f;   /* macro SPACE */
        float grv = g * (rs < 0.0f ? 0.0f : rs);
        if (grv > 0.0f) {
            rv_any = 1;
            for (uint32_t i = 0; i < n; i++) RV[i] += (float)x[i] * grv;
        }
        int dry = pc >= 0 && tr->bfx_off;
        if (dry) late |= (uint8_t)(1u << t);
        peak[t] = mix_track(c, t, n, L, R, S, SC, !dry, 1);
    }

    /* ---- MOVE a la derecha: la mezcla entera también entra a la reverb (se lava) */
    float mv = (float)c->move * (1.0f / 63.0f);
    if (mv > 0.0f) {
        float k = mv * 0.35f;
        for (uint32_t i = 0; i < n; i++) RV[i] += (L[i] + R[i]) * k;
        rv_any = 1;
    }

    /* ---- delay a Fs/2 (escribe la suma de dos muestras, lee con interpolación lineal) y captura del punch */
    int16_t *fxb = c->mem->fx.fx;
    if (!(c->arena_busy || c->smp_rec)) {
        int16_t *dly = c->mem->fx.dly;
        static const uint8_t DT[4] = {24, 48, 72, 96};
        uint32_t dd = bm_ticks_to_samples(c, DT[m->dly_time & 3]) / 2u;
        if (dd > BM_DELAY_LEN - 2) dd = BM_DELAY_LEN - 2;
        if (dd < 1) dd = 1;
        float fb = (float)m->dly_fb * (0.9f / 127.0f);
        if (pc == FX_FREEZE) fb = 1.0f;
        if (pc == FX_THROW && fb < 0.75f) fb = 0.75f;
        float in_g = pc == FX_FREEZE ? 0.0f : 1.0f, thr = pc == FX_THROW ? 0.5f : 0.0f;
        float mix = (float)m->dly_mix * (1.0f / 128.0f);
        if (mv < 0.0f) {                                         /* MOVE a la izquierda: la mezcla al eco, más repeticiones */
            thr += -mv * 0.5f;
            fb += -mv * 0.35f; if (fb > 0.9f) fb = 0.9f;
            if (mix < -mv * 0.6f) mix = -mv * 0.6f;
        }
        /* Congela la escritura en fxb tras capturar la ventana en STUT / REV / TAPESTOP (evita sobrescribir a 0.74 s) */
        int freeze_fxb = 0;
        if (pc >= FX_STUT4 && pc <= FX_TAPESTOP) {
            static const uint8_t TKF[4] = {96, 48, 24, 12};
            uint32_t cap_len = pc <= FX_STUT32 ? fx_len(c, TKF[pc]) :
                               (pc == FX_REV8 || pc == FX_REV4) ? fx_len(c, pc == FX_REV8 ? 48 : 96) :
                               bm_ticks_to_samples(c, 96);
            if (cap_len > BM_FXBUF_LEN - BM_BLOCK) cap_len = BM_FXBUF_LEN - BM_BLOCK;
            freeze_fxb = c->punch_t >= cap_len;
        }
        float wow_amt = (float)m->dly_wow * (1.0f / 127.0f);
        float tone_u  = (float)m->dly_tone * (1.0f / 127.0f);
        int tape_on   = m->dly_wow > 0 || m->dly_tone < 126;
        float lp_a    = 0.08f + 0.88f * tone_u * tone_u;
        const float WOW_INC = 6.2831853f * 0.55f / ((float)BM_FS * 0.5f);
        const float FLT_INC = 6.2831853f * 5.80f / ((float)BM_FS * 0.5f);
        for (uint32_t i = 0; i < n; i++) {
            c->d_acc += in_g * (S[i] + thr * (L[i] + R[i]));
            float dv;
            if (c->fx_w & 1u) {
                c->d_prev = c->d_cur;
                if (m->dly_wow > 0) {                             /* Tape Delay: lectura fraccional con wow & flutter */
                    c->d_wow_ph += WOW_INC; if (c->d_wow_ph >= 6.2831853f) c->d_wow_ph -= 6.2831853f;
                    c->d_flt_ph += FLT_INC; if (c->d_flt_ph >= 6.2831853f) c->d_flt_ph -= 6.2831853f;
                    float mod = (sinf(c->d_wow_ph) * 0.72f + sinf(c->d_flt_ph) * 0.28f) * wow_amt * 28.0f;
                    float ddf = (float)dd + mod;
                    if (ddf < 1.0f) ddf = 1.0f;
                    if (ddf > (float)(BM_DELAY_LEN - 3)) ddf = (float)(BM_DELAY_LEN - 3);
                    float rpf = (float)c->dly_w - ddf;
                    if (rpf < 0.0f) rpf += (float)BM_DELAY_LEN;
                    uint32_t r0 = (uint32_t)rpf;
                    if (r0 >= BM_DELAY_LEN) r0 -= BM_DELAY_LEN;
                    uint32_t r1 = r0 + 1u >= BM_DELAY_LEN ? 0u : r0 + 1u;
                    float fr = rpf - (float)(uint32_t)rpf;
                    c->d_cur = ((float)dly[r0] + ((float)dly[r1] - (float)dly[r0]) * fr) * K15;
                } else {
                    uint32_t rd = c->dly_w >= dd ? c->dly_w - dd : c->dly_w + BM_DELAY_LEN - dd;   /* el búfer no es potencia de 2 */
                    c->d_cur = (float)dly[rd] * K15;
                }
                float fb_in = c->d_cur;
                if (tape_on) {                                    /* calidez de cinta (LP) y saturación suave en realimentación */
                    c->d_lp += lp_a * (fb_in - c->d_lp);
                    fb_in = c->d_lp;
                    if (m->dly_wow > 0) fb_in = fb_in / (1.0f + 0.35f * wow_amt * fabsf(fb_in));
                    c->d_cur = fb_in;
                }
                dly[c->dly_w] = to16(c->d_acc * 0.5f + fb_in * fb);
                if (++c->dly_w >= BM_DELAY_LEN) c->dly_w = 0;
                c->d_acc = 0.0f;
                dv = 0.5f * (c->d_prev + c->d_cur);
            } else dv = c->d_cur;
            L[i] += dv * mix; R[i] += dv * mix;
            if (!freeze_fxb) fxb[c->fx_w & FX_MASK] = to16((L[i] + R[i]) * 0.5f);   /* captura para stutter/reverse/tape */
            c->fx_w++;
        }
        c->d_lp = flush(c->d_lp);
    }

    /* ---- reverb (a Fs/2: suma de dos muestras, sale con interpolación lineal) */
    {
        if (!rv_inited) rv_init();
        const bm_meta *mm = &c->pat->meta;
        float mix = (float)mm->rv_mix * (1.0f / 127.0f);
        if (mv > 0.0f && mix < mv * 0.7f) mix = mv * 0.7f;
        if (rv_any || rv_fb1 != 0.0f || rv_fb2 != 0.0f || rv_curL != 0.0f || rv_curR != 0.0f) {
            float decay = 0.45f + 0.5f * (float)mm->rv_size * (1.0f / 127.0f);
            float damp = 0.05f + 0.85f * (float)mm->rv_damp * (1.0f / 127.0f);
            float rv_pk = 0.0f;
            for (uint32_t i = 0; i < n; i++) {
                rv_acc += RV[i];
                if (rv_ph) {
                    rv_prevL = rv_curL; rv_prevR = rv_curR;
                    rv_step(rv_acc * 0.5f, decay, damp, &rv_curL, &rv_curR);
                    rv_acc = 0.0f;
                    float aL = fabsf(rv_curL), aR = fabsf(rv_curR);
                    if (aL > rv_pk) rv_pk = aL;
                    if (aR > rv_pk) rv_pk = aR;
                    L[i] += 0.5f * (rv_prevL + rv_curL) * mix; R[i] += 0.5f * (rv_prevR + rv_curR) * mix;
                } else { L[i] += rv_curL * mix; R[i] += rv_curR * mix; }
                rv_ph ^= 1u;
            }
            rv_fb1 = flush(rv_fb1); rv_fb2 = flush(rv_fb2); rv_lp1 = flush(rv_lp1); rv_lp2 = flush(rv_lp2);
            if (rv_any || rv_pk >= 1e-5f) rv_quiet = 0;
            else if (++rv_quiet > 210u) {                         /* >300 ms en silencio real (supera pre-delay y tanque) */
                rv_curL = rv_curR = rv_prevL = rv_prevR = rv_fb1 = rv_fb2 = 0.0f;
                rv_quiet = 0;
            }
        }
    }

    /* ---- punch-in FX */
    if (pc >= 0) {
        float a1 = 0, a2 = 0, a3 = 0, kq = 1.4f;
        int fhp = 0, fon = 0;
        if (pc == FX_LPF || pc == FX_HPF || pc == FX_KILLLO || pc == FX_KILLHI) {
            uint32_t bar = bm_ticks_to_samples(c, 384);
            int prog = (int)((uint64_t)c->punch_t * 110u / (bar ? bar : 1));
            if (prog > 110) prog = 110;
            int ci = pc == FX_LPF ? 127 - prog : pc == FX_HPF ? prog : pc == FX_KILLLO ? 46 : 58;
            float g = (float)bm_svf_g[bm_clampi(ci, 0, 127)] * (1.0f / 65536.0f);
            a1 = 1.0f / (1.0f + g * (g + kq)); a2 = g * a1; a3 = g * a2;
            fhp = (pc == FX_HPF || pc == FX_KILLLO);
            fon = 1;
        }
        static const uint8_t TK[4] = {96, 48, 24, 12};
        uint32_t len = pc <= FX_STUT32 ? fx_len(c, TK[pc]) : (pc == FX_REV8 || pc == FX_REV4) ? fx_len(c, pc == FX_REV8 ? 48 : 96) : 1;
        uint32_t T = pc == FX_TAPESTOP ? bm_ticks_to_samples(c, 96) : 1;
        float gt = ((c->st.free_ticks % 24u) < 12u) ? 1.0f : 0.0f;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t t = c->punch_t++;
            switch (pc) {
            case FX_STUT4: case FX_STUT8: case FX_STUT16: case FX_STUT32:
                L[i] = R[i] = (float)fxb[(c->punch_w0 + t % len) & FX_MASK] * K15;
                break;
            case FX_REV8: case FX_REV4:
                L[i] = R[i] = (float)fxb[(c->punch_w0 + BM_FXBUF_LEN * 4u - 1u - t % len) & FX_MASK] * K15;
                break;
            case FX_TAPESTOP: {
                int32_t rate = T ? 256 - (int32_t)((uint64_t)t * 256u / T) : 0;   /* Q8 */
                if (rate <= 0) { L[i] = R[i] = 0.0f; break; }
                c->punch_rp += (uint32_t)rate;
                uint32_t k = c->punch_rp >> 8;
                float f = (float)(c->punch_rp & 255u) * (1.0f / 256.0f);
                float s0 = (float)fxb[k & FX_MASK], s1 = (float)fxb[(k + 1u) & FX_MASK];
                L[i] = R[i] = (s0 + (s1 - s0) * f) * K15;
                break;
            }
            case FX_GATE:
                c->gate_g += (gt - c->gate_g) * (1.0f / 64.0f);
                L[i] *= c->gate_g; R[i] *= c->gate_g;
                break;
            case FX_BITCRUSH:                                 /* 5 bits, a propósito */
                L[i] = (float)(int32_t)(L[i] * 16.0f) * (1.0f / 16.0f);
                R[i] = (float)(int32_t)(R[i] * 16.0f) * (1.0f / 16.0f);
                break;
            case FX_SRDOWN:                                   /* ≈ 3.7 kHz, a propósito */
                if (t % 12u == 0) { c->sh_l = L[i]; c->sh_r = R[i]; }
                L[i] = c->sh_l; R[i] = c->sh_r;
                break;
            default: break;
            }
            if (fon) {
                L[i] = svf_run(&c->pf_ic1[0], &c->pf_ic2[0], L[i], a1, a2, a3, kq, fhp);
                R[i] = svf_run(&c->pf_ic1[1], &c->pf_ic2[1], R[i], a1, a2, a3, kq, fhp);
            }
        }
        for (int ch = 0; ch < 2; ch++) { c->pf_ic1[ch] = flush(c->pf_ic1[ch]); c->pf_ic2[ch] = flush(c->pf_ic2[ch]); }
        for (int t = 0; t < BM_TRACKS; t++)                      /* los canales con BEAT FX OFF, sin el efecto */
            if ((late >> t) & 1) mix_track(c, t, n, L, R, S, SC, 1, 0);
    }

    /* ---- filtro del master (K3 de HOME): 64 abierto, a la izquierda pasa-bajos, a la derecha pasa-altos */
    {
        int mf = c->pat->meta.mfilt;
        if (c->move < 0) mf = bm_clampi(60 + c->move, 4, 59);        /* MOVE: cierra el pasa-bajos */
        else if (c->move > 0) mf = bm_clampi(68 + c->move * 3 / 4, 69, 127);   /* abre el pasa-altos */
        if (mf < 60 || mf > 68) {
            int hp = mf > 68;
            int ci = hp ? (mf - 68) * 70 / 59 + 20 : 127 - (60 - mf) * 85 / 60;
            float gq = (float)bm_svf_g[bm_clampi(ci, 0, 127)] * (1.0f / 65536.0f), kq = 1.2f;
            float a1 = 1.0f / (1.0f + gq * (gq + kq)), a2 = gq * a1, a3 = gq * a2;
            for (uint32_t i = 0; i < n; i++) {
                L[i] = svf_run(&c->mf_ic1[0], &c->mf_ic2[0], L[i], a1, a2, a3, kq, hp);
                R[i] = svf_run(&c->mf_ic1[1], &c->mf_ic2[1], R[i], a1, a2, a3, kq, hp);
            }
            for (int ch = 0; ch < 2; ch++) { c->mf_ic1[ch] = flush(c->mf_ic1[ch]); c->mf_ic2[ch] = flush(c->mf_ic2[ch]); }
        } else {
            for (int ch = 0; ch < 2; ch++) { c->mf_ic1[ch] = flush(c->mf_ic1[ch] * 0.5f); c->mf_ic2[ch] = flush(c->mf_ic2[ch] * 0.5f); }
        }
    }

    /* ---- Master Compressor & Leveler (VCA estéreo enlazado con ataque/relajación musicales) */
    if (m->comp_amt > 0 || m->comp_lvl != 64) {
        float amt    = (float)m->comp_amt * (1.0f / 127.0f);
        float thr    = 0.65f - 0.50f * amt;                       /* umbral: -3.7 dB .. -16.5 dB */
        float slope  = amt * (1.0f - 1.0f / (1.0f + 5.0f * amt)); /* razón 1:1 .. 6:1 */
        float makeup = (1.0f + 0.85f * amt) * (0.5f + (float)m->comp_lvl * (1.0f / 128.0f));
        if (c->comp_gain <= 0.0f) c->comp_gain = 1.0f;
        float min_gr = 1.0f;
        for (uint32_t i = 0; i < n; i++) {
            float det = fmaxf(fabsf(L[i]), fabsf(R[i]));
            float k = det > c->comp_env ? 0.0045f : 0.00025f;     /* ~5 ms ataque, ~90 ms release */
            c->comp_env += k * (det - c->comp_env);
            float gr = 1.0f;
            if (amt > 0.0f && c->comp_env > thr) {
                float over = c->comp_env / (thr > 0.02f ? thr : 0.02f);
                gr = powf(over, -slope);
            }
            if (gr < min_gr) min_gr = gr;
            float tgt = gr * makeup;
            if (tgt > 2.5f) tgt = 2.5f;
            c->comp_gain += 0.04f * (tgt - c->comp_gain);
            L[i] *= c->comp_gain;
            R[i] *= c->comp_gain;
        }
        c->comp_env = flush(c->comp_env);
        c->st.comp_gr = (uint8_t)bm_clampi((int)((1.0f - min_gr) * 127.0f + 0.5f), 0, 127);
    } else {
        c->comp_env = flush(c->comp_env * 0.5f);
        c->comp_gain = 1.0f;
        c->st.comp_gr = 0;
    }

    /* ---- sampler: la mezcla (post-FX, pre-master), filtrada y codificada a 24 kHz IMA-ADPCM 4-bit */
    if (c->smp_rec) {
        rec_lp_init();
        float *z = c->smp_z;
        uint32_t rate = c->smp_rec_adpcm ? BM_SMP_REC_RATE : BM_SMP_RATE;
        uint32_t lim  = c->smp_rec_adpcm ? BM_SMP_ADPCM_MAX : BM_SMP_REC_MAX;
        uint32_t cap  = c->smp_cap && c->smp_cap < lim ? c->smp_cap : lim;
        for (uint32_t i = 0; i < n && c->smp_rec; i++) {
            float x = (L[i] + R[i]) * 0.5f;
            float y = rb0 * x + rb1 * z[0] + rb2 * z[1] - ra1 * z[2] - ra2 * z[3];
            z[1] = z[0]; z[0] = x; z[3] = z[2]; z[2] = y;
            c->smp_dec_acc += rate;
            if (c->smp_dec_acc >= BM_FS) {
                c->smp_dec_acc -= BM_FS;
                if (c->smp_rec_pos < cap) {
                    if (c->smp_rec_adpcm) {
                        if (bm_adpcm_enc_sample(&c->smp_enc, c->mem->arena, BM_SMP_REC_MAX, to16(y)))
                            c->smp_rec_pos++;
                        else
                            bm_smp_rec_stop(c);
                    } else {
                        float v = y * 128.0f;
                        int32_t q = (int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f));
                        c->mem->arena[c->smp_rec_pos++] = (uint8_t)(int8_t)(q > 127 ? 127 : (q < -128 ? -128 : q));
                    }
                } else bm_smp_rec_stop(c);                    /* tope: se para sola */
            }
        }
        z[2] = flush(z[2]); z[3] = flush(z[3]);
    }

    /* ---- soft-clipper 2x oversampled con DRIVE, MASTER (rampa por bloque) y fade de escritura de flash */
    uint32_t mt = (uint32_t)c->master_target * c->master_target >> 5;   /* curva cuadrática, Q15 */
    if (mt > 32767) mt = 32767;
    float mg = (float)c->master_gain * K15, dmg = ((float)mt * K15 - mg) / (float)(n ? n : 1);
    float drv = 1.0f + (float)c->drive * (7.0f / 127.0f);
    int os2 = c->drive > 0;                                             /* 2x oversampling cuando hay DRIVE */
    const float FADE = 1.0f / (0.005f * (float)BM_FS);                  /* 5 ms */
    const float CEIL = 29000.0f / 32768.0f * 8388352.0f;                /* techo ≈ -1 dBFS, a 24 bit */
    for (uint32_t i = 0; i < n; i++) {
        float y[2], in[2] = {L[i] * drv, R[i] * drv};
        for (int ch = 0; ch < 2; ch++) {
            float u = bad(in[ch]) ? 0.0f : in[ch];
            float *hu = c->clip_u[ch], *hm = c->clip_m[ch];
            if (os2) {                                       /* 3 muestras de retraso, igual en los dos lados */
                float m = clip_res((9.0f * (hu[0] + hu[1]) - u - hu[2]) * (1.0f / 16.0f));
                if (u >= 1.0f || u <= -1.0f) c->clip_hold = 1;
                float v = 1.5f * hu[2] + 0.5f * clip_res(hu[2]) + (9.0f * (hm[0] + hm[1]) - m - hm[2]) * (1.0f / 32.0f);
                y[ch] = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
                hm[2] = hm[1]; hm[1] = hm[0]; hm[0] = m;
            } else {
                hm[0] = hm[1] = hm[2] = 0.0f;
                if (u >= 1.0f) { y[ch] = 1.0f; c->clip_hold = 1; }
                else if (u <= -1.0f) { y[ch] = -1.0f; c->clip_hold = 1; }
                else y[ch] = u * (1.5f - 0.5f * u * u);
            }
            hu[2] = hu[1]; hu[1] = hu[0]; hu[0] = u;
        }
        if (c->fade_req) { c->fade_gain -= FADE; if (c->fade_gain < 0.0f) c->fade_gain = 0.0f; }
        else { c->fade_gain += FADE; if (c->fade_gain > 1.0f) c->fade_gain = 1.0f; }
        if (c->click) {                                      /* la cuenta de entrada: cuadrada corta, más aguda en el 1 */
            float e = (float)c->click / (float)BM_CLICK, s = (c->click / (c->click_hi ? 14 : 22)) & 1 ? 0.25f : -0.25f;
            for (int ch = 0; ch < 2; ch++) { y[ch] += s * e * e; y[ch] = y[ch] > 1.0f ? 1.0f : y[ch] < -1.0f ? -1.0f : y[ch]; }
            c->click--;
        }
        float g = mg * c->fade_gain * CEIL;
        mg += dmg;
        int32_t oL = (int32_t)(y[0] * g), oR = (int32_t)(y[1] * g);
        if (c->sync_mode == 1) {                                 /* L = pulso, R = mezcla mono */
            oR = (oL + oR) / 2;
            int32_t p = 0;
            if (c->sync_wait) c->sync_wait--;
            else if (c->sync_left) { c->sync_left--; p = 7549747; }
            oL = p;
        }
        out[2 * i + 0] = oL; out[2 * i + 1] = oR;
    }
    c->master_gain = (uint16_t)mt;
    c->st.faded = (c->fade_req && c->fade_gain == 0.0f) ? 1 : 0;
    if (c->clip_hold) { c->st.clip = 1; c->clip_hold = 0; }
    for (int t = 0; t < BM_TRACKS; t++) {
        uint32_t p = (uint32_t)peak[t] >> 7;
        if (p > 255) p = 255;
        uint32_t old = c->peak_acc[t];
        c->peak_acc[t] = p > old ? p : (old * 15) / 16;
        c->st.peak[t] = (uint8_t)c->peak_acc[t];
    }
    if (c->smp_rec) c->st.smp_len = c->smp_rec_pos;
    dsp_guard(c);
}
