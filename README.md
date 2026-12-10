<img src="docs/img/logo.svg" width="72" align="right" alt="Kamerton logo">

# Kamerton — pocket vibration meter and tachometer for marine engineers

**English** · [Русский](README.ru.md)

Free firmware for the M5StickS3 and the Cardputer ADV. These are two different devices: the stick checks pumps and machinery (vibration, speed), the Cardputer watches the ship’s Wi-Fi network. Both have the sound meter and the Bridge. The stick is fixed to the bearing housing,
measures vibration and computes the spectrum and the figures. Charts are shown on a phone in the browser, no app needed.

Made free of charge, as a gift to marine engineers. Questions and ideas: [Issues](../../issues).

**Install from the browser:** https://chemobook.github.io/Kamerton/ (Chrome or Edge, USB cable, no software).
Short FAQ (Russian): [docs/Kamerton-FAQ.pdf](docs/Kamerton-FAQ.pdf).

<img src="docs/img/stick-en-0.png" width="48%" alt="Vibration meter screen"> <img src="docs/img/stick-en-12.png" width="48%" alt="Bridge screen: heel and trim">

## What works on which

| | M5StickS3 | Cardputer ADV |
|---|:---:|:---:|
| Vibration meter: ISO 10816, spectrum, three axes | ✓ | — |
| Tachometer with an IR mark | ✓ | — |
| AI report on the vibration readings | ✓ | — |
| Sound meter | ✓ | ✓ |
| Bridge: heel, trim, ship motion | ✓ | ✓ |
| Bridge: hull vibration | ✓ | — |
| Network: Wi-Fi around, devices, subnets | — | ✓ |
| Link watch, log on microSD | — | ✓ |
| KAMERTON Wi-Fi and the phone page | ✓ | ✓ |
| Controls | two buttons | keyboard |

The Cardputer has had no vibration meter since 0.3.6: it is hard to fix to a pump. It will come back later with an external sensor on a wire.

## Features

| | |
|---|---|
| **Figures** | velocity RMS (mm/s) with ISO 10816-3 zones A/B/C/D; “pump without foreign lines” (without the main engine, diesel generators, shafting, propeller and mains); acceleration RMS and peak; crest factor; kurtosis; HF energy; main peak. All three axes. |
| **Speed** | found from the spectrum by itself: 1× near a synchronous speed (slip 0–6 %) or near the rated speed, checked against 2× and 3×. Can be entered by hand. The mains frequency (50/60 Hz) is found too. |
| **Bearing** | defect frequencies BPFO, BPFI, BSF, FTF: from a catalogue, from the geometry, from a template or **automatically from kW and speed** (the spectrum then shows bands where to look for a defect). |
| **Gear pumps** | gear mesh frequency GMF, harmonics, sidebands, signs of wear. |
| **Ship** | enter the main engine, up to three diesel generators, shafting and propeller. Their lines are grey on the spectrum and do not spoil the pump assessment. |
| **Background** | record the vibration with the pump stopped and subtract it. |
| **Two sensors** | built-in BMI270 on the foundation + external LIS3DSH on the bearing: vibration shared with the foundation is removed by coherence. |
| **Phone** | the page follows the device menu: tabs Vibration, Tachometer, Sound meter, Bridge, Network (Cardputer), Data analysis, Settings; a tab switches the device mode. Live charts: spectrum (Hz or orders), signal, trend; saved measurements, comparison of two pumps, CSV export. Languages: Russian, English, German, Filipino (picked from the browser language). The stick screen is in Russian or English. |
| **Network** | the stick’s own Wi-Fi network **KAMERTON** (its password is on the device screen) is always on (http://192.168.4.1). Joining another Wi-Fi (at home, in port) is optional: from there the measurements can be seen, and changes need the same password. |
| **Tachometer** | stick only: an IR beam and a light mark on the shaft give the speed without contact, with a graph, an average line, a ±1 % band and motor slip. The bot sends a test disk to print. |
| **Sound meter** | built-in microphone: noise in dB(A) as a guide, bars for cavitation, bearings and impacts; the engine-room background is recorded with a long press and subtracted. Stick and Cardputer. |
| **Bridge** | the device lies flat on the bridge: heel and trim (now and the mean without rolling; one button sets 0), roll and pitch (period, amplitude), vertical accelerations and slamming, a rough GM estimate from the roll period, a parametric resonance warning, hull vibration from the main engine and propeller (on the stick). The screen shows only the essentials and a bow, stern and sides scheme; the ship data and details are in the "Bridge" tab in the browser. One button sets the zero (Enter, a long press on the stick); the tie to the ship comes from the clinometer and the draughts. |
| **Network** (Cardputer) | the Wi-Fi networks around with the channel load, the devices and subnets of your own network, a watch over the link to the router; what is found goes to the microSD card. The device search sends requests into the network and starts only by hand: ask before doing it in someone else’s network. |
| **Device check** | the bot sends files: 50–400 Hz tones for the vibration meter, a sound test for the sound meter (noise, HF noise, clicks, a level step) and a two-mark disk for the tachometer. The result shows on the last screen of the mode, “Test”: the sensor is on only while that screen is open. |
| **Reliability** | watchdog, rollback of a failed update, crash report, safe mode. |

### Sensors and their limits

The stick works with the **built-in** sensor, with an **external** one, or with **both** at once (Settings → Sensor).

| Sensor | Band | What it is for |
|---|---|---|
| built-in **BMI270** | up to ~740 Hz | works at once, nothing to connect: unbalance, misalignment, looseness, developed bearing defects |
| external **LIS3DSH** | up to ~400 Hz (its anti-alias filter) | a small sensor on a wire, for the bearing or a place where the device does not fit |
| **both** | up to ~400 Hz | external on the bearing, built-in on the foundation: the vibration they share is removed |

The 740 Hz limit belongs to the BMI270 chip, not to Kamerton: the sensors have one common interface (`main/sensor.h`), and
a sensor with a wider band can be added as one more driver. Early bearing damage (2–20 kHz) is out of reach of both sensors
above. Kamerton is a tool for assessment
and trending, not a certified measuring instrument: it does not replace a calibrated meter and has not yet been compared with one.
In detail: [accuracy and limits](https://chemobook.github.io/Kamerton/en/accuracy.html), [checks of the calculations](docs/verification.md) (in Russian).

## What you need

* **M5StickS3** (ESP32-S3, 8 MB flash, 8 MB PSRAM) or **Cardputer ADV** (keyboard, microSD card; no vibration meter).
* Optional: an external **LIS3DSH** accelerometer on SPI: Hat2 header of the stick (see below).
* A phone or laptop with a browser.

## Installing

The easiest way: open **https://chemobook.github.io/Kamerton/** in Chrome or Edge on a computer, connect the stick
by USB-C and press **Install**. The page also shows how to update and what the screens look like.

Without the browser:

1. Download from the latest [release](../../releases/latest): `kamerton.bin`, `bootloader.bin`,
   `partition-table.bin`, `ota_data_initial.bin`, `SHA256.txt`, and put them into the `release/` folder of this repository.
2. Connect the stick by USB and run `release/flash.command` (macOS; on Linux `bash release/flash.command`).
   The script installs esptool, saves a full copy of the stick’s flash into `backup/` once, and writes Kamerton.
   The same by hand:
   ```bash
   python3 -m esptool --chip esp32s3 -b 1500000 write-flash 0x0 bootloader.bin 0x8000 partition-table.bin 0xd000 ota_data_initial.bin 0x20000 kamerton.bin
   ```
3. Join the Wi-Fi network **KAMERTON** (the password is on the device’s “Settings” screen, where it starts) with your phone and open **http://192.168.4.1**.

Later versions can be installed without a cable: Settings → Firmware → `kamerton.bin`.
If the new firmware does not run for 15 seconds, the stick returns to the previous one by itself.

### Cardputer ADV

The Cardputer is installed [from the browser](https://chemobook.github.io/Kamerton/en/), like the stick, or with M5Launcher: install the Launcher from https://bmorcelli.github.io/Launcher/, copy
[kamerton-cardputer.bin](https://github.com/chemobook/Kamerton/releases/latest/download/kamerton-cardputer.bin) to the root of a microSD card (FAT32), open SD in the Launcher and choose Install.
Without the Launcher, write the full image `kamerton-cardputer-full.bin` from the release at address 0x0.
Keys: ← → or Tab step through the modes, 1–4 jump to one, ↑ ↓ switch the screens of a mode, Enter or Space: zero on the Bridge, background on the Sound meter, search in Network; W adds Wi-Fi.

## Using it

* Fix the stick **rigidly** to the bearing housing: a magnet, a clamp or 3M VHB double-sided tape.
  Held in the hand it gives only a rough estimate.
* **Axes V, H, A.** The device finds the vertical by gravity and names its axes the way ISO 10816 does:
  V vertical, H horizontal across the shaft, A axial along the shaft (on a vertical pump A points up, H and H2 are horizontal).
  The shaft is taken along the long side of the device; if it runs another way, hold the big button on the **Axes** screen
  or press “Change shaft” on the page. Set the pump’s shaft (horizontal or vertical) on the “Pump” tab.
  The ISO zone is judged by the highest radial axis (V or H).
* Place it on the end shield or the motor housing next to the bearing, on flat metal: not on the fan cover or thin fins.
  Always measure at the same point (mark it), so the trend and the comparison are fair.
* On the “Pump” tab enter at least kW and mains, or turn on “All automatic”. Peaks get labels: 1×, 2×, blade pass, BPFO…
* On the “Ship” tab enter the machinery running nearby: its lines turn grey.
* For the bearing watch the kurtosis (≈3 is normal, above 4–5 means impacts) and a rising HF energy.

### Stick buttons

* At power-on: a splash with the firmware version, then a key hint (any button to start).
* **Side button**: click for the next mode, hold for the previous one. Modes: Vibration · Tachometer · Sound meter · Bridge · Settings.
* **Big button**: click for the next screen of the mode (vibration: Overview · Axes · Signal · Test); hold to freeze the readings, hold again to release them. On the sound meter a long press records the background.
* Dots in the status bar show the screen within the mode. A mode’s sensor runs only on its own screens.

### External LIS3DSH

Stick, Hat2: **3V3** pin 13, **GND** pin 1, **SCK** G6, **MOSI/SDA** G7, **MISO/SDO** G8, **CS** G5
(pins can be changed in the settings). 4-wire SPI. In the settings choose “external LIS3DSH” or “both”.
If the sensor does not answer, Kamerton keeps working on the built-in one and says so.

## Building from source

ESP-IDF **v5.5.6** (no Arduino, no LVGL).

```bash
tools/setup_idf55.command     # once: installs ESP-IDF 5.5.6 into ~/esp/esp-idf-5.5
tools/build.command           # build; the result goes to release/
tests/run.sh                  # all tests on a Mac/Linux, no device needed
python3 tools/sim_stick.py    # stick simulator: the web page without hardware, http://localhost:8080
```

Page translations live in `tools/i18n_src.py` (the source text is Russian). After editing run `python3 tools/i18n_src.py`.
The install page (`docs/index.html`, `docs/en/index.html`) is built from `site/index.src.html`: run `python3 site/build.py`.
Code comments are in English, user-facing texts in Russian.

### Tests

* `tests/run.sh` runs the firmware's own sources on a computer against fakes of the hardware, with memory checks on:
  the sensor drivers (settings, ranges, FIFO, overflow, bus errors, wrong wiring), the web server (every kind of bad request,
  out of memory, settings) and the firmware update (lost link, silent phone, foreign or damaged firmware, flash errors),
  then the maths (FFT, velocity, speed, coherence). Both devices.
* `python3 tests/device_test.py 192.168.4.1 --load 60` tests a real device over Wi-Fi: answers, bad requests, then an hour of
  page loads and live streams; no restart is allowed.
* **The calculations checked against reference signals**, with tolerances and the discrepancies found: [docs/verification.md](docs/verification.md) (in Russian).
* GitHub runs the tests and builds the firmware for both devices on every change: [![CI](https://github.com/chemobook/Kamerton/actions/workflows/ci.yml/badge.svg)](https://github.com/chemobook/Kamerton/actions/workflows/ci.yml)

**Reliability.** 0.3.5 was tested under load for more than an hour on both devices: two live graph streams and constant page loads.
No restarts and no crashes. The M5StickS3 answered every request (more than 18,000); the Cardputer ADV left 9 of 16,651 unanswered (0.05 %),
and its spare memory almost ran out under this load. In 0.3.6 its vibration meter is off and about 120 KB are free after start; 0.3.6 itself had only a short test, a few minutes under load. The sensor, update and web server tests run on GitHub on every change.

### Layout

* `main/sensor_*.cpp` sensor drivers, `acq.cpp` acquisition into a ring buffer (32 s, two channels).
* `main/dsp.cpp` FFT, figures, coherence. `machine.cpp` speed, mains, foreign lines, bearing, gears.
* `main/bridge.cpp` Bridge: heel, trim, ship motion.
* `main/analysis.cpp` processing, background. `web.cpp` + `web/index.html` the phone page. `ui.cpp` the stick screen.
* `main/net.cpp` Wi-Fi: own network and optional connection to another one.

### API

* `GET /api/state` status and figures (JSON).
* `GET /api/capture.csv?s=10` raw signal for 1–30 s. `GET /api/spectrum.csv` averaged spectrum.
* `GET /api/screen.bmp?page=0..16` the stick screen as a picture.
* The Bridge state is in `/api/state`, field `bridge`.
* `ws://<address>/ws` stream: `W` (signal), `S` (spectra), JSON `{"t":"m"}` (figures).

## Version history

* **0.3.7** **Step-by-step measurement** on the stick and on its page: what to measure (a pump or a unit), where to put the stick, a 10/30/60 s countdown, a verdict and a “Save” button; the machine's passport in a few taps. “Sensor overload” and “sensor does not respond” warnings instead of a falsely good zone. Data analysis: one list of measurements, delete one or all; sending for analysis always says what happened. “Freeze the readings” instead of Pause. Cardputer, Network: device inventory (new and gone), maker by MAC, a day's watch over the link, ports.
* **0.3.6** Cardputer ADV: a new Network mode (Wi-Fi around, devices and subnets, a link watch, all to the microSD card); the vibration meter is off, as the device is hard to fix to a pump, so there is memory to spare. The shaft line is gone from Hull vibration: too imprecise at low speed.
* **0.3.5** Security: the own network no longer has a common password. Each new firmware makes a random one of 8 characters at its first start and shows it on the screen; it stays until the next firmware, and one of your own can be set in the settings. Through another Wi-Fi, settings, commands and firmware updates need that password. A failed answer of the web server no longer loses memory. Axes are named by direction: V / H / A from gravity, with the Axes screen and a shaft button; saved measurements keep the measuring point 1–4.
* **0.3.4** Cardputer: no more restarts when an open web page takes the memory; updating over Wi-Fi no longer stalls or hangs the device, and the page says if the new version did not start. The web page loads about four times less data. The site installs both devices from the browser.
* **0.3.3** Fixes after a full check of 0.3.2. Bridge: no more false parametric resonance alarm, correct 180° calibration, saving the ship data keeps the zero. The sound meter no longer hangs after a pause of the vibration meter; a disconnected external sensor is reported; an update refuses the other device’s firmware; the web page is steadier on a weak link.
* **0.3.2** Update from the phone with one button. Live charts in every mode, the phone computes the spectrum; the phone screen stays on. Bridge: the sides on the stick are fixed (bow: the IR end, stern: USB), one button makes the position now 0, the large figures show this moment. After power-on the device shows the network and the address for the phone; the next screen is a Wi-Fi QR code. Sound meter: the background recording starts 2 s after the button, so its click no longer gets in. Short address http://kamerton.local on your Wi-Fi. Firmware files: kamerton*.bin.
* **0.3.1** New name: **Kamerton** (formerly Vibroscope), device network **KAMERTON**. Web page: the mode follows the phone and the device both ways, Bridge included; layout fits phone screens; new "Data analysis" tab (measurements, tachometer and sound meter records, AI analysis: 2 reports a month free, then paid); the Vibration tab is lighter. Bridge: heel and trim follow within 2 s at rest, the voyage log is gone, a new ship outline. Device: a battery icon with the charge, the spectrum screen is gone from the device, the Sound meter screen is fixed. Cardputer ADV: no tachometer in its firmware, keys 1–4.
* **0.3.0** **Bridge**: heel, trim, ship motion, slamming, a rough GM estimate, a parametric resonance warning, hull vibration from the main engine and propeller, a voyage log; sensor calibration and a tie to the ship with no zeroing on board. A "Kamerton" splash with the version and a key hint at power-on. The web page now follows the device menu. The stick draws its screen 7× faster (frame in fast memory). Cardputer ADV: less memory used, stable with the page open.
* **0.2.9** **Sound meter** on the stick and the Cardputer: dB(A), cavitation, bearings, impacts, background recording and subtraction. New menu: the side button steps through modes, the big one through screens, a long press pauses. Each mode ends with a “Test” screen for the bot’s files (new: the sound meter test and a two-mark disk for the tachometer). Sensors run only on their own mode’s screens; background test recognition is gone. On the Cardputer ADV the microphone works around an ESP-IDF 5.5 bug (data line GPIO46).
* **0.2.8** first firmware for the **Cardputer ADV** (via M5Launcher, keyboard, signal recordings on microSD). On the stick, a “Tachometer” screen: speed from an IR mark on the shaft, a graph with the average and ±1 %, slip and a load hint. Sound test: the bot @vibrometer_bot sends a file with tones of 50–400 Hz; on a speaker the device recognises the test and shows “Passed” with set and measured frequencies (checked on the stick and the Cardputer: 6 of 6, error up to 0.1 Hz). The status line no longer runs into the charge level.
* **0.2.7** the own network is now called **KAMERTON** and is protected by the password 12345678 (changeable in the settings); the stick starts on the “Settings” screen with the password and address. AI analysis through the Telegram bot @vibrometer_bot: a new “Telegram” screen on the stick with a QR code to link it, and on the “AI analysis” tab the buttons “Send for analysis” and “Download report file” (the file can be forwarded to the bot later); the PDF report comes to the chat. The vibration norm is chosen in the pump passport: ISO 10816-7 for centrifugal pumps (by power up to and above 200 kW, categories I and II), ISO 10816-3 for gear and screw pumps. The external LIS3DSH has its anti-aliasing filter on, bandwidth 400 Hz.
* **0.2.6** running speed at any speed: a "drive" field in the pump passport (auto / mains / frequency converter); a converter or an inverter compressor is found in 480–7200 rpm by the 1×, 2×, 3× harmonics (confirmed 3 times in a row); in "auto" the synchronous speeds come first. The main peak no longer jumps between two near-equal lines (another line has to be 15 % higher 3 times in a row). After unplugging USB the charge level does not show more than charging did while the cell settles.
* **0.2.5** steady readings at rest: "at rest / no vibration" instead of digits dancing on noise; the main peak is named only when it stands out of the noise (no more random 10-16 Hz); the headline value, the axis and the kurtosis are smoothed on the stick screen.
* **0.2.4** the 5 V boost on Grove/Hat2 is off (it ran from the battery all the time, drained it and made charging stop and start; the external LIS3DSH uses 3V3); steady charge level while charging (filtered, only rises); short USB drop-outs no longer switch the stick off; a hint when charging keeps stopping.
* **0.2.3** battery protection: an empty battery no longer makes the stick restart in a loop (it charges first, or switches off with “Charge me”); clean shutdown when the battery runs out; correct charge level from a Li-ion curve, voltage shown on the phone.
* **0.2.2** install and update from the browser (GitHub page); stick screen in Russian or English; the raw CSV no longer stalls the page.
* **0.2.1** own network (then Vibro-Setup) always on, other Wi-Fi optional; the page in 4 languages.
* **0.2** “ship mode”: automatic speed and mains, ship machinery, background, gear pumps,
  comparison of measurements, two sensors with coherence-based suppression.
* **0.1** first version: spectrum, ISO 10816, pump profiles.

## License

MIT, see [LICENSE](LICENSE): free to use, change and distribute, also commercially, with no warranty. Third-party parts and their
licenses (ESP-IDF, M5Unified, uPlot, Golos Text and others): [THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt).

This is an independent project, not affiliated with M5Stack, Espressif or ISO; the names belong to their owners.
