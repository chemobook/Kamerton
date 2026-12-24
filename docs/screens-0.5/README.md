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

- **Zone on the examples / Зона на примерах:** the data are made up but agree with the code (`main/norm.h`): a pump up to 200 kW without a chosen norm is judged by ISO 10816-7 class II, A below 3.2, B below 5.1, C below 8.5 mm/s. So `vib-main` (2.91 mm/s) and `phone-meas-result` (3.10 mm/s, 15 kW pump) are zone A. With another norm the same numbers give another zone (10816-3 G2 rigid: 2.91 is C).
  Данные выдуманные, но согласованы с кодом: насос до 200 кВт без выбранной нормы оценивается по ISO 10816-7 класс II (A до 3,2; B до 5,1; C до 8,5 мм/с), поэтому 2,91 и 3,10 мм/с это зона A. По другой норме те же числа дали бы другую зону.
