/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — núcleo WAVE (core/bm_wave.h). Lo que se aprendió con ANALOG en el FM-1 (lab 34):
 * osciladores por bloque, en pasadas cortas (la FPU usa los registros de los enteros y un bucle con
 * todo junto se queda sin ellos), el filtro recalcula sus coeficientes cada 8 muestras con el corte
 * interpolado en semitonos, las envolventes guardan sus coeficientes mientras no cambie el ajuste
 * y la saturación es un polinomio sin divisiones. */
#include <new>
#include <math.h>
#include <string.h>
#include "bm_wave.h"
#include "bm_config.h"
#include "bm_params.h"
#include "bm_wt.h"
#include "bm_vpool.h"

#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/filter.h"
#include "stmlib/dsp/units.h"

using namespace stmlib;

static float fs_ = 44118.0f;

extern "C" { volatile float bm_wv_btpos[2]; volatile uint32_t bm_wv_btseq; }

namespace {

enum { ST_OFF, ST_A, ST_D, ST_S, ST_R };

struct Adsr {
    float v; uint8_t st;
    void Gate(bool retrig) { if (retrig || st == ST_OFF || st == ST_R) st = ST_A; }
    void Release() { if (st != ST_OFF) st = ST_R; }
    inline float Next(float ka, float kd, float s, float kr) {
        switch (st) {
        case ST_A: v += (1.3f - v) * ka; if (v >= 1.0f) { v = 1.0f; st = ST_D; } break;
        case ST_D: v = s + (v - s) * kd; if (v - s < 1.0e-4f) { v = s; st = ST_S; } break;
        case ST_S: v = s; break;
        case ST_R: v *= kr; if (v < 1.0e-4f) { v = 0.0f; st = ST_OFF; } break;
        default: v = 0.0f; break;
        }
        return v;
    }
    /* 16 samples at once (BUNO-6, 0.9): r16 = (1 - k)^16 for the attack, k^16 for decay and
     * release, stage changes on the 16-sample grid; off at -60 dB */
    inline float Next16(float ra16, float kd16, float s, float kr16) {
        switch (st) {
        case ST_A: v = 1.3f - (1.3f - v) * ra16; if (v >= 1.0f) { v = 1.0f; st = ST_D; } break;
        case ST_D: v = s + (v - s) * kd16; if (v - s < 1.0e-4f) { v = s; st = ST_S; } break;
        case ST_S: v = s; break;
        case ST_R: v *= kr16; if (v < 1.0e-3f) { v = 0.0f; st = ST_OFF; } break;
        default: v = 0.0f; break;
        }
        return v;
    }
};
inline float pow16(float x) { x *= x; x *= x; x *= x; return x * x; }

inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

struct Osc {
    float ph;
    inline float saw(float dt) const { return 2.0f * ph - 1.0f - blep(ph, dt); }
    inline float sqr(float dt, float pw) const {
        float p2 = ph + 1.0f - pw; if (p2 >= 1.0f) p2 -= 1.0f;
        return (ph < pw ? 1.0f : -1.0f) + blep(ph, dt) - blep(p2, dt);
    }
    inline float tri() const { return 4.0f * fabsf(ph - 0.5f) - 1.0f; }
    inline void step(float dt) { ph += dt; if (ph >= 1.0f) ph -= 1.0f; }
};

inline float ftz(float x) { return (x > -1e-15f && x < 1e-15f) ? 0.0f : x; }

inline float clip3(float x)
{
    x = x < -1.5f ? -1.5f : (x > 1.5f ? 1.5f : x);
    return x - 0.148148f * x * x * x;
}

/* Escalera de 4 polos (TPT de un polo en cascada, realimentación de la salida anterior y saturación
 * a la entrada). k hasta ~3.9: autooscila. La compensación de ganancia evita que la resonancia
 * vacíe los graves, como en las escaleras de verdad hasta cierto punto. */
struct Ladder {
    float s[4], y4;
    void Init() { s[0] = s[1] = s[2] = s[3] = 0.0f; y4 = 0.0f; }
    inline float Process(float x, float G, float k) {
        float u = clip3((x * (1.0f + 0.35f * k)) - k * y4);
        float v, y;
        v = (u - s[0]) * G; y = v + s[0]; s[0] = y + v; u = y;
        v = (u - s[1]) * G; y = v + s[1]; s[1] = y + v; u = y;
        v = (u - s[2]) * G; y = v + s[2]; s[2] = y + v; u = y;
        v = (u - s[3]) * G; y = v + s[3]; s[3] = y + v;
        y4 = y;
        return y;
    }
    /* la misma, con una curva suave a la entrada de cada etapa (la de Huovilainen pone tanh en las cuatro):
     * los transistores de la escalera del Minimoog se saturan de a poco, no solo en la realimentación.
     * Solo la B-MINI (una voz): cuesta 4 polinomios por muestra. */
    static inline float st(float u) { u = u < -2.0f ? -2.0f : (u > 2.0f ? 2.0f : u); return u - 0.0833f * u * u * u; }
    inline float ProcessNL(float x, float G, float k) {
        float u = clip3((x * (1.0f + 0.35f * k)) - k * y4);
        float v, y;
        v = (st(u) - s[0]) * G; y = v + s[0]; s[0] = y + v; u = y;
        v = (st(u) - s[1]) * G; y = v + s[1]; s[1] = y + v; u = y;
        v = (st(u) - s[2]) * G; y = v + s[2]; s[2] = y + v; u = y;
        v = (st(u) - s[3]) * G; y = v + s[3]; s[3] = y + v;
        y4 = y;
        return y;
    }
};

struct Voice {
    Osc o[3], sub;
    float wph[2][4];             /* BITTAL: fases del unísono de cada oscilador */
    Ladder lad;
    Svf f1, f2;
    Adsr ea, ef;
    float note, target, vel;
    float lph, lsh, ldel;        /* LFO: fase, valor del azar, rampa del retardo (BUNO-6) */
    float cut_prev, gate_g;
    uint32_t rng;
    uint8_t first, gate, tieg;   /* tieg: B-MINI, la nota llegó ligada por un GLIDE de paso (SCL) */
    float dr[3];                 /* la deriva lenta de cada oscilador (en cents / su escala) */
    float card[5];               /* la "tarjeta" de la voz: tolerancias fijas de 3 osciladores, corte y tiempos (-1..1) */
    uint8_t key[8];
    float k[8];
};

/* the voices live in the shared pool (bm_vpool.h): only T3-T6 voices play these machines */
static_assert(sizeof(Voice) <= BM_VPOOL_BYTES && alignof(Voice) <= 8, "WAVE voice does not fit the shared pool (bm_vpool.h)");
inline Voice &V(int v) { return *reinterpret_cast<Voice *>(bm_vpool(v)); }
inline bool mine(int v) { return bm_vpool_is(v, VP_WAVE) != 0; }

/* BUNO-6, per channel: what acts on the sum of its voices (bm_wv_bus) — the HPF, and the VCF when
 * the paraphonic fast path is on */
struct Bus { Ladder lad; float hp, cut_prev, lph, ldel; uint8_t para; };
Bus bus_[BM_TRACKS];
/* el LFO del canal en este bloque, por carril (el audio puede ir en los dos núcleos: un canal por carril) */
float lfo_now_[2];

inline float rnd(uint32_t &s) { s = s * 1664525u + 1013904223u; return (float)(int32_t)s * (1.0f / 2147483648.0f); }

/* Lo orgánico (2026-10-26, pedido del usuario: las máquinas "suenan a juguete"): ninguna nota sale igual.
 * - La tarjeta de cada voz del pool: una tolerancia fija de afinación, corte y tiempos, como las tarjetas
 *   de voz de un Juno o los osciladores de un Minimoog (sale del número de voz: siempre la misma).
 * - La deriva: un paseo al azar con retorno, ~0.6 de desvío en ~0.6 s, una vez por bloque, por oscilador.
 * - Los osciladores corren libres: cada nota arranca en otra fase. */
static uint32_t seed_ = 0x2545F491u;
inline float card_of(int v, int k)
{
    uint32_t h = (uint32_t)(v + 1) * 2654435761u ^ (uint32_t)(k + 1) * 40503u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return (float)(h & 0xFFFF) * (2.0f / 65535.0f) - 1.0f;
}
inline void drift_step(Voice &z, int n)
{
    float a = 0.15f * (float)n * (1.0f / 256.0f), leak = 0.01f * (float)n * (1.0f / 256.0f);
    for (int k = 0; k < 3; k++) { z.dr[k] += a * rnd(z.rng) - leak * z.dr[k]; CONSTRAIN(z.dr[k], -2.0f, 2.0f); }
}
/* cents -> razón de frecuencia, para unos pocos cents: 1 + c·ln2/1200 (sin exp) */
inline float cents(float c) { return 1.0f + c * 0.000577623f; }
inline float ka_of(float t) { return 1.0f - expf(-1.466f / (t * fs_ + 1.0f)); }
inline float kx_of(float t) { return expf(-4.6f / (t * fs_ + 1.0f)); }
inline float pc(int v) { return (float)v * (1.0f / 127.0f); }
inline float bip(int v) { return (float)(v - 64) * (1.0f / 63.0f); }

/* los coeficientes de las envolventes: solo si cambió el ajuste (expf cuesta 556 ns en el FM-1) */
inline void env_coefs(Voice &z, const uint8_t idx[8], const uint8_t *prm, const float scale[8])
{
    for (int i = 0; i < 8; i++) {
        if (idx[i] == 0xFF) continue;
        uint8_t v = prm[idx[i]];
        uint8_t key = (uint8_t)(v ^ (uint8_t)(scale[i] * 16.0f));
        if (z.key[i] != key || z.first) {
            z.key[i] = key;
            float t = bm_env_s(v) * scale[i];
            z.k[i] = (i % 4) == 0 ? ka_of(t) : kx_of(t);
        }
    }
}

inline void glide(Voice &z, int gl, int n)
{
    if (z.note == z.target) return;
    float gt = gl ? bm_env_s(gl) : 0.0f;
    float k = gt > 0.0f ? 1.0f - expf(-(float)n / (gt * fs_ * 0.35f)) : 1.0f;
    z.note += (z.target - z.note) * k;
    if (fabsf(z.target - z.note) < 0.001f) z.note = z.target;
}

inline float hz_of(float note) { return 440.0f * SemitonesToRatioSafe(note - 69.0f); }

/* corte en semitonos sobre 20 Hz -> G de la escalera (cada 8 muestras) */
inline float ladder_g(float semis)
{
    float f = SemitonesToRatioSafe(semis) * 20.0f / fs_;
    CONSTRAIN(f, 0.0002f, 0.45f);
    float w = 3.14159265f * f;
    float g = w * (1.0f + w * w * (0.33333f + w * w * 0.13333f));   /* tan(w), suficiente hasta 0.45 */
    return g / (1.0f + g);
}

/* búfer de trabajo, uno por núcleo: con el audio en dos núcleos, T3 (B-MINI) calcula en uno y T5-T6
 * (BITTAL, BUNO-6) en el otro al mismo tiempo */
float SB[2][BM_BLOCK];

/* ------------------------------------------------------------ B-MINI */
float mini_osc(Osc &o, int w, float dt)
{
    float y;
    switch (w) {
    case MN_WAVE_TRI: y = o.tri(); break;
    case MN_WAVE_SHARK: { float t = o.tri(); y = t + 0.5f * (o.saw(dt) - t); break; }
    case MN_WAVE_SQR: y = o.sqr(dt, 0.5f); break;
    case MN_WAVE_WIDE: y = o.sqr(dt, 0.3f); break;
    case MN_WAVE_NARROW: y = o.sqr(dt, 0.12f); break;
    default: y = o.saw(dt); break;
    }
    o.step(dt);
    return y;
}

static const float RANGE[6] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 1.0f / 256.0f};   /* 32' 16' 8' 4' 2' y LO (8 octavas abajo) */

/* lo que vale el oscilador en su fase, sin antialias: el OSC 3 como modulador (una vez por bloque) */
static float mini_mod_osc(const Osc &o, int w)
{
    switch (w) {
    case MN_WAVE_TRI: return o.tri();
    case MN_WAVE_SHARK: return 0.5f * (o.tri() + 2.0f * o.ph - 1.0f);
    case MN_WAVE_SQR: return o.ph < 0.5f ? 1.0f : -1.0f;
    case MN_WAVE_WIDE: return o.ph < 0.3f ? 1.0f : -1.0f;
    case MN_WAVE_NARROW: return o.ph < 0.12f ? 1.0f : -1.0f;
    default: return 2.0f * o.ph - 1.0f;
    }
}

int render_mini(Voice &z, const uint8_t *prm, const uint8_t mac[4], float *out, int n, float *b1, int lane)
{
    drift_step(z, n);
    int gl = prm[MN_GLIDE];
    if (z.tieg && gl < 30) gl = 30;                                /* GLIDE de paso: se oye aunque la perilla esté en 0 */
    glide(z, gl, n);
    /* la modulación, como en el POLY D: MOD MIX entre el OSC 3 y el LFO (el del canal, bm_wv_lfo), a los
     * osciladores, al filtro o a los dos, con su cantidad */
    float lamt = pc(prm[MN_LAMT]), mod = 0.0f;
    if (lamt > 0.0f) {
        float s3 = pc(prm[MN_MIX]);
        mod = (1.0f - s3) * lfo_now_[lane & 1] + (s3 > 0.0f ? s3 * mini_mod_osc(z.o[2], prm[MN_W3] % MN_WAVES) : 0.0f);
    }
    int ld = prm[MN_LDEST] % MN_LDESTS;
    bool to_osc = ld != MN_D_CUT, to_cut = ld != MN_D_PITCH;
    /* TUNE: el A-440 del Minimoog, afina los tres osciladores juntos (±1 semitono) */
    float pitch = z.note + bip(prm[MN_TUNE]);
    float f0 = hz_of(pitch) / fs_, vib = to_osc ? SemitonesToRatioSafe(mod * lamt * lamt * 2.0f) : 1.0f;
    float fr[3];
    fr[0] = f0 * vib * RANGE[prm[MN_R1] % 5];
    fr[1] = f0 * vib * RANGE[prm[MN_R2] % 5] * SemitonesToRatioSafe(bip(prm[MN_T2]) * 7.0f);
    fr[2] = f0 * RANGE[prm[MN_R3] % 6] * SemitonesToRatioSafe(bip(prm[MN_T3]) * 7.0f);   /* el que modula no se modula */
    for (int i = 0; i < 3; i++) { fr[i] *= cents(2.0f * z.card[i] + 3.0f * z.dr[i]); CONSTRAIN(fr[i], 0.00001f, 0.25f); }   /* cada VCO a su aire */

    /* las dos envolventes; la macro F DECAY (64 = nada) corre la caída de la de filtro */
    static const uint8_t KI[8] = {0, 1, 0xFF, 3, 4, 5, 0xFF, 7};
    static const float SC[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    int fd = prm[MN_FD] + (int)mac[3] - 64;
    const uint8_t ev[8] = {prm[MN_FA], (uint8_t)(fd < 0 ? 0 : fd > 127 ? 127 : fd), 0, prm[MN_FR], prm[MN_AA], prm[MN_AD], 0, prm[MN_AR]};
    env_coefs(z, KI, ev, SC);

    const uint8_t W[3] = {(uint8_t)(prm[MN_W1] % MN_WAVES), (uint8_t)(prm[MN_W2] % MN_WAVES), (uint8_t)(prm[MN_W3] % MN_WAVES)};
    const float Lv[3] = {pc(prm[MN_L1]), pc(prm[MN_L2]), pc(prm[MN_L3])};
    for (int i = 0; i < n; i++) b1[i] = 0.0f;
    for (int k = 0; k < 3; k++) {
        if (Lv[k] <= 0.0f) {
            if (k == 2) {
                /* OSC 3 avanza su fase aunque no suene en la mezcla para modular filtro/osciladores (LO) */
                z.o[2].ph += (float)n * fr[2];
                z.o[2].ph -= (float)(int)z.o[2].ph;
            }
            continue;
        }
        for (int i = 0; i < n; i++) b1[i] += Lv[k] * mini_osc(z.o[k], W[k], fr[k]);
    }
    float noise = pc(prm[MN_NOISE]);
    if (noise > 0.0f) for (int i = 0; i < n; i++) b1[i] += noise * rnd(z.rng);
    float drive = pc(prm[MN_DRIVE]), pre = 0.55f + 2.5f * drive * drive;
    for (int i = 0; i < n; i++) b1[i] = clip3(b1[i] * pre);

    /* filtro: CUTOFF, EMPHASIS y CONTOUR (la cantidad de la envolvente de filtro) */
    float cut = (float)mac[0] * (120.0f / 127.0f) + pc(mac[2]) * 72.0f * z.ef.v
              + pc(prm[MN_KEYT]) * (z.note - 60.0f) + pc(prm[MN_VELF]) * z.vel * 24.0f
              + (to_cut ? mod * lamt * 36.0f : 0.0f)
              + (z.vel > 0.99f ? 14.0f : 0.0f)                     /* ACCENT (SCL): más filtro */
              + 0.5f * z.card[3];
    if (z.first) { z.cut_prev = cut; z.first = 0; }
    float kres = pc(mac[1]) * 3.95f;
    float c0 = z.cut_prev, dc = (cut - c0) / (float)n;
    z.cut_prev = cut;
    for (int i0 = 0; i0 < n; i0 += 8) {
        int i1 = i0 + 8 < n ? i0 + 8 : n;
        float G = ladder_g(c0 + dc * (float)(i0 + 4));
        for (int i = i0; i < i1; i++) b1[i] = z.lad.ProcessNL(b1[i], G, kres);
    }
    float fsus = pc(prm[MN_FS]), as = pc(prm[MN_AS]);
    float velg = (1.0f - pc(prm[MN_VELA]) * (1.0f - z.vel)) * (z.vel > 0.99f ? 1.3f : 1.0f);   /* y más fuerte */
    float ka = z.k[4], kd = z.k[5], kr = z.k[7];
    for (int i = 0; i < n; i++) out[i] = b1[i] * z.ea.Next(ka, kd, as, kr) * velg * 1.2f;
    ka = z.k[0]; kd = z.k[1]; kr = z.k[3];
    {
        float ra16 = pow16(1.0f - ka), kd16 = pow16(kd), kr16 = pow16(kr);
        int i0 = 0;
        for (; i0 + 16 <= n; i0 += 16) z.ef.Next16(ra16, kd16, fsus, kr16);
        for (int i = i0; i < n; i++) z.ef.Next(ka, kd, fsus, kr);
    }
    return z.ea.st != ST_OFF;
}

/* ------------------------------------------------------------ BUNO-6
 * 0.9, lighter (it was the most expensive machine on the FM-1): the HPF is one per channel on the
 * sum of the voices, as in the Juno-60 (bm_wv_bus); the x0.55 of the mixer goes with the oscillators
 * (no pass of its own); the VCF updates its coefficients every 16 samples; a released voice ends at
 * -60 dB. With the paraphonic fast path (WV_PARA, see bm_wv_bus) the voice skips its VCF: the
 * channel filters the sum once. */
#define BN_COEF_N 16

int render_buno(Voice &z, const uint8_t *prm, const uint8_t mac[4], float *out, int n, float *b1, bool para, int lane)
{
    /* el LFO del Juno: uno para todas las voces, con su retardo (bm_wv_lfo) */
    float lfo = lfo_now_[lane & 1];

    static const uint8_t KI[8] = {BN_A, BN_D, 0xFF, BN_R, 0xFF, 0xFF, 0xFF, 0xFF};
    const float et = 1.0f + 0.06f * z.card[4];                        /* cada tarjeta, sus tiempos */
    const float SC[8] = {et, et, 1, et, 1, 1, 1, 1};
    env_coefs(z, KI, prm, SC);
    drift_step(z, n);

    static const float RNG[3] = {0.5f, 1.0f, 2.0f};                  /* 16' 8' 4' */
    float pitch = z.note + lfo * pc(prm[BN_LFODCO]) * pc(prm[BN_LFODCO]) * 3.0f;
    float f0 = hz_of(pitch) / fs_ * RNG[prm[BN_RANGE] % 3] * cents(1.5f * z.card[0] + 1.5f * z.dr[0]);   /* el DCO es estable: poco */
    CONSTRAIN(f0, 0.00001f, 0.25f);
    float pwm = pc(prm[BN_PWM]), mod;
    switch (prm[BN_PWMSRC] % BN_PWMS) {
    case BN_PWM_MAN: mod = 1.0f; break;
    case BN_PWM_ENV: mod = z.ef.v; break;
    default: mod = 0.5f + 0.5f * lfo; break;
    }
    float pw = 0.5f - 0.46f * pwm * mod;
    bool saw = prm[BN_SAW] != 0, pul = prm[BN_PULSE] != 0;
    /* the mixer (x0.55) folded into the levels: one pass less */
    const float MIX = 0.55f;
    float subl = pc(prm[BN_SUB]) * MIX, noise = pc(prm[BN_NOISE]) * MIX;
    if (saw && pul) for (int i = 0; i < n; i++) { b1[i] = MIX * (z.o[0].saw(f0) + z.o[0].sqr(f0, pw)); z.o[0].step(f0); }
    else if (saw) for (int i = 0; i < n; i++) { b1[i] = MIX * z.o[0].saw(f0); z.o[0].step(f0); }
    else if (pul) for (int i = 0; i < n; i++) { b1[i] = MIX * z.o[0].sqr(f0, pw); z.o[0].step(f0); }
    else for (int i = 0; i < n; i++) { b1[i] = 0.0f; z.o[0].step(f0); }
    if (subl > 0.0f) { float fs2 = f0 * 0.5f; for (int i = 0; i < n; i++) { b1[i] += subl * z.sub.sqr(fs2, 0.5f); z.sub.step(fs2); } }
    if (noise > 0.0f) for (int i = 0; i < n; i++) b1[i] += noise * rnd(z.rng);

    /* VCF: FREQ, RES, ENV (con su polaridad), LFO y teclado */
    if (!para) {
        float env = pc(mac[2]) * 84.0f * z.ef.v * (prm[BN_ENVPOL] ? -1.0f : 1.0f);
        float cut = (float)mac[0] * (120.0f / 127.0f) + env + pc(mac[3]) * lfo * 30.0f   /* macro LFO: el LFO al VCF */
                  + pc(prm[BN_KEYT]) * (z.note - 60.0f) + pc(prm[BN_VELF]) * z.vel * 20.0f + 0.6f * z.card[3];   /* el VCF de cada tarjeta */
        if (z.first) { z.cut_prev = cut; z.first = 0; }
        float kres = pc(mac[1]) * 3.9f;
        float c0 = z.cut_prev, dc = (cut - c0) / (float)n;
        z.cut_prev = cut;
        for (int i0 = 0; i0 < n; i0 += BN_COEF_N) {
            int i1 = i0 + BN_COEF_N < n ? i0 + BN_COEF_N : n;
            float G = ladder_g(c0 + dc * (float)((i0 + i1) / 2));
            for (int i = i0; i < i1; i++) b1[i] = z.lad.Process(b1[i], G, kres);
        }
    } else { z.first = 0; z.cut_prev = (float)mac[0] * (120.0f / 127.0f); z.lad.Init(); }   /* (where the VCF resumes, clean) */
    /* VCA: con la envolvente o en GATE (con 2 ms de suavizado) */
    float s = pc(prm[BN_S]);
    float velg = (1.0f - pc(prm[BN_VELA]) * (1.0f - z.vel)) * 1.3f;
    float ka = z.k[0], kd = z.k[1], kr = z.k[3];
    if (prm[BN_VCA]) {
        float tgt = z.gate ? 1.0f : 0.0f, kg = 1.0f / (0.002f * fs_);
        for (int i = 0; i < n; i++) {
            z.ef.Next(ka, kd, s, kr);
            z.gate_g += (tgt - z.gate_g) * kg;
            out[i] = b1[i] * z.gate_g * velg;
        }
        z.ea.v = z.gate_g > z.ef.v ? z.gate_g : z.ef.v;
        z.ea.st = (z.gate || z.gate_g > 1e-3f || z.ef.st != ST_OFF) ? ST_S : ST_OFF;
        if (!z.gate && z.gate_g <= 1e-3f) z.ea.st = ST_OFF;
    } else {
        /* the envelope every 16 samples, a straight line in between (no per-sample stage switch) */
        float ra16 = pow16(1.0f - ka), kd16 = pow16(kd), kr16 = pow16(kr);
        int i0 = 0;
        for (; i0 + 16 <= n; i0 += 16) {
            float e0 = z.ef.v, e1 = z.ef.Next16(ra16, kd16, s, kr16), de = (e1 - e0) * (1.0f / 16.0f);
            for (int i = 0; i < 16; i++) out[i0 + i] = b1[i0 + i] * (e0 + de * (float)(i + 1)) * velg;
        }
        for (int i = i0; i < n; i++) out[i] = b1[i] * z.ef.Next(ka, kd, s, kr) * velg;
        if (z.ef.st == ST_R && z.ef.v < 1e-3f) { z.ef.v = 0.0f; z.ef.st = ST_OFF; }   /* -60 dB: done */
        z.ea.v = z.ef.v; z.ea.st = z.ef.st;
    }
    return z.ea.st != ST_OFF;
}

/* ------------------------------------------------------------ BITTAL */
inline float lfo_at(Voice &z, int shape)
{
    float p = z.lph;
    switch (shape) {
    case BT_L_SIN: return sinf(6.2831853f * p);
    case BT_L_TRI: return 4.0f * fabsf(p - 0.5f) - 1.0f;
    case BT_L_SAW: return 1.0f - 2.0f * p;
    case BT_L_SQR: return p < 0.5f ? 1.0f : -1.0f;
    default: return z.lsh;
    }
}

/* un oscilador de tabla con su unísono, sumado en dst */
void wt_osc(Voice &z, int o, int slot, float f0, float pos, int uni, float det, float lvl, float *dst, int n)
{
    if (!bm_wt_ready(slot) || lvl <= 0.0f) return;
    int nf = bm_wt_frames(slot);
    CONSTRAIN(pos, 0.0f, 1.0f);
    float fp = pos * (float)(nf - 1);
    int fa = (int)fp, fb = fa + 1 < nf ? fa + 1 : fa;
    float ff = fp - (float)fa;
    float hz = f0 * fs_ * (1.0f + det);
    int lvlx = bm_wt_level_for(hz), N;
    const int16_t *ta = bm_wt_data(slot, fa, lvlx, &N);
    const int16_t *tb = bm_wt_data(slot, fb, lvlx, &N);
    float fN = (float)N;
    uint32_t mask = (uint32_t)N - 1u;
    float g = lvl * (1.0f / 32768.0f) / sqrtf((float)uni);
    /* 0.9: one frame read when there is one frame or the crossfade is (almost) at one end */
    bool one = fa == fb || ff < (1.0f / 128.0f) || ff > (127.0f / 128.0f);
    if (one && ff > 0.5f) ta = tb;
    for (int u = 0; u < uni; u++) {
        float sp = uni > 1 ? ((float)u / (float)(uni - 1)) * 2.0f - 1.0f : 0.0f;
        float dt = f0 * (1.0f + det * sp);
        CONSTRAIN(dt, 0.00001f, 0.45f);
        float ph = z.wph[o][u];
        if (one)
            for (int i = 0; i < n; i++) {
                float x = ph * fN;
                uint32_t i0 = (uint32_t)x;
                float fr = x - (float)i0;
                uint32_t j0 = i0 & mask, j1 = (i0 + 1u) & mask;
                dst[i] += ((float)ta[j0] + fr * (float)(ta[j1] - ta[j0])) * g;
                ph += dt; if (ph >= 1.0f) ph -= 1.0f;
            }
        else
            for (int i = 0; i < n; i++) {
                float x = ph * fN;
                uint32_t i0 = (uint32_t)x;
                float fr = x - (float)i0;
                uint32_t j0 = i0 & mask, j1 = (i0 + 1u) & mask;
                float a = (float)ta[j0] + fr * (float)(ta[j1] - ta[j0]);
                float b = (float)tb[j0] + fr * (float)(tb[j1] - tb[j0]);
                dst[i] += (a + ff * (b - a)) * g;
                ph += dt; if (ph >= 1.0f) ph -= 1.0f;
            }
        z.wph[o][u] = ph;
    }
}

/* 0.9: table readers (unison voices of both oscillators) a BITTAL voice may use when the channel
 * plays several notes: all of them share 8 (WV_READERS). The larger unison gives way first. */
inline void cap_readers(int &u1, int &u2, int budget)
{
    if (budget <= 0) return;
    while (u1 + u2 > budget && (u1 > 1 || u2 > 1)) { if (u1 >= u2 && u1 > 1) u1--; else if (u2 > 1) u2--; else u1--; }
}

int render_bittal(Voice &z, const uint8_t *prm, const uint8_t mac[4], float *out, int n, float *b1, int readers)
{
    bm_wv_btseq++;
    glide(z, prm[BT_GLIDE], n);
    float lamt = pc(prm[BT_LAMT]) + 0.5f * bm_bt_macro(prm, mac, BTM_LFO), lfo = 0.0f;
    CONSTRAIN(lamt, 0.0f, 1.0f);
    if (lamt > 0.0f) {
        z.lph += bm_lfo_hz(prm[BT_LRATE]) * (float)n / fs_;
        if (z.lph >= 1.0f) { z.lph -= (float)(int)z.lph; z.lsh = rnd(z.rng); }
        lfo = lfo_at(z, prm[BT_LSHAPE] % BT_LSHAPES);
    }
    int ld = prm[BT_LDEST] % BT_LDESTS;
    float rel = 1.0f + 3.0f * bm_bt_macro(prm, mac, BTM_REL);
    if (rel < 0.15f) rel = 0.15f;
    static const uint8_t KI[8] = {BT_MA, BT_MD, 0xFF, BT_MR, BT_AA, BT_AD, 0xFF, BT_AR};
    float SC[8] = {1, 1, 1, rel, 1, 1, 1, rel};
    env_coefs(z, KI, prm, SC);

    float pitch = z.note + (ld == BT_D_PITCH ? lfo * lamt * lamt * 12.0f : 0.0f);
    drift_step(z, n);
    float f0 = hz_of(pitch) / fs_ * cents(0.8f * z.card[0] + 1.0f * z.dr[0]);   /* digital: casi nada */
    float dets = bm_bt_macro(prm, mac, BTM_DET);
    /* frame position: macros, LFO and (0.9) ENV 2, the PPG's envelope sweep through the table */
    float pall = bm_bt_macro(prm, mac, BTM_POS) + (ld == BT_D_POS ? lfo * lamt * 0.5f : 0.0f) + pc(prm[BT_EPOS]) * z.ef.v;
    for (int i = 0; i < n; i++) b1[i] = 0.0f;
    float lv[2] = {pc(prm[BT_L1]), pc(prm[BT_L2]) + bm_bt_macro(prm, mac, BTM_LVL2)};
    int un[2] = {lv[0] > 0.0f ? 1 + (prm[BT_U1] & 3) : 0, lv[1] > 0.0f ? 1 + (prm[BT_U2] & 3) : 0};
    cap_readers(un[0], un[1], readers);
    for (int o = 0; o < 2; o++) {
        const int b = o ? BT_L2 : BT_L1;                             /* L, S, F, P, U, D en orden */
        float lvl = lv[o];
        if (lvl <= 0.0f || un[o] <= 0) continue;
        float semi = bip(prm[b + 1]) * 24.0f + bip(prm[b + 2]) * 0.5f;
        float pos = pc(prm[b + 3]) + pall + bm_bt_macro(prm, mac, o ? BTM_POS2 : BTM_POS1);
        int uni = un[o];
        float det = (pc(prm[b + 5]) + 0.5f * dets) * 0.02f;
        if (det < 0.0f) det = 0.0f;
        wt_osc(z, o, o, f0 * SemitonesToRatioSafe(semi), pos, uni, det, lvl, b1, n);
        bm_wv_btpos[o] = pos < 0.0f ? 0.0f : pos > 1.0f ? 1.0f : pos;       /* (para la pantalla) */
    }
    float drive = pc(prm[BT_DRIVE]) + bm_bt_macro(prm, mac, BTM_DRIVE);
    CONSTRAIN(drive, 0.0f, 1.0f);
    float pre = 0.8f + 2.5f * drive * drive;
    for (int i = 0; i < n; i++) b1[i] = clip3(b1[i] * pre);

    int ft = prm[BT_FT] % BT_FILTERS;
    if (ft != BT_F_OFF) {
        float fenv = bip(prm[BT_FENV]) + bm_bt_macro(prm, mac, BTM_FENV);
        float cut = (float)prm[BT_CUT] * (120.0f / 127.0f) + bm_bt_macro(prm, mac, BTM_CUT) * 60.0f
                  + fenv * 72.0f * z.ef.v + pc(prm[BT_KEYT]) * (z.note - 60.0f) + pc(prm[BT_VELF]) * z.vel * 24.0f
                  + (ld == BT_D_CUT ? lfo * lamt * 48.0f : 0.0f);
        if (z.first) { z.cut_prev = cut; z.first = 0; }
        float res = pc(prm[BT_RES]) + bm_bt_macro(prm, mac, BTM_RES);
        CONSTRAIN(res, 0.0f, 1.0f);
        float c0 = z.cut_prev, dc = (cut - c0) / (float)n;
        z.cut_prev = cut;
        float q = 0.5f + 24.5f * res * res * res, q2 = 0.5f + 0.02f * q, kres = res * 3.9f;
        for (int i0 = 0; i0 < n; i0 += 8) {
            int i1 = i0 + 8 < n ? i0 + 8 : n;
            float cs = c0 + dc * (float)(i0 + 4);
            if (ft == BT_F_LADDER) {
                float G = ladder_g(cs);
                for (int i = i0; i < i1; i++) b1[i] = z.lad.Process(b1[i], G, kres);
                continue;
            }
            float f = SemitonesToRatioSafe(cs) * 20.0f / fs_;
            CONSTRAIN(f, 0.0003f, 0.36f);
            z.f1.set_f_q<FREQUENCY_FAST>(f, q);
            switch (ft) {
            case BT_F_LP12: for (int i = i0; i < i1; i++) b1[i] = z.f1.Process<FILTER_MODE_LOW_PASS>(b1[i]); break;
            case BT_F_BP: for (int i = i0; i < i1; i++) b1[i] = z.f1.Process<FILTER_MODE_BAND_PASS_NORMALIZED>(b1[i]) * 1.5f; break;
            case BT_F_HP: for (int i = i0; i < i1; i++) b1[i] = z.f1.Process<FILTER_MODE_HIGH_PASS>(b1[i]); break;
            default:
                z.f2.set_f_q<FREQUENCY_FAST>(f, q2);
                for (int i = i0; i < i1; i++) b1[i] = z.f2.Process<FILTER_MODE_LOW_PASS>(z.f1.Process<FILTER_MODE_LOW_PASS>(b1[i]));
                break;
            }
        }
    } else z.first = 0;

    float as = pc(prm[BT_AS]), ms = pc(prm[BT_MS]);
    float velg = 1.0f - pc(prm[BT_VELA]) * (1.0f - z.vel);
    float trem = ld == BT_D_AMP ? lamt * 0.5f : 0.0f;
    float g = velg * (1.0f - trem + trem * lfo) * 1.1f;
    float ka = z.k[4], kd = z.k[5], kr = z.k[7];
    for (int i = 0; i < n; i++) out[i] = b1[i] * z.ea.Next(ka, kd, as, kr) * g;
    ka = z.k[0]; kd = z.k[1]; kr = z.k[3];
    {
        float ra16 = pow16(1.0f - ka), kd16 = pow16(kd), kr16 = pow16(kr);
        int i0 = 0;
        for (; i0 + 16 <= n; i0 += 16) z.ef.Next16(ra16, kd16, ms, kr16);
        for (int i = i0; i < n; i++) z.ef.Next(ka, kd, ms, kr);
    }
    return z.ea.st != ST_OFF;
}

int render(Voice &z, int eng, const uint8_t *prm, const uint8_t mac[4], float *out, int n, int lane, int flags)
{
    if (z.ea.st == ST_OFF && z.ef.st == ST_OFF) { memset(out, 0, sizeof(float) * (size_t)n); return 0; }
    float *b1 = SB[lane & 1];
    switch (eng) {
    case ENG_MINI: return render_mini(z, prm, mac, out, n, b1, lane);
    case ENG_BUNO: return render_buno(z, prm, mac, out, n, b1, (flags & WV_PARA) != 0, lane);
    default: return render_bittal(z, prm, mac, out, n, b1, flags & WV_READERS_MASK);
    }
}

}  // namespace

extern "C" {

float bm_bt_macro(const uint8_t *prm, const uint8_t mac[4], int dest)
{
    float s = 0.0f;
    for (int i = 0; i < 4; i++)
        if (prm[BT_M1D + 2 * i] == dest) s += pc(mac[i]) * bip(prm[BT_M1A + 2 * i]);
    return s;
}

void bm_wv_init(float fs)
{
    fs_ = fs;
    seed_ = 0x2545F491u;                                 /* el azar arranca igual en cada arranque */
    memset(SB, 0, sizeof SB);
    memset(bus_, 0, sizeof bus_);
    for (int v = BM_V_POOL0; v < BM_VOICES; v++)        /* sin restos de un arranque anterior: se rearman al tocar */
        if (mine(v)) bm_vpool_owner[v - BM_V_POOL0] = VP_NONE;
}

void bm_wv_start(int v, int eng, const uint8_t *prm, const uint8_t mac[4], float note, float vel, int legato)
{
    if (!bm_vpool_ok(v)) return;
    if (!bm_vpool_take(v, VP_WAVE)) {                    /* the pool voice held another machine */
        Voice *n = new (bm_vpool(v)) Voice();
        memset(n, 0, sizeof *n);
        n->ea.st = n->ef.st = ST_OFF;
        legato = 0;
    }
    Voice &z = V(v);
    (void)mac;
    int tied = legato == 3;                              /* 3: ligada por el GLIDE del paso (B-MINI) */
    if (tied) legato = 1;
    z.tieg = (uint8_t)(tied && eng == ENG_MINI);
    int gl = eng == ENG_MINI ? (z.tieg ? 30 : prm[MN_GLIDE]) : eng == ENG_BITTAL ? prm[BT_GLIDE] : 0;
    bool alive = z.ea.st != ST_OFF && z.ea.st != ST_R;
    if (legato == 1 && alive) { z.target = note; if (!gl) z.note = note; z.vel = vel; z.gate = 1; return; }
    bool sounding = legato == 2 && z.ea.st != ST_OFF;
    bool from = sounding || (legato == 2 && eng == ENG_MINI);
    z.target = note;
    if (!from || !gl) z.note = note;
    z.vel = vel;
    if (!sounding) {
        z.f1.Init(); z.f2.Init(); z.lad.Init();
        z.rng = 0x9E3779B9u * (uint32_t)(v + 1) ^ (seed_ += 0x6D2B79F5u);   /* cada nota, otra: corren libres */
        z.o[0].ph = rnd(z.rng) * 0.5f + 0.5f; z.o[1].ph = rnd(z.rng) * 0.5f + 0.5f; z.o[2].ph = rnd(z.rng) * 0.5f + 0.5f;
        z.sub.ph = z.o[0].ph * 0.5f;                                      /* el sub sigue al DCO */
        for (int k = 0; k < 5; k++) z.card[k] = card_of(v, k);
        for (int o = 0; o < 2; o++) for (int u = 0; u < 4; u++) z.wph[o][u] = rnd(z.rng) * 0.5f + 0.5f;
        z.ea.v = z.ef.v = 0.0f; z.gate_g = 0.0f;
        z.first = 1;
    }
    z.gate = 1;
    z.lph = 0.0f; z.lsh = rnd(z.rng); z.ldel = 0.0f;              /* BITTAL: su LFO por voz, desde la nota */
    z.ea.Gate(true); z.ef.Gate(true);
}

void bm_wv_release(int v)
{
    if (!mine(v)) return;
    V(v).ea.Release(); V(v).ef.Release(); V(v).gate = 0;
}

float bm_wv_level(int v) { return mine(v) ? V(v).ea.v : 0.0f; }

/* El LFO del canal (B-MINI y BUNO-6), una vez por bloque antes de las voces: corre libre, como el
 * oscilador 3 del Minimoog y el LFO del Juno (uno para todas las voces). El retardo del Juno vuelve a
 * empezar cuando se toca después de soltar todo (restart = 1). */
void bm_wv_lfo(int t, int eng, const uint8_t *prm, int n, int lane, int restart)
{
    if (t < 0 || t >= BM_TRACKS) return;
    Bus &b = bus_[t];
    int rate = eng == ENG_BUNO ? prm[BN_LRATE] : prm[MN_LRATE];
    b.lph += bm_lfo_hz(rate) * (float)n / fs_;
    if (!(b.lph >= 0.0f && b.lph < 1e6f)) b.lph = 0.0f;
    if (b.lph >= 1.0f) b.lph -= (float)(int)b.lph;
    float v = 4.0f * fabsf(b.lph - 0.5f) - 1.0f;
    if (eng == ENG_MINI && prm[MN_LWAVE]) v = b.lph < 0.5f ? 1.0f : -1.0f;   /* B-MINI: TRI o SQUARE, como el POLY D */
    if (eng == ENG_BUNO && prm[BN_LDELAY]) {
        if (restart) b.ldel = 0.0f;
        float dl = bm_env_s(prm[BN_LDELAY]);
        b.ldel += (float)n / (fs_ * (dl > 0.002f ? dl : 0.002f));
        if (b.ldel > 1.0f) b.ldel = 1.0f;
        v *= b.ldel;
    }
    lfo_now_[lane & 1] = v;
}

int bm_wv_render(int v, int eng, const uint8_t *prm, const uint8_t mac[4], float *out, int n, int lane, int flags)
{
    if (n <= 0) return 0;
    if (!mine(v)) { memset(out, 0, sizeof(float) * (size_t)n); return 0; }
    Voice &z = V(v);
    int alive = render(z, eng, prm, mac, out, n, lane, flags);
    /* Un NaN en un filtro o una envolvente se queda: la última muestra y los estados, una vez por
     * bloque. Si algo se rompió, la voz vuelve a cero, el bloque sale en silencio y se avisa (-1). */
    float s = z.ea.v + z.ef.v + z.lad.y4 + z.lad.s[0] + z.lad.s[1] + z.lad.s[2] + z.lad.s[3] + z.gate_g
            + z.note + z.cut_prev + z.lph;
    if (!(s > -1e9f && s < 1e9f) || !(out[n - 1] > -1e4f && out[n - 1] < 1e4f)) {
        memset(out, 0, sizeof(float) * (size_t)n);
        z.f1.Init(); z.f2.Init(); z.lad.Init(); z.gate_g = 0.0f;
        z.ea.v = z.ef.v = 0.0f; z.ea.st = z.ef.st = ST_OFF;
        z.note = z.target = 60.0f; z.cut_prev = 0.0f; z.lph = 0.0f; z.first = 1;
        return -1;
    }
    /* colas: lo que se apaga solo no baja a los subnormales (lentos), una vez por bloque */
    for (int i = 0; i < 4; i++) z.lad.s[i] = ftz(z.lad.s[i]);
    z.lad.y4 = ftz(z.lad.y4); z.gate_g = ftz(z.gate_g);
    return alive;
}

/* ------------------------------------------------------------ BUNO-6: the channel bus */
int bm_wv_para(const uint8_t *prm, const uint8_t mac[4])
{
    return mac[2] == 0 && mac[3] == 0 && prm[BN_KEYT] == 0 && prm[BN_VELF] == 0 && mac[1] < 32;
}

int bm_wv_bus(int t, const uint8_t *prm, const uint8_t mac[4], int32_t *buf, int n, int any, int para)
{
    if (t < 0 || t >= BM_TRACKS) return 0;
    Bus &b = bus_[t];
    if (!any || n <= 0) { b.lad.Init(); b.hp = 0.0f; b.para = 0; return 0; }   /* silence: starts clean */
    /* Juno-60 HPF positions (Electric Druid's and pendragon-andyh's measurements): 6 dB/oct on the sum */
    static const float HPF_HZ[4] = {0.0f, 154.0f, 339.0f, 720.0f};
    int hpf = prm[BN_HPF] & 3;
    if (!para) b.para = 0;
    if (!para && !hpf) { b.hp = 0.0f; return 0; }
    const float in = 1.0f / 32768.0f, outg = 32768.0f;
    if (para) {
        /* paraphonic fast path: one VCF on the sum (the cutoff is the same for every voice). The sum
         * goes in at 0.35 so the ladder's input saturation stays about where one voice drives it. */
        float cut = (float)mac[0] * (120.0f / 127.0f), kres = pc(mac[1]) * 3.9f;
        if (!b.para) { b.lad.Init(); b.cut_prev = cut; b.para = 1; }
        float c0 = b.cut_prev, dc = (cut - c0) / (float)n;
        b.cut_prev = cut;
        for (int i0 = 0; i0 < n; i0 += BN_COEF_N) {
            int i1 = i0 + BN_COEF_N < n ? i0 + BN_COEF_N : n;
            float G = ladder_g(c0 + dc * (float)((i0 + i1) / 2));
            for (int i = i0; i < i1; i++) buf[i] = (int32_t)(b.lad.Process((float)buf[i] * (in * 0.35f), G, kres) * (outg / 0.35f));
        }
    }
    if (hpf) {
        float a = expf(-6.2831853f * HPF_HZ[hpf] / fs_), lp = b.hp;
        for (int i = 0; i < n; i++) { float x = (float)buf[i]; lp = x + a * (lp - x); buf[i] = (int32_t)(x - lp); }
        b.hp = lp;
    }
    float s = b.hp + b.lad.y4 + b.lad.s[0] + b.lad.s[1] + b.lad.s[2] + b.lad.s[3] + b.cut_prev;
    if (!(s > -1e12f && s < 1e12f)) {                    /* NaN/inf: back to zero, the caller counts it */
        b.lad.Init(); b.hp = 0.0f; b.cut_prev = 0.0f; b.para = 0;
        for (int i = 0; i < n; i++) buf[i] = 0;
        return -1;
    }
    for (int i = 0; i < 4; i++) b.lad.s[i] = ftz(b.lad.s[i]);
    b.lad.y4 = ftz(b.lad.y4); b.hp = ftz(b.hp);
    return 0;
}

void bm_wv_bench(const uint8_t *pm, const uint8_t *pb, const uint8_t *pn, const uint8_t mac[4],
                 uint32_t (*now)(void), uint32_t out[3], int reps)
{
    static float buf[BM_BLOCK];
    alignas(8) static unsigned char mem[sizeof(Voice)];
    const uint8_t *P[3] = {pm, pb, pn};
    const int E[3] = {ENG_MINI, ENG_BITTAL, ENG_BUNO};
    for (int m = 0; m < 3; m++) {
        Voice &z = *new (mem) Voice();
        memset(&z, 0, sizeof z);
        z.ea.st = z.ef.st = ST_OFF;
        z.note = z.target = 48.0f; z.vel = 0.8f; z.rng = 1; z.first = 1; z.gate = 1;
        z.ea.Gate(true); z.ef.Gate(true);
        uint32_t t0 = now();
        for (int r = 0; r < reps; r++) render(z, E[m], P[m], mac, buf, BM_BLOCK, 0, 0);
        out[m] = now() - t0;
    }
}

}  // extern "C"
