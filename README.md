<img src="docs/img/logo.svg" width="72" align="right" alt="Kamerton logo">

# Kamerton — a pocket diagnostic tool for machines

**English** · [Русский](README.ru.md)

Free open firmware for the **M5StickS3** and the **Cardputer ADV**. A small device that gives a quick first answer about a machine: is this pump or motor all right, is the bearing getting worse, where does that hum come from, how does a boat or trailer tilt and roll. It suits the home (a washing machine, a fan), a car, a workshop and a ship. It began as a ship engineer’s tool, which is why the logo is a porthole. The stick is the simple part; everything that needs a keyboard, a big screen or a record goes to the phone, in an ordinary browser, with no app.

Free and open for everyone who looks after machines. Questions and ideas: [Issues](../../issues).

**Install from the browser:** https://chemobook.github.io/Kamerton/ (Chrome or Edge, USB cable, no software). Manuals, schemes and screenshots are on the same site. Short FAQ (Russian): [docs/Kamerton-FAQ.pdf](docs/Kamerton-FAQ.pdf).

<img src="docs/screens-0.5/en/vib-main.png" width="48%" alt="Vibrometer screen"> <img src="docs/screens-0.5/en/vib-trend-3min.png" width="48%" alt="Vibration chart, 3 minutes">

## The idea

Kamerton is built on a few rules. Every new feature has to agree with them.

1. **A hint for the technician, not a calibrated instrument.** It answers “is it worth a closer look, and where?” and shows how a machine changes from one measurement to the next. It does not replace a calibrated meter and has not yet been compared with one (see [accuracy and limits](https://chemobook.github.io/Kamerton/en/accuracy.html)). Where the device is unsure, it says so instead of showing a nice green figure.
2. **A simple stick, a capable browser.** The stick has two buttons and a small screen, so it only does what is easy to do with them: measure, show the essentials, count down. Choosing, typing, charts, comparison and saving happen on the phone page that the stick serves itself. When in doubt, the stick gets simpler and the browser gets richer.
3. **Guided vibration measurement in the browser.** The phone page leads the measurement step by step, either quick (one point) or full (all the points, the machine’s passport, a report). Meanwhile the stick shows where to put it, the countdown and the result.
4. **Works without internet.** No registration, no account. The stick makes its own Wi-Fi network **KAMERTON** at once; the phone joins it. Another Wi-Fi is optional.
5. **The data stay with you.** Measurements are kept on the stick and on your phone, not on somebody’s server. Nothing is sent anywhere unless you send it yourself.
6. **Free and open.** MIT licence, source code here, support is voluntary. No subscriptions, no ads, no paywall.
7. **Honest about limits.** The built-in sensor sees up to about 740 Hz. Early bearing damage at several kilohertz is out of its reach. The limits are written down in [KNOWN-ISSUES.md](KNOWN-ISSUES.md).

### What is new in 0.5.4

* **Sound level meter**: a fixed sound-frequency-map scale is gone, so a quiet room stays cold instead of turning red; the map is now a full spectrum sent in overlapping frames (about 30 per second on the stick; the 0.5.2 frame-shift bug is fixed in 0.5.3). the wrong map of 0.5.2 is why 0.5.2 should not be installed;
* **Vibration meter**: about 1900 spectrum lines up to ~740 Hz (professional meters use 800–1600), the page shows the line count, step and averaging time, a peak-hold mode, and an exact sampling rate;
* **Stick on USB**: while a graph page is open and visible, the stick does not go to standby (on the battery: after 15 minutes without action as before);
* **Web server of the stick** no longer hangs on a silent client; the live graph is steadier;
* **Cardputer**: a third browser page gets a clear “too many pages” message instead of flickering.

Checked on the stick: 0.5.4 ran 24 hours with one open page, with no restarts and no hangs (one link loss of about 10 s). **0.5.4 has not been run on the Cardputer yet**, and the over-the-air update 0.5.3 → 0.5.4 has not been tried on a device. After the update refresh the stick's page and enter the new password from the screen. The 0.5.1 changes (device card, analysis with your own AI, manual measurement, charts) are kept; see the history below.

### What came in 0.5.1

* a **device card**: one file (ZIP) per machine, kept by you, with the passport, notes, photos and every measurement of every sensor; the phone page opens, edits and compares it, and can measure straight into a point of the card;
* **analysis with your own AI**: the card page has a ready instruction, so any AI assistant you already use can read the file and write the report. No server of ours is needed and nothing is paid for. AI is a helper, not a verdict;
* a **manual measurement from the stick**: hold the blue button on the first screen of an instrument; the result stays on the stick (ten are kept) and can be added to the card;
* smoother **charts** in the browser with time scales, a sound frequency map, microphone gain with an overload warning;
* the Telegram bot is gone from the device and the page.

Planned, **not in this firmware**: more sensors, found by the stick itself.

## Modes of the stick

The stick goes round in a circle: **Settings → Vibrometer → Tachometer → Magnetometer → Sound level meter**. Side button: next mode (hold: previous). Big button: next screen (hold: choose, or change the time scale on a chart). The guided vibration measurement is started and led from the phone page.

| Mode | What it does |
|---|---|
| **Guided vibration measurement** (phone page) | quick: one point, or full: all the points. A pump has up to four points (motor and pump, at the coupling and at the far end), a unit one point by default (up to four chosen on the page; the stick can be put any way up). The stick shows where to put it, a 10-second countdown and the result: velocity RMS and the ISO 10816 zone. |
| **Vibrometer** | live vibration without a guide: figures per axis, spectrum, signal, then a chart page. |
| **Tachometer** | speed without contact: IR beam and a light mark on the shaft, with a graph, an average line and a ±1 % band. |
| **Magnetometer** | an optional external sensor (GY-271 type; the chip is detected by the stick itself). It shows the field, checks a solenoid or coil (field present, weak, none) and records the raw data to CSV. |
| **Sound level meter** | noise in dB(A) as a guide, bars for cavitation, bearings and impacts; the room background is recorded with a long press and subtracted. |
| **Inclinometer** | tilt on two axes, roll period and amplitude, vertical accelerations, base vibration. For ships there is a switchable “Ship” profile (page settings, off by default): a rough GM estimate, a parametric-resonance warning, the ship data and machinery. On the stick it starts only from the “Inclinometer” tab of the phone page (the buttons do not lead there), runs for long measurements and does not switch off: plug the stick into the mains or a power bank. On the Cardputer it is in the menu as before. |

Every function (vibration, magnetometer, sound, tachometer) has a **chart page** after the main one: hold the big button to change the scale (now, 1, 3, 10 minutes; the tachometer up to 3). After 5 minutes without action the screen dims and shows the clock and tips, the sensors stop and the processor slows down; Wi-Fi keeps working. After 10 minutes the stick on its battery switches itself off; on USB the screen and the radio go off instead, and a button brings it back. None of this happens during a measurement or in Inclinometer. The Cardputer does not sleep: it watches the network.

**Manual measurement.** On the first screen of an instrument (vibration, tachometer, magnetometer, sound level meter) hold the blue button: “Hands off”, a countdown, then the result on the screen. The stick keeps the last ten, even over a switch-off; they are listed on the data page, where you can add one to a device card or delete it.

The magnetometer and the tachometer **cannot work together**: the sensor plug and the IR window are on the same side of the stick. For slip, measure one after the other.

**How to fix it.** The best way is a neodymium magnet on the head of a bearing-cover bolt or a foot bolt (not on a fan cover). The housings of many motors and pumps are aluminium, so the magnet goes on the bolt, not on the housing. A plastic wedge between the fins is the spare way. Always measure at the same marked point.

## What works on which

| | M5StickS3 | Cardputer ADV |
|---|:---:|:---:|
| Vibrometer, guided vibration measurement | ✓ | — |
| Tachometer with an IR mark | ✓ | — |
| Magnetometer (external sensor) | ✓ | not yet |
| Charts with a time scale | ✓ | — |
| Manual measurement (hold the blue button) | ✓ | — |
| Device card (in the page) | ✓ | ✓ (page only) |
| Sound level meter | ✓ | ✓ |
| Inclinometer | ✓ | ✓ |
| Base vibration (Inclinometer) | ✓ | — |
| Network: Wi-Fi around, devices, subnets | — | ✓ |
| Link watch, log on microSD | — | ✓ |
| KAMERTON Wi-Fi and the phone page | ✓ | ✓ |
| Controls | two buttons | keyboard |

The Cardputer has had no vibration meter since 0.3.6: it is hard to fix to a pump. It is for the Wi-Fi network and for Inclinometer; the vibration meter will come back with an external sensor on a wire. The Cardputer has no 3.3 V on its connector, so the magnetometer would need a 5 V-tolerant board; this is not done yet. **0.5.4 has not been run on the Cardputer yet**: it builds and passes the computer tests, but its screens keep the old layout and the new modes above are for the stick. 0.5.3 was checked on it with trial builds of the same code. See [KNOWN-ISSUES.md](KNOWN-ISSUES.md).

The phone page speaks Russian, English, German and Filipino (picked from the browser language). The stick screen is in Russian or English.

## Features

| | |
|---|---|
| **Figures** | velocity RMS (mm/s) with ISO 10816-3 zones A/B/C/D; “pump without foreign lines” (without the main engine, diesel generators, shafting, propeller and mains); acceleration RMS and peak; crest factor; kurtosis; HF energy; main peak. All three axes. |
| **Speed** | found from the spectrum by itself: 1× near a synchronous speed (slip 0–6 %) or near the rated speed, checked against 2× and 3×. Can be entered by hand. The mains frequency (50/60 Hz) is found too. |
| **Bearing** | defect frequencies BPFO, BPFI, BSF, FTF: from a catalogue, from the geometry, from a template or **automatically from kW and speed** (the spectrum then shows bands where to look for a defect). |
| **Gear pumps** | gear mesh frequency GMF, harmonics, sidebands, signs of wear. |
| **Ship profile** (page settings, off by default; it switches on by itself if ship data were entered before) | enter the main engine, up to three diesel generators, shafting and propeller. Their lines are grey on the spectrum and do not spoil the pump assessment. |
| **Background** | record the vibration with the pump stopped and subtract it. |
| **Two sensors** | built-in BMI270 on the foundation + external LIS3DSH on the bearing: vibration shared with the foundation is removed by coherence. |
| **Phone** | the page follows the device menu: tabs Device card, Step-by-step vibration test, Vibrometer, Tachometer, Magnetometer (when connected), Sound level meter, Inclinometer, Network Wi-Fi (Cardputer), Data analysis (measurements), Settings; a tab switches the device mode. Live charts: spectrum (Hz or orders), signal, trend; saved measurements, comparison of two pumps, CSV export. Languages: Russian, English, German, Filipino (picked from the browser language). The stick screen is in Russian or English. |
| **Device Wi-Fi** | the stick’s own Wi-Fi network **KAMERTON** (its password is on the device screen) is always on (http://192.168.4.1). Joining another Wi-Fi (at home, in port) is optional: from there the measurements can be seen, and changes need the same password. |
| **Tachometer** | stick only: an IR beam and a light mark on the shaft give the speed without contact, with a graph, an average line, a ±1 % band and motor slip. |
| **Sound level meter** | built-in microphone: noise in dB(A) as a guide, bars for cavitation, bearings and impacts; the room background is recorded with a long press and subtracted. Stick and Cardputer. |
| **Inclinometer** | the device lies flat: heel and trim (now and the mean without rolling; one button sets 0), roll and pitch (period, amplitude), vertical accelerations and slamming, for ships base vibration (on the stick). The screen shows only the essentials; the details are in the “Inclinometer” tab in the browser. In the “Ship” profile: a rough GM estimate from the roll period, a parametric resonance warning, hull vibration from the main engine and propeller, the ship data. One button sets the zero (Enter, a long press on the stick); on a ship the tie to the hull comes from the clinometer and the draughts. |
| **Network** (Cardputer) | the Wi-Fi networks around with the channel load, the devices and subnets of your own network, a watch over the link to the router; what is found goes to the microSD card. The device search sends requests into the network and starts only by hand: ask before doing it in someone else’s network. |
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

Later versions can be installed without a cable: on the phone page, Settings → Firmware → `kamerton.bin` (`kamerton-cardputer.bin` for the Cardputer).
If the new firmware does not run for 15 seconds, the stick returns to the previous one by itself.

### Cardputer ADV

The Cardputer is installed [from the browser](https://chemobook.github.io/Kamerton/en/), like the stick, or with M5Launcher: install the Launcher from https://bmorcelli.github.io/Launcher/, copy
[kamerton-cardputer.bin](https://github.com/chemobook/Kamerton/releases/latest/download/kamerton-cardputer.bin) to the root of a microSD card (FAT32), open SD in the Launcher and choose Install.
Without the Launcher, write the full image `kamerton-cardputer-full.bin` from the release at address 0x0.
Keys: ← → or Tab step through the modes, 1–4 jump to one, ↑ ↓ switch the screens of a mode, Enter or Space: zero in Inclinometer, background on the Sound level meter, search in Network; W adds Wi-Fi.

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
* In the “Ship” profile enter the machinery running nearby: its lines turn grey.
* For the bearing watch the kurtosis (≈3 is normal, above 4–5 means impacts) and a rising HF energy.

### Stick buttons

* At power-on: a splash with the firmware version, then a key hint (any button to start). The hint can be opened again on the last screen of Settings.
* **Side button**: click for the next mode, hold for the previous one. Modes in a circle: Settings · Vibrometer · Tachometer · Magnetometer · Sound level meter.
* **Big button**: click for the next screen of the mode; hold to choose the highlighted item (on a chart page: to change the time scale). The line at the bottom of the screen always says which button does what; the upper button leaves.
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

**Reliability.** The load test of more than an hour (two live graph streams and constant page loads) was run on 0.3.5: no restarts and no crashes. The M5StickS3 answered every request (more than 18,000); the Cardputer ADV left 9 of 16,651 unanswered (0.05 %), and its spare memory almost ran out. Since 0.3.6 its vibration meter is off and about 120 KB are free after start. For 0.5.4 the stick ran 24 hours with one open page: no restarts, no hangs, one link loss of about 10 s, free memory never below about 15 KB. With three pages open at once the stick's web server used to stop answering for minutes; 0.5.4 fixes the likely cause, and we test with one page. There is no such long test for the Cardputer, and for the stick only one 24-hour run exists: see [KNOWN-ISSUES.md](KNOWN-ISSUES.md). The sensor, update and web server tests run on GitHub on every change.

### Layout

* `main/sensor_*.cpp` sensor drivers, `acq.cpp` acquisition into a ring buffer (32 s, two channels).
* `main/dsp.cpp` FFT, figures, coherence. `machine.cpp` speed, mains, foreign lines, bearing, gears.
* `main/bridge.cpp` Inclinometer (the ship profile calculations included).
* `main/analysis.cpp` processing, background. `web.cpp` + `web/index.html` the phone page. `ui.cpp` the stick screen.
* `main/net.cpp` Wi-Fi: own network and optional connection to another one.
* `main/guide.cpp`, `meas.cpp` the guided measurement and the manual measurement from the stick. `history.cpp` history for the graphs. `mag.cpp`, `tacho.cpp`, `soundmeter.cpp` magnetometer, tachometer, sound level meter. `idle.cpp` standby.

### API

* `GET /api/state` status and figures (JSON).
* `GET /api/capture.csv?s=10` raw signal for 1–30 s. `GET /api/spectrum.csv` averaged spectrum.
* `GET /api/history?f=0..3&n=600` the last seconds of one function for the graphs (0 magnetometer, 1 vibration, 2 sound, 3 tachometer); stick only. `GET /api/mag.csv` the magnetometer recording.
* `GET /api/screen.bmp?page=N` the stick screen as a picture (screen page number, 0–28).
* The Inclinometer state is in `/api/state`, field `bridge`.
* `ws://<address>/ws` stream: `W` (signal), `S` (spectra), JSON `{"t":"m"}` (figures).

## Version history

Latest versions below; every version in full is in [docs/history.md](docs/history.md), a short list in [CHANGELOG.md](CHANGELOG.md).

* **0.5.4** Stick on USB does not go to standby while a graph page is open and visible. The stick's web server no longer hangs on a silent client. The sound colour scale follows the picture (a quiet room stays cold). Cardputer: a clear message for a third page. Stick: 24-hour run passed; Cardputer not checked.
* **0.5.3** Fixes the 0.5.2 sound map (frames were shifted, the tone looked stepped) and the lost sound stream on the Cardputer.
* **0.5.2** (do not install, use 0.5.3 or later) Faster sound meter (about 30 frames per second on the stick), ~1900 spectrum lines in the vibration meter, exact sampling rate, a fix for a possible restart with the sound page open.
* **0.5.1** **Device card**: one ZIP file per machine, measuring straight into a point of the card, a ready text for your own AI assistant. **Manual measurement from the stick** (hold the blue button), ten results are kept on the stick. **Charts in the browser** with 1/3/10-minute scales, a sound frequency map, microphone gain. The Telegram bot is gone from the device and the page. After the update refresh the stick's page and enter the new password from the screen. A release for the M5StickS3; on the Cardputer ADV only the page changed.
* **0.5.0** **Guided vibration measurement** runs on the phone page, not in the stick menu. **Magnetometer** (GY-271 and similar), **charts** with time scales, **standby** (the screen dims after 5 minutes, the stick on battery switches off after 10). The **Tachometer** shows a number only for a steady signal. Function names: Tachometer, Sound level meter, Inclinometer; the ship items moved into a “Ship” profile that is off by default.
* **0.4.4–0.4.1** the start-up hint and the Settings screen in three steps, the device address on the Wi-Fi network, picking a network from a list, rollback of a failed update, releases with SHA-256, a more exact battery level while charging.
* **0.3.7** **Step-by-step measurement** on the stick and on its page: what to measure, where to put the stick, a countdown, a verdict, “Save”. “Sensor overload” and “sensor does not respond” warnings instead of a falsely good zone. Cardputer, Network: device inventory, maker by MAC, a day's watch over the link, ports.
* **0.3.6** Cardputer ADV: a Network mode (Wi-Fi around, devices and subnets, microSD log); its vibration meter is off.
* **0.3.5** Security: the own network has no common password, the device makes a random one at its first start. Axes are named by direction: V / H / A.

## License

MIT, see [LICENSE](LICENSE): free to use, change and distribute, also commercially, with no warranty. Third-party parts and their
licenses (ESP-IDF, M5Unified, uPlot, Golos Text and others): [THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt).

This is an independent project, not affiliated with M5Stack, Espressif or ISO; the names belong to their owners.
