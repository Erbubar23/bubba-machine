// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Erbubar23
// La consola de Bubba Machine por USB-MIDI, desde el navegador (hal/fm1/fm1_consola.c):
//   pedido F0 7D 42 4D cmd nibbles… F7 · respuesta F0 7D 42 4D (cmd|0x40) nibbles… F7
// La usa la plataforma de control (web/control.html; control_mock.js la imita con ?mock=1). Órdenes:
//   01 estado (palabras de 32 bits, FM1_STAT_*; tools/fm1/consola.py CAMPOS) · 07 off16 registro de texto
//   20 toma · 21 idioma (sub 3 = quitar) · 22 sonido (sub 4 idx = borrar uno del usuario)
//   23 sub idx: 0 informe (bm_app_report), 1 toma idx, 2 sonido del usuario idx, 3 borrar la toma idx
// Las que llevan datos van en trozos de 256 bytes: sub 0 = empezar, 1 = datos, 2 = terminar.
// Los errores llevan code: 'noport' (no hay puerto del FM-1), 'timeout' (no contestó), 'rejected'.

const PUERTO = /bubba|fm-?1/i;

export function puertos(access) {
  const pick = (it) => [...it.values()].find((p) => PUERTO.test(p.name || "") && p.state !== "disconnected");
  return { out: pick(access.outputs), inp: pick(access.inputs) };
}

function fallo(code, msg) { const e = new Error(msg); e.code = code; return e; }

function sysex(cmd, data) {
  const m = [0xF0, 0x7D, 0x42, 0x4D, cmd];
  for (const b of data) m.push(b >> 4, b & 15);
  m.push(0xF7);
  return m;
}

// Un pedido a la vez: la respuesta se reconoce por la orden, así que dos pedidos cruzados se pisarían.
let cola = Promise.resolve();

function pedirPuerto(out, inp, cmd, data, ms) {
  return new Promise((ok, bad) => {
    const prev = inp.onmidimessage;
    const t = setTimeout(() => { inp.onmidimessage = prev; bad(fallo("timeout", "the FM-1 did not answer")); }, ms);
    inp.onmidimessage = (ev) => {
      const d = ev.data;
      if (d.length > 5 && d[1] === 0x7D && d[2] === 0x42 && d[3] === 0x4D && d[4] === (cmd | 0x40)) {
        clearTimeout(t); inp.onmidimessage = prev;
        const r = [];
        for (let i = 5; i + 1 < d.length - 1; i += 2) r.push((d[i] << 4) | d[i + 1]);
        ok(r);
      }
    };
    try {
      out.send(sysex(cmd, data));
    } catch (err) {
      clearTimeout(t); inp.onmidimessage = prev; bad(err);
    }
  });
}

// un pedido suelto: devuelve los bytes de la respuesta
export function pedir(access, cmd, data = [], ms = 3000) {
  const job = cola.then(() => {
    const { out, inp } = puertos(access);
    if (!out || !inp) throw fallo("noport", "no FM-1 MIDI port");
    return pedirPuerto(out, inp, cmd, data, ms);
  });
  cola = job.catch(() => {});
  return job;
}

const be32 = (v) => [v >>> 24, (v >> 16) & 255, (v >> 8) & 255, v & 255];

// manda bytes con una orden de trozos (20 toma, 21 idioma, 22 sonido); avance(0..1) opcional.
// fin = [a32, b16] del paso 2 (la toma lleva ahí su largo y su BPM). Un rechazo lleva e.step.
export async function enviar(access, cmd, bytes, avance, fin = [0, 0]) {
  const paso = async (sub, a, b, body) => {
    const r = await pedir(access, cmd, [sub, ...be32(a), (b >> 8) & 255, b & 255, ...body]);
    if (r[1] !== 1) { const e = fallo("rejected", "the FM-1 refused step " + sub); e.step = sub; throw e; }
  };
  await paso(0, 0, 0, []);
  if (cmd === 0x20) await new Promise((r) => setTimeout(r, 200));      /* el audio suelta la arena */
  for (let o = 0; o < bytes.length; o += 256) {
    await paso(1, o, 0, bytes.subarray(o, o + 256));
    if (avance) avance(o / bytes.length);
  }
  await paso(2, fin[0], fin[1], []);
  if (avance) avance(1);
}

// espera a que el FM-1 con Bubba Machine aparezca (después de instalar, arranca y enumera de nuevo)
export async function esperar(access, ms = 15000) {
  const t0 = Date.now();
  while (Date.now() - t0 < ms) {
    try { await pedir(access, 0x01, [], 1500); return true; } catch (_) { /* todavía arrancando */ }
    await new Promise((r) => setTimeout(r, 700));
  }
  return false;
}

/* ---------------- respaldo y restauración completa (.bmbak) ----------------
 * Formato .bmbak: "BMBK" + ver(1) + rsv(3) + crc32(4) + region0(0x097000..0x0BF000 = 160 KiB)
 *                 + region1(0x0C0000..0x0E0000 = 128 KiB). Jamás toca el sector 0x0BF000 (arranque). */
export const BAK_REGIONS = [[0x097000, 0x028000], [0x0C0000, 0x020000]];
export const BAK_BODY_LEN = BAK_REGIONS.reduce((a, r) => a + r[1], 0);
const CRC32_T = (() => {
  const t = new Uint32Array(256);
  for (let i = 0; i < 256; i++) { let c = i; for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1); t[i] = c >>> 0; }
  return t;
})();
export function crc32(u8) {
  let c = 0xFFFFFFFF;
  for (let i = 0; i < u8.length; i++) c = CRC32_T[(c ^ u8[i]) & 255] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}

export async function crearBackup(access, avance) {
  const body = new Uint8Array(BAK_BODY_LEN);
  let pos = 0;
  for (const [base, len] of BAK_REGIONS) {
    for (let off = 0; off < len; off += 64) {
      const n = Math.min(64, len - off);
      const r = await pedir(access, 0x03, [...be32(base + off), n], 3000);
      if (r.length < 5 + n || r[4] !== n) throw fallo("rejected", "flash read failed at 0x" + (base + off).toString(16));
      body.set(r.slice(5, 5 + n), pos);
      pos += n;
      if (avance && (off & 1023) === 0) avance(pos / BAK_BODY_LEN);
    }
  }
  const out = new Uint8Array(12 + BAK_BODY_LEN);
  out.set([0x42, 0x4D, 0x42, 0x4B, 1, 0, 0, 0], 0);
  const c = crc32(body);
  out[8] = c & 255; out[9] = (c >> 8) & 255; out[10] = (c >> 16) & 255; out[11] = (c >>> 24) & 255;
  out.set(body, 12);
  if (avance) avance(1);
  return out;
}

export async function restaurarBackup(access, raw, avance) {
  if (!(raw instanceof Uint8Array) || raw.length !== 12 + BAK_BODY_LEN ||
      raw[0] !== 0x42 || raw[1] !== 0x4D || raw[2] !== 0x42 || raw[3] !== 0x4B || raw[4] !== 1)
    throw fallo("rejected", "invalid .bmbak file");
  const body = raw.subarray(12);
  const expect = (raw[8] | raw[9] << 8 | raw[10] << 16 | raw[11] << 24) >>> 0;
  if (crc32(body) !== expect) throw fallo("rejected", ".bmbak CRC32 mismatch");
  let pos = 0;
  const paso = async (sub, addr, chunk) => {
    const r = await pedir(access, 0x25, [sub, ...be32(addr), 0, 0, ...chunk], 5000);
    if (r[1] !== 1) throw fallo("rejected", "restore refused at 0x" + addr.toString(16));
  };
  for (const [base, len] of BAK_REGIONS) {
    for (let s = 0; s < len; s += 4096) {
      await paso(0, base + s, []);
      for (let off = 0; off < 4096; off += 64) {
        const chunk = body.subarray(pos, pos + 64);
        let blank = true;
        for (let i = 0; i < chunk.length; i++) if (chunk[i] !== 0xFF) { blank = false; break; }
        if (!blank) await paso(1, base + s + off, chunk);
        pos += 64;
      }
      if (avance) avance(pos / BAK_BODY_LEN);
    }
  }
  await paso(2, 0, []);
  if (avance) avance(1);
}
