/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Erbubar23 */
/* Bubba Machine — constantes del sistema (SPEC_V3). Un solo lugar para los números. */
#ifndef BM_CONFIG_H
#define BM_CONFIG_H

#define BM_VERSION_STR "0.12.0-beta"
#define BM_FMT           3        /* generación de ajustes y tomas (0.3 no lee los de 0.2) */
#define BM_PAT_FMT       10       /* formato de patrones (10: prm de 56). Hasta la v1 solo se lee además el anterior (9) */
#define BM_FMV_BYTES     156      /* la voz de la BX-7 en el patrón (= BM_FM_PATCH, VCED de la DX7) */
#define BM_PRM           56       /* parámetros de sonido por canal, además de las 4 macros (los snapshots guardan los 48 primeros) */

/* ---- Audio (SPEC_V3 §1.4, §3.1) ---- */
#define BM_FS_OUT        44118u   /* ≈ 24 MHz / 544, fijo por hardware */
#define BM_OVERSAMPLE    1u       /* 0.4: los motores corren a la frecuencia de salida (antes Fs/2) */
#define BM_FS            44118u   /* frecuencia de los motores y del bus de mezcla (float) */
#define BM_ROM_RATE      22059u   /* frecuencia de los kits de la ROM (tools/gen_assets.py) */
#define BM_BLOCK         64u      /* frames por bloque = 1.45 ms */

/* ---- Secuenciador (§4) ---- */
#define BM_TRACKS        6
#define BM_STEPS         64
#define BM_PAGE_STEPS    16
#define BM_PAGES         4
#define BM_EVENTS        4        /* eventos por paso */
#define BM_GATES         8        /* notas sonando por canal del secuenciador (bm_ctx.gate) */
#define BM_PPQN          96
#define BM_TICKS_STEP    24       /* 96 PPQN / 4 semicorcheas */
#define BM_PATTERNS      9        /* HOME: W1-W9 (los objetos 9-15 de la flash se ignoran) */
#define BM_CH_W0         10       /* HOME: las blancas 11-16 son los mutes; la 10, espacio de seguridad sin función */
#define BM_SONG_MAX      64
#define BM_PAT_MAX_EVENTS 768
#define BM_LANES         16       /* instrumentos de las pistas TR (T1 batería, T2 sampler) */
#define BM_TR_TRACKS     2
#define BM_SYN_TRACKS    4        /* T3..T6 */
#define BM_LANE_LOCKS    64       /* P-Locks por pista TR (lista dispersa) */
#define BM_LOOP_EVENTS   96       /* eventos de la loopera por synth */
#define BM_SCENES        4
#define BM_BAR_TICKS     (BM_PPQN * 4)
#define BM_CLICK         1600     /* la cuenta de entrada: muestras que dura cada click (36 ms) */

/* ---- Voces (§3.4) ---- */
#define BM_VOICES        22
#define BM_V_DRUM0       0        /* 0..5 reservadas a T1 */
#define BM_V_DRUM_N      6
#define BM_V_POOL0       6        /* 6..21 pool compartido T2-T6, con un tope por máquina (bm_engines.c) */
#define BM_V_POOL_N      16
#define BM_STEAL_FADE    88       /* 2 ms a BM_FS */

/* ---- Memoria (docs/TRAZA_FM1.md) ----
 * Arena de 128 KiB compartida: normalmente delay (64 KiB) + captura del punch-in (64 KiB);
 * mientras se graba un sample, la arena es el buffer de grabación. */
#define BM_DELAY_LEN     17648u   /* int16 a BM_FS/2 = 0.80 s (el delay filtra a 11 kHz, como uno de cinta) */
#define BM_FXBUF_LEN     32768u   /* int16 a BM_FS ≈ 0.74 s (stutter/reverse/tape) */
#define BM_ARENA_LEN     (BM_DELAY_LEN * 2u + BM_FXBUF_LEN * 2u)
#define BM_SMP_RATE      16000u   /* sampler a 16 kHz, 8 bit */
#define BM_SMP_REC_MAX   49152u   /* ≈ 3.07 s grabando: la RAM de grabación (la zona la comparten tomas y sonidos) */
#define BM_SLICES        16       /* cortes de un loop del sampler (uno por blanca) */
#define BM_PENDING_LEN   16384u   /* patrones por escribir, empacados uno tras otro (de fábrica pesan 1.5-2.2 KB) */
#define BM_CMDQ_LEN      128

/* ---- UI (§6) ---- */
#define UI_HOLD_MS       300u
#define UI_LONG_MS       2000u   /* pulsación larga: pantallas especiales */
#define UI_OVERLAY_MS    1500u
#define UI_TOAST_MS      1500u
#define UI_FPS           30u
#define UI_AUTOSAVE_MS   10000u
#define UI_BOOT_MS       1200u
#define UI_ENTER_MS      400u    /* recuadro de ALGORITHM en HOME antes de entrar al canal */

/* ---- Pantalla (§1.2, §6.3) ---- */
#define BM_LCD_W         240
#define BM_LCD_H         240
/* 2026-10-22: cada perilla se dibuja una sola vez. Donde la pantalla ya muestra K1-K4 (un panel,
 * una lista) no va la franja de perillas y el visor llega hasta el teclado; si no, la franja va
 * entre el visor y el teclado. El teclado y la fila de las perillas grandes, siempre abajo. */
#define BM_STATUS_H      24       /* cabecera: máquina, PLAY/REC, patrón, BPM, CPU */
#define BM_CTX_Y         24       /* visor: lo propio de cada pantalla */
#define BM_CTX_H         112      /* con la franja de perillas (24..135) */
#define BM_CTX_H_TALL    170      /* sin ella (24..193) */
#define BM_LEGEND_Y      136      /* perillas K1-K4: dial, valor y nombre (cuando la pantalla no las muestra) */
#define BM_LEGEND_H      58
#define BM_KEYS_Y        194      /* teclado: negras 194-207, blancas = pasos 209-225 */
#define BM_KEYS_H        32
#define BM_FOOT_Y        226      /* SELECT, ALGORITHM y PRESETS: qué hacen aquí */
#define BM_FOOT_H        14
#define BM_STRIP_H       8        /* franja de render */
#define BM_TILE_W        60       /* 4 tiles por franja: solo se envía lo que cambió */

/* ---- Flash (§4.4) ---- */
#define BM_FLASH_SIZE    0x100000u
#define BM_SECTOR        0x1000u
#define BM_PAGE          0x100u
/* Mapa de la zona de datos (hal/fm1/fm1_hw.h): patrones, la batería del usuario, registro de arranques (0xBF000),
 * tomas, idioma (0xD9000), globales, cargador en espera (0xE0000) y ajustes del SDK (0xE5000-0xECFFF). */
#define BM_STORE_LO      0x097000u
#define BM_STORE_HI      0x0B3000u  /* log de patrones: 14 slots de 8 KiB (eran 20: 11 objetos vivos como mucho) */
#define BM_KIT_LO        0x0B3000u  /* la batería acústica del usuario (core/bm_kit.h, la sube la web): 48 KiB */
#define BM_KIT_HI        0x0BF000u
#define BM_TAKE_LO       0x0C0000u  /* zona compartida: tomas desde abajo y snapshots del usuario desde arriba, 100 KiB */
#define BM_TAKE_HI       0x0D9000u
#define BM_LANG_LO       0x0D9000u  /* paquete de idioma (bm_lang.h): 16 KiB */
#define BM_LANG_HI       0x0DD000u
#define BM_TAKE_HDR      128u       /* cabecera al inicio del primer sector de cada toma */
#define BM_TAKES         8          /* tomas como máximo */
#define BM_TAKES_MAX_LEN 96000u     /* 6 s de tomas en total (16 kHz, 8 bit); el resto de la zona es de los sonidos */
#define BM_GLOB_LO       0x0DD000u
#define BM_GLOB_HI       0x0E0000u
#define BM_SLOT_SIZE     0x2000u  /* 8 KiB = 2 sectores */

#endif
