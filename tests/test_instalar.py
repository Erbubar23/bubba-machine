# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Erbubar23
"""La página del instalador (web/instalar.html) contra un FM-1 simulado (tests/fm1_sim.mjs), en Chrome sin ventana.

  py -3 tests/test_instalar.py [carpeta de capturas]
"""
import concurrent.futures, functools, http.server, json, os, shutil, subprocess, sys, tempfile, threading, time, urllib.request

import websocket  # websocket-client
from test_control import CHROMES, ROOT, Callado, Pagina, libre

# modo: ota = quedó a medias · corta = se desconecta al escribir · nada = sin aparato · rechaza = otro arranque
SIM = '''navigator.requestMIDIAccess = async () => {
  const S = await import("/tests/fm1_sim.mjs"), U = await import("/web/fm1_update.js"), modo = %s;
  const v = (await (await fetch("/web/fm1/versiones.json")).json())[0];
  const p = await U.revisarPaquete(new Uint8Array(await (await fetch("/web/fm1/" + v.fwsc)).arrayBuffer()));
  const acc = new S.Acceso(), flash = S.flashDe(p), bueno = flash.slice();
  flash.fill(0x5A, 0x4000);
  if (modo === "rechaza") flash[0x200] ^= 1;
  const d = window.fm1 = new S.FM1(acc, flash); d.alVolver = p.ident; d.igual = () => bueno.every((b, i) => b === d.flash[i]);
  if (modo === "corta") d.cortarEn = 200 * 512;
  if (modo !== "nada") d.arrancar(modo === "ota" ? "ota" : "app", modo === "ota" ? "ota-FM-1_015" : "FM-1_015");
  return acc;
};'''


def caso(nombre, modo, pasos, query='', ancho=1000):
    dbg, port = libre(), libre()
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', port), functools.partial(Callado, directory=ROOT))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    prof = tempfile.mkdtemp()
    ch = subprocess.Popen([next(c for c in CHROMES if c and os.path.isfile(c)), '--headless=new', '--no-first-run', '--remote-allow-origins=*',
                           '--remote-debugging-port=%d' % dbg, '--user-data-dir=' + prof, 'about:blank'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(60):
            try:
                ws = next(t['webSocketDebuggerUrl'] for t in json.load(urllib.request.urlopen('http://127.0.0.1:%d/json' % dbg)) if t['type'] == 'page')
                break
            except (OSError, StopIteration):
                time.sleep(0.2)
        p = Pagina(ws)
        p.cmd('Page.addScriptToEvaluateOnNewDocument', source=SIM % json.dumps(modo))
        p.ir('http://127.0.0.1:%d/web/instalar.html%s' % (port, query), ancho)
        mal = []
        for expr, ms in pasos:
            if expr == CLIC:
                p.js(expr)
            elif not p.esperar(expr, ms):
                mal.append(expr + ' · se ve: ' + str(p.js('document.querySelector(".caja").innerText')))
        mal += [e for e in p.errores if '/local/FM-1.fwsc' not in e]
        if len(sys.argv) > 1:
            p.captura(os.path.join(sys.argv[1], 'instalar-%s.png' % nombre), ancho)
        print('%s %s%s' % ('MAL ' if mal else 'ok  ', nombre, ''.join('\n     ' + m for m in mal)), flush=True)
        return not mal
    finally:
        ch.terminate(); ch.wait(10); srv.shutdown()
        shutil.rmtree(prof, ignore_errors=True)


B, D, CLIC = 'document.getElementById("go")', 'document.getElementById("dev")', 'document.getElementById("go").click()'
LISTO = '!%s.disabled && ' % B
FIN = ['document.getElementById("listo").innerText.includes("Bubba Machine") && %s.className === "ok"' % D, 60000]
CASOS = [
    ('listo', 'app', [(LISTO + B + '.textContent.startsWith("Instalar Bubba Machine 0.") && ' + D + '.textContent === "FM-1 conectado."', 15000)]),
    ('instala', 'app', [(LISTO + 'true', 15000), (CLIC, 0), (CLIC, 0), (B + '.textContent.startsWith("Instalando")', 5000), tuple(FIN), ('fm1.igual()', 1000)]),
    ('corta', 'corta', [(LISTO + 'true', 15000), (CLIC, 0), (LISTO + B + '.textContent === "Continuar la instalación"', 40000), (CLIC, 0), tuple(FIN), ('fm1.igual()', 1000)]),
    ('medias-en', 'ota', [(LISTO + B + '.textContent === "Resume the install"', 15000), (CLIC, 0), tuple(FIN)], '?lang=en'),
    ('rechaza', 'rechaza', [(LISTO + 'true', 15000), (CLIC, 0), (D + '.textContent.includes("No se escribió nada") && fm1.escrito === 0', 40000)]),
    ('nada', 'nada', [(B + '.disabled && ' + D + '.textContent.includes("Conecta el FM-1")', 15000)], '', 390),
    ('fabrica', 'app', [(B + '.disabled && document.getElementById("v15").offsetParent && ' + B + '.textContent.includes("fábrica")', 15000)], '?fabrica'),
]

if __name__ == '__main__':
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        res = list(pool.map(lambda c: caso(*c), CASOS))
    print('todo bien' if all(res) else 'FALLAS')
    sys.exit(0 if all(res) else 1)
