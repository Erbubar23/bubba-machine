# Instalar Bubba Machine

## Estado actual: beta (0.12.0-beta)

Bubba Machine es una **beta**. Corre en el FM-1 del autor, el único donde se ha probado. No se ha probado en los FM-1 nuevos con flash `UC25HQ80`.

> **Si vienes de la 0.10 o de una anterior, el primer arranque borra tus patrones y escenas guardados**, y la 0.10 no permite respaldarlos. Las tomas, los sonidos y los ajustes se quedan. Si un patrón te importa, grábalo antes por la salida de audio.
>
> Desde la 0.12, haz un respaldo antes de actualizar: [Control](../web/control.html) › DEVICE › **Respaldo completo (.bmbak)**.

Cada versión también se publica como `bubba-machine-<versión>.fwsc` en las [releases de GitHub](https://github.com/Erbubar23/bubba-machine/releases), para los instaladores que usan ese paquete (como el [FM-1 Firmware Hub](https://fm1.designburgapps.com/)).

Si no quieres arriesgar tu FM-1, usa el emulador (abajo): corre el mismo código.

## Mientras tanto: el emulador

1. Abre el [emulador](https://erbubar23.github.io/bubba-machine/emulador.html) en Chrome o Edge.
2. Pulsa **Encender**. Arranca con una demo.
3. Con el teclado de la computadora:
   - **Espacio** es PLAY, **Enter** es REC y **Shift** es HOME (el modificador: un toque regresa al mezclador).
   - Los números **1-9 y 0** son HOME, SEQ, EDIT, ENV, FX, SCL, ARP, SAVE, LFO y GLO, y las **flechas** son OCT− y OCT+.
   - Las filas **Z-/** y **Q-P** tocan las teclas del FM-1.
   - La **rueda del mouse** sobre una perilla la gira.
4. En **Sampler y memoria** puedes cargar un WAV de hasta 3 s como toma nueva.

El emulador corre el mismo código C que el aparato.

## Cómo se instala

Necesitas una computadora con **Chrome o Edge** y un **cable USB de datos**.

1. Conecta el FM-1 por USB y préndelo.
2. Abre el **[instalador](https://erbubar23.github.io/bubba-machine/instalar.html)** y permite el MIDI.
3. Pulsa **Instalar**. No desconectes hasta que diga «Listo».

El instalador solo instala. El español, las tomas, los sonidos y los respaldos están en [Control](../web/control.html).

Si dice que otro programa usa el FM-1, cierra el DAW, M-UPGRADE u otra pestaña con un instalador, y vuelve a conectar el cable.

**Desde una copia del repositorio:** `py -3 tools/fm1/servir.py` abre el mismo instalador en `http://localhost:8765/instalar.html` con la versión que compilaste.

Cómo funciona por dentro:

- El firmware que corre prepara el **cargador de actualización oficial de M-VAVE** y reinicia en él.
- Ese cargador escribe el programa nuevo.
- El arranque del chip y los datos del aparato (por encima de `0xED000`) no se tocan.
- El paquete se niega a instalarse si el arranque del aparato no es idéntico al del archivo.

## Volver al firmware de fábrica

**Hazlo siempre antes de instalar otro firmware:** algunos instaladores ajenos no funcionan desde Bubba. Hay tres caminos, del más cómodo al de emergencia:

- **Desde la página [Volver al firmware de fábrica](https://erbubar23.github.io/bubba-machine/instalar.html?fabrica)**: descarga el archivo de M-VAVE, elígelo y pulsa el botón. La página comprueba que sea el correcto.
- **Con M-UPGRADE**, el actualizador oficial de M-VAVE. Bubba Machine se presenta como la versión 3 del FM-1 y habla el mismo protocolo, así que M-UPGRADE ofrece la V15. Varios usuarios lo han confirmado en Windows.
- **Desde X0X o su modo seguro**, con su propio instalador.

## Si algo sale mal

- **Se cortó la instalación** (el FM-1 aparece como «ota-FM-1»): vuelve a conectarlo con el instalador abierto: el botón cambia a **Continuar la instalación**. El FM-1 se queda en ese modo hasta terminar.
- **Modo seguro:** si Bubba Machine no llega a arrancar bien dos veces seguidas, arranca sin sonido y con el USB activo, para reinstalar o volver al de fábrica. También se entra prendiéndolo con OCT− y OCT+ apretados.
- **Modo del chip:** después de cuatro arranques fallidos, o con OCT− y OCT+ juntos 5 s, el FM-1 entra en el modo de actualización propio del chip y no aparece como MIDI. Desde una consola de Windows **abierta como administrador**:

  ```
  py -3 tools/fm1/rescate.py respaldo
  py -3 tools/fm1/rescate.py restaurar FM-1.fwsc
  ```

  Siempre guarda primero un respaldo completo de la flash. Después solo escribe la zona del programa, y comprueba lo escrito.
- **Nada de lo anterior responde:** queda el *FM-1 Transporter*, una placa RP2040 conectada a las líneas USB.

## Seguridad

Instalar firmware no oficial **puede dejar tu FM-1 inservible** y probablemente anula la garantía. Este software se entrega sin garantía (ver [licencia](../LICENSE), secciones 15 y 16). Mientras el [registro de cambios](../CHANGELOG.md) no marque una versión como **probada en hardware**, es una prueba.
