/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* PIANO: ver core/bm_piano.h. Lo que cambia despacio (envolventes, onda, afinación) se calcula una vez por
 * bloque y se recorre en línea recta; por muestra quedan ocho lecturas de tabla y tres filtros de un polo. */
#include <math.h>
#include <string.h>
#include "bm_piano.h"
#include "bm_config.h"
#include "bm_params.h"
#include "bm_vpool.h"

#define FS ((float)BM_FS)
#define PI2 6.2831853f
#define U7(x) ((float)(x) * (1.0f / 127.0f))
#define LVL 0.50f                     /* al volumen de las demás máquinas de notas */

typedef struct {
    uint8_t gate, on, note, zone;
    float vel, freq, target;          /* Hz */
    uint32_t p1, p2;                  /* fase de las dos cuerdas */
    float t;                          /* segundos desde el golpe */
    float y1, yc, z;                  /* brillo, cuerpo y el ruido del martillo */
    float x1, x2, xn;                 /* caídas: golpe, cola y martillo */
    float h1, h2;                     /* el golpe grave: un resonador a 95 Hz */
    float at, rel, sus;               /* ataque, apagador y lo que queda de SUSTAIN al soltar */
    float g, gh;                      /* ganancias al final del bloque anterior */
    float lfo, level;
    uint32_t rng;
    /* lo que sale de las perillas: se rehace solo cuando cambian */
    uint8_t sig[4 + PN_NPRM], fresh;
    float t1, t2, d2, vo, hp, kf, ct, dk, seg[4];
} piano_voice;

typedef char piano_voice_fits[sizeof(piano_voice) <= BM_VPOOL_BYTES ? 1 : -1];

static piano_voice *pv(int v) { return bm_vpool_ok(v) ? (piano_voice *)bm_vpool(v) : NULL; }
static float hz_of(int note) { float o = (float)(note - 60) / 36.0f; return 440.0f * exp2f((float)(note - 69) / 12.0f + o * o * o * 0.006f); }   /* afinación estirada */
static float ratio(float cents) { return 1.0f + cents * 0.00057779f; }   /* 2^(c/1200): menos de 27 centésimas */

static void setup(piano_voice *v, const uint8_t *prm, const uint8_t mac[4])
{
    if (v->fresh && !memcmp(v->sig, mac, 4) && !memcmp(v->sig + 4, prm, PN_NPRM)) return;
    memcpy(v->sig, mac, 4); memcpy(v->sig + 4, prm, PN_NPRM); v->fresh = 1;
    float br = U7(mac[0]), k = (float)v->note, s = U7(mac[3]), dyn = 1.0f - U7(prm[PN_TOUCH]) * (1.0f - v->vel), dp = U7(prm[PN_DAMPER]);
    float esc = exp2f(-(k - 60.0f) / 24.0f), b = exp2f((br - 0.5f) * 4.4f), f = v->target;
    v->d2 = exp2f((U7(mac[1]) - 0.6f) * 3.2f);
    v->t1 = 0.55f * exp2f(-(k - 57.0f) / 26.0f) * v->d2;
    v->t2 = 5.0f * exp2f(-(k - 60.0f) / 21.0f) * v->d2;
    v->ct = 0.4f + 26.0f * s * s;
    v->vo = 1.0f / (1.0f + (b > 1.0f ? (b - 1.0f) * 0.42f : 0.0f)) * dyn;
    v->hp = b * exp2f((dyn - 0.85f) * 2.4f);
    f = 2.2f * f; f = f < 450.0f ? 450.0f : f > 5000.0f ? 5000.0f : f;
    v->kf = 1.0f - expf(-PI2 * f / FS);
    v->dk = 0.018f + 0.9f * powf(dp, 2.2f);
    v->seg[0] = (1.0f - dyn) * 1.3f + (br < 0.45f ? (0.45f - br) * 1.6f : 0.0f);   /* más suave o más apagado: empieza más oscuro */
    v->seg[1] = 0.18f * esc * v->d2; v->seg[2] = 0.75f * esc * v->d2; v->seg[3] = 2.4f * esc * v->d2;
}

void bm_piano_start(int voice, int note, float vel, int legato, const uint8_t *prm, const uint8_t mac[4])
{
    piano_voice *v = pv(voice);
    if (!v) return;
    bool owned = bm_vpool_take(voice, VP_PIANO) != 0;
    note = note < 0 ? 0 : note > 127 ? 127 : note;
    if (legato && owned && v->on) { v->target = hz_of(note); v->note = (uint8_t)note; v->gate = 1; v->fresh = 0; return; }
    memset(v, 0, sizeof *v);
    v->gate = v->on = 1; v->note = (uint8_t)note;
    int z = (note - 24 + 6) / 12;
    v->zone = (uint8_t)(note < 24 ? 0 : z >= BM_PIANO_ZONES ? BM_PIANO_ZONES - 1 : z);
    v->vel = vel < 0.05f ? 0.05f : vel > 1.0f ? 1.0f : vel;
    v->freq = v->target = hz_of(note);
    v->p1 = 0x21000000u; v->p2 = 0x5E000000u;
    v->x1 = v->x2 = v->xn = v->rel = v->sus = 1.0f;
    v->h2 = -0.013540f;                                             /* sen(-w)/r: el golpe grave arranca en cero */
    v->rng = (uint32_t)note * 7919u + 1u;
    v->level = v->vel;
    setup(v, prm, mac);
}

void bm_piano_release(int voice)
{
    if (bm_vpool_is(voice, VP_PIANO)) pv(voice)->gate = 0;
}

float bm_piano_level(int voice) { return bm_vpool_is(voice, VP_PIANO) ? pv(voice)->level : 0.0f; }

int bm_piano_render(int voice, const uint8_t *prm, const uint8_t mac[4], float *out, int n)
{
    piano_voice *v = bm_vpool_is(voice, VP_PIANO) ? pv(voice) : NULL;
    if (!v || !v->on) { memset(out, 0, (size_t)n * sizeof(float)); return 0; }
    setup(v, prm, mac);
    float dt = (float)n / FS, su = U7(prm[PN_SUS]) * 0.8f, amt = U7(prm[PN_LAMT]);
    int dest = prm[PN_LDEST] % PNL_N;
    /* el movimiento */
    v->lfo += bm_lfo_hz(prm[PN_LRATE]) * dt; v->lfo -= (float)(int)v->lfo;
    float lf = amt > 0.0f ? sinf(PI2 * v->lfo) * amt : 0.0f;
    /* afinación: el deslizamiento y las dos cuerdas */
    float gl = U7(prm[PN_GLIDE]);
    v->freq += (v->target - v->freq) * (gl > 0.005f ? 1.0f - expf(-dt / (0.004f + 0.35f * gl * gl)) : 1.0f);
    float f = v->freq * (dest == PNL_PITCH ? 1.0f + lf * 0.03f : 1.0f) * (4294967296.0f / FS);
    float lim = 2147483000.0f;
    uint32_t i1 = (uint32_t)(f < lim ? f * ratio(-0.4f * v->ct) : lim), i2 = (uint32_t)(f < lim ? f * ratio(0.6f * v->ct) : lim);
    /* entre qué dos ondas va */
    float q = v->t < v->seg[1] ? v->t / v->seg[1] : v->t < v->seg[2] ? 1.0f + (v->t - v->seg[1]) / (v->seg[2] - v->seg[1])
              : v->t < v->seg[3] ? 2.0f + (v->t - v->seg[2]) / (v->seg[3] - v->seg[2]) : 3.0f;
    q = q * (1.0f - su * 0.75f) + v->seg[0] - (dest == PNL_BRIGHT ? lf * 1.5f : 0.0f);
    q = q < 0.0f ? 0.0f : q > 3.0f ? 3.0f : q;
    const bm_piano_zone *zn = &bm_piano_zones[v->zone];
    int j = (int)q > 2 ? 2 : (int)q;
    uint32_t N = 1u << zn->bits, M = N - 1u, sh = 32u - zn->bits;
    const int16_t *w0 = bm_piano_rom + zn->off + (uint32_t)j * N, *w1 = w0 + N;
    float fr = q - (float)j, fk = 1.0f / (float)(1u << 16) / 32768.0f;
    /* envolventes, al final de este bloque */
    v->t += dt;
    v->x1 *= expf(-dt / v->t1); v->x2 *= expf(-dt / v->t2); v->xn *= expf(-dt / 0.004f);
    float a = bm_env_s(prm[PN_ATK]); v->at += dt / (a < 0.0015f ? 0.0015f : a); if (v->at > 1.0f) v->at = 1.0f;
    bool damp = !v->gate && !prm[PN_PEDAL] && v->note <= 90;      /* los agudos del piano no llevan apagador */
    if (damp) v->rel *= expf(-dt / v->dk);
    if (!v->gate) v->sus *= expf(-dt / 3.0f);                      /* con el pedal, SUSTAIN no deja la nota para siempre */
    su *= v->sus;
    float vol = v->at * v->rel * (dest == PNL_VOLUME ? 1.0f - amt * 0.4f + lf * 0.4f : 1.0f) * LVL;
    float g1 = (su + (1.0f - su) * (0.87f * v->x1 + 0.13f * v->x2)) * v->vo * vol;
    float dyn = 1.0f - U7(prm[PN_TOUCH]) * (1.0f - v->vel), gh1 = U7(mac[2]) * dyn * vol;
    float g = v->g, dg = (g1 - g) / (float)n, gh = v->gh, dgh = (gh1 - gh) / (float)n, bo = U7(prm[PN_BODY]) * 1.5f, xn = v->xn * 0.45f;
    v->g = g1; v->gh = gh1;
    const float kc = 0.023920f, hp = v->hp, kf = v->kf;            /* 170 Hz */
    const float c1 = 1.9981987f, c2 = 0.9983823f;                    /* 95 Hz que se apaga en 28 ms: 2 r cos w y r^2, con r^2 = e^(-2/(.028 FS)) */
    uint32_t p1 = v->p1, p2 = v->p2, rng = v->rng;
    float y1 = v->y1, yc = v->yc, z = v->z, h1 = v->h1, h2 = v->h2, pk = 0.0f;
    for (int i = 0; i < n; i++) {
        p1 += i1; p2 += i2;
        uint32_t ai = p1 >> sh, bi = p2 >> sh, an = (ai + 1u) & M, bn = (bi + 1u) & M;
        float af = (float)((p1 << zn->bits) >> 16), bf = (float)((p2 << zn->bits) >> 16);
        float a0 = (float)(w0[ai] * 65536) + af * (float)(w0[an] - w0[ai]), b0 = (float)(w0[bi] * 65536) + bf * (float)(w0[bn] - w0[bi]);
        float a1 = (float)(w1[ai] * 65536) + af * (float)(w1[an] - w1[ai]), b1 = (float)(w1[bi] * 65536) + bf * (float)(w1[bn] - w1[bi]);
        float s0 = a0 * 0.6f + b0 * 0.4f, y = (s0 + fr * (a1 * 0.6f + b1 * 0.4f - s0)) * fk;
        y1 += kf * (y - y1); y = y1 + (y - y1) * hp;               /* BRIGHT y la fuerza */
        yc += kc * (y - yc); y += yc * bo;                         /* la caja */
        rng = rng * 1664525u + 1013904223u;
        z += 0.35f * ((float)(int32_t)rng * (1.0f / 2147483648.0f) - z);
        float h = c1 * h1 - c2 * h2; h2 = h1; h1 = h;              /* el golpe del martillo: madera y fieltro */
        g += dg; gh += dgh;
        y = y * g + (z * xn + h * 0.16f) * gh;
        out[i] = y;
        float m = y < 0.0f ? -y : y;
        if (m > pk) pk = m;
    }
    if (!(pk < 100.0f) || !(h1 * h1 < 100.0f)) { memset(out, 0, (size_t)n * sizeof(float)); v->on = 0; v->level = 0.0f; return -1; }
    v->p1 = p1; v->p2 = p2; v->rng = rng; v->z = z;
    v->y1 = fabsf(y1) < 1e-15f ? 0.0f : y1; v->yc = fabsf(yc) < 1e-15f ? 0.0f : yc;
    if (fabsf(h1) < 1e-9f && fabsf(h2) < 1e-9f) h1 = h2 = 0.0f;
    v->h1 = h1; v->h2 = h2;
    v->level = v->level * 0.85f + pk * 0.15f;
    if (v->t > 0.1f && v->at >= 1.0f && g1 < 1e-4f) { v->on = 0; return 0; }
    return 1;
}
