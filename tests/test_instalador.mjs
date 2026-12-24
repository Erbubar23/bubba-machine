// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Erbubar23
//
// Prueba del instalador web contra un FM-1 simulado (sin aparato, sin MIDI real).
//
//   node tests/test_instalador.mjs FM-1.fwsc PAQUETE.fwsc
//
// FM-1.fwsc es el V15 de M-VAVE (no está en el repositorio) y PAQUETE.fwsc uno armado con
// tools/fm1/fwsc.py. El FM-1 simulado se porta como lo documentado: en el paso 1 el firmware
// que corre lee la cabecera, el cargador y los primeros 16 KiB de flash.bin, y se niega si
// no son iguales a los suyos; en el paso 2 el cargador pide la imagen como en la captura de
// FM-1-RE (docs/io/12-v15-reflash-proof.md) y la escribe.
import { readFileSync } from "node:fs";
import * as U from "../web/fm1_update.js";
import { Acceso, FM1, enc, rd16, rd32, flashDe } from "./fm1_sim.mjs";

let fallos = 0;
const ok = (c, m) => { console.log(`${c ? "ok  " : "FALLA"} ${m}`); if (!c) fallos++; };

// ----------------------------------------------------------------- pruebas ---
const [v15path, pkgpath] = process.argv.slice(2);
if (!v15path || !pkgpath) { console.log("uso: node tests/test_instalador.mjs FM-1.fwsc PAQUETE.fwsc"); process.exit(2); }
const v15 = new Uint8Array(readFileSync(v15path));
const nuestro = new Uint8Array(readFileSync(pkgpath));

const sv15 = await U.revisarPaquete(v15);
ok(sv15.stock && sv15.ident === "FM-1_015", `el V15 se reconoce (${sv15.ident})`);
const pk = await U.revisarPaquete(nuestro);
ok(!pk.stock && /^FM-1_\d+$/.test(pk.ident), `nuestro paquete pasa la revisión (${pk.ident})`);

// paquetes dañados o con otro arranque no se ofrecen
const roto = nuestro.slice(); roto[5000] ^= 1;
await U.revisarPaquete(roto).then(() => ok(false, "un byte cambiado se detecta"), (e) => ok(e.code === "paquete", `un byte cambiado se detecta: ${e.message}`));
const flashOff = (() => { const h = U.imagenLogica(nuestro).slice(0, 0x90); enc(h, 0x40, 0x50); return rd32(h, 0x48); })();
const otroArranque = U.imagenLogica(nuestro); otroArranque[flashOff + 0x100] ^= 0xFF;
{
  // rearmar el paquete con el arranque cambiado y los CRC buenos: tiene que negarse por la cabecera del flash
  const img = otroArranque;
  const h = img.slice(0, 0x40); enc(h, 0, 0x40);
  const n = rd16(h, 8);
  const lst = img.slice(0x40, 0x40 + n * 0x50);
  for (let k = 0; k < n; k++) {
    enc(lst, k * 0x50, 0x50);
    if (rd16(lst, k * 0x50) === 0) { const c = U.crc16(img.subarray(flashOff, flashOff + rd32(lst, k * 0x50 + 12))); lst[k * 0x50 + 4] = c & 0xFF; lst[k * 0x50 + 5] = c >> 8; }
    enc(lst, k * 0x50, 0x50);
  }
  const c = U.crc16(lst); h[2] = c & 0xFF; h[3] = c >> 8;
  const c2 = U.crc16(h.subarray(2, 0x40)); h[0] = c2 & 0xFF; h[1] = c2 >> 8;
  enc(h, 0, 0x40); img.set(h, 0); img.set(lst, 0x40);
  const raw = new Uint8Array(img.length + 20);
  for (let i = 0; i < 20; i++) { raw.set(img.subarray(i * 0x2F, (i + 1) * 0x2F), i * 0x30); raw[i * 0x30 + 0x2F] = nuestro[i * 0x30 + 0x2F]; }
  raw.set(img.subarray(940), 960);
  await U.revisarPaquete(raw).then(() => ok(false, "otro arranque se rechaza"), (e) => ok(/arranque/.test(e.message), `otro arranque se rechaza: ${e.message}`));
}

const silencio = () => {};

// 1. instalación completa desde X0X (el arranque del aparato es el del V15)
{
  const acc = new Acceso();
  const flash = flashDe(sv15).slice(); flash.fill(0x5A, 0x4000);   // "X0X" en la zona de la app
  const dev = new FM1(acc, flash); dev.alVolver = pk.ident; dev.arrancar("app", "FM-1_912");
  const up = new U.Actualizador(acc, silencio);
  const pasos = [];
  const fin = await up.instalar(pk, (k) => { if (pasos[pasos.length - 1] !== k) pasos.push(k); });
  const igual = flashDe(pk).every((b, i) => b === dev.flash[i]);
  ok(fin === pk.ident && igual, `X0X -> ${fin}: flash.bin escrito igual al del paquete (${pasos.join(" > ")})`);
}

// 2. un aparato con otro arranque se niega en el paso 1 y no se escribe nada
{
  const acc = new Acceso();
  const flash = flashDe(sv15).slice(); flash[0x200] ^= 1;
  const antes = flash.slice();
  const dev = new FM1(acc, flash); dev.arrancar("app", "FM-1_912");
  const up = new U.Actualizador(acc, silencio);
  await up.instalar(pk).then(() => ok(false, "arranque distinto: rechazado"), (e) =>
    ok(e.code === "rechazado" && dev.rechazo && dev.flash.every((b, i) => b === antes[i]), `arranque distinto: rechazado sin escribir (${e.message})`));
}

// 3. corte a la mitad del paso 2 y «Continuar» con el mismo archivo
{
  const acc = new Acceso();
  const flash = flashDe(sv15).slice(); flash.fill(0x5A, 0x4000);
  const dev = new FM1(acc, flash); dev.alVolver = pk.ident; dev.cortarEn = 200 * 512; dev.arrancar("app", "FM-1_912");
  const up = new U.Actualizador(acc, silencio);
  let e1 = null;
  await up.instalar(pk).catch((e) => { e1 = e; });
  ok(e1 && e1.code === "perdido", `corte en el paso 2: ${e1 && e1.message}`);
  await new Promise((r) => setTimeout(r, 500));
  const fin = await up.continuar(pk);
  ok(fin === pk.ident && flashDe(pk).every((b, i) => b === dev.flash[i]), `«Continuar» termina la escritura (${fin})`);
}

// 4. volver al V15 desde nuestro firmware
{
  const acc = new Acceso();
  const flash = flashDe(pk).slice();
  const dev = new FM1(acc, flash); dev.alVolver = "FM-1_015"; dev.arrancar("app", pk.ident);
  const up = new U.Actualizador(acc, silencio);
  const fin = await up.instalar(sv15);
  ok(fin === "FM-1_015" && flashDe(sv15).every((b, i) => b === dev.flash[i]), `de vuelta al V15 (${fin})`);
}

// 5. otros aparatos MIDI no se tocan
{
  const acc = new Acceso();
  let tocado = false;
  acc.conectar({ recibir: () => { tocado = true; } }, "Teclado Roland");
  const up = new U.Actualizador(acc, silencio);
  ok((await up.conectado()) === null && !tocado, "un teclado MIDI conectado no recibe nada");
}

console.log(fallos ? `${fallos} FALLAS` : "todo bien");
process.exit(fallos ? 1 : 0);
