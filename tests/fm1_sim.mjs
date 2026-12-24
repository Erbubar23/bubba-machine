// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Erbubar23
//
// Un FM-1 simulado con su MIDI, para test_instalador.mjs (Node) y test_instalar.py (la página, en Chrome).
import * as U from "../web/fm1_update.js";

// ------------------------------------------------------------- MIDI falso ---
class Puerto {
  constructor(name, dev, dir) { this.name = name; this.dev = dev; this.dir = dir; this.state = "connected"; this.onmidimessage = null; }
  async open() { if (this.state !== "connected") throw new Error("desconectado"); }
  send(b) { if (this.state !== "connected") throw new Error("desconectado"); this.dev.recibir(Array.from(b)); }
}

export class Acceso {
  constructor() { this.inputs = new Map(); this.outputs = new Map(); this.n = 0; }
  conectar(dev, name) {
    const id = String(++this.n);
    const i = new Puerto(name, dev, "in"), o = new Puerto(name, dev, "out");
    dev.puertos = [i, o]; dev.emitir = (b) => setTimeout(() => i.onmidimessage && i.state === "connected" && i.onmidimessage({ data: Uint8Array.from(b) }), 1);
    this.inputs.set(id, i); this.outputs.set(id, o);
    return id;
  }
  desconectar(dev) {
    for (const p of dev.puertos) p.state = "disconnected";
    for (const m of [this.inputs, this.outputs]) for (const [k, p] of m) if (p.dev === dev) m.delete(k);
  }
}

// ------------------------------------------------------- FM-1 simulado ---
export const enc = (b, o, n) => { let k = 0xFFFF; for (let i = 0; i < n; i++) { b[o + i] ^= k & 0xFF; k = ((k << 1) ^ (k & 0x8000 ? 0x1021 : 0)) & 0xFFFF; } };
export const rd16 = (b, o) => b[o] | (b[o + 1] << 8);
export const rd32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;

function idMsg(text) {
  const body = [0x00, 0x59, 0x11, 27, 0, 0];
  const id = new Array(27).fill(0);
  for (let i = 0; i < text.length; i++) id[i] = text.charCodeAt(i);
  let s = 0; for (const b of id) s += b;
  return [0xF0, ...U.pack7([...body, ...id, ~s & 0xFF]), 0xF7];
}

function reqMsg(addr, len) {
  const b = [0x00, 0x59, 0x30, 8, 0, 0, 0, addr & 0xFF, (addr >>> 8) & 0xFF, (addr >>> 16) & 0xFF, (addr >>> 24) & 0xFF, len & 0xFF, (len >> 8) & 0xFF, 0];
  let s = 0; for (let i = 6; i < 14; i++) s += b[i];
  return [0xF0, ...U.pack7([...b, ~s & 0xFF]), 0xF7];
}

export class FM1 {
  constructor(acc, flash) {
    this.acc = acc; this.flash = flash; this.modo = null; this.ident = null; this.cola = null; this.escrito = 0;
  }
  arrancar(modo, ident) {
    this.modo = modo; this.ident = ident;
    this.acc.conectar(this, modo === "ota" ? "ota-FM-1" : "FM-1 Midi");
  }
  apagar() { this.acc.desconectar(this); }
  recibir(b) {
    if (b.length === 10 && b[1] === 0x00 && b[2] === 0x32 && b[3] === 0x45) return this.emitir(idMsg(this.ident));
    if (b.length === 6 && b[1] === 0x22 && b[2] === 0x24) { this.sesion(); return; }
    if (this.cola) { const r = this.cola; this.cola = null; r(b); }
  }
  async leer(addr, len) {
    for (let t = 0; t < 3; t++) {
      const p = new Promise((r) => { this.cola = r; setTimeout(() => r(null), 5000); });
      this.emitir(reqMsg(addr, len));
      const b = await p;
      if (!b) continue;
      const u = U.unpack7(b.slice(1, -1));
      if (u.length !== len + 15 || u[2] !== 0x30 || rd32(u, 7) !== addr || (u[11] | (u[12] << 8)) !== len) continue;
      let s = 0; for (let i = 6; i < u.length - 1; i++) s += u[i];
      if ((~s & 0xFF) !== u[u.length - 1]) continue;
      return Uint8Array.from(u.slice(14, 14 + len));
    }
    return null;
  }
  async cabecera() {
    const a = await this.leer(0, 512), b = await this.leer(512, 512);
    if (!a || !b) return null;
    const h = new Uint8Array(1024); h.set(a); h.set(b, 512);
    enc(h, 0, 0x40);
    const n = rd16(h, 8);
    if (U.crc16(h.subarray(2, 0x40)) !== rd16(h, 0) || U.crc16(h.subarray(0x40, 0x40 + n * 0x50)) !== rd16(h, 2)) return null;
    const e = {};
    for (let k = 0; k < n; k++) { enc(h, 0x40 + k * 0x50, 0x50); e[rd16(h, 0x40 + k * 0x50)] = { off: rd32(h, 0x48 + k * 0x50), size: rd32(h, 0x4C + k * 0x50) }; }
    return e;
  }
  async sesion() {
    await new Promise((r) => setTimeout(r, 50));
    if (this.modo === "app") return this.paso1();
    return this.paso2();
  }
  async paso1() {                                   // firmware que corre: revisa y pasa al cargador
    const e = await this.cabecera();
    if (!e || !e[0] || !e[100]) return;
    const l = await this.leer(e[100].off, 512);
    if (!l || rd16(l, 0) !== 0xEBAA || rd16(l, 2) !== 0x5881) return;
    for (let i = 0; i < 0x4000; i += 512) {
      const b = await this.leer(e[0].off + i, 512);
      if (!b || b.some((x, k) => x !== this.flash[i + k])) { this.rechazo = true; return; }
    }
    const len = rd32(l, 8);
    for (let i = 0; i < len; i += 512) if (!(await this.leer(e[100].off + 0x20 + i, Math.min(512, len - i)))) return;
    const ok = await this.leer(0xE0000000, 8);
    if (!ok || String.fromCharCode(...ok) !== "success\0") return;
    this.apagar();
    setTimeout(() => this.arrancar("ota", "ota-FM-1_015"), 300);
  }
  async paso2() {                                   // cargador: escribe flash.bin de arriba abajo
    const e = await this.cabecera();
    if (!e || !e[0]) return;
    const n = e[0].size;
    for (let a = n - 512; a >= 0; a -= 512) {
      const b = await this.leer(e[0].off + a, 512);
      if (!b) return;
      this.flash.set(b, a);
      this.escrito += 512;
      if (this.cortarEn && this.escrito >= this.cortarEn) { this.cortarEn = 0; this.apagar(); setTimeout(() => this.arrancar("ota", "ota-FM-1_015"), 300); return; }
    }
    if (!(await this.leer(0xF0000000, 8))) return;
    this.apagar();
    setTimeout(() => this.arrancar("app", this.alVolver), 300);
  }
}

export const flashDe = (p) => { const img = p.image; const h = img.slice(0, 0x90); enc(h, 0x40, 0x50); const o = rd32(h, 0x48), n = rd32(h, 0x4C); return img.slice(o, o + n); };
