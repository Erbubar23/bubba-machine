#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Erbubar23
"""Cambia golpes de la batería acústica de la BR-8 en el FM-1, por la consola MIDI.

  py -3 tools/fm1/kit.py                         muestra qué golpes tiene (de fábrica o tuyos)
  py -3 tools/fm1/kit.py 2=caja.wav 9=ride.wav   reemplaza esos golpes (1 KICK ... 10 CRASH)
  py -3 tools/fm1/kit.py 2=caja.wav --8bits      en mu-law de 8 bits (más limpio, ocupa el doble)
  py -3 tools/fm1/kit.py --fabrica               vuelve a la batería de fábrica

Hace lo mismo que la sección DRUM KIT de web/control.html: cada audio se recorta desde el golpe, se
normaliza y se guarda como los de fábrica (tools/gen_kit.py); los tuyos que ya estaban se leen del
aparato y se vuelven a mandar. Todo vive en su propia zona de 48 KiB (core/bm_kit.h). Con el
transporte parado. Cierra antes la web de control u otro programa que use el MIDI del FM-1.
"""
import argparse, os, struct, subprocess, sys

AQUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, AQUI)
sys.path.insert(0, os.path.join(os.path.dirname(AQUI)))
import consola  # noqa: E402
from fm1_midi import Puerto  # noqa: E402
import gen_kit as G  # noqa: E402
import numpy as np  # noqa: E402

KIT_LO, CAP, TROZO = 0xB3000, 0xC000, 256
ROL = ['AC KICK', 'AC SNARE', 'X-STICK', 'RIMSHOT', 'AC CL HAT', 'AC OP HAT', 'AC HI TOM', 'AC LO TOM', 'AC RIDE', 'AC CRASH']
FABRICA = [(g[0], g[2], g[3], g[4] is not None) for g in G.GOLPES]


def leer_flash(p, adr, n):
    out = bytearray()
    while len(out) < n:
        k = min(64, n - len(out))
        r = consola.pedir(p, 0x03, (adr + len(out)).to_bytes(4, 'big') + bytes([k]))
        if len(r) < 5 + k or r[4] != k:
            sys.exit('el FM-1 no devolvió la flash en 0x%X' % (adr + len(out)))
        out += r[5:5 + k]
    return bytes(out)


def cabecera(h):
    if h[:4] != b'BMK1' or h[12] != 10:
        return [None] * 10
    l = []
    for i in range(10):
        nm, fl, _, hz, lb, off, n = struct.unpack_from('<6sBBHHII', h, 16 + 20 * i)
        l.append({'name': nm.decode('ascii', 'replace').strip(), 'flags': fl, 'hz': hz, 'lb': lb, 'off': off, 'n': n} if n else None)
    return l


def bytes_de(e):
    return e['n'] if e['flags'] & 2 else (e['n'] + G.POR_BLOQUE - 1) // G.POR_BLOQUE * G.BLOQUE


def ulaw(x):
    out = bytearray()
    for v in x.astype(int):
        s = 0x80 if v < 0 else 0
        v = min(abs(v), 32635) + 0x84
        e = 7
        m = 0x4000
        while not (v & m) and e > 0:
            e -= 1; m >>= 1
        out.append(~(s | e << 4 | ((v >> (e + 3)) & 0x0F)) & 255)
    return bytes(out)


def golpe(ruta, i, ocho, seg):
    nombre, hz, seg0, bucle = FABRICA[i]
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', ruta, '-ac', '1', '-af', 'aresample=%d:resampler=soxr' % hz,
                          '-f', 'f32le', '-'], capture_output=True, check=True).stdout
    x = np.frombuffer(raw, dtype=np.float32).astype(np.float64)
    G.bajar, G.leer = (lambda r: r), (lambda f, h: x)         # preparar() lee de aquí
    pcm, lb = G.preparar([(ruta, 1.0)], hz, seg or seg0, 0.5 if bucle else None)
    datos = ulaw(pcm) if ocho else G.adpcm(pcm, 0.5 if bucle or i == 4 else 0.0)
    nm = os.path.splitext(os.path.basename(ruta))[0].upper()[:6]
    return {'name': nm, 'flags': (1 if lb >= 0 else 0) | (2 if ocho else 0), 'hz': hz, 'lb': max(lb, 0), 'n': len(pcm), 'datos': datos}


def imagen(golpes):
    import zlib
    ent, datos = bytearray(), bytearray()
    for g in golpes:
        if not g:
            ent += bytes(20); continue
        ent += struct.pack('<6sBBHHII', g['name'].encode('ascii', 'replace')[:6].ljust(6, b' '), g['flags'], 0, g['hz'], g['lb'], 256 + len(datos), g['n'])
        datos += g['datos']
    cuerpo = bytes([10, 0, 0, 0]) + ent
    cuerpo += bytes(256 - 12 - len(cuerpo)) + datos
    return b'BMK1' + struct.pack('<II', 12 + len(cuerpo), zlib.crc32(cuerpo)) + cuerpo


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('golpes', nargs='*', help='N=archivo (N de 1 a 10)')
    ap.add_argument('--8bits', dest='ocho', action='store_true', help='mu-law de 8 bits en vez de ADPCM de 4')
    ap.add_argument('--dura', type=float, default=0, help='segundos (si no, lo que dura el de fábrica)')
    ap.add_argument('--fabrica', action='store_true', help='vuelve a la batería de fábrica')
    a = ap.parse_args()
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    nuevos = {}
    for g in a.golpes:
        k, _, f = g.partition('=')
        if not k.isdigit() or not 1 <= int(k) <= 10 or not f:
            ap.error('cada golpe va como N=archivo, con N de 1 a 10: %r' % g)
        nuevos[int(k) - 1] = golpe(f, int(k) - 1, a.ocho, a.dura)
    with Puerto('Bubba') as p:
        def pedido(sub, off=0, cuerpo=b''):
            r = consola.pedir(p, 0x24, bytes([sub]) + off.to_bytes(4, 'big') + bytes(2) + cuerpo)
            if len(r) < 2 or r[1] != 1:
                sys.exit('el FM-1 rechazó el paso %d: ¿está sonando? Para el transporte (STOP) y prueba otra vez' % sub)
        cur = cabecera(leer_flash(p, KIT_LO, 216))
        if a.fabrica:
            pedido(3)
            print('listo: la batería de fábrica')
            return
        if not nuevos:
            for i in range(10):
                e = cur[i]
                print('%2d %-9s %s' % (i + 1, ROL[i], 'TUYO   %-6s %.2f s %d bits' % (e['name'], e['n'] / e['hz'], 8 if e['flags'] & 2 else 4)
                                       if e else 'fábrica %s' % FABRICA[i][0]))
            return
        fin = []
        for i in range(10):
            if i in nuevos: fin.append(nuevos[i])
            elif cur[i]:
                e = dict(cur[i]); e['datos'] = leer_flash(p, KIT_LO + e['off'], bytes_de(e)); fin.append(e)
            else: fin.append(None)
        img = imagen(fin)
        if len(img) > CAP:
            sys.exit('no entra: %d bytes de %d (acórtalos con --dura o usa 4 bits)' % (len(img), CAP))
        pedido(0)
        for off in range(0, len(img), TROZO):
            pedido(1, off, img[off:off + TROZO])
        pedido(2)
    for i, g in nuevos.items():
        print('%2d %-9s ahora %-6s %.2f s %d bits' % (i + 1, ROL[i], g['name'], g['n'] / g['hz'], 8 if g['flags'] & 2 else 4))
    print('listo: %d de %d bytes' % (len(img), CAP))


if __name__ == '__main__':
    main()
