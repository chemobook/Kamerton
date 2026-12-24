# Screens of 0.5.0 / Экраны 0.5.0

`ru/` and `en/`: the same file names in both. / Одинаковые имена файлов в обеих папках.

- **Stick screens** (`meas-*`, `vib-*`, `mag-*`, `tacho-*`, `sound-*`): drawn from the firmware's own code with the stick's real fonts
  (`python3 tools/render_site_screens.py OUTDIR`), 2x size (480x270; the unit's upright screens 270x480). Data are made up;
  the network password shown is the made-up `a1b2c3d4`.
  Экраны стика нарисованы кодом прошивки настоящими шрифтами, данные выдуманные, пароль на экране «Телефон» выдуманный.
- **Phone screens** (`phone-*`): the device page, 390 px wide, opened locally on the simulator `tools/sim_stick.py` with made-up data
  (the simulator also gives the made-up network "sim"), footer cut off.
  Страница прибора на имитаторе с выдуманными данными, ширина 390 px.
- Not here: a stick menu screen and the first Settings page (it shows the network password) are deliberately left out; the stick has no separate menu screen.
  Нет: экрана меню (такого экрана у стика нет) и первой страницы настроек (на ней пароль сети).
