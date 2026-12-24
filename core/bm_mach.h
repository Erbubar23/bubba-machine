/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — lo que comparten las máquinas de los canales de notas por dentro (V_MACH): cómo se
 * describe una perilla de una página, cómo se lee, se escribe y se muestra, y lo que se toca igual en
 * todas (OCT, REC tipo SLOOP, la nota que arranca la grabación, la página SEQ). Cada máquina tiene sus
 * menús (core/bm_bx7.c, core/bm_b303.c y core/bm_panel.c: B-MINI, BUNO-6, BITTAL). */
#ifndef BM_MACH_H
#define BM_MACH_H

#include "bm_app_int.h"

/* qué mueve una perilla: un byte de la voz de la BX-7 (K_FMV) o de su operador (K_OP), un campo del
 * canal, una macro, un byte de prm, el largo en compases, el ON/OFF de una casilla de FX, volver al
 * preset, o el LATCH del arpegiador. K_PRMI: un byte de prm al revés (max - v); K_R3: el RANGE del OSC 3
 * del B-MINI, con LO primero (en prm va al final, MN_R_LO). */
enum { K_NONE, K_FMV, K_OP, K_TRK, K_MAC, K_PRM, K_LEN, K_ON, K_RST, K_LATCH, K_MACH, K_QUANT,
       K_PRMI, K_R3, K_SLEN,             /* K_SLEN: el largo de las notas del paso del cursor */
       K_META, K_DJF, K_DRV, K_COUNT,    /* del proyecto · FILTER del canal · DRIVE (en 0, la distorsión apagada) · COUNT IN */
       K_SNOTE, K_SACC, K_SGLD,          /* la nota, el ACCENT y el GLIDE del paso del cursor */
       K_SCHD, K_SPROB, K_SREP, K_SMIC,  /* el paso del cursor: su acorde, CHANCE, REPEAT y NUDGE (1..23, 12 = en su lugar) */
       K_CHSET, K_CHINV,                 /* las teclas de acordes: el juego y la inversión */
       K_SLICE };                        /* el Slicer: un campo del pad elegido o de su ventana (core/bm_slicer.c) */
enum { F_INT, F_P1, F_LIST, F_ONOFF, F_BIP, F_PCT, F_RAWPCT, F_TRSP, F_DT, F_HZ, F_NOTE, F_BARS, F_STEPS, F_CH,
       F_OHZ, F_DMS, F_GLIDE,       /* el corte, la caída y el slide del BB-303 */
       F_PHZ, F_TIME, F_RATE, F_MIX,     /* las de panel: el corte, un tiempo, la velocidad del LFO, MOD MIX (OSC 3 / LFO) */
       F_SEMI, F_CENT, F_NN, F_DJF,
       F_CHORD, F_REP, F_CHN, F_NUD };                 /* BITTAL: TRANSP en semitonos, FINE en cents */
typedef struct { const char *name; uint8_t kind, idx, lo, max, fmt; const char *const *list; } bxp;

#define TRK(f) ((uint8_t)offsetof(bm_track, f))
#define NONE {"", K_NONE, 0, 0, 0, F_INT, NULL}

/* Las páginas iguales en todas las máquinas de notas (SEQ, LOOP, KEYS, ARP, GLO y la fila CHANNEL de FX):
 * sus perillas, o NULL si esa fila es de la máquina. */
const bxp *mach_setup_row(void);                    /* MACHINE, MIDI CH, MIDI OUT, RESET */
const bxp *mach_common(const bm_app *a, int row);
const bxp *mach_row(const bm_app *a, int row);   /* la fila row del menú abierto, sea común o de la máquina */
int  mach_group(const bm_app *a, int *first, int *cnt);   /* la página: su número, su primera fila y cuántas lleva */
int  mach_sub(const bm_app *a);                  /* la fila que mueven las perillas */
int  mach_send(const bm_app *a, int t, int rev);             /* DELAY o REVERB del canal: 0 si su efecto está apagado */
void mach_set_send(bm_app *a, int t, int rev, int v);        /* y subirlo lo prende */
void mach_dial(bm_app *a, int k, const bxp *p, int d);       /* girar la perilla k (-1 ALGORITHM), con su valor abajo */
extern const char *const bx7_fx_names[BXF_N];
int  mach_lfo_amt(const bm_app *a);              /* cuánto mueve el LFO de la máquina (0: apagado) */

/* grabar: el loop que crece, KEEP y la cuenta (core/bm_loop.c) */
void mach_grow(bm_app *a);                       /* REC empezó: si el canal está vacío, el loop crece */
void mach_rec_note(bm_app *a, int t, uint32_t rt, uint32_t bt);   /* una nota grabada: cada vuelta es un UNDO */
int  mach_grow_len(const bm_app *a, int *base);  /* creciendo: los pasos que lleva y dónde empezó (0: no crece) */
void mach_heard(bm_app *a, int k, int t, uint8_t note, int vel);   /* una nota tocada sin grabar, para KEEP */
void mach_heard_off(bm_app *a, int k);
int  mach_heard_n(const bm_app *a);
void mach_loop_key(bm_app *a, int w, int b);          /* LOOP, también en la rejilla (L_LOOP): herramientas, compases y largo */
void mach_loop_keys(const bm_app *a, bm_keyfn *K);
int  mach_loop_step(const bm_app *a);                 /* el paso que suena (-1 parado) */
bool mach_step_has(const bm_app *a, int s);
void mach_keep(bm_app *a);
void mach_loop_tick(bm_app *a);

int  mach_get(const bm_app *a, const bxp *p);
void mach_fmt(const bxp *p, int v, char *b, int cap);
int  mach_pct(const bxp *p, int v);
/* gira la perilla k: escribe el valor y devuelve el nuevo (-1 si no cambió; el título lo arma quien llama) */
int  mach_turn(bm_app *a, const bxp *p, int d);
void mach_legend(const bm_app *a, const bxp *P, bm_legend L[4]);
bool mach_oct(bm_app *a, int id, bm_gkind k);         /* OCT -/+ (los dos: todo a 0); true = lo usó */
void mach_rec(bm_app *a, bm_gkind k);                 /* REC tipo SLOOP; sostenido 2 s borra el canal */
/* toca la nota de la tecla k con esa fuerza; con REC armado la primera nota arranca y graba. Devuelve 1
 * si grabó la nota (para marcarle acento o slide). */
int  mach_play(bm_app *a, int k, int vel);
uint8_t mach_common_led(const bm_app *a, int i);      /* HOME, REC y OCT: 0xFF si no es uno de esos */
void mach_head(bm_app *a);                            /* al entrar: sin grabación armada ni casilla tomada */
bool mach_knobs_shown(const bm_app *a);               /* la pantalla ya muestra K1-K4: sin la franja de perillas */
bool mach_is_motion(const bm_app *a);                 /* LFO > MOTION: secuenciador de modulación por pasos */
bool mach_is_loop(const bm_app *a);                   /* SEQ otra vez: el largo y las herramientas del loop */
bool mach_steps(const bm_app *a);                     /* SEQ sin REC: las blancas son los pasos y las negras las notas */
bool mach_boxes(const bm_app *a);                     /* STEP BOXES: los pasos en 16 cuadros */
int  mach_step_note(const bm_app *a);                 /* la nota que ponen las blancas */
bool mach_chords(const bm_app *a);                    /* las teclas tocan acordes (SCL > CHORDS) */
int  mach_chord(const bm_app *a, int pad, uint8_t n[4]);   /* las notas del acorde pad (0-15) */
int  mach_step_chord(const bm_app *a, int s);         /* bm_chord_id de las notas del paso, o -1 vacío */
void mach_undo_save(bm_app *a);                       /* antes de cambiar el canal: lo que devuelve UNDO */
void mach_motion_legend(const bm_app *a, bm_legend L[4]);
void mach_motion_encoder(bm_app *a, int id, int d);
void mach_motion_key(bm_app *a, int k, int w, int b);
void mach_motion_keys(const bm_app *a, bm_keyfn K[BM_KEYS]);

/* el BB-303 (core/bm_b303.c) */
int  b303_page_of(int btn);
bool b303_button(bm_app *a, int id, bm_gkind k);
void b303_key(bm_app *a, int k, int w, int b);
void b303_encoder(bm_app *a, int id, int d);
void b303_bigknobs(const bm_app *a, const char **sel, const char **alg, const char **pre);
uint8_t b303_btn_led(const bm_app *a, int i);
const char *b303_title(const bm_app *a, char *buf, int cap);
void mach_scl_toggle(bm_app *a, int s, bool slide);   /* el ACCENT (o SLIDE / GLIDE) del paso s */

/* las de panel: B-MINI, BUNO-6, BITTAL (core/bm_panel.c) */
int  panel_page_of(int btn);
bool panel_button(bm_app *a, int id, bm_gkind k);
void panel_key(bm_app *a, int k, int w, int b);
void panel_encoder(bm_app *a, int id, int d);
void panel_bigknobs(const bm_app *a, const char **sel, const char **alg, const char **pre);
uint8_t panel_btn_led(const bm_app *a, int i);
const char *panel_title(const bm_app *a, char *buf, int cap);
int  panel_sub(const bm_app *a);                      /* la fila del menú que mueven las perillas */
int  panel_lfo_n(const bm_app *a);                    /* cuántas páginas de LFO tiene (la siguiente es MOTION) */
int  panel_group(const bm_app *a, int *first, int *cnt);   /* la página: su número, su primera fila y cuántas lleva */
const bxp *panel_row(const bm_app *a, int s);         /* las perillas de la fila s de EDIT, ENV o LFO */
const bxp *b303_row(const bm_app *a, int i);          /* las de la 303 y las de la BX-7 */
const bxp *bx7_row(const bm_app *a, int i);
int  bx7_group(const bm_app *a, int *first, int *cnt);
uint8_t *bx7_sub(bm_app *a);                          /* la fila elegida (EDIT tiene una por operador) */
const char *panel_tab(const bm_app *a, int i);        /* el nombre de la página i de EDIT (NULL: no hay más) */

extern const bxp PX_FX_STD[4];                        /* FX: DRIVE TONE LEVEL CHORUS */
extern const char *const bmini_r3_names[6];

/* el Slicer (core/bm_slicer.c): EDIT (TRIM, SOUND), ENV, FX y GLO; SEQ, LFO y SCL son su rejilla (V_CH) */
int  slicer_page_of(int btn);
bool slicer_button(bm_app *a, int id, bm_gkind k);
void slicer_key(bm_app *a, int k, int w, int b);
void slicer_encoder(bm_app *a, int id, int d);
void slicer_legend(const bm_app *a, bm_legend L[4]);
void slicer_bigknobs(const bm_app *a, const char **sel, const char **alg, const char **pre);
uint8_t slicer_btn_led(const bm_app *a, int i);
const char *slicer_title(const bm_app *a, char *buf, int cap);
void slicer_keys(const bm_app *a, bm_keyfn K[BM_KEYS]);
void slicer_status(const bm_app *a, char *b, int cap, uint16_t *col);   /* la cabecera: SAMPLE o el pad y su toma */
bool slicer_knobs_shown(const bm_app *a);
int  slicer_sub(const bm_app *a);
const bxp *slicer_knobs(const bm_app *a);
int  slicer_get(const bm_app *a, const bxp *p);
void slicer_fmt(const bm_app *a, const bxp *p, int v, char *b, int cap);
int  slicer_pct(const bm_app *a, const bxp *p, int v);
int  slicer_turn(bm_app *a, const bxp *p, int d);
bool slicer_live(const bm_app *a, const bxp *p);      /* ¿la perilla hace algo ahora? */
bool slicer_take(const bm_app *a, int pad, bm_smp_src *m);   /* la toma del pad (si tiene) */
void slicer_view(const bm_app *a, uint32_t *v0, uint32_t *v1);   /* PAD: la ventana de la onda, en muestras */
enum { SLE_PAD, SLE_SAMPLE };                           /* las páginas de EDIT en el Slicer */
int  slicer_src(const bm_app *a);                     /* la toma de la cinta (-1 ninguna) */
void slicer_tape(bm_app *a, int src);                 /* esa toma, a la cinta */
bool slicer_new_take(bm_app *a, int src);             /* la recién guardada: a la cinta, y con CUT a los pads (true) */
void slicer_tick(bm_app *a);
void slicer_key_up(bm_app *a, int k);                 /* soltar el pad que graba (HOLD PAD) */
const bxp *slicer_pad_row(int r);                     /* PAD: las perillas de la fila r (0 o 1) */
void slicer_grid_knob(bm_app *a, int k, int d);      /* la rejilla: LEVEL, LENGTH, PITCH y RELEASE */
void slicer_grid_legend(const bm_app *a, bm_legend L[4]);
extern const char *const slicer_mode_names[PAD_MODES];

#endif
