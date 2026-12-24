<p align="center"><img src="web/img/og.png" alt="Bubba Machine: seis canales, diez máquinas y dieciséis pads para el M-VAVE FM-1"></p>

<p align="center"><b>Convierte tu M-VAVE FM-1 en una groovebox al estilo de una MPC o una Maschine.</b><br>
Seis canales, diez máquinas y dieciséis pads. Firmware libre, escrito desde cero.</p>

<p align="center">
<a href="https://erbubar23.github.io/bubba-machine/">Sitio web</a> ·
<a href="https://erbubar23.github.io/bubba-machine/emulador.html">Probar en el navegador</a> ·
<a href="https://erbubar23.github.io/bubba-machine/instalar.html">Instalar</a> ·
<a href="docs/MANUAL.md">Manual</a> ·
<a href="CHANGELOG.md">Cambios</a> ·
<a href="#in-english">English</a>
</p>

<p align="center">
<img src="web/img/pad-br8.png" width="185" alt="BR-8">
<img src="web/img/pad-bp1.png" width="185" alt="BP-1">
<img src="web/img/pad-b303.png" width="185" alt="BB-303">
<img src="web/img/pad-bmini.png" width="185" alt="B-MINI">
<img src="web/img/pad-bx7.png" width="185" alt="BX-7">
<img src="web/img/pad-bittal.png" width="185" alt="BITTAL">
<img src="web/img/pad-buno.png" width="185" alt="BUNO-6">
<img src="web/img/pad-cuerda.png" width="185" alt="CUERDA">
<img src="web/img/pad-modal.png" width="185" alt="MODAL">
<img src="web/img/pad-piano.png" width="185" alt="PIANO">
<img src="web/img/pad-chords.png" width="185" alt="CHORDS">
<img src="web/img/pad-boxes.png" width="185" alt="STEP BOXES">
</p>

## Qué haces con ella

- **Cortar.** El sampler **BP-1** reparte una toma en 16 pads y escribe la secuencia que la reconstruye.
- **Tocar.** Dieciséis teclas blancas son dieciséis acordes de tu escala. Las negras los cambian a séptima, novena, sus o inversión.
- **Secuenciar.** Las blancas son los 16 pasos en todas las máquinas. Cada paso guarda su probabilidad, sus repeticiones, su adelanto y su largo.
- **Armar el tema.** Nueve patrones con cuatro escenas cada uno, mutes, un loop que crece mientras grabas y MORPH entre dos ajustes del sonido.

## Las diez máquinas

| Máquina | Qué es |
|---|---|
| **BR-8** | Batería con 16 instrumentos modelados, acentos, notas fantasma, euclidiano y dos sonidos por instrumento |
| **BP-1** | Sampler de 16 pads |
| **BB-303** | Bajo ácido, por la TB-303 |
| **B-MINI** | Bajos y solos, por el Minimoog |
| **BX-7** | FM de seis operadores y 32 algoritmos, por la DX7 |
| **BITTAL** | Tablas de onda; carga presets de Vital |
| **BUNO-6** | Polifónico con chorus, por el Juno-6 |
| **CUERDA** | Cuerdas por modelado físico |
| **MODAL** | Barras y campanas por modelado físico |
| **PIANO** | Ondas calculadas con las medidas de un Steinway |

T1 siempre es BR-8 y T6 siempre es BP-1. De T2 a T5 eliges.

**El sonido:** las máquinas y la mezcla corren a 44.1 kHz y 24 bits, en coma flotante, con delay de cinta, reverb, compresor y saturación con sobremuestreo. Todo se calcula en vivo; lo único grabado es lo que tú cortas. Ver [audio](docs/AUDIO.md).

## Instalar

1. **Pruébala primero** en el [emulador](https://erbubar23.github.io/bubba-machine/emulador.html): es el mismo código.
2. Conecta el FM-1 por USB y abre el [instalador](https://erbubar23.github.io/bubba-machine/instalar.html) en Chrome o Edge.
3. En [Control](https://erbubar23.github.io/bubba-machine/control.html) cargas audio, sonidos y el español, y haces respaldos.

**Antes de instalar, ten en cuenta que la 0.12.0-beta es una beta:**

- Se probó en un solo FM-1.
- **Si vienes de la 0.10 o de una anterior, el primer arranque borra tus patrones y escenas.** La 0.10 no permite respaldarlos. Las tomas, los sonidos y los ajustes se quedan.
- **Para pasar de Bubba a otro firmware, vuelve primero al de fábrica.** Algunos instaladores ajenos no funcionan desde Bubba ([#6](https://github.com/Erbubar23/bubba-machine/issues/6), [#13](https://github.com/Erbubar23/bubba-machine/issues/13)). [Cómo volver](docs/INSTALAR.md#volver-al-firmware-de-fábrica).
- No se ha probado en los FM-1 nuevos con flash `UC25HQ80`.

## Documentación

| | |
|---|---|
| [Manual](docs/MANUAL.md) | Cómo se toca |
| [Instalar](docs/INSTALAR.md) | Paso a paso, y cómo volver al de fábrica |
| [Cambios](CHANGELOG.md) | Qué trae cada versión |
| [Hoja de ruta](docs/HOJA_DE_RUTA.md) | Lo que sigue |
| [Desarrollo](docs/DESARROLLO.md) | Compilar y probar |
| [Audio](docs/AUDIO.md) | Calidad, carga y límites |
| [Contribuir](CONTRIBUTING.md) | Cómo ayudar |
| [Créditos](CREDITOS.md) | Bibliotecas, sonidos y marcas |

## Licencia

Bubba Machine es **software libre** bajo la [GNU General Public License v3.0 o posterior](LICENSE) (`GPL-3.0-or-later`). Puedes usarlo, estudiarlo, modificarlo y compartirlo; si distribuyes una versión modificada, tiene que seguir siendo libre y con su código fuente.

- **Todo el código es propio**, escrito desde cero. De la ingeniería inversa pública del FM-1 solo se usaron hechos de hardware (pines, tiempos, mapa de memoria). Ver [créditos](CREDITOS.md).
- **Los sonidos se calculan en vivo** (Plaits, msfa y modelos propios); el firmware no lleva audio grabado de terceros. Las ondas del `PIANO` se calculan con los armónicos medidos en un Steinway de la Universidad de Iowa. Los sonidos de fábrica de B-MINI y BITTAL salen de presets de Vital de la comunidad con licencia libre (CC0, Unlicense y GPL-3.0), con su crédito en [CREDITOS.md](CREDITOS.md).

M-VAVE, FM-1, MPC, Maschine y las demás máquinas mencionadas son marcas de sus dueños. Este proyecto no está afiliado a ellos ni respaldado por ellos. Instalar firmware no oficial puede dejar tu aparato inservible: es bajo tu propio riesgo.

---

## In English

**Bubba Machine turns the M-VAVE FM-1 into a groovebox in the spirit of an MPC or a Maschine:** six tracks, ten machines and sixteen pads. Free firmware (GPL-3.0-or-later), written from scratch in C99.

- **Chop** a take into 16 pads; the sampler writes the sequence that plays it back.
- **Play** sixteen chords of your scale from the white keys.
- **Sequence** every machine the same way, with chance, repeats, nudge and length on each step.
- **Build** the track with nine patterns, four scenes each, mutes and a morph between two settings of the sound.

[Website](https://erbubar23.github.io/bubba-machine/en/) · [Try it in your browser](https://erbubar23.github.io/bubba-machine/emulador.html?lang=en) · [Install](https://erbubar23.github.io/bubba-machine/instalar.html?lang=en) · [Manual](docs/en/MANUAL.md) · [Changelog](docs/en/CHANGELOG.md) · [Roadmap](docs/en/ROADMAP.md) · [Credits](docs/en/CREDITS.md)

**0.12.0-beta is a beta,** tested on a single FM-1:

- Coming from 0.10 or older, the first start erases your saved patterns and scenes, and 0.10 cannot back them up. Takes, sounds and settings are kept.
- To move from Bubba to another firmware, go back to the factory one first ([how](docs/en/INSTALL.md#back-to-the-factory-firmware)). Some other installers do not work from Bubba (#6, #13).
- Not tested on the newer FM-1 with `UC25HQ80` flash.

Issues and pull requests in English are welcome. M-VAVE, FM-1, MPC, Maschine and the other machines mentioned are trademarks of their owners; this project is not affiliated with or endorsed by them.
