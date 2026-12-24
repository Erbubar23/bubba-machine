# Bubba Machine 0.12 — Manual

Bubba Machine turns the FM-1 into a groovebox in the spirit of an MPC or a Maschine: you chop, play, sequence and build the track on **six tracks**, each with its own machine. T1 is always the **BR-8** drums and T6 the **BP-1** sampler; T2 to T5 pick among eight more.

> Names in CAPITALS appear on screen exactly like that. The screen is in English; Spanish is a [language pack](#screen-language).

> **Coming from 0.10 or older:** the first start erases the saved patterns and scenes **once** and writes nine factory patterns. Takes, your own sounds and the settings are kept. Until v1 any update may erase what you saved.

## Five minutes

1. Switch on and press **PLAY**: pattern 1 plays.
2. On HOME, tap the **white keys 1-9** to change pattern. While playing, the change lands at the end of the bar.
3. Tap the **white keys 11-16** to mute and unmute tracks T1 to T6.
4. Tap a **black key 1-6** to enter a machine. The whole FM-1 is now that instrument. **HOME** takes you back.
5. Inside a synth, press **SCL** twice: every white key is now a chord of the scale.
6. Press **REC** and play. Press **SEQ** to see and edit what you recorded.

## The rules

- **A menu button** opens its page. The same button again opens the next page, in a circle.
- **HOME** always goes back to the mixer.
- **SELECT** picks what you are working on: the track on HOME, the step on SEQ, or the row that K1-K4 move.
- **ALGORITHM** is the main control: the tempo on HOME, the instrument on the drums, the pad on the sampler, the filter or its equivalent on the synths.
- **PRESETS** changes the sound: the kit, the preset or the take.
- **Hold 2 s:** HOME = SYSTEM, SAVE = quick save, REC = clear the track.
- **Hold GLO:** a quick guide for the page you are on.
- The bottom of the screen names the 27 keys and says what the three big knobs do.

**The lights** are white only. Off = nothing here. Dim = available. Medium = has something. On = selected or sounding. Blink = the playhead, or something waiting to start.

## HOME: the mixer

![HOME: the six-track mixer](../../assets/screens/00-home.png)

| Keys | What they do |
|---|---|
| **White 1-9** | Patterns 01-09 |
| **White 11-16** | Mute T1-T6. Hold = solo |
| **Black 1-6** | Enter T1-T6. Hold = only select it, to mix it |
| **Black 8-11** | Scenes A-D |

**K1-K4** are the selected track: VOLUME, FILTER (left low-pass, right high-pass), DELAY and REVERB.

**HOME again** goes through three views:

- **MIXER.**
- **PATTERNS:** the nine patterns with the machines each one uses, and the scenes.
- **MORPH A-B:** K1 and K2 store two settings of the sound, K4 glides from one to the other and K3 is a filter for the whole mix.

![PATTERNS](../../assets/screens/60-home-patterns.png)

**REC on HOME** enters the machine and records there. The drums record without leaving HOME.

### Scenes

A scene stores which tracks and which drum and pad sounds are muted. Each pattern has four.

- **Tap an empty scene** to store the mutes of now.
- **Tap a stored scene** to launch it on the next bar.
- **Hold a scene 3 s** to delete it.
- Scene **B** comes with everything muted: tap B to drop the whole mix, and A to bring it back.

### GLO: the whole machine

GLO on HOME opens four pages:

| Page | Knobs |
|---|---|
| **SELECT MACHINE** | SELECT = track, ALGORITHM = machine. Stay on one for 2 s to load it |
| **TEMPO AND SCALE** | SWING, SCALE, ROOT, TRANSP |
| **MASTER FX** | DLY TIME, DLY FDBK, REV SIZE, REV MIX |
| **TAPE AND COMP** | TAPE WOW, TAPE TONE, COMP, LEVELER |

**BUNO-6, BITTAL and BX-7 are heavy:** each fits on one track, and at most two of them play at once. The others can repeat.

## The sequencer

The drums, the sampler and the synths all use the same keys: **the white keys are the 16 steps, the black keys pick what goes in them.**

### Steps on the synths (SEQ)

![Steps with chords](../../assets/screens/87-chord-steps.png)

| Keys | What they do |
|---|---|
| **White 1-16** | Set or clear the step |
| **Black 1-8** | The note of the scale, or the chord when CHORDS is on. OCT changes the octave (or shows chords 9-16) |
| **Black 9-10** | Previous / next bar |
| **Black 11** | What the white keys do: STEP, ACCENT or GLIDE |

- **Hold a step and tap a black key** to add or remove a note, up to four, or to change its chord.
- **K1-K4:** NOTE (or CHORD), ACCENT, LENGTH and GLIDE of the step under the cursor.

### Step boxes (SEQ again)

![Step boxes](../../assets/screens/87-boxes.png)

| Knob | What it does |
|---|---|
| **CHANCE** | How often the step plays. A chord plays whole or not at all |
| **REPEAT** | X1 to X4 inside the step |
| **NUDGE** | Early or late. In the middle, ON GRID |
| **LENGTH** | How long it lasts |

Black 11 makes the white keys set REPEAT or CHANCE.

### Loop (SEQ a third time)

White keys = the exact length. Black keys: 1 UNDO, 2 REDO, 3 KEEP, 4 X2, 5 /2, 6 CLEAR, 7-10 = 1 to 4 bars. Knobs: LENGTH, SPEED, QUANT and COUNT IN.

- **KEEP** writes what you just played, even if you were not recording.
- Every track has its own length (1 to 64 steps) and its own speed.

### Recording

- **On an empty track** the loop grows bar by bar, up to four, and REC closes it. Less than half a bar is dropped.
- **On a track with notes** the length stays and you overdub. UNDO takes back only the last time around.
- **Stopped,** REC waits for your first note, which becomes step 1.
- **QUANT** says how much your timing is corrected. **COUNT IN** gives one bar of clicks when you record from PLAY.
- **REC held 2 s** clears the track.

## Chords (SCL again)

![Chords](../../assets/screens/87-chords.png)

On BX-7, BITTAL, BUNO-6, CUERDA, MODAL and PIANO, **SCL** opens KEYS and **SCL again** opens CHORDS. The last one you opened decides what the keys play.

- **White 1-16:** sixteen chords of your scale.
- **Hold black 1-5:** triad, 7th, 9th, SUS2 or SUS4. **Hold 6-7:** first or second inversion.
- **Black 9-11:** the bank: DIATONIC, PROGRESS or NEO SOUL.
- **K1-K4:** BANK, INVERT, ROOT and SCALE.

KEYS has SCALE, ROOT, TRANSP and LATCH.

## BR-8: drums

![The BR-8 sequencer](../../assets/screens/02-seq-tr.png)

Sixteen modeled instruments. **Black 1-8** pick the instrument and OCT switches between 1-8 and 9-16.

| Button | Page |
|---|---|
| **SEQ** | The steps. Hold a step: K1 = accent or ghost note, K2 = repeats. Black 11 = REPEAT |
| **SEQ again** | LOOP, then LENGTH AND SPEED, where each sound keeps its own length |
| **EDIT** | The hit and the instrument: TUNE, DECAY, TONE, and MODEL, LEVEL, CHOKE |
| **ENV** | SOUND A, SOUND B and the MORPH between them |
| **LFO** | Accents and ghost notes |
| **ARP** | EUCLID: spreads hits evenly over the bar, and fills |
| **SCL** | MUTE SOUNDS, with the white keys |
| **FX** | VOLUME, FILTER, DELAY, REVERB |
| **GLO** | KIT, SPEED, MIDI CH, MIDI OUT |

## BP-1: the sampler

![BP-1: the take cut into pads](../../assets/screens/92-slicer-sample.png)

Sixteen pads, each a piece of a take with its own start, length and sound.

1. **Get a take.** Load audio from [Control](#control), or sample what Bubba is playing: EDIT twice opens SAMPLE, and **black 11** starts it on the next bar. **REC + a pad** samples straight onto that pad.
2. **Cut it.** Black 1 cuts on the hits, 2 into 8 and 3 into 16 equal parts. It also **writes the sequence** that plays the take back. Or press black 6 and tap the white keys while it plays.
3. **Play it** and program the grid with SEQ, as on the drums.

| Button | Page |
|---|---|
| **EDIT** | PAD: START, LENGTH, PITCH, MODE; second row ZOOM, LEVEL, REVERSE, TEMPO |
| **EDIT again** | SAMPLE: BARS, START (NEXT BAR or HOLD PAD), CUT, SENS |
| **ENV** | ATTACK, RELEASE, LOOP IN, LOOP OUT |
| **GLO** | TAKES: the eight takes and the free memory. Black 11 deletes one |

**Black 4** copies a pad, **5** pastes it and **9** undoes the last pad edit. **MODE:** ONESHOT plays whole, KEY plays while you hold, THRU keeps going through the take, LOOP repeats.

- **BP-1 samples Bubba's own mix.** Outside audio comes in through Control.
- A new take is ready to play once you stop.
- Up to 8 takes. Recorded on the FM-1: about 4 s each. Loaded from Control: 3 s each, 6 s in total.

## The synths

They share SEQ, SCL, ARP, FX and GLO. EDIT, ENV and LFO change with each machine.

| Machine | What it is | EDIT |
|---|---|---|
| **BB-303** | Acid bass, after the TB-303. One note at a time | CUTOFF, RESO, ENV MOD, DECAY; TUNING, WAVE, SLIDE, VOLUME |
| **B-MINI** | Bass and lead, after the Minimoog | OSC, MIXER, FILTER, LOUD |
| **BX-7** | Six-operator FM, after the DX7 | VOICE, the operator, SCALING and CURVES, PITCH ENVELOPE. Black 1-6 pick the operator |
| **BITTAL** | Wavetables | OSC 1, OSC 2, FILTER, VOICE |
| **BUNO-6** | Polysynth with chorus, after the Juno-6 | DCO, VCF, VCA |
| **CUERDA** | Physically modeled strings | BRIGHT, DAMP, STRUCT, BOW; EXCITER, POS, BODY, GLIDE |
| **MODAL** | Physically modeled bars and bells | BRIGHT, DAMP, STRUCT, POS; EXCITER, DENS, STIFF, MODES |
| **PIANO** | Waves computed from a Steinway, 8 voices | BRIGHT, DECAY, HAMMER, DETUNE; BODY, TOUCH, DAMPER, PEDAL |

![BB-303](../../assets/screens/81-b303-panel.png) ![B-MINI](../../assets/screens/83-bmini-filter.png) ![BX-7](../../assets/screens/80-bx7-main.png) ![BITTAL](../../assets/screens/85-bittal-osc1.png)

![BUNO-6](../../assets/screens/84-buno-dco.png) ![CUERDA](../../assets/screens/70-string-main.png) ![MODAL](../../assets/screens/70-modal-main.png) ![PIANO](../../assets/screens/70-piano-main.png)

- **ARP:** MODE, OCTAVE, RATE and GATE. LATCH is on SCL.
- **FX:** the first row is the machine's own effects (DRIVE at 0 = off); the second is VOLUME, FILTER, DELAY and REVERB. On the BX-7 it is a chain of six effects: SELECT picks one, and holding OCT while you turn SELECT moves it.
- **LFO:** AMOUNT first. Its last page is **MOTION**: four movements written step by step, or recorded live with REC and PLAY.
- **GLO, CHANNEL SETUP:** MACHINE (stay 2 s to load it), MIDI CH, MIDI OUT and RESET.
- **OCT - and + together** set the octave back to 0.

## Saving

**Autosave is off: what you change is kept when you save it or change pattern.**

- **SAVE held 2 s** saves right away. **SAVE** opens a screen with SAVE, SAVE AS and CLEAR PATTERN: SELECT picks one and SAVE runs it.
- **Changing pattern** saves what you changed in the one you leave, except mutes you tapped live. For those, use SAVE.
- **While playing, saving waits until you stop.** Stop before you switch the FM-1 off.

## Factory patterns

| Pattern | What it is |
|---|---|
| **01-03** | *Around the World*, transcribed for the machines: intro, verse and chorus. The vocal is not included |
| **04** | Acid Techno |
| **05** | Synthwave |
| **06** | Electro FM |
| **07** | Wavetable Dub |
| **08** | Physical Acoustic |
| **09** | Deep House |

04 to 09 are original.

## System (HOME 2 s)

![SYSTEM](../../assets/screens/25-system-en.png)

SELECT picks the row and ALGORITHM changes it: CLOCK (internal or external), SYNC OUT, IDLE LEDS, LANGUAGE, THEME (NEON, STUDIO, AMBER, DAYLIGHT), CPU CLOCK, MIDI PC, MIDI LEARN, TWO CORES and VERSION.

## MIDI

- **Input:** each track listens on its MIDI CH. From the factory: 1 = BR-8 (T1), 2 = BP-1 (T6), 3 = T2, 4 = T3, 5 = T5, 6 = T4.
- **Output:** the clock, and the notes of every track with MIDI OUT on.
- **External clock:** PLAY waits for the clock.
- **MIDI PC** changes pattern with Program Change. **MIDI LEARN** assigns controllers.

## Control

[Control](../../web/control.html) manages the FM-1 from Chrome or Edge over USB:

- **TAKES:** load audio, trim it and hear it as the FM-1 will play it.
- **SOUNDS:** Vital presets for B-MINI, BITTAL and BUNO-6.
- **SCREEN LANGUAGE.**
- **DEVICE:** the memory, the log, and a full **backup** (`.bmbak`) you can restore. It needs 0.12 on the FM-1; 0.10 cannot make one.

Changes wait until you press **Send to FM-1**, with the FM-1 stopped.

## Screen language

Load Spanish from Control and switch it on in SYSTEM › LANGUAGE. A firmware update does not erase it.

To translate Bubba, copy `lang/plantilla.txt` to `lang/<code>.txt`, write each phrase below the original and run `py -3 tools/gen_lang.py`. The FM-1 font has no accents. What you leave out stays in English.
