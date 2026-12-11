// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Erbubar23
// La batería acústica de la BR-8 (core/bm_kit.h): 10 golpes que tocan los modelos ACOUSTIC (kits
// ACOUSTIC). El firmware no trae ninguno: los tuyos van a su propia zona de 48 KB (BM_KIT_LO), sin
// ocupar lugar de tomas ni de sonidos, y MODEL solo ofrece los que están cargados. Aquí se prepara cada golpe igual que
// tools/gen_kit.py (recorte desde el golpe, −1 dBFS, IMA ADPCM de 4 bits o mu-law de 8 bits), se arma
// la imagen, se lee la del aparato (consola 03) y se manda (consola 24, como el idioma).

export const KIT_LO = 0xB3000, KIT_CAP = 0xC000, HDR = 256, BLOCK = 256, PER = 504, SLOTS = 10;
export const F_LOOP = 1, F_ULAW = 2;
/* el modelo que toca cada golpe (bm_params.c DRM_LIST) y el nombre y el largo que se proponen al cargarlo */
export const ROLE = ["AC KICK", "AC SNARE", "X-STICK", "RIMSHOT", "AC CL HAT", "AC OP HAT", "AC HI TOM", "AC LO TOM", "AC RIDE", "AC CRASH"];
export const FACTORY = [["KICK", 0.42], ["SNARE", 0.40], ["XSTICK", 0.15], ["RIMSHT", 0.25], ["CL HAT", 0.12], ["OP HAT", 0.34],
  ["HI TOM", 0.40], ["LO TOM", 0.50], ["RIDE", 0.30], ["CRASH", 0.40]];
export const CYMBAL = [false, false, false, false, true, true, false, false, true, true];

/* ---------------------------------------------------------------- IMA ADPCM y mu-law */
const PASO = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73,
  80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
  544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499,
  2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
  12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
const INDICE = [-1, -1, -1, -1, 2, 4, 6, 8];
const D = new Int32Array(89 * 16), NX = new Uint8Array(89 * 16);
for (let i = 0; i < 89; i++) for (let c = 0; c < 16; c++) {
  const s = PASO[i];
  const d = (s >> 3) + (c & 1 ? s >> 2 : 0) + (c & 2 ? s >> 1 : 0) + (c & 4 ? s : 0);
  D[i * 16 + c] = c & 8 ? -d : d;
  NX[i * 16 + c] = Math.max(0, Math.min(88, i + INDICE[c & 7]));
}
const clip16 = (v) => (v > 32767 ? 32767 : v < -32768 ? -32768 : v);

// int16 -> bloques de 256 bytes (cabecera: predictor, índice, 0). Cada código mira también la muestra
// siguiente; ruido > 0 empuja el error a los agudos (platillos), como gen_kit.py.
export function adpcm(x, ruido = 0) {
  const n = x.length, nb = Math.ceil(n / PER), out = new Uint8Array(nb * BLOCK);
  let pred = 0, idx = 0, e = 0;
  for (let b = 0; b < nb; b++) {
    const o = b * BLOCK;
    out[o] = pred & 255; out[o + 1] = (pred >> 8) & 255; out[o + 2] = idx; out[o + 3] = 0;
    for (let k = 0; k < PER; k++) {
      const i = b * PER + k;
      if (i >= n) break;
      const t0 = x[i] + ruido * e, t1 = i + 1 < n ? x[i + 1] : null;
      let best = 0, bc = Infinity;
      for (let c = 0; c < 16; c++) {
        const p1 = clip16(pred + D[idx * 16 + c]);
        let cost = (p1 - t0) * (p1 - t0);
        if (t1 !== null) {
          const i1 = NX[idx * 16 + c] * 16;
          let m = Infinity;
          for (let c2 = 0; c2 < 16; c2++) { const p2 = clip16(p1 + D[i1 + c2]), q = (p2 - t1) * (p2 - t1); if (q < m) m = q; }
          cost += m;
        }
        if (cost < bc) { bc = cost; best = c; }
      }
      pred = clip16(pred + D[idx * 16 + best]); idx = NX[idx * 16 + best];
      e = x[i] - pred;
      out[o + 4 + (k >> 1)] |= k & 1 ? best << 4 : best;
    }
  }
  return out;
}

export function adpcmLeer(data, n) {
  const y = new Int16Array(n);
  let pred = 0, idx = 0;
  for (let i = 0; i < n; i++) {
    const b = Math.floor(i / PER), k = i - b * PER, o = b * BLOCK;
    if (k === 0) { pred = (data[o] | data[o + 1] << 8) << 16 >> 16; idx = Math.min(88, data[o + 2]); }
    const byte = data[o + 4 + (k >> 1)], c = k & 1 ? byte >> 4 : byte & 15;
    pred = clip16(pred + D[idx * 16 + c]); idx = NX[idx * 16 + c];
    y[i] = pred;
  }
  return y;
}

// G.711 mu-law (el decodificador de core/bm_kit.c)
export function ulaw(x) {
  const out = new Uint8Array(x.length);
  for (let i = 0; i < x.length; i++) {
    let v = x[i], sign = 0;
    if (v < 0) { v = -v; sign = 0x80; }
    v = Math.min(v, 32635) + 0x84;
    let exp = 7;
    for (let m = 0x4000; (v & m) === 0 && exp > 0; m >>= 1) exp--;
    out[i] = ~(sign | exp << 4 | ((v >> (exp + 3)) & 0x0F)) & 255;
  }
  return out;
}
export function ulawLeer(data, n) {
  const y = new Int16Array(n);
  for (let i = 0; i < n; i++) {
    const u = ~data[i] & 255;
    let t = ((u & 0x0F) << 3) + 0x84;
    t <<= (u & 0x70) >> 4;
    y[i] = u & 0x80 ? 0x84 - t : t - 0x84;
  }
  return y;
}

export const bytesDe = (flags, n) => (flags & F_ULAW ? n : Math.ceil(n / PER) * BLOCK);

/* ---------------------------------------------------------------- un golpe */
// x: Float32 mono a hz. Desde el golpe (2 % del pico, con 0.8 ms antes), seg segundos, −1 dBFS.
// Sin bucle se apaga en el último 30 %; con bucle repite la cola desde un bloque (cruce de 30 ms).
export function preparar(x, hz, seg, bucle) {
  let pk = 1e-9;
  for (let i = 0; i < x.length; i++) pk = Math.max(pk, Math.abs(x[i]));
  let i0 = 0;
  while (i0 < x.length && Math.abs(x[i0]) <= pk * 0.02) i0++;
  i0 = Math.max(0, i0 - Math.round(0.0008 * hz));
  const n = Math.max(64, Math.min(x.length - i0, Math.round(seg * hz)));
  const y = Float64Array.from(x.subarray(i0, i0 + n));
  let lb = -1;
  if (!bucle || n < 3 * PER) {
    const k = Math.floor(n * 0.3);
    for (let j = 0; j < k; j++) y[n - k + j] *= 0.5 + 0.5 * Math.cos(Math.PI * j / Math.max(1, k - 1));
  } else {
    lb = Math.floor(n * 0.5 / PER);
    const ls = lb * PER, k = Math.min(ls, n - ls, Math.round(0.03 * hz));
    for (let j = 0; j < k; j++) { const w = j / Math.max(1, k - 1); y[n - k + j] = y[n - k + j] * (1 - w) + y[ls - k + j] * w; }
  }
  let m = 1e-9;
  for (let j = 0; j < n; j++) m = Math.max(m, Math.abs(y[j]));
  const out = new Int16Array(n), g = 0.89 * 32767 / m;
  for (let j = 0; j < n; j++) out[j] = Math.round(y[j] * g);
  return { pcm: out, loopBlk: lb };
}

// lo que va a la imagen: { name, hz, flags, loopBlk, n, data }
export function codificar(pcm, hz, loopBlk, ocho, nombre, cimbal) {
  const flags = (loopBlk >= 0 ? F_LOOP : 0) | (ocho ? F_ULAW : 0);
  const data = ocho ? ulaw(pcm) : adpcm(pcm, cimbal ? 0.5 : 0);
  return { name: nombre, hz, flags, loopBlk: Math.max(0, loopBlk), n: pcm.length, data };
}

export function oir(g) { return g.flags & F_ULAW ? ulawLeer(g.data, g.n) : adpcmLeer(g.data, g.n); }

/* ---------------------------------------------------------------- la imagen */
let CRC = null;
function crc32(b, o) {
  if (!CRC) { CRC = new Uint32Array(256); for (let i = 0; i < 256; i++) { let c = i; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; CRC[i] = c >>> 0; } }
  let c = 0xFFFFFFFF;
  for (let i = o; i < b.length; i++) c = CRC[(c ^ b[i]) & 255] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}

// golpes: 10 de { name, hz, flags, loopBlk, n, data } o null (= el de fábrica)
export function imagen(golpes) {
  const total = HDR + golpes.reduce((a, g) => a + (g ? g.data.length : 0), 0);
  const b = new Uint8Array(total), w16 = (o, v) => { b[o] = v & 255; b[o + 1] = (v >> 8) & 255; };
  const w32 = (o, v) => { w16(o, v & 0xFFFF); w16(o + 2, v >>> 16); };
  b.set([0x42, 0x4D, 0x4B, 0x31], 0); w32(4, total); b[12] = SLOTS;
  let off = HDR;
  golpes.forEach((g, i) => {
    if (!g) return;
    const e = 16 + 20 * i, nm = (g.name || "").toUpperCase().replace(/[^ -~]/g, "").slice(0, 6).padEnd(6, " ");
    for (let k = 0; k < 6; k++) b[e + k] = nm.charCodeAt(k);
    b[e + 6] = g.flags; w16(e + 8, g.hz); w16(e + 10, g.loopBlk); w32(e + 12, off); w32(e + 16, g.n);
    b.set(g.data, off); off += g.data.length;
  });
  w32(8, crc32(b, 12));
  return b;
}

// la cabecera de la zona del aparato (216 bytes): por golpe, el tuyo o null (= suena el de fábrica)
export function cabecera(h) {
  if (h.length < 216 || h[0] !== 0x42 || h[1] !== 0x4D || h[2] !== 0x4B || h[3] !== 0x31 || h[12] !== SLOTS) return null;
  const r16 = (o) => h[o] | h[o + 1] << 8, r32 = (o) => (r16(o) | r16(o + 2) << 16) >>> 0;
  const l = [];
  for (let i = 0; i < SLOTS; i++) {
    const e = 16 + 20 * i, n = r32(e + 16);
    l.push(n ? { name: String.fromCharCode(...h.slice(e, e + 6)).trim(), flags: h[e + 6], hz: r16(e + 8), loopBlk: r16(e + 10), off: r32(e + 12), n } : null);
  }
  return l;
}

// leer de la flash del aparato (consola 03: de a 64 bytes, la respuesta = dirección, cuántos, datos)
export async function leerFlash(pedir, acc, adr, len, avance) {
  const out = new Uint8Array(len);
  for (let o = 0; o < len; o += 64) {
    const k = Math.min(64, len - o), a = adr + o;
    const r = await pedir(acc, 0x03, [a >>> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255, k]);
    if (r[4] !== k || r.length < 5 + k) throw Object.assign(new Error("flash read"), { code: "timeout" });
    out.set(r.slice(5, 5 + k), o);
    if (avance) avance(o / len);
  }
  return out;
}

export async function leerKit(pedir, acc) { return cabecera(await leerFlash(pedir, acc, KIT_LO, 216)); }

/* ---------------------------------------------------------------- escuchar */
let sonando = null;
export function escucharGolpe(g, alTerminar) {
  pararGolpe();
  const y = oir(g), ctx = new (window.AudioContext || window.webkitAudioContext)();
  const b = ctx.createBuffer(1, Math.max(1, y.length), g.hz), d = b.getChannelData(0);
  for (let i = 0; i < y.length; i++) d[i] = y[i] / 32768;
  const s = ctx.createBufferSource();
  s.buffer = b; s.connect(ctx.destination); s.start();
  s.onended = () => { if (sonando && sonando.s === s) { pararGolpe(); if (alTerminar) alTerminar(); } };
  sonando = { ctx, s };
}
export function pararGolpe() {
  if (!sonando) return;
  const { ctx, s } = sonando;
  sonando = null;
  try { s.stop(); } catch (_) { /* ya terminó */ }
  ctx.close();
}
