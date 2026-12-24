# Bubba Machine 0.12 — Manual

Bubba Machine convierte el FM-1 en una groovebox al estilo de una MPC o una Maschine: cortas, tocas, secuencias y armas el tema en **seis canales**, cada uno con su máquina. T1 siempre es la batería **BR-8** y T6 el sampler **BP-1**; T2 a T5 eligen entre ocho más.

> Los nombres en MAYÚSCULAS salen así en la pantalla. La pantalla está en inglés; el español es un [paquete de idioma](#idioma-de-la-pantalla).

> **Si vienes de la 0.10 o de una anterior:** el primer arranque borra **una vez** los patrones y escenas guardados y escribe nueve de fábrica. Las tomas, tus sonidos y los ajustes se quedan. Hasta la v1, cualquier actualización puede borrar lo guardado.

## En cinco minutos

1. Prende el FM-1 y pulsa **PLAY**: suena el patrón 1.
2. En HOME, toca las **blancas 1 a 9** para cambiar de patrón. Si está sonando, el cambio entra al terminar el compás.
3. Toca las **blancas 11 a 16** para callar o prender los canales T1 a T6.
4. Toca una **negra de la 1 a la 6** para entrar a una máquina. Todo el FM-1 pasa a ser ese instrumento. **HOME** te regresa.
5. Dentro de un sinte, pulsa **SCL** dos veces: cada blanca es ahora un acorde de la escala.
6. Pulsa **REC** y toca. Pulsa **SEQ** para ver y editar lo que grabaste.

## Las reglas

- **Un botón de menú** abre su página. El mismo botón otra vez abre la siguiente, en círculo.
- **HOME** siempre regresa al mezclador.
- **SELECT** elige en qué trabajas: el canal en HOME, el paso en SEQ, o la fila que mueven K1 a K4.
- **ALGORITHM** es el control principal: el tempo en HOME, el instrumento en la batería, el pad en el sampler, y el filtro o su equivalente en los sintes.
- **PRESETS** cambia el sonido: el kit, el preset o la toma.
- **Sostener 2 s:** HOME = SYSTEM, SAVE = guardado rápido, REC = borrar el canal.
- **Sostener GLO:** una guía rápida de la página donde estás.
- La parte de abajo de la pantalla nombra las 27 teclas y dice qué hacen las tres perillas grandes.

**Las luces** son solo blancas. Apagada = aquí no hay nada. Tenue = disponible. Media = tiene algo. Prendida = elegida o sonando. Parpadeo = por dónde va, o algo que espera para entrar.

## HOME: el mezclador

![HOME: el mezclador de los seis canales](../assets/screens/00-home.png)

| Teclas | Qué hacen |
|---|---|
| **Blancas 1-9** | Patrones 01-09 |
| **Blancas 11-16** | Callan T1-T6. Sostener = solo |
| **Negras 1-6** | Entran a T1-T6. Sostener = solo elegirlo, para mezclarlo |
| **Negras 8-11** | Escenas A-D |

**K1 a K4** son del canal elegido: VOLUME, FILTER (izquierda quita agudos, derecha quita graves), DELAY y REVERB.

**HOME otra vez** recorre tres vistas:

- **MIXER.**
- **PATTERNS:** los nueve patrones con las máquinas que usa cada uno, y las escenas.
- **MORPH A-B:** K1 y K2 guardan dos ajustes del sonido, K4 pasa de uno al otro y K3 es un filtro para toda la mezcla.

![PATTERNS](../assets/screens/60-home-patterns.png)

**REC en HOME** entra a la máquina y graba ahí. La batería graba sin salir de HOME.

### Escenas

Una escena guarda qué canales y qué sonidos de la batería y de los pads están callados. Cada patrón tiene cuatro.

- **Toca una escena vacía** para guardar los silencios de ahora.
- **Toca una guardada** para lanzarla en el siguiente compás.
- **Sostén una escena 3 s** para borrarla.
- La escena **B** viene con todo callado: toca B para cortar la mezcla y A para regresarla.

### GLO: toda la máquina

GLO en HOME abre cuatro páginas:

| Página | Perillas |
|---|---|
| **SELECT MACHINE** | SELECT = canal, ALGORITHM = máquina. Quédate 2 s en una para cargarla |
| **TEMPO AND SCALE** | SWING, SCALE, ROOT, TRANSP |
| **MASTER FX** | DLY TIME, DLY FDBK, REV SIZE, REV MIX |
| **TAPE AND COMP** | TAPE WOW, TAPE TONE, COMP, LEVELER |

**BUNO-6, BITTAL y BX-7 son pesadas:** cada una cabe en un solo canal, y suenan dos a la vez como máximo. Las demás se pueden repetir.

## El secuenciador

La batería, el sampler y los sintes usan las mismas teclas: **las blancas son los 16 pasos y las negras eligen qué va en ellos.**

### Pasos en los sintes (SEQ)

![Pasos con acordes](../assets/screens/87-chord-steps.png)

| Teclas | Qué hacen |
|---|---|
| **Blancas 1-16** | Ponen o quitan el paso |
| **Negras 1-8** | La nota de la escala, o el acorde si CHORDS está puesto. OCT cambia la octava (o muestra los acordes 9 a 16) |
| **Negras 9-10** | Compás anterior / siguiente |
| **Negra 11** | Qué hacen las blancas: STEP, ACCENT o GLIDE |

- **Sostén un paso y toca una negra** para sumar o quitar una nota, hasta cuatro, o para cambiar su acorde.
- **K1 a K4:** NOTE (o CHORD), ACCENT, LENGTH y GLIDE del paso donde está el cursor.

### Los 16 cuadros (SEQ otra vez)

![STEP BOXES](../assets/screens/87-boxes.png)

| Perilla | Qué hace |
|---|---|
| **CHANCE** | Qué tan seguido suena el paso. Un acorde suena completo o no suena |
| **REPEAT** | De X1 a X4 dentro del paso |
| **NUDGE** | Lo adelanta o lo atrasa. En medio, ON GRID |
| **LENGTH** | Cuánto dura |

Con la negra 11, las blancas ponen REPEAT o CHANCE.

### Loop (SEQ una tercera vez)

Blancas = el largo exacto. Negras: 1 UNDO, 2 REDO, 3 KEEP, 4 X2, 5 /2, 6 CLEAR, 7 a 10 = de 1 a 4 compases. Perillas: LENGTH, SPEED, QUANT y COUNT IN.

- **KEEP** escribe lo que acabas de tocar, aunque no estuvieras grabando.
- Cada canal tiene su propio largo (de 1 a 64 pasos) y su propia velocidad.

### Grabar

- **En un canal vacío** el loop crece compás por compás, hasta cuatro, y REC lo cierra. Menos de medio compás se descarta.
- **En un canal con notas** el largo no cambia y grabas encima. UNDO quita solo la última vuelta.
- **Parado,** REC espera tu primera nota, que será el paso 1.
- **QUANT** dice cuánto se corrige tu tiempo. **COUNT IN** da un compás de clicks cuando grabas desde PLAY.
- **REC sostenido 2 s** borra el canal.

## Acordes (SCL otra vez)

![CHORDS](../assets/screens/87-chords.png)

En BX-7, BITTAL, BUNO-6, CUERDA, MODAL y PIANO, **SCL** abre KEYS y **SCL otra vez** abre CHORDS. La última que abriste decide qué tocan las teclas.

- **Blancas 1-16:** dieciséis acordes de tu escala.
- **Sostén una negra de la 1 a la 5:** tríada, séptima, novena, SUS2 o SUS4. **Sostén la 6 o la 7:** primera o segunda inversión.
- **Negras 9-11:** el juego de acordes: DIATONIC, PROGRESS o NEO SOUL.
- **K1 a K4:** BANK, INVERT, ROOT y SCALE.

KEYS tiene SCALE, ROOT, TRANSP y LATCH.

## BR-8: la batería

![El secuenciador de la BR-8](../assets/screens/02-seq-tr.png)

Dieciséis instrumentos modelados. Las **negras 1 a 8** eligen el instrumento y OCT cambia entre 1-8 y 9-16.

| Botón | Página |
|---|---|
| **SEQ** | Los pasos. Sostén uno: K1 = acento o nota fantasma, K2 = repeticiones. Negra 11 = REPEAT |
| **SEQ otra vez** | LOOP, y después LENGTH AND SPEED, donde cada sonido conserva su propio largo |
| **EDIT** | El golpe y el instrumento: TUNE, DECAY, TONE, y MODEL, LEVEL, CHOKE |
| **ENV** | SOUND A, SOUND B y el MORPH entre los dos |
| **LFO** | Acentos y notas fantasma |
| **ARP** | EUCLID: reparte los golpes en el compás, y rellenos |
| **SCL** | MUTE SOUNDS, con las blancas |
| **FX** | VOLUME, FILTER, DELAY, REVERB |
| **GLO** | KIT, SPEED, MIDI CH, MIDI OUT |

## BP-1: el sampler

![BP-1: la toma cortada en pads](../assets/screens/92-slicer-sample.png)

Dieciséis pads. Cada uno es un pedazo de una toma, con su inicio, su largo y su sonido.

1. **Consigue una toma.** Carga audio desde [Control](#control), o graba lo que está sonando en Bubba: EDIT dos veces abre SAMPLE y la **negra 11** empieza en el siguiente compás. **REC + un pad** graba directo en ese pad.
2. **Córtala.** La negra 1 corta en los golpes, la 2 en 8 partes y la 3 en 16. También **escribe la secuencia** que toca la toma completa. O pulsa la negra 6 y toca las blancas mientras suena.
3. **Tócala** y programa la rejilla con SEQ, igual que la batería.

| Botón | Página |
|---|---|
| **EDIT** | PAD: START, LENGTH, PITCH, MODE; segunda fila ZOOM, LEVEL, REVERSE, TEMPO |
| **EDIT otra vez** | SAMPLE: BARS, START (NEXT BAR u HOLD PAD), CUT, SENS |
| **ENV** | ATTACK, RELEASE, LOOP IN, LOOP OUT |
| **GLO** | TAKES: las ocho tomas y la memoria libre. La negra 11 borra una |

La **negra 4** copia un pad, la **5** lo pega y la **9** deshace el último cambio del pad. **MODE:** ONESHOT suena completo, KEY mientras sostienes, THRU sigue por la toma y LOOP repite.

- **BP-1 graba la mezcla de Bubba.** El audio de fuera entra por Control.
- Una toma nueva se puede tocar cuando paras.
- Hasta 8 tomas. Grabadas en el FM-1: unos 4 s cada una. Cargadas desde Control: 3 s cada una y 6 s en total.

## Los sintes

Comparten SEQ, SCL, ARP, FX y GLO. EDIT, ENV y LFO cambian en cada máquina.

| Máquina | Qué es | EDIT |
|---|---|---|
| **BB-303** | Bajo ácido, por la TB-303. Una nota a la vez | CUTOFF, RESO, ENV MOD, DECAY; TUNING, WAVE, SLIDE, VOLUME |
| **B-MINI** | Bajos y solos, por el Minimoog | OSC, MIXER, FILTER, LOUD |
| **BX-7** | FM de seis operadores, por la DX7 | VOICE, el operador, SCALING y CURVES, PITCH ENVELOPE. Las negras 1 a 6 eligen el operador |
| **BITTAL** | Tablas de onda | OSC 1, OSC 2, FILTER, VOICE |
| **BUNO-6** | Polifónico con chorus, por el Juno-6 | DCO, VCF, VCA |
| **CUERDA** | Cuerdas por modelado físico | BRIGHT, DAMP, STRUCT, BOW; EXCITER, POS, BODY, GLIDE |
| **MODAL** | Barras y campanas por modelado físico | BRIGHT, DAMP, STRUCT, POS; EXCITER, DENS, STIFF, MODES |
| **PIANO** | Ondas calculadas de un Steinway, 8 voces | BRIGHT, DECAY, HAMMER, DETUNE; BODY, TOUCH, DAMPER, PEDAL |

![BB-303](../assets/screens/81-b303-panel.png) ![B-MINI](../assets/screens/83-bmini-filter.png) ![BX-7](../assets/screens/80-bx7-main.png) ![BITTAL](../assets/screens/85-bittal-osc1.png)

![BUNO-6](../assets/screens/84-buno-dco.png) ![CUERDA](../assets/screens/70-string-main.png) ![MODAL](../assets/screens/70-modal-main.png) ![PIANO](../assets/screens/70-piano-main.png)

- **ARP:** MODE, OCTAVE, RATE y GATE. LATCH está en SCL.
- **FX:** la primera fila son los efectos de la máquina (DRIVE en 0 = apagado); la segunda, VOLUME, FILTER, DELAY y REVERB. En la BX-7 es una cadena de seis efectos: SELECT elige uno, y si sostienes OCT mientras giras SELECT lo mueves de lugar.
- **LFO:** primero AMOUNT. Su última página es **MOTION**: cuatro movimientos escritos paso por paso, o grabados en vivo con REC y PLAY.
- **GLO, CHANNEL SETUP:** MACHINE (quédate 2 s para cargarla), MIDI CH, MIDI OUT y RESET.
- **OCT - y + juntos** regresan la octava a 0.

## Guardar

**El autoguardado está apagado: lo que cambias se queda cuando guardas o cambias de patrón.**

- **SAVE sostenido 2 s** guarda de inmediato. **SAVE** abre una pantalla con SAVE, SAVE AS y CLEAR PATTERN: SELECT elige y SAVE lo hace.
- **Cambiar de patrón** guarda lo que cambiaste en el que dejas, menos los silencios que tocaste en vivo. Para esos, usa SAVE.
- **Si está sonando, el guardado espera a que pares.** Para antes de apagar el FM-1.

## Patrones de fábrica

| Patrón | Qué es |
|---|---|
| **01-03** | *Around the World*, transcrita para las máquinas: intro, verso y estribillo. No incluye la voz |
| **04** | Acid Techno |
| **05** | Synthwave |
| **06** | Electro FM |
| **07** | Wavetable Dub |
| **08** | Physical Acoustic |
| **09** | Deep House |

Del 04 al 09 son originales.

## Sistema (HOME 2 s)

![SYSTEM](../assets/screens/25-system-en.png)

SELECT elige la fila y ALGORITHM la cambia: CLOCK (interno o externo), SYNC OUT, IDLE LEDS, LANGUAGE, THEME (NEON, STUDIO, AMBER, DAYLIGHT), CPU CLOCK, MIDI PC, MIDI LEARN, TWO CORES y VERSION.

## MIDI

- **Entrada:** cada canal escucha en su MIDI CH. De fábrica: 1 = BR-8 (T1), 2 = BP-1 (T6), 3 = T2, 4 = T3, 5 = T5, 6 = T4.
- **Salida:** el reloj, y las notas de cada canal que tenga MIDI OUT prendido.
- **Reloj externo:** PLAY espera el reloj.
- **MIDI PC** cambia de patrón con Program Change. **MIDI LEARN** asigna controladores.

## Control

[Control](../web/control.html) maneja el FM-1 desde Chrome o Edge, por USB:

- **TOMAS:** carga audio, recórtalo y escúchalo como lo va a tocar el FM-1.
- **SONIDOS:** presets de Vital para B-MINI, BITTAL y BUNO-6.
- **IDIOMA de la pantalla.**
- **DEVICE:** la memoria, el registro, y un **respaldo** completo (`.bmbak`) que puedes restaurar. Necesita la 0.12 en el FM-1; la 0.10 no puede hacerlo.

Los cambios esperan hasta que pulsas **Mandar al FM-1**, con el FM-1 parado.

## Idioma de la pantalla

Carga el español desde Control y préndelo en SYSTEM › LANGUAGE. Actualizar el firmware no lo borra.

Para traducir Bubba, copia `lang/plantilla.txt` a `lang/<código>.txt`, escribe cada frase debajo de la original y corre `py -3 tools/gen_lang.py`. La letra del FM-1 no tiene acentos. Lo que no traduzcas sale en inglés.
