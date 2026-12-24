/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Motores de modelado físico CUERDA (ENG_STRING) y MODAL (ENG_MODAL) sobre el pool de voces
 * compartido (bm_vpool.h, <= 984 bytes por voz). Sin heap, sin STL ni excepciones. */
#include <math.h>
#include <string.h>
#include <new>
#include "bm_phys.h"
#include "bm_piano.h"
#include "bm_vpool.h"
#include "bm_config.h"
#include "bm_params.h"
#include "plaits/resources.h"

namespace {

static constexpr float FS_HALF = (float)BM_FS * 0.5f;   /* 22059 Hz */
static constexpr float TWO_PI  = 6.283185307f;
static constexpr float PI_F    = 3.141592654f;

static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline float ftz(float x) { return fabsf(x) < 1e-18f ? 0.0f : x; }
static inline bool badf(float x) { return !(x == x) || fabsf(x) > 1e6f; }
static inline float softclip(float x) { return x / (1.0f + fabsf(x)); }

static inline float lcg_noise(uint32_t &rng)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}

static inline float lut_stiff(float u)
{
    u = clampf(u, 0.0f, 1.0f) * (float)(LUT_STIFFNESS_SIZE - 1);
    int i = (int)u;
    if (i >= LUT_STIFFNESS_SIZE - 1) return plaits::lut_stiffness[LUT_STIFFNESS_SIZE - 1];
    float f = u - (float)i;
    return plaits::lut_stiffness[i] + (plaits::lut_stiffness[i + 1] - plaits::lut_stiffness[i]) * f;
}

static inline float midi_hz(float note)
{
    return 440.0f * exp2f((note - 69.0f) * (1.0f / 12.0f));
}

/* ------------------------------------------------------------ estado de voz (<= 984 B) */
static constexpr int STR_DLEN = 384;
static constexpr int MOD_MAX  = 16;

struct StringState {
    int16_t  delay[STR_DLEN];      /* 768 B: línea de retardo a Fs/2 (~57 Hz mínimo) */
    uint16_t wptr;
    uint8_t  dec_ph;
    uint8_t  sub_oct;              /* 1 si la nota bajó de ~58 Hz y se refuerza con sub */
    float    lp_st;                /* filtro pasa-bajos de amortiguación */
    float    ap_x, ap_y;           /* filtro pasa-todo de dispersión (rigidez) */
    float    dc_x, dc_y;           /* bloqueador de DC */
    float    body_s1, body_s2;     /* resonancia cálida del cuerpo */
    float    exc_lp;               /* filtro del excitador */
    float    exc_env;              /* energía restante del pulso de excitación */
    float    bow_env;              /* envolvente suave del arco */
    float    prev_out, cur_out;    /* interpolación lineal 2x (Fs/2 -> Fs) */
    float    sub_ph;               /* refuerzo sub-octava para graves profundos */
};

struct ModalState {
    float   s1[MOD_MAX];           /* 64 B: estados integradores SVF */
    float   s2[MOD_MAX];           /* 64 B */
    float   g[MOD_MAX];            /* 64 B: frecuencia de cada modo */
    float   r[MOD_MAX];            /* 64 B: amortiguación (1/Q) */
    float   amp[MOD_MAX];          /* 64 B: amplitud por posición de golpe y brillo */
    uint8_t nmodes;
    uint8_t dec_ph;
    uint8_t pad[2];
    float   exc_lp;
    float   exc_env;
    float   dust_acc;
    float   prev_out, cur_out;
};

struct PhysVoice {
    uint8_t  kind;                 /* 0 = CUERDA, 1 = MODAL */
    uint8_t  gate;
    uint8_t  note;
    uint8_t  amp_stage;            /* 0=OFF, 1=ATK, 2=DEC, 3=SUS, 4=REL */
    float    vel;
    float    freq, target_freq;
    float    amp_env;
    float    level;                /* nivel reciente para prioridad de robo */
    float    lfo_ph;
    uint32_t rng;
    union {
        StringState str;
        ModalState  mod;
    } u;
};

static_assert(sizeof(PhysVoice) <= BM_VPOOL_BYTES, "PhysVoice exceeds BM_VPOOL_BYTES");

static inline PhysVoice *vp(int v)
{
    return bm_vpool_ok(v) ? reinterpret_cast<PhysVoice *>(bm_vpool(v)) : nullptr;
}

/* Relaciones modales: armónicas (0), marimba/barra (0.5), campana/placa metálica (1.0) */
static const float RATIO_BAR[MOD_MAX] = {
    1.000f, 2.756f, 5.404f, 8.933f, 13.344f, 18.64f, 24.81f, 31.87f,
    3.932f, 6.45f,  9.54f,  12.15f, 15.80f,  19.90f, 23.40f, 28.20f
};
static const float RATIO_BELL[MOD_MAX] = {
    1.000f, 2.000f, 2.400f, 3.000f, 3.890f, 4.350f, 5.404f, 6.230f,
    7.120f, 8.150f, 9.210f, 10.65f, 11.90f, 13.40f, 15.10f, 16.80f
};

static void modal_update_modes(PhysVoice *z, float hz, const uint8_t *prm, const uint8_t mac[4])
{
    ModalState &m = z->u.mod;
    float bright = (float)mac[0] * (1.0f / 127.0f);
    float damp   = (float)mac[1] * (1.0f / 127.0f);
    float struc  = (float)mac[2] * (1.0f / 127.0f);
    float pos    = 0.08f + 0.42f * ((float)mac[3] * (1.0f / 127.0f));
    float stiff  = lut_stiff((float)prm[MD_STIFF] * (1.0f / 127.0f));
    int nm = 4 + (int)prm[MD_MODES] * 12 / 127;
    if (nm > MOD_MAX) nm = MOD_MAX;
    if (nm < 4) nm = 4;
    m.nmodes = (uint8_t)nm;

    float nyq = FS_HALF * 0.44f;
    float base_q = 12.0f + 520.0f * damp * damp * damp;
    if (!z->gate) base_q *= 0.25f + 0.75f * damp;

    for (int k = 0; k < nm; k++) {
        float harm = (float)(k + 1);
        float ratio;
        if (struc < 0.5f) {
            float t = struc * 2.0f;
            ratio = harm + (RATIO_BAR[k] - harm) * t;
        } else {
            float t = (struc - 0.5f) * 2.0f;
            ratio = RATIO_BAR[k] + (RATIO_BELL[k] - RATIO_BAR[k]) * t;
        }
        /* dispersión por rigidez: estira agudos como en cuerdas/barras reales */
        float fk = hz * ratio * (1.0f + stiff * (float)(k * k) * 0.012f);
        if (fk >= nyq || fk < 25.0f) {
            m.g[k] = 0.0f;
            m.r[k] = 1.0f;
            m.amp[k] = 0.0f;
            continue;
        }
        float w = PI_F * fk / FS_HALF;
        /* tan(w) aproximado estable para w < 0.44*pi */
        float g = tanf(w);
        float mode_damp = 1.0f + (float)k * (0.28f - 0.18f * bright);
        float q = base_q / mode_damp;
        if (q < 3.0f) q = 3.0f;
        /* patrón espacial del golpe (posición de baqueta) + inclinación espectral */
        float sp = fabsf(sinf(PI_F * (float)(k + 1) * pos));
        float tilt = powf(0.28f + 0.72f * bright, (float)k * 0.65f);
        m.g[k] = g;
        m.r[k] = 1.0f / q;
        m.amp[k] = (0.22f + 0.78f * sp) * tilt / (1.0f + 0.18f * (float)k);
    }
}

static void string_init(PhysVoice *z, const uint8_t *prm, const uint8_t mac[4])
{
    StringState &s = z->u.str;
    memset(&s, 0, sizeof s);
    float bright = (float)mac[0] * (1.0f / 127.0f);
    float pos    = 0.06f + 0.44f * ((float)prm[ST_POS] * (1.0f / 127.0f));
    int exc      = prm[ST_EXC] & 3;
    float hz     = z->freq;
    s.sub_oct = 0;
    while (hz < 60.0f) { hz *= 2.0f; s.sub_oct = 1; }
    float period = clampf(FS_HALF / hz, 4.0f, (float)(STR_DLEN - 4));
    int plen = (int)period;
    int comb = (int)(period * pos);
    if (comb < 1) comb = 1;
    if (comb >= plen) comb = plen - 1;

    /* Semilla inicial en la línea de retardo para respuesta inmediata sin latencia (pluck/pick/mallet) */
    if (exc != 3) {
        float lp = 0.0f;
        float cut = exc == 2 ? (0.08f + 0.25f * bright) : exc == 1 ? (0.35f + 0.60f * bright) : (0.18f + 0.65f * bright);
        float raw[STR_DLEN];
        for (int i = 0; i < plen; i++) {
            float n = lcg_noise(z->rng);
            if (exc == 2) {                                       /* mallet: pulso cosenoidal suave */
                float env = sinf(PI_F * (float)i / (float)plen);
                n = n * 0.35f + env * 0.85f;
            }
            lp += cut * (n - lp);
            raw[i] = lp;
        }
        float mean = 0.0f;
        for (int i = 0; i < plen; i++) {
            float v = raw[i] - 0.72f * raw[(i + plen - comb) % plen];   /* muesca de posición del plectro */
            raw[i] = v;
            mean += v;
        }
        mean /= (float)(plen ? plen : 1);
        float gain = z->vel * (exc == 1 ? 0.88f : 0.76f) * 26000.0f;
        for (int i = 0; i < plen; i++) {
            float v = (raw[i] - mean) * gain;
            if (v > 30000.0f) v = 30000.0f;
            else if (v < -30000.0f) v = -30000.0f;
            s.delay[i] = (int16_t)v;
        }
        s.exc_env = exc == 1 ? 0.25f : 0.15f;
    } else {
        s.exc_env = 0.0f;
        s.bow_env = 0.05f;
    }
    s.wptr = (uint16_t)(plen % STR_DLEN);
}

static void step_env(PhysVoice *z, const uint8_t *prm, int idx_aa)
{
    float atk = bm_env_s(prm[idx_aa + 0]);
    float dec = bm_env_s(prm[idx_aa + 1]);
    float sus = (float)prm[idx_aa + 2] * (1.0f / 127.0f);
    float rel = bm_env_s(prm[idx_aa + 3]);
    float dt  = 1.0f / FS_HALF;

    if (!z->gate && z->amp_stage != 0 && z->amp_stage != 4) z->amp_stage = 4;
    switch (z->amp_stage) {
    case 1: {
        float step = dt / (atk < 0.001f ? 0.001f : atk);
        z->amp_env += step;
        if (z->amp_env >= 1.0f) { z->amp_env = 1.0f; z->amp_stage = 2; }
        break;
    }
    case 2: {
        float step = dt / (dec < 0.002f ? 0.002f : dec);
        z->amp_env -= step * (1.0f - sus);
        if (z->amp_env <= sus) { z->amp_env = sus; z->amp_stage = 3; }
        break;
    }
    case 3:
        z->amp_env = sus;
        break;
    case 4: {
        float step = dt / (rel < 0.004f ? 0.004f : rel);
        z->amp_env -= step * (z->amp_env < 0.05f ? 0.05f : z->amp_env);
        if (z->amp_env <= 1e-4f) { z->amp_env = 0.0f; z->amp_stage = 0; }
        break;
    }
    default:
        z->amp_env = 0.0f;
        break;
    }
}

static float render_string_half(PhysVoice *z, const uint8_t *prm, const uint8_t mac[4])
{
    StringState &s = z->u.str;
    float bright = (float)mac[0] * (1.0f / 127.0f);
    float damp   = (float)mac[1] * (1.0f / 127.0f);
    float struc  = (float)mac[2] * (1.0f / 127.0f);
    float bow_m  = (float)mac[3] * (1.0f / 127.0f);
    int   exc    = prm[ST_EXC] & 3;
    float body   = (float)prm[ST_BODY] * (1.0f / 127.0f);

    /* LFO */
    float lfo_hz  = bm_lfo_hz(prm[ST_LRATE]);
    float lfo_amt = (float)prm[ST_LAMT] * (1.0f / 127.0f);
    z->lfo_ph += lfo_hz / FS_HALF;
    if (z->lfo_ph >= 1.0f) z->lfo_ph -= 1.0f;
    float lfo = sinf(TWO_PI * z->lfo_ph);
    int ldest = prm[ST_LDEST] % 3;
    if (ldest == 1) bright = clampf(bright + lfo * lfo_amt * 0.4f, 0.0f, 1.0f);
    else if (ldest == 2) bow_m = clampf(bow_m + lfo * lfo_amt * 0.4f, 0.0f, 1.0f);

    /* Glide */
    float gl = (float)prm[ST_GLIDE] * (1.0f / 127.0f);
    if (gl > 0.005f) {
        float k = 1.0f / (1.0f + gl * gl * 4000.0f);
        z->freq += (z->target_freq - z->freq) * k;
    } else {
        z->freq = z->target_freq;
    }

    float hz = z->freq;
    if (ldest == 0 && lfo_amt > 0.0f) hz *= exp2f(lfo * lfo_amt * (1.5f / 12.0f));
    while (hz < 60.0f) hz *= 2.0f;

    float d_samp = clampf(FS_HALF / hz - 0.5f, 3.0f, (float)(STR_DLEN - 3));
    float rp = (float)s.wptr - d_samp;
    if (rp < 0.0f) rp += (float)STR_DLEN;
    int i0 = (int)rp;
    int i1 = (i0 + 1) % STR_DLEN;
    float fr = rp - (float)i0;
    float y = ((float)s.delay[i0] + ((float)s.delay[i1] - (float)s.delay[i0]) * fr) * (1.0f / 32768.0f);

    /* Amortiguación pasa-bajos */
    float lp_c = 0.08f + 0.88f * bright * bright;
    s.lp_st += lp_c * (y - s.lp_st);

    /* Dispersión pasa-todo (rigidez/inharmonicidad tipo cuerda metálica/piano) */
    float ap_a = -0.72f * struc;
    float ap_out = ap_a * s.lp_st + s.ap_x - ap_a * s.ap_y;
    s.ap_x = s.lp_st;
    s.ap_y = ap_out;

    /* Realimentación y amortiguación al soltar la tecla */
    float fb = 0.960f + 0.0388f * powf(damp, 0.45f);
    if (!z->gate && prm[ST_AR] < 95) {
        float rel_k = 0.92f + 0.078f * ((float)prm[ST_AR] / 95.0f);
        if (fb > rel_k) fb = rel_k;
    }

    /* Excitador continuo (BOW) o cola de ataque */
    float inj = 0.0f;
    if (s.exc_env > 1e-4f) {
        float n = lcg_noise(z->rng);
        s.exc_lp += (0.2f + 0.7f * bright) * (n - s.exc_lp);
        inj += s.exc_lp * s.exc_env * z->vel * 0.35f;
        s.exc_env *= 0.965f;
    }
    float bow_lvl = exc == 3 ? (0.35f + 0.65f * bow_m) : bow_m;
    if (bow_lvl > 0.01f && z->gate) {
        s.bow_env += 0.003f * (bow_lvl * z->vel - s.bow_env);
        float vb = 0.28f * s.bow_env;
        float dv = vb - ap_out;
        /* curva de fricción tipo arco (stick-slip) */
        float fric = dv / (1.0f + 4.5f * dv * dv);
        inj += fric * (0.28f + 0.35f * bright) * s.bow_env;
    } else {
        s.bow_env *= 0.985f;
    }

    float next_v = softclip((ap_out * fb + inj) * 1.05f) * 0.96f;
    s.delay[s.wptr] = (int16_t)clampf(next_v * 32767.0f, -32767.0f, 32767.0f);
    s.wptr = (uint16_t)((s.wptr + 1) % STR_DLEN);

    /* Bloqueador DC */
    float dc = ap_out - s.dc_x + 0.994f * s.dc_y;
    s.dc_x = ap_out;
    s.dc_y = dc;

    /* Resonancia cálida del cuerpo (~190 Hz bandpass suave) */
    float out = dc;
    if (body > 0.01f) {
        float bg = 0.055f, br = 0.22f;
        float hp = (dc - (br + bg) * s.body_s1 - s.body_s2) / (1.0f + bg * (bg + br));
        float bp = bg * hp + s.body_s1; s.body_s1 = bg * hp + bp;
        float lp = bg * bp + s.body_s2; s.body_s2 = bg * bp + lp;
        out += bp * body * 0.65f;
    }
    if (s.sub_oct) {
        s.sub_ph += z->freq / FS_HALF;
        if (s.sub_ph >= 1.0f) s.sub_ph -= 1.0f;
        out = out * 0.78f + sinf(TWO_PI * s.sub_ph) * 0.25f * z->amp_env * z->vel;
    }
    step_env(z, prm, ST_AA);
    return out * z->amp_env;
}

static float render_modal_half(PhysVoice *z, const uint8_t *prm, const uint8_t mac[4])
{
    ModalState &m = z->u.mod;
    float bright = (float)mac[0] * (1.0f / 127.0f);
    float dens   = (float)prm[MD_DENS] * (1.0f / 127.0f);
    int   exc    = prm[MD_EXC] & 3;

    /* LFO */
    float lfo_hz  = bm_lfo_hz(prm[MD_LRATE]);
    float lfo_amt = (float)prm[MD_LAMT] * (1.0f / 127.0f);
    z->lfo_ph += lfo_hz / FS_HALF;
    if (z->lfo_ph >= 1.0f) z->lfo_ph -= 1.0f;
    float lfo = sinf(TWO_PI * z->lfo_ph);
    int ldest = prm[MD_LDEST] % 3;

    /* Glide */
    float gl = (float)prm[MD_GLIDE] * (1.0f / 127.0f);
    if (gl > 0.005f) {
        float k = 1.0f / (1.0f + gl * gl * 4000.0f);
        z->freq += (z->target_freq - z->freq) * k;
    } else {
        z->freq = z->target_freq;
    }

    /* Excitador */
    float in = 0.0f;
    if (m.exc_env > 1e-4f) {
        float n = lcg_noise(z->rng);
        float cut = exc == 1 ? (0.40f + 0.55f * bright) : (0.10f + 0.65f * bright);
        m.exc_lp += cut * (n - m.exc_lp);
        in += (exc == 1 ? (m.exc_lp * 0.7f + n * 0.3f) : m.exc_lp) * m.exc_env * z->vel;
        m.exc_env *= (exc == 1 ? 0.90f : (0.92f + 0.055f * dens));
    }
    if (z->gate) {
        if (exc == 2) {                                           /* DUST: chispas/granos continuos */
            m.dust_acc += 0.0006f + 0.006f * dens * dens;
            if (m.dust_acc >= 1.0f) {
                m.dust_acc -= 1.0f;
                in += lcg_noise(z->rng) * z->vel * (0.45f + 0.4f * bright);
            }
        } else if (exc == 3) {                                    /* NOISE: aire/arco filtrado continuo */
            float n = lcg_noise(z->rng);
            m.exc_lp += (0.08f + 0.55f * bright) * (n - m.exc_lp);
            in += m.exc_lp * z->vel * (0.08f + 0.18f * dens);
        }
    }

    float sum = 0.0f;
    float pitch_mul = (ldest == 0 && lfo_amt > 0.0f) ? exp2f(lfo * lfo_amt * (1.5f / 12.0f)) : 1.0f;
    for (int k = 0; k < m.nmodes; k++) {
        float gk = m.g[k] * pitch_mul;
        if (gk <= 0.0f) continue;
        float rk = m.r[k];
        float a1 = 1.0f / (1.0f + gk * (gk + rk));
        float hp = (in - (rk + gk) * m.s1[k] - m.s2[k]) * a1;
        float bp = gk * hp + m.s1[k]; m.s1[k] = gk * hp + bp;
        float lp = gk * bp + m.s2[k]; m.s2[k] = gk * bp + lp;
        sum += bp * m.amp[k];
    }
    step_env(z, prm, MD_AA);
    return softclip(sum * 1.4f) * z->amp_env;
}

}  // namespace

extern "C" {

void bm_phys_start(int voice, int eng, int note, float vel, int legato, const uint8_t *prm, const uint8_t mac[4])
{
    if (eng == ENG_PIANO) { bm_piano_start(voice, note, vel, legato, prm, mac); return; }
    PhysVoice *z = vp(voice);
    if (!z) return;
    uint8_t kind = eng == ENG_MODAL ? 1u : 0u;
    bool owned = bm_vpool_take(voice, VP_PHYS) != 0 && z->kind == kind;
    float hz = midi_hz((float)note);

    if (legato && owned && z->amp_stage != 0) {
        z->target_freq = hz;
        z->note = (uint8_t)note;
        z->gate = 1;
        if (kind == 1) modal_update_modes(z, hz, prm, mac);
        return;
    }

    new (z) PhysVoice();
    z->kind = kind;
    z->gate = 1;
    z->note = (uint8_t)note;
    z->vel  = clampf(vel, 0.05f, 1.0f);
    z->freq = z->target_freq = hz;
    z->amp_stage = 1;
    z->amp_env = (prm[kind ? MD_AA : ST_AA] <= 2) ? 1.0f : 0.0f;
    z->level = z->vel;
    z->rng = 0x51A7u ^ ((uint32_t)voice * 7919u) ^ ((uint32_t)note * 2654435761u);

    if (kind == 0) {
        string_init(z, prm, mac);
    } else {
        memset(&z->u.mod, 0, sizeof z->u.mod);
        z->u.mod.exc_env = 1.0f;
        modal_update_modes(z, hz, prm, mac);
    }
}

void bm_phys_release(int voice)
{
    bm_piano_release(voice);
    if (!bm_vpool_is(voice, VP_PHYS)) return;
    PhysVoice *z = vp(voice);
    if (!z) return;
    z->gate = 0;
    if (z->amp_stage != 0) z->amp_stage = 4;
}

int bm_phys_render(int voice, int eng, const uint8_t *prm, const uint8_t mac[4], float *out, int n)
{
    if (eng == ENG_PIANO) return bm_piano_render(voice, prm, mac, out, n);
    if (!bm_vpool_is(voice, VP_PHYS)) { memset(out, 0, (size_t)n * sizeof(float)); return 0; }
    PhysVoice *z = vp(voice);
    uint8_t kind = eng == ENG_MODAL ? 1u : 0u;
    if (!z || z->kind != kind || z->amp_stage == 0) { memset(out, 0, (size_t)n * sizeof(float)); return 0; }

    /* Modal actualiza coeficientes por bloque (barato y responde en tiempo real a perillas y P-Locks) */
    if (kind == 1) modal_update_modes(z, z->freq, prm, mac);

    float pk = 0.0f;
    for (int i = 0; i < n; i++) {
        float y;
        if (kind == 0) {
            StringState &s = z->u.str;
            if (!s.dec_ph) {
                s.prev_out = s.cur_out;
                s.cur_out = render_string_half(z, prm, mac);
                y = 0.5f * (s.prev_out + s.cur_out);
            } else {
                y = s.cur_out;
            }
            s.dec_ph ^= 1u;
        } else {
            ModalState &m = z->u.mod;
            if (!m.dec_ph) {
                m.prev_out = m.cur_out;
                m.cur_out = render_modal_half(z, prm, mac);
                y = 0.5f * (m.prev_out + m.cur_out);
            } else {
                y = m.cur_out;
            }
            m.dec_ph ^= 1u;
        }
        if (badf(y)) {
            memset(out, 0, (size_t)n * sizeof(float));
            z->amp_stage = 0;
            z->level = 0.0f;
            return -1;
        }
        out[i] = y * 0.72f;
        float a = fabsf(out[i]);
        if (a > pk) pk = a;
    }

    if (kind == 0) {
        StringState &s = z->u.str;
        s.lp_st = ftz(s.lp_st); s.ap_x = ftz(s.ap_x); s.ap_y = ftz(s.ap_y);
        s.dc_x = ftz(s.dc_x); s.dc_y = ftz(s.dc_y);
        s.body_s1 = ftz(s.body_s1); s.body_s2 = ftz(s.body_s2);
    } else {
        ModalState &m = z->u.mod;
        for (int k = 0; k < m.nmodes; k++) { m.s1[k] = ftz(m.s1[k]); m.s2[k] = ftz(m.s2[k]); }
    }

    z->level = z->level * 0.85f + pk * 0.15f;
    if (!z->gate && z->amp_stage == 0) return 0;
    if (!z->gate && z->level < 1e-4f && pk < 1e-4f) { z->amp_stage = 0; return 0; }
    return 1;
}

float bm_phys_level(int voice)
{
    if (!bm_vpool_is(voice, VP_PHYS)) return bm_piano_level(voice);
    PhysVoice *z = vp(voice);
    return z ? clampf(z->level, 0.0f, 1.0f) : 0.0f;
}

}  // extern "C"
