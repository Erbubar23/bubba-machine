#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Erbubar23
"""La batería acústica de fábrica (los modelos ACOUSTIC de la BR-8).

Los golpes son de Virtuosity Drums (Versilian Studios y Karoryfer Samples, CC0 1.0):
https://github.com/sfzinstruments/virtuosity_drums — un kit de jazz grabado en Virtuosity Musical
Instruments (Boston) con seis micrófonos. Se mezcla el micrófono cercano con los aéreos, se recorta,
se baja a 24 o 32 kHz y se guarda en IMA ADPCM de 4 bits (bloques de 256 bytes, ver core/bm_kit.h).
Los platillos guardan un tramo del final que se repite (con el cruce ya hecho en los datos): la
envolvente DECAY los apaga.

  py -3 tools/gen_kit.py            core/gen/bm_kit_rom.c sin golpes (hoy: cada uno carga los suyos)
  py -3 tools/gen_kit.py --fabrica  baja lo que falte (build/kit_src) y escribe:
    assets/kit/*.wav                el material antes del ADPCM (16 bits), para escuchar
    core/gen/bm_kit_rom.c           la imagen del kit (el mismo formato que sube la web)
  py -3 tools/gen_kit.py --oir      además, lo que sale del ADPCM en build/kit_oir/*.wav

El mismo formato lo arma web/control_kit.js en el navegador con los WAV del usuario.
"""
import os, struct, subprocess, sys, urllib.request, wave, zlib
import numpy as np

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FUENTE = 'https://raw.githubusercontent.com/sfzinstruments/virtuosity_drums/master/Samples/'
CACHE = os.path.join(RAIZ, 'build', 'kit_src')
ESPACIO = 0xC000                 # BM_KIT_HI - BM_KIT_LO: lo mismo que entra en la zona del usuario

# nombre (6), archivos (ruta, ganancia), kHz, segundos, bucle desde (fracción del largo) o None.
# Hats y platillos: el error del ADPCM va a los agudos (adpcm(ruido=0.5)), donde ellos lo tapan.
GOLPES = [
    ('KICK',  [('kickmic/kick/kickmic_kick_snoff_vl4_rr1', 1.0), ('oh/kick/oh_kick_snoff_vl4_rr1', 0.5)], 24000, 0.42, None),
    ('SNARE', [('snaremic/snare/snaremic_snare_center_vl30', 1.0), ('oh/snare/oh_snare_center_vl30', 0.6)], 32000, 0.40, None),
    ('XSTICK', [('snaremic/snare/snaremic_snare_crossstick_vl13', 1.0), ('oh/snare/oh_snare_crossstick_vl13', 0.6)], 32000, 0.15, None),
    ('RIMSHT', [('snaremic/snare/snaremic_snare_rimshot_vl10', 1.0), ('oh/snare/oh_snare_rimshot_vl10', 0.6)], 32000, 0.25, None),
    ('CL HAT', [('oh/hh/oh_hh_closed_vl3_rr1', 1.0)], 32000, 0.12, None),
    ('OP HAT', [('oh/hh/oh_hh_open_vl3_rr1', 1.0)], 32000, 0.34, 0.55),
    ('HI TOM', [('oh/htom/oh_htom_center_vl13', 1.0)], 24000, 0.40, None),
    ('LO TOM', [('oh/ltom/oh_ltom_center_vl13', 1.0)], 24000, 0.50, None),
    ('RIDE',  [('oh/ride/oh_ride_ride_vl3_rr1', 1.0)], 32000, 0.30, 0.45),
    ('CRASH', [('oh/crash/oh_crash_crash_vl3_rr1', 1.0)], 32000, 0.40, 0.50),
]

# ------------------------------------------------------------ IMA ADPCM (core/bm_kit.h)
PASO = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73,
        80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
        544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499,
        2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
        12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
INDICE = [-1, -1, -1, -1, 2, 4, 6, 8]
BLOQUE, POR_BLOQUE = 256, 504    # 4 bytes de cabecera (predictor int16, índice, 0) + 504 nibbles


def adpcm_paso(pred, idx, code):
    s = PASO[idx]
    d = s >> 3
    if code & 1: d += s >> 2
    if code & 2: d += s >> 1
    if code & 4: d += s
    pred = pred - d if code & 8 else pred + d
    pred = max(-32768, min(32767, pred))
    idx = max(0, min(88, idx + INDICE[code & 7]))
    return pred, idx


_D = np.zeros((89, 16), np.int64)                # el paso de cada código en cada índice, y el índice que sigue
_NX = np.zeros((89, 16), np.int64)
for _i in range(89):
    for _c in range(16):
        _s = PASO[_i]
        _d = (_s >> 3) + (_s >> 2 if _c & 1 else 0) + (_s >> 1 if _c & 2 else 0) + (_s if _c & 4 else 0)
        _D[_i, _c], _NX[_i, _c] = -_d if _c & 8 else _d, max(0, min(88, _i + INDICE[_c & 7]))


def adpcm(x, ruido=0.0):
    """int16 -> bloques; el estado sigue de un bloque al otro y cada cabecera lo guarda. Elige cada
    código mirando también la muestra siguiente; ruido > 0 empuja el error a los agudos (platillos)."""
    out, pred, idx, e, n = bytearray(), 0, 0, 0.0, len(x)
    x = np.asarray(x, dtype=np.int64)
    for b in range(0, n, POR_BLOQUE):
        out += struct.pack('<hBB', pred, idx, 0)
        nib = []
        for k in range(b, min(b + POR_BLOQUE, n)):
            p1 = np.clip(pred + _D[idx], -32768, 32767)
            costo = (p1 - (x[k] + ruido * e)) ** 2
            if k + 1 < n:
                p2 = np.clip(p1[:, None] + _D[_NX[idx]], -32768, 32767)
                costo = costo + ((p2 - x[k + 1]) ** 2).min(axis=1)
            code = int(np.argmin(costo))
            pred, idx = int(p1[code]), int(_NX[idx, code])
            e = float(x[k] - pred)
            nib.append(code)
        nib += [0] * (POR_BLOQUE - len(nib))
        out += bytes(nib[i] | nib[i + 1] << 4 for i in range(0, POR_BLOQUE, 2))
    return bytes(out)


def adpcm_leer(data, n):
    y, pred, idx = [], 0, 0
    for i in range(n):
        b, k = divmod(i, POR_BLOQUE)
        if k == 0: pred, idx = struct.unpack_from('<hB', data, b * BLOQUE)
        byte = data[b * BLOQUE + 4 + k // 2]
        pred, idx = adpcm_paso(pred, idx, (byte >> 4) if k & 1 else (byte & 15))
        y.append(pred)
    return np.array(y, dtype=np.int16)


# ------------------------------------------------------------ imagen (core/bm_kit.h)
RUIDO_AGUDO = ('CL HAT', 'OP HAT', 'RIDE', 'CRASH')
MAGIA, CABECERA, ENTRADA, SLOTS, DATOS = b'BMK1', 16, 20, 10, 256


def imagen(golpes):
    """golpes: [(nombre, kHz, muestras int16, bloque del bucle o -1)] (None = el de fábrica)"""
    ent, datos = bytearray(), bytearray()
    for g in golpes:
        if g is None:
            ent += bytes(ENTRADA); continue
        nombre, hz, x, bucle = g
        off = DATOS + len(datos)
        datos += adpcm(x, 0.5 if nombre.strip() in RUIDO_AGUDO else 0.0)
        ent += struct.pack('<6sBBHHII', nombre.encode('ascii')[:6].ljust(6, b' '), 1 if bucle >= 0 else 0, 0,
                           hz, max(bucle, 0), off, len(x))
    ent += bytes(ENTRADA * (SLOTS - len(golpes)))
    cuerpo = bytes([SLOTS, 0, 0, 0]) + ent
    cuerpo += bytes(DATOS - 12 - len(cuerpo)) + datos     # cuerpo = lo que va desde el byte 12
    total = 12 + len(cuerpo)
    return MAGIA + struct.pack('<II', total, zlib.crc32(cuerpo)) + cuerpo


# ------------------------------------------------------------ audio
def bajar(ruta):
    f = os.path.join(CACHE, os.path.basename(ruta) + '.flac')
    if not os.path.exists(f):
        os.makedirs(CACHE, exist_ok=True)
        print('bajando', ruta)
        urllib.request.urlretrieve(FUENTE + ruta + '.flac', f + '.tmp')
        os.replace(f + '.tmp', f)
    return f


def leer(f, hz):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', f, '-ac', '1', '-af', 'aresample=%d:resampler=soxr' % hz,
                          '-f', 'f32le', '-'], capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype=np.float32).astype(np.float64)


def preparar(arch, hz, seg, bucle):
    x = None
    for ruta, g in arch:
        y = leer(bajar(ruta), hz) * g
        x = y if x is None else x[:min(len(x), len(y))] + y[:min(len(x), len(y))]
    pk = np.max(np.abs(x))
    i0 = max(0, int(np.argmax(np.abs(x) > pk * 0.02)) - int(0.0008 * hz))   # el golpe, con 0.8 ms antes
    n = int(seg * hz)
    x = x[i0:i0 + n].copy()
    lb = -1
    if bucle is None:                                  # sin bucle: se apaga en el último 30 %
        k = int(len(x) * 0.3)
        x[-k:] *= 0.5 + 0.5 * np.cos(np.linspace(0, np.pi, k))
    else:                                              # bucle: desde un bloque, con el cruce hecho
        lb = int(len(x) * bucle) // POR_BLOQUE
        ls = lb * POR_BLOQUE
        k = min(ls, len(x) - ls, int(0.03 * hz))
        w = np.linspace(0, 1, k)
        x[len(x) - k:] = x[len(x) - k:] * (1 - w) + x[ls - k:ls] * w
    x *= 0.89 / np.max(np.abs(x))                      # −1 dBFS
    return np.round(x * 32767).astype(np.int16), lb


def wav(f, hz, x):
    with wave.open(f, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(hz); w.writeframes(x.tobytes())


def vacio():
    with open(os.path.join(RAIZ, 'core', 'gen', 'bm_kit_rom.c'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('/* SPDX-License-Identifier: GPL-3.0-or-later\n'
                ' * Copyright (C) 2026 Erbubar23 */\n'
                '/* Generado por tools/gen_kit.py: no editar. Sin golpes de fábrica (pedido del usuario, 2026-10-26):\n'
                ' * los modelos ACOUSTIC tocan los que sube el usuario (web/control_kit.js, tools/fm1/kit.py). */\n'
                '#include "../bm_kit.h"\n\n'
                'const uint32_t bm_kit_rom_len = 0u;\n'
                'const uint8_t bm_kit_rom[1] = {0};\n')
    print('core/gen/bm_kit_rom.c: sin golpes de fábrica')


def main():
    if '--fabrica' not in sys.argv:
        return vacio()
    golpes, enc = [], 0
    os.makedirs(os.path.join(RAIZ, 'assets', 'kit'), exist_ok=True)
    escala = 1.0
    for _ in range(8):                                 # si no entra, todos un poco más cortos
        golpes = []
        for nombre, arch, hz, seg, bucle in GOLPES:
            x, lb = preparar(arch, hz, seg * escala, bucle)
            golpes.append((nombre, hz, x, lb))
        img = imagen(golpes)
        if len(img) <= ESPACIO: break
        escala *= ESPACIO / len(img) * 0.995
    else:
        sys.exit('el kit no entra en %d bytes' % ESPACIO)
    oir = '--oir' in sys.argv
    if oir: os.makedirs(os.path.join(RAIZ, 'build', 'kit_oir'), exist_ok=True)
    for nombre, hz, x, lb in golpes:
        base = nombre.strip().lower().replace(' ', '_')
        wav(os.path.join(RAIZ, 'assets', 'kit', base + '.wav'), hz, x)
        y = adpcm_leer(adpcm(x, 0.5 if nombre.strip() in RUIDO_AGUDO else 0.0), len(x))
        snr = 10 * np.log10(np.sum(x.astype(float) ** 2) / max(1.0, np.sum((x.astype(float) - y) ** 2)))
        if oir: wav(os.path.join(RAIZ, 'build', 'kit_oir', base + '.wav'), hz, y)
        print('  %-6s %5d Hz  %.3f s  bucle %s  ADPCM %.1f dB' % (nombre, hz, len(x) / hz, lb if lb >= 0 else '-', snr))
    with open(os.path.join(RAIZ, 'core', 'gen', 'bm_kit_rom.c'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('/* SPDX-License-Identifier: GPL-3.0-or-later\n'
                ' * Copyright (C) 2026 Erbubar23 */\n'
                '/* Generado por tools/gen_kit.py: no editar. La batería acústica de fábrica: Virtuosity Drums\n'
                ' * (Versilian Studios y Karoryfer Samples, CC0 1.0), en el formato de core/bm_kit.h. */\n'
                '#include "../bm_kit.h"\n\n'
                'const uint32_t bm_kit_rom_len = %du;\n' % len(img))
        f.write('const uint8_t bm_kit_rom[%d] __attribute__((aligned(4))) = {\n' % len(img))
        for i in range(0, len(img), 24):
            f.write('    ' + ','.join(str(b) for b in img[i:i + 24]) + ',\n')
        f.write('};\n')
    print('imagen: %d bytes de %d (escala %.3f)' % (len(img), ESPACIO, escala))


if __name__ == '__main__':
    main()
