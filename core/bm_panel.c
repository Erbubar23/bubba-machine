/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — las máquinas de panel por dentro: B-MINI (Minimoog, con los menús del POLY D de
 * Behringer), BUNO-6 (Juno-6) y BITTAL (Vital), 2026-10-22. Cada sección del panel en su botón:
 *   EDIT       el panel, una sección por página (con pestañas arriba)
 *   ENV        sus envolventes (una página cada una)
 *   LFO        su modulación (BITTAL: y los destinos de sus 4 macros)
 *   FX         DRIVE, TONE, LEVEL y CHORUS, y la fila del canal
 *   SEQ, SCL, ARP y GLO, como en todas (bm_mach.c)
 *   ALGORITHM  el corte del filtro, en cualquier página · PRESETS los sonidos
 * Una página muestra de una a tres filas de cuatro perillas: SELECT elige la fila que mueven, y el botón
 * del menú otra vez pasa a la página siguiente, en círculo. Se sale con otro menú o HOME; el de una
 * sola fila, otra vez, vuelve al panel. */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "bm_mach.h"
#include "bm_util.h"
#include "bm_params.h"
#include "bm_lang.h"

#define VOLUME {"VOLUME", K_TRK, TRK(level), 0, 127, F_PCT, NULL}
#define TRANSP {"TRANSP", K_TRK, TRK(transpose), 0, 48, F_TRSP, NULL}
#define BRIGHT {"BRIGHT", K_MAC, 0, 0, 127, F_PCT, NULL}
#define ADSR(A, D, S, R) {{"ATTACK", K_PRM, A, 0, 127, F_TIME, NULL}, {"DECAY", K_PRM, D, 0, 127, F_TIME, NULL}, \
                          {"SUSTAIN", K_PRM, S, 0, 127, F_PCT, NULL}, {"RELEASE", K_PRM, R, 0, 127, F_TIME, NULL}}

/* ------------------------------------------------------------ B-MINI: el Minimoog, como el POLY D */
static const char *const MN_RANGES[5] = {"32'", "16'", "8'", "4'", "2'"};
const char *const bmini_r3_names[6] = {"LO", "32'", "16'", "8'", "4'", "2'"};
static const char *const MN_WAVES_N[MN_WAVES] = {"TRI", "SHARK", "SAW", "SQUARE", "WIDE", "NARROW"};
static const char *const MN_MODES[2] = {"MONO", "LEGATO"};
static const char *const MN_LWAVES[2] = {"TRI", "SQUARE"};
static const char *const MN_DESTS[MN_LDESTS] = {"OSC", "FILTER", "BOTH"};
static const bxp MN_EDIT[8][4] = {
    {{"RANGE", K_PRM, MN_R1, 0, 4, F_LIST, MN_RANGES}, {"TUNE ALL", K_PRM, MN_TUNE, 0, 127, F_BIP, NULL},
     {"WAVE", K_PRM, MN_W1, 0, MN_WAVES - 1, F_LIST, MN_WAVES_N}, {"LEVEL", K_PRM, MN_L1, 0, 127, F_PCT, NULL}},
    {{"RANGE", K_PRM, MN_R2, 0, 4, F_LIST, MN_RANGES}, {"FREQ", K_PRM, MN_T2, 0, 127, F_BIP, NULL},
     {"WAVE", K_PRM, MN_W2, 0, MN_WAVES - 1, F_LIST, MN_WAVES_N}, {"LEVEL", K_PRM, MN_L2, 0, 127, F_PCT, NULL}},
    {{"RANGE", K_R3, MN_R3, 0, 5, F_LIST, bmini_r3_names}, {"FREQ", K_PRM, MN_T3, 0, 127, F_BIP, NULL},
     {"WAVE", K_PRM, MN_W3, 0, MN_WAVES - 1, F_LIST, MN_WAVES_N}, {"LEVEL", K_PRM, MN_L3, 0, 127, F_PCT, NULL}},
    {{"OSC 1", K_PRM, MN_L1, 0, 127, F_PCT, NULL}, {"OSC 2", K_PRM, MN_L2, 0, 127, F_PCT, NULL},
     {"OSC 3", K_PRM, MN_L3, 0, 127, F_PCT, NULL}, {"NOISE", K_PRM, MN_NOISE, 0, 127, F_PCT, NULL}},
    {{"GLIDE", K_PRM, MN_GLIDE, 0, 127, F_TIME, NULL}, {"MODE", K_PRM, MN_MODE, 0, 1, F_LIST, MN_MODES},
     {"DRIVE", K_PRM, MN_DRIVE, 0, 127, F_PCT, NULL}, VOLUME},
    {{"CUTOFF", K_MAC, 0, 0, 127, F_PHZ, NULL}, {"EMPHASIS", K_MAC, 1, 0, 127, F_PCT, NULL},
     {"CONTOUR", K_MAC, 2, 0, 127, F_PCT, NULL}, {"KBD CTRL", K_PRM, MN_KEYT, 0, 127, F_PCT, NULL}},
    ADSR(MN_FA, MN_FD, MN_FS, MN_FR), ADSR(MN_AA, MN_AD, MN_AS, MN_AR)};
static const char *const MN_EDIT_N[8] = {"OSC 1", "OSC 2", "OSC 3", "LEVELS", "OUTPUT", "FILTER", "CONTOUR", "LOUDNESS"};
static const uint8_t MN_EDIT_G[] = {3, 2, 2, 1, 0};
static const char *const MN_EDIT_T[] = {"OSC", "MIXER", "FILTER", "LOUD"};
static const bxp MN_ENV[2][4] = {ADSR(MN_FA, MN_FD, MN_FS, MN_FR), ADSR(MN_AA, MN_AD, MN_AS, MN_AR)};
static const char *const MN_ENV_N[2] = {"FILTER", "LOUDNESS"};
static const bxp MN_LFO[2][4] = {
    {{"AMOUNT", K_PRM, MN_LAMT, 0, 127, F_PCT, NULL}, {"RATE", K_PRM, MN_LRATE, 0, 127, F_RATE, NULL},
     {"WAVE", K_PRM, MN_LWAVE, 0, 1, F_LIST, MN_LWAVES}, {"DEST", K_PRM, MN_LDEST, 0, MN_LDESTS - 1, F_LIST, MN_DESTS}},
    {{"MOD MIX", K_PRMI, MN_MIX, 0, 127, F_MIX, NULL}, {"3 RANGE", K_R3, MN_R3, 0, 5, F_LIST, bmini_r3_names},
     {"3 FREQ", K_PRM, MN_T3, 0, 127, F_BIP, NULL}, {"3 WAVE", K_PRM, MN_W3, 0, MN_WAVES - 1, F_LIST, MN_WAVES_N}}};
static const char *const MN_LFO_N[2] = {"LFO", "OSC 3"};

/* ------------------------------------------------------------ BUNO-6: el Juno-6 */
static const char *const BN_RANGES[3] = {"16'", "8'", "4'"};
static const char *const BN_PWM_N[BN_PWMS] = {"LFO", "MANUAL", "ENV"};
static const char *const BN_HPFS[4] = {"0", "1", "2", "3"};
static const char *const BN_POLS[2] = {"+", "-"};
static const char *const BN_VCAS[2] = {"ENV", "GATE"};
#define BN_CHOR {"CHORUS", K_PRM, BN_CHORUS, 0, BN_CHORUSES - 1, F_LIST, bm_bn_chorus_names}   /* el del Juno, con I+II */
static const bxp BN_EDIT[5][4] = {
    {{"RANGE", K_PRM, BN_RANGE, 0, 2, F_LIST, BN_RANGES}, {"PULSE", K_PRM, BN_PULSE, 0, 1, F_ONOFF, NULL},
     {"SAW", K_PRM, BN_SAW, 0, 1, F_ONOFF, NULL}, {"SUB", K_PRM, BN_SUB, 0, 127, F_PCT, NULL}},
    {{"LFO", K_PRM, BN_LFODCO, 0, 127, F_PCT, NULL}, {"PWM", K_PRM, BN_PWM, 0, 127, F_PCT, NULL},
     {"PWM MODE", K_PRM, BN_PWMSRC, 0, BN_PWMS - 1, F_LIST, BN_PWM_N}, {"NOISE", K_PRM, BN_NOISE, 0, 127, F_PCT, NULL}},
    {{"FREQ", K_MAC, 0, 0, 127, F_PHZ, NULL}, {"RES", K_MAC, 1, 0, 127, F_PCT, NULL},
     {"ENV", K_MAC, 2, 0, 127, F_PCT, NULL}, {"LFO", K_MAC, 3, 0, 127, F_PCT, NULL}},
    {{"HPF", K_PRM, BN_HPF, 0, 3, F_LIST, BN_HPFS}, {"ENV +/-", K_PRM, BN_ENVPOL, 0, 1, F_LIST, BN_POLS},
     {"KYBD", K_PRM, BN_KEYT, 0, 127, F_PCT, NULL}, {"VELO", K_PRM, BN_VELF, 0, 127, F_PCT, NULL}},
    {{"ENV/GATE", K_PRM, BN_VCA, 0, 1, F_LIST, BN_VCAS}, {"VELO", K_PRM, BN_VELA, 0, 127, F_PCT, NULL}, BN_CHOR, VOLUME}};
static const char *const BN_EDIT_N[5] = {"DCO", "DCO MOD", "VCF", "VCF MOD", "VCA"};
static const uint8_t BN_EDIT_G[] = {2, 2, 1, 0};
static const char *const BN_EDIT_T[] = {"DCO", "VCF", "VCA"};
static const bxp BN_ENV[1][4] = {ADSR(BN_A, BN_D, BN_S, BN_R)};
static const char *const BN_ENV_N[1] = {""};
static const bxp BN_LFO[1][4] = {
    {{"TO VCF", K_MAC, 3, 0, 127, F_PCT, NULL}, {"RATE", K_PRM, BN_LRATE, 0, 127, F_RATE, NULL},
     {"TO DCO", K_PRM, BN_LFODCO, 0, 127, F_PCT, NULL}, {"DELAY", K_PRM, BN_LDELAY, 0, 127, F_TIME, NULL}}};
static const char *const BN_LFO_N[1] = {""};

/* ------------------------------------------------------------ BITTAL: Vital */
static const char *const BT_UNIS[4] = {"1", "2", "3", "4"};
static const char *const BT_FILTERS_N[BT_FILTERS] = {"LP 24", "LP 12", "BP", "HP", "LADDER", "OFF"};
static const char *const BT_MODES[WM_MODES] = {"POLY", "MONO", "LEGATO"};
static const char *const BT_LSHAPES_N[BT_LSHAPES] = {"SINE", "TRI", "SAW", "SQUARE", "RANDOM"};
static const char *const BT_LDESTS_N[BT_LDESTS] = {"PITCH", "CUTOFF", "POSITION", "LEVEL"};
#define BT_OSC(L, S, P, U) {{"LEVEL", K_PRM, L, 0, 127, F_PCT, NULL}, {"TRANSP", K_PRM, S, 0, 127, F_SEMI, NULL}, \
                            {"FRAME", K_PRM, P, 0, 127, F_PCT, NULL}, {"UNISON", K_PRM, U, 0, 3, F_LIST, BT_UNIS}}
#define BT_EPOSP {"ENV2 POS", K_PRM, BT_EPOS, 0, 127, F_PCT, NULL}   /* cuánto corre ENV 2 la tabla, de los dos */
#define BT_OSCP(D, F, T) {{"DETUNE", K_PRM, D, 0, 127, F_PCT, NULL}, {"FINE", K_PRM, F, 0, 127, F_CENT, NULL}, \
                          {"TABLE", K_PRM, T, 0, 63, F_INT, NULL}, BT_EPOSP}
static const bxp BT_EDIT[7][4] = {
    BT_OSC(BT_L1, BT_S1, BT_P1, BT_U1), BT_OSCP(BT_D1, BT_F1, BT_TAB1),
    BT_OSC(BT_L2, BT_S2, BT_P2, BT_U2), BT_OSCP(BT_D2, BT_F2, BT_TAB2),
    {{"CUTOFF", K_PRM, BT_CUT, 0, 127, F_PHZ, NULL}, {"RESO", K_PRM, BT_RES, 0, 127, F_PCT, NULL},
     {"DRIVE", K_PRM, BT_DRIVE, 0, 127, F_PCT, NULL}, {"MODEL", K_PRM, BT_FT, 0, BT_FILTERS - 1, F_LIST, BT_FILTERS_N}},
    {{"ENV2 AMT", K_PRM, BT_FENV, 0, 127, F_BIP, NULL}, {"KEYTRK", K_PRM, BT_KEYT, 0, 127, F_PCT, NULL},
     {"VELO", K_PRM, BT_VELF, 0, 127, F_PCT, NULL}, BT_EPOSP},
    {{"MODE", K_PRM, BT_MODE, 0, WM_MODES - 1, F_LIST, BT_MODES}, {"GLIDE", K_PRM, BT_GLIDE, 0, 127, F_TIME, NULL},
     {"VELO", K_PRM, BT_VELA, 0, 127, F_PCT, NULL}, VOLUME}};
static const char *const BT_EDIT_N[7] = {"OSC 1", "OSC 1 +", "OSC 2", "OSC 2 +", "FILTER", "FILTER +", "VOICE"};
static const uint8_t BT_EDIT_G[] = {2, 2, 2, 1, 0};
static const char *const BT_EDIT_T[] = {"OSC 1", "OSC 2", "FILTER", "VOICE"};
static const bxp BT_ENV[2][4] = {ADSR(BT_AA, BT_AD, BT_AS, BT_AR), ADSR(BT_MA, BT_MD, BT_MS, BT_MR)};
static const char *const BT_ENV_N[2] = {"ENV 1", "ENV 2"};
#define BT_MAC(n1, d1, a1, n2, d2, a2) {{n1 " TO", K_PRM, d1, 0, BTM_TARGETS - 1, F_LIST, bm_btm_names}, \
                                        {n1 " AMT", K_PRM, a1, 0, 127, F_BIP, NULL}, \
                                        {n2 " TO", K_PRM, d2, 0, BTM_TARGETS - 1, F_LIST, bm_btm_names}, \
                                        {n2 " AMT", K_PRM, a2, 0, 127, F_BIP, NULL}}
static const bxp BT_LFO[4][4] = {
    {{"AMOUNT", K_PRM, BT_LAMT, 0, 127, F_PCT, NULL}, {"RATE", K_PRM, BT_LRATE, 0, 127, F_RATE, NULL},
     {"SHAPE", K_PRM, BT_LSHAPE, 0, BT_LSHAPES - 1, F_LIST, BT_LSHAPES_N}, {"DEST", K_PRM, BT_LDEST, 0, BT_LDESTS - 1, F_LIST, BT_LDESTS_N}},
    {{"MACRO 1", K_MAC, 0, 0, 127, F_PCT, NULL}, {"MACRO 2", K_MAC, 1, 0, 127, F_PCT, NULL},
     {"MACRO 3", K_MAC, 2, 0, 127, F_PCT, NULL}, {"MACRO 4", K_MAC, 3, 0, 127, F_PCT, NULL}},
    BT_MAC("M1", BT_M1D, BT_M1A, "M2", BT_M2D, BT_M2A),
    BT_MAC("M3", BT_M3D, BT_M3A, "M4", BT_M4D, BT_M4A)};
static const char *const BT_LFO_N[4] = {"LFO", "MACROS", "MACRO 1-2", "MACRO 3-4"};
static const uint8_t BT_LFO_G[] = {1, 3, 0};

/* ------------------------------------------------------------ CUERDA y MODAL (Plaits) */
static const char *const ST_EXC_N[STE_N] = {"PLUCK", "PICK", "MALLET", "BOW"};
static const char *const ST_LD_N[STL_N] = {"PITCH", "BRIGHT", "BOW"};
static const bxp ST_EDIT[3][4] = {
    {{"BRIGHT", K_MAC, 0, 0, 127, F_PCT, NULL}, {"DAMP", K_MAC, 1, 0, 127, F_PCT, NULL},
     {"STRUCT", K_MAC, 2, 0, 127, F_PCT, NULL}, {"BOW", K_MAC, 3, 0, 127, F_PCT, NULL}},
    {{"EXCITER", K_PRM, ST_EXC, 0, STE_N - 1, F_LIST, ST_EXC_N}, {"POS", K_PRM, ST_POS, 0, 127, F_PCT, NULL},
     {"BODY", K_PRM, ST_BODY, 0, 127, F_PCT, NULL}, {"GLIDE", K_PRM, ST_GLIDE, 0, 127, F_TIME, NULL}},
    {{"MODE", K_PRM, ST_MODE, 0, WM_MODES - 1, F_LIST, BT_MODES}, {"GLIDE", K_PRM, ST_GLIDE, 0, 127, F_TIME, NULL}, TRANSP, VOLUME}};
static const char *const ST_EDIT_N[3] = {"STRING", "EXCITER", "VOICE"};
static const uint8_t ST_EDIT_G[] = {2, 1, 0};
static const char *const ST_EDIT_T[] = {"STRING", "VOICE"};
static const bxp ST_ENV[1][4] = {
    {{"ATTACK", K_PRM, ST_AA, 0, 127, F_TIME, NULL}, {"DECAY", K_PRM, ST_AD, 0, 127, F_TIME, NULL},
     {"SUSTAIN", K_PRM, ST_AS, 0, 127, F_PCT, NULL}, {"RELEASE", K_PRM, ST_AR, 0, 127, F_TIME, NULL}}};
static const char *const ST_ENV_N[1] = {""};
static const bxp ST_LFO[1][4] = {
    {{"AMOUNT", K_PRM, ST_LAMT, 0, 127, F_PCT, NULL}, {"RATE", K_PRM, ST_LRATE, 0, 127, F_RATE, NULL},
     {"DEST", K_PRM, ST_LDEST, 0, STL_N - 1, F_LIST, ST_LD_N}, BRIGHT}};
static const char *const ST_LFO_N[1] = {""};

static const char *const MD_EXC_N[MDE_N] = {"MALLET", "STRIKE", "DUST", "NOISE"};
static const char *const MD_LD_N[MDL_N] = {"PITCH", "BRIGHT", "STRUCT"};
static const bxp MD_EDIT[3][4] = {
    {{"BRIGHT", K_MAC, 0, 0, 127, F_PCT, NULL}, {"DAMP", K_MAC, 1, 0, 127, F_PCT, NULL},
     {"STRUCT", K_MAC, 2, 0, 127, F_PCT, NULL}, {"POS", K_MAC, 3, 0, 127, F_PCT, NULL}},
    {{"EXCITER", K_PRM, MD_EXC, 0, MDE_N - 1, F_LIST, MD_EXC_N}, {"DENS", K_PRM, MD_DENS, 0, 127, F_PCT, NULL},
     {"STIFF", K_PRM, MD_STIFF, 0, 127, F_PCT, NULL}, {"MODES", K_PRM, MD_MODES, 0, 127, F_PCT, NULL}},
    {{"MODE", K_PRM, MD_MODE, 0, WM_MODES - 1, F_LIST, BT_MODES}, {"GLIDE", K_PRM, MD_GLIDE, 0, 127, F_TIME, NULL},
     TRANSP, VOLUME}};
static const char *const MD_EDIT_N[3] = {"MODAL", "RESON", "VOICE"};
static const char *const MD_EDIT_T[] = {"MODAL", "VOICE"};
static const bxp MD_ENV[1][4] = {
    {{"ATTACK", K_PRM, MD_AA, 0, 127, F_TIME, NULL}, {"DECAY", K_PRM, MD_AD, 0, 127, F_TIME, NULL},
     {"SUSTAIN", K_PRM, MD_AS, 0, 127, F_PCT, NULL}, {"RELEASE", K_PRM, MD_AR, 0, 127, F_TIME, NULL}}};
static const char *const MD_ENV_N[1] = {""};
static const bxp MD_LFO[1][4] = {
    {{"AMOUNT", K_PRM, MD_LAMT, 0, 127, F_PCT, NULL}, {"RATE", K_PRM, MD_LRATE, 0, 127, F_RATE, NULL},
     {"DEST", K_PRM, MD_LDEST, 0, MDL_N - 1, F_LIST, MD_LD_N}, BRIGHT}};
static const char *const MD_LFO_N[1] = {""};

static const char *const PN_PED_N[2] = {"UP", "HOLD"};
static const char *const PN_LD_N[PNL_N] = {"VOLUME", "PITCH", "BRIGHT"};
#define PN_DEC {"DECAY", K_MAC, 1, 0, 127, F_PCT, NULL}
#define PN_DMP {"DAMPER", K_PRM, PN_DAMPER, 0, 127, F_PCT, NULL}
static const bxp PN_EDIT[3][4] = {
    {BRIGHT, PN_DEC, {"HAMMER", K_MAC, 2, 0, 127, F_PCT, NULL}, {"DETUNE", K_MAC, 3, 0, 127, F_PCT, NULL}},
    {{"BODY", K_PRM, PN_BODY, 0, 127, F_PCT, NULL}, {"TOUCH", K_PRM, PN_TOUCH, 0, 127, F_PCT, NULL}, PN_DMP,
     {"PEDAL", K_PRM, PN_PEDAL, 0, 1, F_LIST, PN_PED_N}},
    {{"MODE", K_PRM, PN_MODE, 0, WM_MODES - 1, F_LIST, BT_MODES}, {"GLIDE", K_PRM, PN_GLIDE, 0, 127, F_TIME, NULL}, TRANSP, VOLUME}};
static const char *const PN_EDIT_N[3] = {"STRINGS", "ACTION", "VOICE"};
static const char *const PN_EDIT_T[] = {"PIANO", "VOICE"};
static const bxp PN_ENV[1][4] = {
    {{"ATTACK", K_PRM, PN_ATK, 0, 127, F_TIME, NULL}, PN_DEC, {"SUSTAIN", K_PRM, PN_SUS, 0, 127, F_PCT, NULL}, PN_DMP}};
static const bxp PN_LFO[1][4] = {
    {{"AMOUNT", K_PRM, PN_LAMT, 0, 127, F_PCT, NULL}, {"RATE", K_PRM, PN_LRATE, 0, 127, F_RATE, NULL},
     {"DEST", K_PRM, PN_LDEST, 0, PNL_N - 1, F_LIST, PN_LD_N}, BRIGHT}};

/* ------------------------------------------------------------ los efectos, iguales en todas */
#define PX_FX(...) {{"DRIVE", K_DRV, PX_DS_G, 0, 127, F_PCT, NULL}, {"TONE", K_PRM, PX_DS_T, 0, 127, F_PCT, NULL}, \
                    {"LEVEL", K_PRM, PX_DS_L, 0, 127, F_PCT, NULL}, {__VA_ARGS__}}
const bxp PX_FX_STD[4] = PX_FX("CHORUS", K_PRM, PX_CHORUS, 0, 2, F_LIST, bm_px_chorus_names);
static const bxp PX_FX_BN[4] = PX_FX("CHORUS", K_PRM, BN_CHORUS, 0, BN_CHORUSES - 1, F_LIST, bm_bn_chorus_names);

/* Cada menú es una lista de filas de cuatro perillas; g dice cuántas filas lleva cada página (la suma,
 * todas; NULL: una página con todas). El botón pasa de página y SELECT de fila; sub[] es la fila. */
typedef struct {
    const char *name;                              /* para el recuadro: "B-MINI CUTOFF" */
    int edit_n; const bxp (*edit)[4]; const char *const *edit_names; const uint8_t *edit_g; const char *const *edit_tabs;
    int env_n; const bxp (*env)[4]; const char *const *env_names;
    int lfo_n; const bxp (*lfo)[4]; const char *const *lfo_names; const uint8_t *lfo_g;
    const bxp *fx;
    bxp algo;                                      /* ALGORITHM: el corte */
} pmach;

static const pmach PM[6] = {
    {"B-MINI", 8, MN_EDIT, MN_EDIT_N, MN_EDIT_G, MN_EDIT_T, 2, MN_ENV, MN_ENV_N, 2, MN_LFO, MN_LFO_N, NULL, PX_FX_STD,
     {"CUTOFF", K_MAC, 0, 0, 127, F_PHZ, NULL}},
    {"BUNO-6", 5, BN_EDIT, BN_EDIT_N, BN_EDIT_G, BN_EDIT_T, 1, BN_ENV, BN_ENV_N, 1, BN_LFO, BN_LFO_N, NULL, PX_FX_BN,
     {"FREQ", K_MAC, 0, 0, 127, F_PHZ, NULL}},
    {"BITTAL", 7, BT_EDIT, BT_EDIT_N, BT_EDIT_G, BT_EDIT_T, 2, BT_ENV, BT_ENV_N, 4, BT_LFO, BT_LFO_N, BT_LFO_G, PX_FX_STD,
     {"CUTOFF", K_PRM, BT_CUT, 0, 127, F_PHZ, NULL}},
    {"CUERDA", 3, ST_EDIT, ST_EDIT_N, ST_EDIT_G, ST_EDIT_T, 1, ST_ENV, ST_ENV_N, 1, ST_LFO, ST_LFO_N, NULL, PX_FX_STD,
     {"BRIGHT", K_MAC, 0, 0, 127, F_PCT, NULL}},
    {"MODAL", 3, MD_EDIT, MD_EDIT_N, ST_EDIT_G, MD_EDIT_T, 1, MD_ENV, MD_ENV_N, 1, MD_LFO, MD_LFO_N, NULL, PX_FX_STD,
     {"BRIGHT", K_MAC, 0, 0, 127, F_PCT, NULL}},
    {"PIANO", 3, PN_EDIT, PN_EDIT_N, ST_EDIT_G, PN_EDIT_T, 1, PN_ENV, MD_ENV_N, 1, PN_LFO, MD_LFO_N, NULL, PX_FX_STD,
     {"BRIGHT", K_MAC, 0, 0, 127, F_PCT, NULL}}};

static const pmach *pm_of(const bm_app *a)
{
    int e = a->pat.trk[a->track].engine;
    return &PM[e == ENG_BUNO ? 1 : e == ENG_BITTAL ? 2 : e == ENG_STRING ? 3 : e == ENG_MODAL ? 4 : e == ENG_PIANO ? 5 : 0];
}

int panel_page_of(int btn)
{
    switch (btn) {
    case BTN_EDIT: return BXP_MAIN;
    case BTN_SEQ: return BXP_SEQ;
    case BTN_FX: return BXP_FX;
    case BTN_ENV: return BXP_ENV;
    case BTN_LFO: return BXP_LFO;
    case BTN_SCL: return BXP_SCL;
    case BTN_ARP: return BXP_ARP;
    case BTN_GLO: return BXP_GLO;
    default: return -1;
    }
}

/* las filas de un menú (en LFO, una más: MOTION) */
static int rows(const pmach *m, int p)
{
    switch (p) {
    case BXP_MAIN: return m->edit_n;
    case BXP_ENV: return m->env_n;
    case BXP_LFO: return m->lfo_n + 1;
    case BXP_FX: return 2;
    default: return 1;
    }
}

/* la página de la fila s: su primera fila y cuántas lleva */
static int page_at(const pmach *m, int p, int s, int *first, int *cnt)
{
    const uint8_t *g = p == BXP_MAIN ? m->edit_g : p == BXP_LFO ? m->lfo_g : NULL;
    int all = p == BXP_LFO ? m->lfo_n : rows(m, p), f = 0, i = 0;
    if (p == BXP_LFO && s >= all) { *first = all; *cnt = 1; return 99; }   /* MOTION, sola */
    while (g && g[i] && s >= f + g[i]) f += g[i++];
    *first = f; *cnt = g && g[i] ? g[i] : all;
    return i;
}

int panel_lfo_n(const bm_app *a) { return pm_of(a)->lfo_n; }

int panel_sub(const bm_app *a) { return a->bx.sub[a->bx.page % BXP_N] % rows(pm_of(a), a->bx.page); }

int panel_group(const bm_app *a, int *first, int *cnt) { return page_at(pm_of(a), a->bx.page, panel_sub(a), first, cnt); }

const bxp *panel_row(const bm_app *a, int s)
{
    const pmach *m = pm_of(a);
    return a->bx.page == BXP_FX ? m->fx : a->bx.page == BXP_ENV ? m->env[s % m->env_n] : a->bx.page == BXP_LFO ? m->lfo[s % m->lfo_n] : m->edit[s % m->edit_n];
}

bool panel_button(bm_app *a, int id, bm_gkind k)
{
    int p = panel_page_of(id);
    if (p < 0) return true;                                   /* lo demás no hace nada */
    if (k != G_TAP && k != G_HOLD) return true;
    bm_bx7ui *u = &a->bx;
    const pmach *m = pm_of(a);
    int n = rows(m, p), first, cnt;
    if (u->page != p) {                                       /* otro menú: entra en su página 1 */
        u->page = (uint8_t)p;
        u->sub[p] = 0;
    } else if (n > 1) {                                       /* la página siguiente (con una sola, su otra fila), en círculo */
        page_at(m, p, panel_sub(a), &first, &cnt);
        u->sub[p] = (uint8_t)((cnt == n ? panel_sub(a) + 1 : first + cnt) % n);
    } else u->page = BXP_MAIN;                                /* de una sola fila: otra vez, el panel */
    a->ov.on = 0;
    return true;
}

void panel_key(bm_app *a, int k, int w, int b)
{
    (void)w; (void)b;
    mach_play(a, k, 105);
}

void panel_encoder(bm_app *a, int id, int d)
{
    if (id == ENC_ALGO) mach_dial(a, -1, &pm_of(a)->algo, d);     /* el corte, en cualquier página */
    else if (id == ENC_PRESETS) app_enc_source(a, a->track, d);
}

void panel_bigknobs(const bm_app *a, const char **sel, const char **alg, const char **pre)
{
    *sel = "-"; *alg = pm_of(a)->algo.name; *pre = "PRESET";
}

uint8_t panel_btn_led(const bm_app *a, int i)
{
    int p = panel_page_of(i);
    if (p < 0) return LED_OFF;
    return p == a->bx.page ? LED_ON : LED_DIM;
}

const char *panel_title(const bm_app *a, char *buf, int cap)
{
    const pmach *m = pm_of(a);
    int s = panel_sub(a);
    switch (a->bx.page) {
    case BXP_ENV: snprintf(buf, (size_t)cap, m->env_n > 1 ? "ENV %s" : "ENV", T(m->env_names[s])); break;
    case BXP_LFO:
        if (s >= m->lfo_n) snprintf(buf, (size_t)cap, "LFO %s", T("MOTION"));
        else snprintf(buf, (size_t)cap, "%s", m->lfo_names[s][0] ? T(m->lfo_names[s]) : "LFO");
        break;
    default: snprintf(buf, (size_t)cap, "%s", T(m->edit_names[s % m->edit_n])); break;
    }
    return buf;
}

/* las pestañas de EDIT */
const char *panel_tab(const bm_app *a, int i)
{
    const pmach *m = pm_of(a);
    for (int j = 0; j <= i; j++) if (!m->edit_g[j]) return NULL;
    return m->edit_tabs[i];
}
