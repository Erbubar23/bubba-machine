// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Erbubar23
//
// La página del instalador (instalar.html): conectas el FM-1, pulsas Instalar y listo. No hace nada
// más; respaldos, tomas, sonidos e idioma están en control.html. La escritura la hace fm1_update.js.
// Con ?fabrica la misma página vuelve al V15 de M-VAVE: ese archivo no se publica aquí ni su servidor
// deja bajarlo desde otro sitio, así que se elige a mano (tools/fm1/servir.py lo entrega solo).
import { Actualizador, revisarPaquete, V15_SHA256, sha256 } from "./fm1_update.js?v=5";

const Q = new URLSearchParams(location.search);
const EN = Q.get("lang") === "en", FAB = Q.has("fabrica");
const V15_URL = "https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/FM-1.fwsc";
const T = {
  es: {
    titulo: FAB ? "Volver al firmware de fábrica" : "Instala Bubba Machine en tu FM-1",
    intro: FAB ? "Conecta el FM-1 por USB, elige el archivo de M-VAVE y pulsa el botón." : "Conecta el FM-1 por USB y pulsa Instalar. Tarda alrededor de un minuto y medio.",
    nota: FAB ? "No desconectes el cable mientras instala." : "No desconectes el cable mientras instala. Si vienes de la 0.10 o de una anterior, se borran tus patrones guardados. Es una beta, sin garantía.",
    pie: FAB ? '<a href="instalar.html">Instalar Bubba Machine</a>' : '<a href="?fabrica">Volver al firmware de fábrica</a> · <a href="docs/instalar.html#si-algo-sale-mal">Ayuda</a>',
    pide: `<a href="${V15_URL}">Descarga FM-1.fwsc de M-VAVE</a> y elígelo aquí:`, nostock: "Ese archivo no es el FM-1 V15 de M-VAVE.",
    nomidi: "Abre esta página en Chrome o Edge, en una computadora.",
    bloqueado: "El navegador bloqueó el MIDI. Pulsa el ícono junto a la dirección, permite «Dispositivos MIDI» y recarga.",
    permite: "Permite el acceso MIDI cuando el navegador lo pida.",
    busca: "Conecta el FM-1 por USB y préndelo.", ocupado: "Otro programa está usando el FM-1. Ciérralo y vuelve a conectar el cable.",
    otro: "El aparato conectado no es un FM-1.", hay: "FM-1 conectado.", medias: "Quedó una instalación a medias. Continúa para terminarla.",
    baja: "Preparando la descarga…", nobaja: "No se pudo descargar el firmware. Recarga la página.",
    conectar: "Conectar el FM-1", instalar: (n) => `Instalar ${n}`, continuar: "Continuar la instalación", fabrica: "el firmware de fábrica",
    va: (p) => `Instalando… ${p}%`, noquites: "Instalando. No desconectes el cable.", reinicia: "Reiniciando el FM-1…", fin: "Listo.",
    listo: FAB ? "Tu FM-1 ya tiene el firmware de fábrica." : 'Tu FM-1 ya tiene Bubba Machine. <a href="docs/manual.html">Aprende a tocarla</a>.',
    e: { rechazado: "El FM-1 no aceptó la instalación. No se escribió nada.", novuelve: "Ya se instaló, pero el FM-1 no volvió. Apágalo y préndelo.",
      corte: "Se cortó la conexión. Vuelve a conectar el cable e inténtalo otra vez." },
  },
  en: {
    titulo: FAB ? "Back to the factory firmware" : "Install Bubba Machine on your FM-1",
    intro: FAB ? "Connect the FM-1 over USB, choose M-VAVE's file and press the button." : "Connect the FM-1 over USB and press Install. It takes about a minute and a half.",
    nota: FAB ? "Don't unplug the cable while it installs." : "Don't unplug the cable while it installs. Coming from 0.10 or older, your saved patterns are erased. This is a beta, with no warranty.",
    pie: FAB ? '<a href="instalar.html?lang=en">Install Bubba Machine</a>' : '<a href="?lang=en&fabrica">Back to the factory firmware</a> · <a href="en/docs/install.html#if-something-goes-wrong">Help</a>',
    pide: `<a href="${V15_URL}">Download FM-1.fwsc from M-VAVE</a> and choose it here:`, nostock: "That file is not M-VAVE's FM-1 V15.",
    nomidi: "Open this page in Chrome or Edge, on a computer.",
    bloqueado: "The browser blocked MIDI. Click the icon next to the address, allow \"MIDI devices\" and reload.",
    permite: "Allow MIDI access when the browser asks.",
    busca: "Connect the FM-1 over USB and switch it on.", ocupado: "Another app is using the FM-1. Close it and reconnect the cable.",
    otro: "The connected device is not an FM-1.", hay: "FM-1 connected.", medias: "An install was left halfway. Resume to finish it.",
    baja: "Getting the download ready…", nobaja: "The firmware could not be downloaded. Reload the page.",
    conectar: "Connect the FM-1", instalar: (n) => `Install ${n}`, continuar: "Resume the install", fabrica: "the factory firmware",
    va: (p) => `Installing… ${p}%`, noquites: "Installing. Don't unplug the cable.", reinicia: "Restarting the FM-1…", fin: "Done.",
    listo: FAB ? "Your FM-1 is back on the factory firmware." : 'Your FM-1 now runs Bubba Machine. <a href="en/docs/manual.html">Learn to play it</a>.',
    e: { rechazado: "The FM-1 did not accept the install. Nothing was written.", novuelve: "It was installed, but the FM-1 did not come back. Switch it off and on.",
      corte: "The connection was cut. Reconnect the cable and try again." },
  },
}[EN ? "en" : "es"];

const $ = (id) => document.getElementById(id);
const log = (t) => console.info("[instalador] " + t);
document.documentElement.lang = EN ? "en" : "es";
document.title = T.titulo;
for (const k of ["titulo", "intro", "nota", "pie", "pide"]) $(k).innerHTML = T[k];
$("idioma").textContent = EN ? "Español" : "English";
$("idioma").href = "?" + [EN ? "" : "lang=en", FAB ? "fabrica" : ""].filter(Boolean).join("&");
if (EN) $("inicio").href = "en/index.html";
$("archivo").hidden = !FAB;

let up = null, permiso = "prompt", dev = null;      // dev: lo que contestó el FM-1, o null
let pkg = null, nombre = "", falla = "";            // el paquete revisado y su nombre
let escribiendo = false, hecho = false, aviso = "";

function pinta() {
  if (escribiendo) return;
  const ota = !!dev && dev.ota, fm1 = !!dev && (ota || dev.model === "FM-1");
  const ocupado = up && (up.vistos || []).some((x) => x.estado === "ocupado");
  const [t, c] = !navigator.requestMIDIAccess ? [T.nomidi, "bad"] : permiso === "denied" ? [T.bloqueado, "bad"] : !up ? [T.permite, ""]
    : hecho ? [T.fin, "ok"] : falla ? [falla, "bad"] : aviso && !ota ? [aviso, "bad"] : ota ? [T.medias, ""]
    : !dev ? (ocupado ? [T.ocupado, "bad"] : [T.busca, ""]) : !fm1 ? [T.otro, "bad"] : !pkg && !FAB ? [T.baja, ""] : [T.hay, "ok"];
  $("dev").textContent = t; $("dev").className = c;
  const conectar = !up && !!navigator.requestMIDIAccess && permiso !== "denied";
  $("go").textContent = conectar ? T.conectar : ota ? T.continuar : T.instalar(nombre || "Bubba Machine");
  $("go").disabled = !conectar && !(up && fm1 && pkg);
  $("go").hidden = hecho;
  $("listo").hidden = !hecho;
}

// ---------------------------------------------------------------------- MIDI ---
async function midi() {
  try {
    const acc = await navigator.requestMIDIAccess({ sysex: true });
    up = new Actualizador(acc, log);
    acc.onstatechange = () => { clearTimeout(detectar.t); detectar.t = setTimeout(detectar, 800); };
    detectar();
  } catch (_) {
    try { permiso = (await navigator.permissions.query({ name: "midi", sysex: true })).state; } catch (_) { permiso = "denied"; }
  }
  pinta();
}

// solo el saludo de identidad, no escribe nada; mientras no haya FM-1 vuelve a mirar
let buscando = null;
async function detectar() {
  clearTimeout(detectar.t);
  if (!up || escribiendo || hecho) return;
  if (!buscando) buscando = up.conectado().catch(() => null).then((d) => { dev = d; buscando = null; });
  await buscando;
  pinta();
  if (!dev && !escribiendo) detectar.t = setTimeout(detectar, 2000);
}

// ---------------------------------------------------------------- el paquete ---
async function baja(url, sha) {
  const r = await fetch(url, { cache: "no-cache" });
  if (!r.ok) throw new Error("HTTP " + r.status);
  const raw = new Uint8Array(await r.arrayBuffer());
  if ((await sha256(raw)) !== sha) throw new Error("la descarga llegó dañada");
  return revisarPaquete(raw);
}

async function preparar() {
  if (FAB) {
    nombre = T.fabrica;
    try { pkg = await baja("fm1/local/FM-1.fwsc", V15_SHA256); $("archivo").hidden = true; } catch (_) { /* fuera de servir.py se elige a mano */ }
  } else {
    try {
      const v = (await (await fetch("fm1/versiones.json", { cache: "no-cache" })).json())[0];
      nombre = v.nombre;
      pkg = await baja("fm1/" + v.fwsc, v.fwsc_sha256);
    } catch (e) { log(e.message); falla = T.nobaja; }
  }
  pinta();
}

$("v15").addEventListener("change", async (e) => {
  const f = e.target.files[0];
  if (!f) return;
  const raw = new Uint8Array(await f.arrayBuffer()), bien = (await sha256(raw)) === V15_SHA256;
  pkg = bien ? await revisarPaquete(raw) : null;
  falla = bien ? "" : T.nostock;
  pinta();
});

// ------------------------------------------------------------------ instalar ---
const guard = (e) => { e.preventDefault(); e.returnValue = ""; };
$("go").addEventListener("click", async () => {
  if (!up) { midi(); return; }
  if (escribiendo || !pkg) return;
  escribiendo = true; aviso = "";                    // antes de esperar: un segundo toque no arranca otra
  clearTimeout(detectar.t);
  $("go").disabled = true; $("v15").disabled = true;
  if (buscando) await buscando;
  window.addEventListener("beforeunload", guard);
  $("dev").textContent = T.noquites; $("dev").className = "";
  $("bar").hidden = false;
  const total = Math.ceil(pkg.image.length / 512);
  const avance = (p) => { $("bar").value = p; $("go").textContent = T.va(Math.round(p)); };
  avance(0);
  try {
    const fin = await (dev && dev.ota ? up.continuar : up.instalar).call(up, pkg, (k, n) => {
      if (k === "revisa") avance(Math.min(8, n / 5));
      if (k === "escribe") avance(8 + Math.min(90, (n / total) * 90));
      if (k === "reinicio") { avance(99); $("dev").textContent = T.reinicia; }
    });
    log("arrancó con " + fin);
    if (fin === pkg.ident) { hecho = true; $("listo").innerHTML = T.listo; } else aviso = T.e.rechazado;
  } catch (e) {
    log((e.code || "") + ": " + e.message);
    aviso = T.e[e.code] || T.e.corte;
  }
  escribiendo = false;
  window.removeEventListener("beforeunload", guard);
  $("bar").hidden = true; $("v15").disabled = false;
  dev = null;
  pinta();
  detectar();
});

pinta();
preparar();
if (navigator.requestMIDIAccess) midi();
