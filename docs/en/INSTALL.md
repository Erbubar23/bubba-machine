# Installing Bubba Machine

## Current status: beta (0.12.0-beta)

Bubba Machine is a **beta**. It runs on the author's FM-1, the only one it has been tested on. It has not been tested on the newer FM-1 with `UC25HQ80` flash.

> **Coming from 0.10 or older, the first start erases your saved patterns and scenes**, and 0.10 cannot back them up. Takes, sounds and settings are kept. If a pattern matters to you, record it from the audio output first.
>
> From 0.12 on, make a backup before updating: [Control](../../web/control.html) › DEVICE › **Full backup (.bmbak)**.

Every version is also published as `bubba-machine-<version>.fwsc` in the [GitHub releases](https://github.com/Erbubar23/bubba-machine/releases), for installers that use that package (such as the [FM-1 Firmware Hub](https://fm1.designburgapps.com/)).

If you don't want to risk your FM-1, use the emulator (below): it runs the same code.

## Meanwhile: the emulator

1. Open the [emulator](https://erbubar23.github.io/bubba-machine/emulador.html?lang=en) in Chrome or Edge.
2. Press **Power on**. It starts with a demo.
3. With the computer keyboard:
   - **Space** is PLAY, **Enter** is REC and **Shift** is HOME (the modifier: a tap goes back to the mixer).
   - Numbers **1-9 and 0** are HOME, SEQ, EDIT, ENV, FX, SCL, ARP, SAVE, LFO and GLO, and the **arrows** are OCT− and OCT+.
   - The **Z-/** and **Q-P** rows play the FM-1 keys.
   - The **mouse wheel** over a knob turns it.
4. In **Sampler and memory** you can load a WAV of up to 3 s as a new take.

The emulator runs exactly the same C code as the device.

## How to install

You need a computer with **Chrome or Edge** and a **USB data cable**.

1. Connect the FM-1 over USB and switch it on.
2. Open the **[installer](https://erbubar23.github.io/bubba-machine/instalar.html?lang=en)** and allow MIDI.
3. Press **Install**. Don't unplug until it says "Done".

The installer only installs. Spanish, takes, sounds and backups are in [Control](../../web/control.html).

If it says another app is using the FM-1, close your DAW, M-UPGRADE or any other tab with an installer, and reconnect the cable.

**From a copy of the repository:** `py -3 tools/fm1/servir.py` opens the same installer at `http://localhost:8765/instalar.html` with the version you built.

How it works inside:

- The running firmware prepares **M-VAVE's official update loader** and restarts into it.
- That loader writes the new program.
- The chip's boot area and the device data (above `0xED000`) are not touched.
- The package refuses to install if the device's boot area is not identical to the file's.

## Back to the factory firmware

**Always do this before you install another firmware:** some other installers do not work from Bubba. There are three ways, from the easiest to the emergency one:

- **From the page [Back to the factory firmware](https://erbubar23.github.io/bubba-machine/instalar.html?lang=en&fabrica)**: download M-VAVE's file, choose it and press the button. The page checks that it is the right one.
- **With M-UPGRADE**, M-VAVE's official updater. Bubba Machine presents itself as FM-1 version 3 and speaks the same protocol, so M-UPGRADE offers V15. Several users have confirmed it on Windows.
- **From X0X or its safe mode**, with its own installer.

## If something goes wrong

- **The install was interrupted** (the FM-1 shows up as "ota-FM-1"): reconnect it with the installer open: the button changes to **Resume the install**. The FM-1 stays in that mode until it finishes.
- **Safe mode:** if Bubba Machine fails to start properly twice in a row, it starts with no sound and USB on, so you can reinstall or go back to the factory firmware. You also get there by switching it on with OCT− and OCT+ held.
- **Chip mode:** after four failed starts, or with OCT− and OCT+ held together for 5 s, the FM-1 enters the chip's own update mode and doesn't show up as MIDI. From a Windows console **run as administrator**:

  ```
  py -3 tools/fm1/rescate.py respaldo
  py -3 tools/fm1/rescate.py restaurar FM-1.fwsc
  ```

  It always saves a full flash backup first. Then it writes only the program area, and checks what it wrote.
- **Nothing above responds:** the *FM-1 Transporter* remains, an RP2040 board wired to the USB lines.

## Safety

Installing unofficial firmware **can brick your FM-1** and will probably void the warranty. This software comes with no warranty (see the [license](../../LICENSE), sections 15 and 16). Until the [changelog](CHANGELOG.md) marks a version as **tested on hardware**, it is a test.
