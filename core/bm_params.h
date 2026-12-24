/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — parámetros de sonido: qué ajustes tiene cada motor, cómo se muestran y cómo se
 * traducen a valores físicos (Hz, segundos). Lo usan la pantalla (páginas del editor), los motores
 * (para calcular) y los presets/kits de fábrica.
 *
 * Cada canal guarda 4 macros (bm_track.macro, las perillas de SEQ y las que admiten P-Lock) y
 * BM_PRM parámetros más (bm_pattern.prm). Un parámetro dice en qué casilla vive: PS_M0..PS_M3 es
 * una macro, PS_TRK(campo) un campo de bm_track (ACCENT, GLIDE, ATTACK, TRANSPOSE...), si no es un
 * índice de prm[]. Todos valen 0..max (max <= 127).
 *
 * Las páginas de cada máquina siguen el panel de la de verdad, en su orden, de a 4 perillas. */
#ifndef BM_PARAMS_H
#define BM_PARAMS_H

#include <stddef.h>
#include "bm_pattern.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PF_PCT, PF_BIP, PF_SEMI, PF_DSEMI, PF_CENT, PF_HZ, PF_TIME, PF_RATE, PF_LIST, PF_ONOFF, PF_INT, PF_DB,
       PF_TRSP,      /* transposición del canal: 24 = 0 semitonos */
       PF_OHZ,       /* corte del BB-303 (bm_acid_cut_hz) */
       PF_DMS,       /* caída del BB-303 (bm_acid_decay_ms) */
       PF_GLIDE,     /* slide del BB-303 en ms */
       PF_MOD,       /* B-MINI: cantidad de modulación con su destino (64 = nada, < OSC, > FILT) */
       PF_ALG,       /* BX-7: 0 = el algoritmo del patch, 1..32 */
       PF_OVR };     /* BX-7: 0 = lo del patch, 1..100 = 0..99 */
#define PS_M0 0x80u               /* casilla = macro 0..3 */
#define PS_T0 0x40u               /* casilla = byte de bm_track (offsetof) */
#define PS_TRK(f) ((uint8_t)(PS_T0 + offsetof(bm_track, f)))
static inline bool bm_ps_trk(unsigned slot) { return (slot & (PS_M0 | PS_T0)) == PS_T0; }

typedef struct {
    const char *name;             /* <= 8 letras */
    uint8_t slot, def, max, fmt;
    const char *const *list;      /* PF_LIST: un nombre por valor */
} bm_pdef;

typedef struct { const char *name; uint8_t n; bm_pdef p[4]; } bm_ppage;

/* ------------------------------------------------------------ BB-303 (TB-303): VCO, VCF y ENV
 * macros: 0 CUTOFF, 1 RESO, 2 ENV MOD, 3 DECAY · PRESETS: los sonidos de bm_ac_presets
 * 2026-10-22: sus efectos, como los del TB-03 de Roland: OVERDRIVE (aquí) y DELAY / REVERB, que son
 * los envíos del canal en la mezcla. AC_FX: bit 0 = OVERDRIVE prendido, bits 1 y 2 = DELAY y REVERB
 * APAGADOS (así un patrón de antes, con 0, suena como siempre). AC_LATCH: el arpegiador sigue. */
enum { AC_WAVE, AC_FX, AC_OD_G, AC_OD_T, AC_OD_L, AC_LATCH, AC_LFO_RATE, AC_LFO_DEPTH, AC_LFO_WAVE, AC_LFO_DEST, AC_NPRM };
/* El LFO del BB-303 (la 303 no tiene; es un añadido): va al compás (RATE = lo que dura un ciclo), con
 * las formas de siempre y patrones de 16 pasos hechos para darle movimiento a una línea. DEPTH 0 = nada. */
enum { ACL_CUTOFF, ACL_PITCH, ACL_RESO, ACL_VOLUME, ACL_DESTS };
enum { ACW_SINE, ACW_TRI, ACW_SAWUP, ACW_SAWDN, ACW_SQUARE, ACW_SH, ACW_PUMP, ACW_GATE, ACW_STEPS, ACW_332, ACW_BUILD, ACW_N };
#define AC_LFO_RATES 8
extern const uint16_t bm_acid_lfo_ticks[AC_LFO_RATES];     /* ticks de un ciclo (96 por negra) */
extern const char *const bm_acid_lfo_rates[AC_LFO_RATES];
extern const char *const bm_acid_lfo_waves[ACW_N];
extern const char *const bm_acid_lfo_dests[ACL_DESTS];
float bm_acid_lfo_shape(int wave, float ph, uint32_t cyc);   /* 0..1 en la fase ph (0..1) del ciclo número cyc */
enum { ACF_OD, ACF_DELAY, ACF_REVERB, ACF_N };   /* las casillas, en el orden fijo del TB-03 */
static inline bool bm_acid_fx_on(const uint8_t *prm, int f)
{
    return f == ACF_OD ? (prm[AC_FX] & 1u) != 0 : !(prm[AC_FX] & (1u << f));
}
static inline uint8_t bm_acid_fx_set(uint8_t m, int f, int on)
{
    uint8_t b = (uint8_t)(1u << f);
    return (uint8_t)((f == ACF_OD) == !!on ? m | b : m & ~b);
}
void bm_acid_fx_defaults(uint8_t *prm);  /* OVERDRIVE apagado con sus valores de fábrica; envíos prendidos */
/* el envío de delay (rev 0) o reverb (rev 1) del canal: lo apaga el FX de la BX-7 o del BB-303 */
bool bm_send_on(const bm_pattern *p, int t, int rev);
#define BM_AC_PAGES 2
extern const bm_ppage bm_ac_pages[BM_AC_PAGES];
typedef struct { const char *name; uint8_t cut, res, env, dec, acc, glide, wave; } bm_ac_preset;
#define BM_AC_PRESETS 12
extern const bm_ac_preset bm_ac_presets[BM_AC_PRESETS];

/* ------------------------------------------------------------ B-MINI (Minimoog): tres osciladores y escalera
 * macros: 0 CUTOFF, 1 EMPHASIS, 2 CONTOUR (cantidad de la envolvente), 3 F DECAY (64 = la de la página)
 * 2026-10-22, sus menús como los del POLY D de Behringer: la modulación mezcla el OSC 3 y el LFO
 * (MN_MIX = lo que pone el OSC 3; 0 = solo el LFO, como antes) y va a los osciladores, al filtro o a
 * los dos; el LFO es triángulo o cuadrada; el OSC 3 tiene el rango LO (MN_R3 = MN_R_LO: un LFO más).
 * Sus efectos, los de las máquinas de panel (PX_*, más abajo). */
enum { MN_W1, MN_R1, MN_L1, MN_W2, MN_R2, MN_T2, MN_L2, MN_W3, MN_R3, MN_T3, MN_L3, MN_NOISE,
       MN_DRIVE, MN_KEYT, MN_VELF, MN_FA, MN_FD, MN_FS, MN_FR, MN_AA, MN_AD, MN_AS, MN_AR,
       MN_LRATE, MN_LAMT, MN_LDEST, MN_GLIDE, MN_MODE, MN_VELA, MN_TUNE, MN_LWAVE, MN_MIX, MN_NPRM };
enum { MN_WAVE_TRI, MN_WAVE_SHARK, MN_WAVE_SAW, MN_WAVE_SQR, MN_WAVE_WIDE, MN_WAVE_NARROW, MN_WAVES };
enum { MN_D_PITCH, MN_D_CUT, MN_D_BOTH, MN_LDESTS };
#define MN_R_LO 5                 /* OSC 3: el rango LO (después de 32' 16' 8' 4' 2') */
enum { WM_POLY, WM_MONO, WM_LEGATO, WM_MODES };
#define BM_MN_PAGES 9
extern const bm_ppage bm_mn_pages[BM_MN_PAGES];

/* ------------------------------------------------------------ BX-7 (DX7): la voz (pat->fmv) y encima
 * macros: 0 BRIGHT, 2 DECAY (R2-3), 3 RELEASE (R4); 64 = la voz tal cual. Después de FX_LAMD (sin uso
 * desde 2026-10-21: la voz se edita entera) los efectos propios, como en el FM-1 de fábrica: seis
 * casillas (filtro, reverb, delay, distorsión, chorus, phaser) en el orden BX_ORD0..5; reverb y delay
 * son los envíos del canal en la mezcla (no se procesan dos veces). BX_MONO: MONO/POLY de EDIT;
 * BX_LATCH: el arpegiador sigue con las teclas sueltas. */
enum { FX_ALG, FX_LSPD, FX_LDLY, FX_LPMD, FX_LAMD,
       BX_FXON, BX_ORD0, BX_ORD1, BX_ORD2, BX_ORD3, BX_ORD4, BX_ORD5,
       BX_FLT_T, BX_FLT_C, BX_FLT_Q, BX_DST_G, BX_DST_T, BX_DST_L, BX_CHO_F, BX_CHO_D, BX_CHO_M,
       BX_PHA_F, BX_PHA_D, BX_PHA_M, BX_MONO, BX_LATCH, FX_NPRM };
enum { BXF_FILTER, BXF_REVERB, BXF_DELAY, BXF_DIST, BXF_CHORUS, BXF_PHASER, BXF_N };   /* las casillas, como en el FM-1 */
#define BX_FX_FIRST BX_FXON
#define BX_FX_LAST  BX_PHA_M
void bm_bx7_fx_defaults(uint8_t *prm);   /* los efectos de fábrica: todo apagado salvo los envíos, orden 0..5 */
#define BM_FX_PAGES 2
extern const bm_ppage bm_fx_pages[BM_FX_PAGES];

/* ------------------------------------------------------------ BUNO-6 (Juno-6): un DCO por voz y chorus
 * macros: 0 FREQ, 1 RES, 2 ENV, 3 LFO (cuánto mueve el LFO al VCF) */
enum { BN_SAW, BN_PULSE, BN_RANGE, BN_SUB, BN_NOISE, BN_PWMSRC, BN_LFODCO, BN_HPF, BN_ENVPOL, BN_PWM,
       BN_KEYT, BN_VELF, BN_A, BN_D, BN_S, BN_R, BN_VCA, BN_LRATE, BN_LDELAY, BN_CHORUS, BN_VELA, BN_NPRM };
enum { BN_PWM_LFO, BN_PWM_MAN, BN_PWM_ENV, BN_PWMS };
enum { BN_CH_OFF, BN_CH_I, BN_CH_II, BN_CH_BOTH, BN_CHORUSES };
#define BM_BN_PAGES 8
extern const bm_ppage bm_bn_pages[BM_BN_PAGES];
extern const char *const bm_bn_chorus_names[BN_CHORUSES];

/* ------------------------------------------------------------ BITTAL (Vital): dos wavetables de un snapshot
 * Las 4 macros son las 4 macros del snapshot: cada una mueve un destino (BT_MxD) con su cantidad. */
enum { BT_L1, BT_S1, BT_F1, BT_P1, BT_U1, BT_D1, BT_TAB1,
       BT_L2, BT_S2, BT_F2, BT_P2, BT_U2, BT_D2, BT_TAB2,
       BT_FT, BT_CUT, BT_RES, BT_DRIVE, BT_FENV, BT_KEYT, BT_VELF,
       BT_AA, BT_AD, BT_AS, BT_AR, BT_MA, BT_MD, BT_MS, BT_MR,
       BT_LSHAPE, BT_LRATE, BT_LDEST, BT_LAMT,
       BT_M1D, BT_M1A, BT_M2D, BT_M2A, BT_M3D, BT_M3A, BT_M4D, BT_M4A,
       BT_MODE, BT_GLIDE, BT_VELA, BT_EPOS, BT_NPRM };
enum { BT_F_LP24, BT_F_LP12, BT_F_BP, BT_F_HP, BT_F_LADDER, BT_F_OFF, BT_FILTERS };
enum { BT_L_SIN, BT_L_TRI, BT_L_SAW, BT_L_SQR, BT_L_SH, BT_LSHAPES };
enum { BT_D_PITCH, BT_D_CUT, BT_D_POS, BT_D_AMP, BT_LDESTS };
enum { BTM_NONE, BTM_CUT, BTM_RES, BTM_POS1, BTM_POS2, BTM_POS, BTM_LVL2, BTM_DET, BTM_LFO, BTM_FENV, BTM_DRIVE,
       BTM_REL, BTM_SPACE, BTM_TARGETS };
#define BM_BT_PAGES 12
extern const bm_ppage bm_bt_pages[BM_BT_PAGES];
extern const char *const bm_btm_names[BTM_TARGETS];
/* cuánto mueve la macro i (0..127, 64 = nada) el destino dest en un canal BITTAL: -1..1 */
float bm_bt_macro(const uint8_t *prm, const uint8_t mac[4], int dest);

/* ------------------------------------------------------------ CUERDA (Plaits String): guía de onda y arco
 * macros: 0 BRIGHT, 1 DAMP, 2 STRUCT (rigidez/dispersión), 3 BOW (arco continuo) */
enum { ST_EXC, ST_POS, ST_BODY, ST_DET, ST_AA, ST_AD, ST_AS, ST_AR,
       ST_LRATE, ST_LAMT, ST_LDEST, ST_GLIDE, ST_MODE, ST_VELA, ST_NPRM };
enum { STE_PLUCK, STE_PICK, STE_MALLET, STE_BOW, STE_N };
enum { STL_PITCH, STL_BRIGHT, STL_BOW, STL_N };
#define BM_ST_PAGES 4
extern const bm_ppage bm_st_pages[BM_ST_PAGES];
typedef struct { const char *name; uint8_t bright, damp, struc, bow, exc, pos, body, rel, glide; } bm_st_preset;
#define BM_ST_PRESETS 12
extern const bm_st_preset bm_st_presets[BM_ST_PRESETS];

/* ------------------------------------------------------------ MODAL (Plaits Modal): resonador de 16 modos
 * macros: 0 BRIGHT, 1 DAMP, 2 STRUCT (armonía -> marimba -> campana), 3 POS (punto de golpe) */
enum { MD_EXC, MD_DENS, MD_STIFF, MD_MODES, MD_AA, MD_AD, MD_AS, MD_AR,
       MD_LRATE, MD_LAMT, MD_LDEST, MD_GLIDE, MD_MODE, MD_VELA, MD_NPRM };
enum { MDE_MALLET, MDE_STRIKE, MDE_DUST, MDE_NOISE, MDE_N };
enum { MDL_PITCH, MDL_BRIGHT, MDL_STRUCT, MDL_N };
#define BM_MD_PAGES 4
extern const bm_ppage bm_md_pages[BM_MD_PAGES];
typedef struct { const char *name; uint8_t bright, damp, struc, pos, exc, dens, stiff, modes, rel; } bm_md_preset;
#define BM_MD_PRESETS 12
extern const bm_md_preset bm_md_presets[BM_MD_PRESETS];

/* ------------------------------------------------------------ PIANO (core/bm_piano.c): dos cuerdas por nota
 * macros: 0 BRIGHT, 1 DECAY, 2 HAMMER (el golpe), 3 DETUNE (entre las dos cuerdas) */
enum { PN_BODY, PN_TOUCH, PN_DAMPER, PN_PEDAL, PN_ATK, PN_SUS, PN_LAMT, PN_LRATE, PN_LDEST, PN_GLIDE, PN_MODE, PN_NPRM };
enum { PNL_VOLUME, PNL_PITCH, PNL_BRIGHT, PNL_N };
#define BM_PN_PAGES 4
extern const bm_ppage bm_pn_pages[BM_PN_PAGES];
typedef struct { const char *name; uint8_t mac[4], body, touch, damper, pedal, atk, sus, lamt, lrate, ldest; } bm_pn_preset;
#define BM_PN_PRESETS 12
extern const bm_pn_preset bm_pn_presets[BM_PN_PRESETS];

/* ------------------------------------------------------------ máquinas de panel: B-MINI, BUNO-6, BITTAL, CUERDA, MODAL, PIANO
 * (2026-10-22) Sus menús son los del B-MINI (core/bm_panel.c) y sus efectos los mismos: DISTORTION
 * (DRIVE, TONE, LEVEL), CHORUS I / II (el del Juno; BUNO-6 usa el suyo, BN_CHORUS, con I+II) y la
 * REVERB, que es el envío del canal; el DELAY solo se maneja desde HOME. Viven en las últimas casillas
 * de prm, que los snapshots no guardan: un preset no los pisa. PX_FX: bit 0 = DISTORTION prendida,
 * bit 1 = REVERB APAGADA (así 0 suena como siempre). PX_LATCH: el arpegiador sigue. */
enum { PX_FX = 48, PX_DS_G, PX_DS_T, PX_DS_L, PX_CHORUS, PX_LATCH, PX_END };
enum { PXF_DIST, PXF_CHORUS, PXF_REVERB, PXF_N };   /* las casillas, en el orden de la cadena */
static inline bool bm_panel_eng(int e) { return e == ENG_MINI || e == ENG_BUNO || e == ENG_BITTAL || e == ENG_STRING || e == ENG_MODAL || e == ENG_PIANO; }
static inline bool bm_px_eng(int e) { return bm_panel_eng(e) || e == ENG_BREAK; }   /* con estos efectos: las de panel y el Slicer */
static inline int bm_px_chorus(const uint8_t *prm, int eng) { return eng == ENG_BUNO ? prm[BN_CHORUS] % BN_CHORUSES : prm[PX_CHORUS] % 3; }
static inline bool bm_px_fx_on(const uint8_t *prm, int eng, int f)
{
    return f == PXF_DIST ? (prm[PX_FX] & 1u) != 0 : f == PXF_CHORUS ? bm_px_chorus(prm, eng) != 0 : !(prm[PX_FX] & 2u);
}
void bm_px_fx_defaults(uint8_t *prm);    /* DISTORTION apagada con sus valores de fábrica, sin chorus, REVERB prendida */
extern const char *const bm_px_chorus_names[3];   /* OFF, I, II */

/* ------------------------------------------------------------ batería: un instrumento (bm_lane) */
enum { LN_LEN, LN_LEVEL, LN_TUNE, LN_DECAY, LN_MODEL, LN_TONE, LN_COLOR, LN_CHOKE };   /* = campos de bm_lane */
#define BM_LANE_PAGES 3
extern const bm_ppage bm_lane_pages[BM_LANE_PAGES];   /* slot = campo LN_* */

typedef struct { char name[6]; uint8_t model, tune, decay, tone, color, level, choke; } bm_kit_lane;
typedef struct { const char *name; bm_kit_lane lane[BM_LANES]; } bm_kit;
#define BM_KITS_N 3
extern const bm_kit bm_kits[BM_KITS_N];
void bm_kit_apply(bm_tr *tr, int kit);                 /* carga el kit en las líneas (no toca largos ni pasos) */
const char *bm_lane_label(const bm_tr *tr, int kit, int lane);   /* nombre del kit, o del modelo si se cambió */

/* páginas del editor del motor del canal (NULL si no tiene) */
const bm_ppage *bm_engine_pages(int engine, int *n);
/* la página de una función en el editor de la máquina (-1 si no tiene): ENV la primera vez, ENV
 * otra vez, LFO */
enum { EPG_ENV1, EPG_ENV2, EPG_LFO };
int  bm_engine_page_of(int engine, int what);
static inline bool bm_engine_paged(int engine) { return engine >= ENG_ACID && engine < ENG_COUNT; }
/* la definición de la macro i de una máquina (nombre, formato y valor de fábrica), o NULL */
const bm_pdef *bm_engine_macro(int engine, int i);
/* las máquinas de T3-T6 y su "inspirada en" (solo para la pantalla) */
#define BM_MACHINES 8
extern const uint8_t bm_machines[BM_MACHINES];
const char *bm_machine_origin(int engine);
/* valor actual de un parámetro de un canal y su escritura directa (sin cola de comandos) */
int  bm_prm_get(const bm_pattern *p, int t, const bm_pdef *d);
/* Los bytes de prm[] que escribe un valor (PF_MOD escribe dos). Solo para casillas de prm[]. */
int  bm_prm_split(const bm_pdef *d, int v, uint8_t slot[2], uint8_t val[2]);
void bm_prm_defaults(bm_pattern *p, int t);            /* el sonido del canal a fábrica (la transposición queda) */
void bm_preset_apply(bm_pattern *p, int t, int preset);   /* el preset del banco de la máquina del canal */
void bm_prm_fmt(const bm_pdef *d, int v, char *buf, int cap);

/* traducción a valores físicos (compartida por la pantalla y los motores) */
float bm_cut_hz(int v);          /* 0..127 -> 20 Hz .. 20 kHz */
float bm_env_s(int v);           /* 0..127 -> 1 ms .. 10 s */
float bm_lfo_hz(int v);          /* 0..127 -> 0.05 .. 25 Hz */
float bm_reso_q(int v);          /* 0..127 -> Q 0.5 .. 25 */

#ifdef __cplusplus
}
#endif

#endif
