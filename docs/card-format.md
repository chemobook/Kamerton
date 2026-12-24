# Device card file, format version 3

A card is one device (a motor, a motor with a load, a unit) with its measurements and journal. The user keeps the file; it opens on any phone or computer with the Kamerton page, without the stick and without the owner's browser data (everything, including photos, is inside).

## File
- A ZIP: `card.json` (UTF-8, required) and `photos/<name>.jpg` (optional, up to 10, each JPEG, long side at most 1280 px, at most 400 KB, no EXIF).
- Name: `kamerton_<number>_<YYYY-MM-DD>.zip`. The name is for people only.
- Written without compression; the reader also accepts deflate (other programs re-save ZIPs).

## card.json (v3)
| Field | Meaning |
|---|---|
| `v` | 3. A file with a newer `v` is refused, never guessed |
| `uid` | permanent id of the device, created once |
| `kind` | `motor` (no load, bench), `motorload`, `unit`, `legacy` (opened from v2) |
| `sub` | load for `motorload`: `fan gear wheel pump belt other`; kind of unit: `car ac other` |
| `orient` | `h` or `v` for motors, empty for units |
| `name`, `no`, `notes` | name, number, free notes |
| passport | `maker year serial kw rpm hz volt amp brgA brgB blades press hTot hOver hBrg dBrg` (strings, as typed; all optional) |
| `photos` | `[{"n":"name.jpg"}]` |
| `log` | `[{"d":"YYYY-MM-DD","t":"what was done"}]` |
| `points` | measuring points, see below |
| `meas` | measurements, see below |

### Point
`{"id":"p1","key":"nde"}` for a template point, `{"id":"p3","name":"Right panel","custom":true,"x":0.8,"y":0.4}` for the user's own. `key`: `nde` far end, `de` drive end, `load` driven machine, `top`, `bottom`, `unit:car`, `unit:ac`, `unit:other`, `legacy:m1 m2 p1 p2`. `x`,`y` (0..1) are the place on the drawing or the user's photo and are optional. A name given by the user wins over the key. Points are put only on stationary parts.

### Measurement
`uid`, `id`, `t` (date), `s` sensor (`vib rpm mag snd amp vol`), `v` main value (mm/s RMS, rpm, uT, dB(A), A, V), `pid` point id (absent if none), `dir` (`vert cross axial`, vibration only), `cond` (`bench` no load, `load` in service; only measurements in the same condition are comparable), `man` 1 if typed by hand, `note`, `ser` signal for a graph. Added in the same format (all optional, only real values): `ts` time of the measurement (ms since 1970), `dur` seconds, `u` unit (`mm/s rpm uT dB(A) A V`), `by` `stick` or `manual`, `fw` firmware version of the stick, `inst` name of the instrument for hand-typed values, `x` what the stick reported with the number (vibration: `axes` [`n`, `role` V/H/A/H2, `v a pk cr ku fp fv`], `peak`, `rpm` {`hz src conf approx`}, `mains`, `iso`, `zone`; sound: `cav bear imp bg` (relative indices, the stick gives no sound frequencies to the page); tachometer: `spread revs echo`; magnetometer: `x y z` in uT, `ac_type hz`). If a point is deleted but its measurements are kept: `pid` is null and `ptn` holds the point's name.

## Old cards
Version 2 cards open as `legacy`: points are made from the old `pt` codes (`m1 m2 p1 p2`), the direction goes to `dir`. Nothing is lost. Version 2 files are not rewritten until the user saves.

## History
- 2026-12-24: v3. Points and device types replace the fixed pump points. Compressors are not offered yet; they will be one more `kind`.
- 2026-12-24 (later): measurements may carry `ts dur u by fw inst x`. Older files open unchanged. Zones are marked as a rough reference for units.
