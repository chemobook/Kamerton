"""Texts of the function pages (ru and en), written as HTML fragments.

Every page has the same short layout (see compact()): a hero with the device and a screen, "How to use" cards,
"Main parameters" (one table) and a folded block "In detail" for specialists. {{ROOT}} is the path to docs/.
Facts come from the firmware code and from docs/verification.md; where there is no data, the page says so.
"""
GH = "https://github.com/chemobook/Kamerton/blob/main/"


def tbl(cap, rows):
    out = '<div class="specw"><table class="spec">' + (f"<caption>{cap}</caption>" if cap else "")
    for k, v, *n in rows:
        out += f"<tr><th>{k}</th><td>{v}" + (f"<small>{n[0]}</small>" if n else "") + "</td></tr>"
    return out + "</table></div>"


def steps(items):
    return '<ol class="lsteps">' + "".join(f"<li>{x}</li>" for x in items) + "</ol>"


def ul(items):
    return '<ul class="list">' + "".join(f"<li>{x}</li>" for x in items) + "</ul>"


def notice(x):
    return f'<div class="notice">{x}</div>'


def srcs(files):
    return '<div class="src">' + "".join(f'<a href="{GH}{f}">{f}</a>' for f in files) + "</div>"


def sec(id_, title, body, alt=False):
    return f'<section{" class=alt" if alt else ""}><div class="wrap"><h2 id="{id_}">{title}</h2>{body}</div></section>\n'


def card(title, intro, items, img=None, btn=None):
    return ('<div class="fcard">' + (f'<div class="shot" style="max-width:300px"><img src="{{{{ROOT}}}}img/{img}" alt=""></div>' if img else "")
            + f"<h3>{title}</h3><p>{intro}</p>" + steps(items) + (f'<a class="go" href="{btn[1]}">{btn[0]} →</a>' if btn else "") + "</div>")


def detail(summary, hint, body):
    return (f'<details class="sp" id="pro"><summary><span>{summary}<span class="small">{hint}</span></span></summary>'
            f'<div class="db">{body}</div></details>')


def compact(cards, notes, main_rows, det, extra="", extra_alt=True):
    """cards: list of card() html (two side by side); notes: html under the cards; extra: more sections between."""
    return (sec("use", cards[0], '<div class="grid2">' + "".join(cards[1:]) + "</div>" + ('<div style="height:12px"></div>' + notes if notes else ""))
            + extra + sec("main", main_rows[0], tbl("", main_rows[1]) + det, alt=extra_alt))


PAGES = {}

# ================================================================= VIBRATION
PAGES["vibration", "ru"] = compact(
 ["Как пользоваться",
  card("Виброметр: живая вибрация", "Поставили стик на корпус подшипника, и значения идут сразу: виброскорость, зона, обороты.",
       ["В меню стика выберите «Виброметр».", "Прижмите стик к корпусу подшипника (лучше магнитом на головку болта).", "Читайте цифру и зону на экране; спектр и график откройте на телефоне."], "s05-vib-wave-now-ru.png"),
  card("Пошаговый замер вибрации", "Замер ведёт страница прибора в телефоне. Стик показывает, куда его поставить, отсчёт и результат.",
       ["На странице откройте вкладку «Пошаговый замер вибрации» и выберите «Быстрый, 1 точка» или «Полный».", "Выберите, что меряем: насос горизонтальный, вертикальный или юнит, затем точку.", "Нажмите «Мерить», поставьте стик по картинке и не трогайте его: идёт отсчёт, потом замер.", "Результат: зона и оценка на экране стика и на телефоне. Решение остаётся за вами."],
       None, ("Подробная инструкция", "../measurement/"))],
 notice("<b>Как крепить стик.</b> Неодимовый магнит на головку болта крышки подшипника или лапы двигателя. Не на кожух вентилятора. Корпуса многих двигателей алюминиевые, магнит к ним не прилипает: нужен болт или сталь."),
 ("Главные параметры", [
   ("Что показывает", "виброскорость СКЗ (мм/с) по трём осям, зона A–D по ISO 10816, спектр, обороты агрегата"),
   ("Датчик", "встроенный BMI270; по желанию внешний LIS3DSH на проводе", "1600 Гц, рабочая полоса до ≈740 Гц (встроенный) и ≈400 Гц (внешний)"),
   ("Диапазон", "±4 g по умолчанию, можно ±2, ±8, ±16 g", "при выходе за диапазон прибор предупреждает и зону не даёт"),
   ("Замер", "быстрый: 1 точка; полный: насос 4 точки, юнит по умолчанию 1 точка (до 4 по выбору)", "отсчёт 10 секунд, повтор, если стик сдвинули больше чем на 15°"),
   ("Нормы", "ISO 10816-1, -3, -7 и 20816 по паспорту насоса", "без паспорта: ISO 10816-7, категория II, 3,2 / 5,1 / 8,5 мм/с"),
   ("Точность расчёта", "лучше 0,1 % на эталонных сигналах в полосе 11–700 Гц", "сверка датчика с поверенным виброметром пока не проведена"),
   ("Устройства", "M5StickS3. На Cardputer ADV нет: его трудно закрепить на насосе")],),
 detail("Подробно для специалистов", "расчёт, пределы, паспорт и отчёт, код",
   tbl("Расчёт", [("Окно БПФ", "512…8192 отсчётов, по умолчанию 4096, окно Ханна, блоки внахлёст 50 %", "шаг по частоте при 4096: 0,39 Гц"), ("Усреднение", "1…32 спектра, по умолчанию 4"), ("Полоса виброскорости", "10…1000 Гц, но не выше того, что видит датчик"), ("Запись сигнала", "буфер 32 с, выгрузка 1…30 с в CSV")])
   + tbl("Показатели по каждой оси", [("Виброскорость", "СКЗ, мм/с"), ("Ускорение", "СКЗ и пик, g; крест-фактор; эксцесс (≥ 4–5 намекает на удары в подшипнике)"), ("Высокие частоты", "СКЗ ускорения выше 300 Гц: растёт раньше других признаков при износе подшипника"), ("Главный пик", "частота и амплитуда самой сильной линии спектра"), ("Машина", "обороты, частота сети, лопаточные частоты и частоты подшипников по паспорту, линии посторонних машин")])
   + "<h3>Пределы метода</h3>" + ul(["Выше 740 Гц прибор не измеряет, а частоты выше 800 Гц могут «отражаться» в рабочую полосу.", "Ровно на 10 Гц результат занижен на 25 %: машине на 600 об/мин поставьте нижнюю границу полосы 5 Гц.", "Высота линии между двумя отсчётами частоты занижена до 15 %; на виброскорость и зону это не влияет."])
   + f"<p class='small'>Камертон оценивает состояние и тренд, он не поверенное средство измерений. <a href='{GH}docs/verification.md'>Таблицы проверки расчётов</a>.</p>"
   + "<h3>Паспорт агрегата</h3><p>Паспорт заполняется на телефоне: система, номер, мощность 5–500 кВт, обороты, тип насоса. Его можно пропустить. Подробности и порядок замера на странице <a href='../measurement/'>«Пошаговый замер вибрации»</a>.</p>"
   + "<h3>Исходники и пример кода</h3>" + srcs(["main/dsp.cpp", "main/analysis.cpp", "main/guide.cpp", "main/sensor_bmi270.cpp", "main/sensor_lis3dsh.cpp", "main/norm.h"])
   + "<p>Прочитать результат по Wi-Fi прибора (сеть KAMERTON):</p><pre><code>import json, urllib.request\n\ns = json.load(urllib.request.urlopen(\"http://kamerton.local/api/state\"))\nm = s[\"metrics\"]\nprint(m[\"v\"], \"мм/с, зона\", m[\"zone\"])\nfor name, ax in zip(\"XYZ\", m[\"axes\"]):\n    print(name, ax[\"v\"], \"мм/с, пик\", ax[\"fp\"], \"Гц\")</code></pre>"
   + "<p class='small'>Сырой сигнал: <code>/api/capture.csv?s=10</code>, спектр: <code>/api/spectrum.csv</code>. Пример собран по исходникам.</p>"))

PAGES["vibration", "en"] = compact(
 ["How to use",
  card("Vibration meter: live vibration", "Put the stick on the bearing housing and the values run at once: velocity, zone, speed.",
       ["Choose “Vibration meter” in the stick’s menu.", "Press the stick to the bearing housing (best by a magnet on a bolt head).", "Read the figure and the zone on the screen; open the phone for the spectrum and the graph."], "s05-vib-wave-now-en.png"),
  card("Step-by-step vibration test", "The device page on the phone leads the reading. The stick shows where to put it, the countdown and the result.",
       ["On the page open the “Step-by-step vibration test” tab and choose “Quick, 1 point” or “Full”.", "Choose what to test: a horizontal pump, a vertical pump or a unit, then the point.", "Press “Measure”, fit the stick as the picture shows and do not touch it: a countdown, then the measurement.", "The result: the zone and an assessment on the stick screen and on the page. The decision stays with you."],
       None, ("Full instructions", "../measurement/"))],
 notice("<b>How to fix the stick.</b> A neodymium magnet on the head of a bearing-cover bolt or a motor foot bolt. Not on the fan cowl. Housings of many motors are aluminium and a magnet does not stick to them: use a bolt or steel."),
 ("Main parameters", [
   ("What it shows", "velocity RMS (mm/s) on three axes, zone A–D by ISO 10816, the spectrum, the machine’s running speed"),
   ("Sensor", "built-in BMI270; optionally an external LIS3DSH on a wire", "1600 Hz, usable band up to ≈740 Hz (built-in) and ≈400 Hz (external)"),
   ("Range", "±4 g by default, ±2, ±8, ±16 g possible", "beyond the range the device warns and gives no zone"),
   ("Reading", "quick: 1 point; full: pump 4 points, unit 1 point by default (up to 4 as chosen)", "10 second countdown, repeated if the stick is moved by more than 15°"),
   ("Limits", "ISO 10816-1, -3, -7 and 20816 from the pump’s passport", "without a passport: ISO 10816-7, category II, 3.2 / 5.1 / 8.5 mm/s"),
   ("Accuracy of the calculation", "better than 0.1 % on reference signals in the 11–700 Hz band", "the sensor has not yet been compared with a calibrated vibration meter"),
   ("Devices", "M5StickS3. Not on the Cardputer ADV: it is hard to fix on a pump")],),
 detail("In detail, for specialists", "calculation, limits, passport and report, code",
   tbl("Calculation", [("FFT window", "512…8192 samples, default 4096, Hann window, blocks overlap 50 %", "frequency step at 4096: 0.39 Hz"), ("Averaging", "1…32 spectra, default 4"), ("Velocity band", "10…1000 Hz, but not above what the sensor sees"), ("Signal recording", "32 s buffer, 1…30 s exported as CSV")])
   + tbl("Figures for each axis", [("Velocity", "RMS, mm/s"), ("Acceleration", "RMS and peak, g; crest factor; kurtosis (≥ 4–5 hints at impacts in a bearing)"), ("High frequencies", "acceleration RMS above 300 Hz: rises earlier than other signs as a bearing wears"), ("Main peak", "frequency and amplitude of the strongest spectrum line"), ("Machine", "running speed, mains frequency, vane-pass and bearing frequencies from the passport, lines of other machines")])
   + "<h3>Limits of the method</h3>" + ul(["Above 740 Hz the device does not measure, and frequencies above 800 Hz may fold into the working band.", "Exactly at 10 Hz the result reads 25 % low: for a machine at 600 rpm set the lower band limit to 5 Hz.", "The height of a line between two frequency steps is up to 15 % low; this does not affect velocity or the zone."])
   + f"<p class='small'>Kamerton assesses condition and trend; it is not a calibrated measuring instrument. <a href='{GH}docs/verification.md'>Calculation test tables (Russian)</a>.</p>"
   + "<h3>The machine’s passport</h3><p>The passport is filled in on the phone: system, number, power 5–500 kW, speed, pump type. It can be skipped. Details and the order of the reading are on the <a href='../measurement/'>“Step-by-step vibration test”</a> page.</p>"
   + "<h3>Source and a code example</h3>" + srcs(["main/dsp.cpp", "main/analysis.cpp", "main/guide.cpp", "main/sensor_bmi270.cpp", "main/sensor_lis3dsh.cpp", "main/norm.h"])
   + "<p>Read the result over the device’s Wi-Fi (the KAMERTON network):</p><pre><code>import json, urllib.request\n\ns = json.load(urllib.request.urlopen(\"http://kamerton.local/api/state\"))\nm = s[\"metrics\"]\nprint(m[\"v\"], \"mm/s, zone\", m[\"zone\"])\nfor name, ax in zip(\"XYZ\", m[\"axes\"]):\n    print(name, ax[\"v\"], \"mm/s, peak\", ax[\"fp\"], \"Hz\")</code></pre>"
   + "<p class='small'>Raw signal: <code>/api/capture.csv?s=10</code>, spectrum: <code>/api/spectrum.csv</code>. The example is written from the source.</p>"))

# ================================================================= MAGNETOMETER
_wire_ru = ('<div class="grid2" style="align-items:start"><div><figure style="margin:0 0 20px"><div class="shot"><img src="{{ROOT}}img/gy271-wiring-sticks3-ru.png" alt="Подключение GY-271 к M5StickS3" loading="lazy"></div><figcaption>Стик экраном вверх, разъёмом к вам.</figcaption></figure></div><div>'
  + tbl("Какой провод куда", [("3V3_L2", "VCC (питание 3,3 В)"), ("GND", "GND"), ("G1", "SCL (такт I²C)"), ("G2", "SDA (данные I²C)"), ("DRDY", "не подключать")])
  + notice("<b>Не трогать EXT 5V, BAT и 5VIN.</b> Датчик питается только от 3V3_L2. Красный провод Grove (5 В) не использовать.")
  + "<p><b>Cardputer ADV</b> так подключить нельзя: на разъёме EXT есть 5 В, но нет 3,3 В, а 5 В на плату подавать нельзя. Нужен стабилизатор 5 → 3,3 В (AMS1117-3.3 или HT7333) и два конденсатора по 10 мкФ. Режим «Магнитометр» в прошивке есть только для стика.</p></div></div>")
_wire_en = ('<div class="grid2" style="align-items:start"><div><figure style="margin:0 0 20px"><div class="shot"><img src="{{ROOT}}img/gy271-wiring-sticks3-en.png" alt="Wiring the GY-271 to the M5StickS3" loading="lazy"></div><figcaption>Stick screen up, connector towards you.</figcaption></figure></div><div>'
  + tbl("Which wire goes where", [("3V3_L2", "VCC (3.3 V power)"), ("GND", "GND"), ("G1", "SCL (I²C clock)"), ("G2", "SDA (I²C data)"), ("DRDY", "leave unconnected")])
  + notice("<b>Do not touch EXT 5V, BAT and 5VIN.</b> The sensor is powered from 3V3_L2 only. Do not use the red Grove wire (5 V).")
  + "<p><b>Cardputer ADV</b> cannot be connected this way: the EXT header has 5 V but no 3.3 V, and 5 V must not go to the board. You need a 5 → 3.3 V regulator (AMS1117-3.3 or HT7333) and two 10 µF capacitors. The Magnetometer mode in the firmware exists for the stick only.</p></div></div>")

PAGES["magnetometer", "ru"] = compact(
 ["Как пользоваться",
  card("Просмотр: поле сейчас", "Поле крупно, полоса уровня, тип (переменное или постоянное), частота сети 50 или 60 Гц и значения X, Y, Z в гауссах.",
       ["Подключите датчик (схема ниже) и выберите в меню «Магнитометр».", "В первую секунду прибор запоминает нуль: держите датчик вдали от источника поля.", "Поднесите датчик к двигателю или катушке и читайте поле. Долгое нажатие обнуляет заново."], "s05-mag-view-ru.png"),
  card("Соленоид / катушка: есть поле или нет", "Три вердикта: «ПОЛЕ ЕСТЬ», «СЛАБОЕ ПОЛЕ» и «ПОЛЯ НЕТ». Быстрая проверка клапана или контактора.",
       ["Подержите датчик у исправного соленоида под током и долгим нажатием запомните эталон.", "Подносите датчик к остальным: прибор скажет, есть поле, слабее эталона больше чем на 20 % или нет.", "Поле не доказывает, что шток сдвинулся."], "s05-mag-solenoid-yes-ru.png")],
 notice("<b>Для двигателя</b> поставьте датчик сбоку, примерно посередине корпуса, и закрепите. <b>К катушкам и контакторам</b> подносите датчик только в изолированном щупе: голую плату к токоведущим частям нельзя.")
 + '<div style="height:12px"></div>' + notice("<b>Пока подключён магнитометр, тахометром пользоваться нельзя:</b> ИК-порт и разъём находятся на одной стороне стика."),
 ("Главные параметры", [
   ("Что показывает", "магнитное поле в гауссах, его тип (переменное 50/60 Гц или постоянное) и вердикт для соленоида"),
   ("Датчик", "плата GY-271, чип QMC5883P на 0x2C", "QMC5883L (0x0D) и HMC5883L (0x1E) прибор тоже распознаёт по регистру ID, но на железе проверен только QMC5883P"),
   ("Диапазон", "QMC: ±8 Гс; HMC: ±1,3 Гс", "выше диапазона на экране «Поле слишком сильное»"),
   ("Частота опроса", "QMC5883P около 260 Гц, QMC5883L 200 Гц, HMC5883L 75 Гц"),
   ("Пороги соленоида", "поля нет: меньше 0,05 Гс; слабое: слабее эталона больше чем на 20 %"),
   ("Подключение", "I²C: SCL G1, SDA G2, питание 3,3 В"),
   ("Устройства", "M5StickS3. На Cardputer ADV нет")],),
 detail("Подробно для специалистов", "расчёт, график, запись, пределы, код",
   tbl("Расчёт", [("Нуль", "среднее первой секунды после входа или по долгому нажатию; поле Земли вычитается"), ("Поле", "√(постоянная часть² + переменная²) по окну 0,5 с"),
     ("Частота сети", "фильтр Гёрцля по окну 1 с, 47–53 и 57–63 Гц; тон несёт не меньше 50 % переменной части. Определяются только 50 и 60 Гц ±2 Гц"),
     ("Тип «переменное»", "найдена частота сети и переменная часть не меньше 20 % поля"), ("Обновление", "расчёт около 13 раз в секунду, экран 10 раз в секунду")])
   + "<h3>График и запись</h3><p>После страницы «Просмотр» идёт график X, Y, Z на одной симметричной шкале. Масштаб меняется долгим нажатием синей кнопки: сейчас (12 секунд), 1, 3, 10 минут. Сырые данные можно записать (до 150 000 отсчётов, около 9 минут) и скачать с телефона файлом CSV; в браузере есть журнал проверок соленоидов до 500 записей.</p>"
   + "<h3>Пределы</h3>" + ul(["Прибор не калиброван: нет компенсации «твёрдого и мягкого железа», только вычитание нуля. Компаса нет.", "Это поле возле корпуса, не ток и не диагностика обмоток: обрыв и межвитковое замыкание не определить.", "Частоты, кроме 50 и 60 Гц, и гармоники не определяются. HMC5883L ловит только слабые поля.", "Искрящий контакт и неисправный автомат одним GY-271 не поймать.", "Насколько магнитометр полезен для диагностики двигателя, покажут записи на работающем двигателе."])
   + "<h3>Исходники</h3>" + srcs(["main/mag.cpp", "main/mag.h", "main/mag_calc.h", "tests/test_mag.cpp"])),
 extra=sec("wiring", "Подключение к стику", _wire_ru, alt=True), extra_alt=False)

PAGES["magnetometer", "en"] = compact(
 ["How to use",
  card("View: the field now", "The field in large figures, a level bar, the type (alternating or steady), the mains frequency 50 or 60 Hz and the X, Y, Z values in gauss.",
       ["Connect the sensor (the diagram below) and choose “Magnetometer” in the menu.", "In the first second the device stores a zero: keep the sensor away from the source.", "Bring the sensor to a motor or coil and read the field. A long press sets a new zero."], "s05-mag-view-en.png"),
  card("Solenoid / coil: is there a field", "Three verdicts: “FIELD PRESENT”, “WEAK FIELD” and “NO FIELD”. A quick check of a valve or contactor.",
       ["Hold the sensor at a healthy energised solenoid and store a reference with a long press.", "Bring the sensor to the others: the device says whether there is a field, more than 20 % weaker than the reference, or none.", "A field does not prove the rod moved."], "s05-mag-solenoid-yes-en.png")],
 notice("<b>For a motor</b> put the sensor on the side, about the middle of the housing, and fix it. <b>For coils and contactors</b> use an insulated probe only: do not bring the bare board near live parts.")
 + '<div style="height:12px"></div>' + notice("<b>While a magnetometer is connected, the tachometer cannot be used:</b> the IR port and the connector are on the same side of the stick."),
 ("Main parameters", [
   ("What it shows", "the magnetic field in gauss, its type (alternating 50/60 Hz or steady) and a verdict for a solenoid"),
   ("Sensor", "GY-271 board, QMC5883P chip at 0x2C", "QMC5883L (0x0D) and HMC5883L (0x1E) are also recognised by their ID register, but only the QMC5883P is tested on hardware"),
   ("Range", "QMC: ±8 G; HMC: ±1.3 G", "above the range the screen says “Field too strong”"),
   ("Sample rate", "QMC5883P about 260 Hz, QMC5883L 200 Hz, HMC5883L 75 Hz"),
   ("Solenoid thresholds", "no field: below 0.05 G; weak: more than 20 % weaker than the reference"),
   ("Connection", "I²C: SCL G1, SDA G2, 3.3 V power"),
   ("Devices", "M5StickS3. Not on the Cardputer ADV")],),
 detail("In detail, for specialists", "calculation, graph, recording, limits, code",
   tbl("Calculation", [("Zero", "the mean of the first second after entering or on a long press; the Earth’s field is subtracted"), ("Field", "√(steady part² + alternating part²) over a 0.5 s window"),
     ("Mains frequency", "Goertzel filter over a 1 s window, 47–53 and 57–63 Hz; the tone carries at least 50 % of the alternating part. Only 50 and 60 Hz ±2 Hz are found"),
     ("Type “alternating”", "a mains frequency is found and the alternating part is at least 20 % of the field"), ("Update rate", "calculation about 13 times a second, the screen 10 times a second")])
   + "<h3>Graph and recording</h3><p>After the “View” page comes a graph of X, Y, Z on one symmetrical scale. The time scale changes with a long press of the blue button: now (12 seconds), 1, 3, 10 minutes. Raw data can be recorded (up to 150,000 samples, about 9 minutes) and downloaded from the phone as a CSV file; the browser keeps a log of solenoid checks of up to 500 entries.</p>"
   + "<h3>Limits</h3>" + ul(["The device is not calibrated: no hard- and soft-iron compensation, only the zero is subtracted. There is no compass.", "It is the field near the housing, not a current or a winding diagnosis: an open circuit or a shorted turn cannot be found.", "Frequencies other than 50 and 60 Hz, and harmonics, are not found. The HMC5883L sees only weak fields.", "One GY-271 cannot catch a sparking contact or a faulty breaker.", "How useful the magnetometer is for motor diagnosis will show with recordings on a running motor."])
   + "<h3>Source</h3>" + srcs(["main/mag.cpp", "main/mag.h", "main/mag_calc.h", "tests/test_mag.cpp"])),
 extra=sec("wiring", "Wiring to the stick", _wire_en, alt=True), extra_alt=False)

# ================================================================= TACHOMETER
PAGES["tachometer", "ru"] = compact(
 ["Как пользоваться",
  card("Замер оборотов", "ИК-светодиод стика светит на вал, приёмник ловит отражение от метки. Один ряд ответов — один оборот.",
       ["Наклейте светлую отражающую метку на вал или торец муфты.", "В меню выберите «Тахометр» и направьте ИК-конец стика на метку с 5–15 см.", "Читайте обороты: число появляется после 11 проходов метки. Без ровной серии меток экран пишет «нет устойчивого сигнала»."], "s05-tacho-graph-15s-ru.png"),
  card("График и проверка", "Рядом с оборотами по метке видны обороты из спектра вибрации: одно проверяет другое.",
       ["График оборотов за 15 секунд, 1 и 3 минуты (масштаб — долгим нажатием синей кнопки).", "Зелёная полоса показывает ±1 % от среднего: видно, плавают ли обороты.", "Проверить прибор можно по диску из Telegram-бота: две метки через 120°."])],
 notice("<b>Пока к стику подключён магнитометр, тахометром пользоваться нельзя:</b> ИК-порт и разъём находятся на одной стороне. На экране тахометра появится подсказка «Отключите магнитометр»."),
 ("Главные параметры", [
   ("Что показывает", "обороты вала (об/мин): текущие, среднее, разброс; график"),
   ("Принцип", "ИК-светодиод и ИК-приёмник стика, несущая 38 кГц, около 770 опросов в секунду"),
   ("Дистанция", "5–15 см до метки"),
   ("Метка", "светлая отражающая наклейка на вал или муфту"),
   ("Устойчивость", "число показывается, когда 10 периодов подряд совпадают в пределах ±20 %: свет лампы или блик числа не дают"),
   ("Точность", "сверка с поверенным тахометром не проводилась", "диапазон оборотов, который гарантируется, не измерен"),
   ("Устройства", "M5StickS3. У Cardputer ADV есть ИК-светодиод, но нет приёмника")],),
 detail("Подробно для специалистов", "расчёт, пределы, код",
   tbl("Расчёт", [("Обороты", "медиана последних оборотов; среднее и разброс по окну; ячейка графика 250 мс"), ("Импульс", "526 мкс, пауза 790 мкс"), ("Потеря метки", "нет ответа дольше 4 периодов опроса (около 5 мс): метка прошла; нет метки 2 секунды: обороты 0"), ("Питание", "ИК включается только пока открыт экран тахометра (нужна шина 5 В)")])
   + "<h3>Пределы</h3>" + ul(["Блестящая метка на ярком солнце или рядом с мощной лампой может мешать приёмнику.", "Скольжение двигателя и нагрузку прибор оценивает по сравнению с синхронной частотой: это подсказка, а не замер мощности."])
   + "<h3>Исходники</h3>" + srcs(["main/tacho.cpp", "main/tacho.h", "main/machine.cpp"])))
PAGES["tachometer", "en"] = compact(
 ["How to use",
  card("Measuring speed", "The stick’s IR LED shines at the shaft and the receiver catches the reflection from the mark. One group of answers is one revolution.",
       ["Stick a light reflective mark on the shaft or the coupling face.", "Choose “Tachometer” in the menu and point the IR end of the stick at the mark from 5–15 cm.", "Read the speed: the number appears after 11 passes of the mark. Without a steady series of marks the screen says “no steady signal”."], "s05-tacho-graph-15s-en.png"),
  card("Graph and check", "Next to the speed from the mark you can see the speed found in the vibration spectrum: one checks the other.",
       ["A graph of speed over 15 seconds, 1 and 3 minutes (change the scale with a long press of the blue button).", "The green band shows ±1 % of the mean: you can see whether the speed drifts.", "To check the device use the disk from the Telegram bot: two marks 120° apart."])],
 notice("<b>While a magnetometer is connected to the stick, the tachometer cannot be used:</b> the IR port and the connector are on the same side. The tachometer screen then says “Unplug the magnetometer”."),
 ("Main parameters", [
   ("What it shows", "shaft speed (rpm): current, mean, spread; a graph"),
   ("Principle", "the stick’s IR LED and IR receiver, 38 kHz carrier, about 770 looks a second"),
   ("Distance", "5–15 cm to the mark"),
   ("Mark", "a light reflective sticker on the shaft or coupling"),
   ("Steadiness", "a number is shown when 10 periods in a row agree within ±20 %: a lamp or a glare gives no number"),
   ("Accuracy", "no comparison with a calibrated tachometer yet", "the range of speeds that is guaranteed has not been measured"),
   ("Devices", "M5StickS3. The Cardputer ADV has an IR LED but no receiver")],),
 detail("In detail, for specialists", "calculation, limits, code",
   tbl("Calculation", [("Speed", "median of the last revolutions; mean and spread over the window; graph cell 250 ms"), ("Burst", "526 µs, pause 790 µs"), ("Mark lost", "no answer for more than 4 poll periods (about 5 ms): the mark has passed; no mark for 2 seconds: speed 0"), ("Power", "the IR is on only while the tachometer screen is open (needs the 5 V rail)")])
   + "<h3>Limits</h3>" + ul(["A glossy mark in bright sun or near a strong lamp may disturb the receiver.", "Motor slip and load are judged against synchronous speed: a hint, not a power measurement."])
   + "<h3>Source</h3>" + srcs(["main/tacho.cpp", "main/tacho.h", "main/machine.cpp"])))

# ================================================================= SOUND
PAGES["sound", "ru"] = compact(
 ["Как пользоваться",
  card("Шум агрегата", "Встроенный микрофон слушает агрегат. Он включается только на экранах шумомера.",
       ["В меню выберите «Шумомер» и подождите секунду-две, пока пойдут данные.", "Поднесите прибор к агрегату и смотрите полосы: кавитация, подшипники, удары. Они появляются только выше 42 дБ(A).", "Сравнивайте с исправным агрегатом: важна разница, а не абсолютные дБ."], "s05-sound-graph-now-ru.png"),
  card("Фон помещения", "Чтобы шум соседних механизмов не мешал, запишите фон и вычтите его из замера.",
       ["Долгое нажатие большой кнопки (на Cardputer — Enter): через 2 секунды начнётся запись фона на 3 секунды.", "Дальше фон вычитается из замера.", "Повторное долгое нажатие сбрасывает фон."])],
 notice("<b>Это не поверенный шумомер.</b> Микрофон не калиброван, уровень в дБ(A) точен примерно до ±5 дБ."),
 ("Главные параметры", [
   ("Что показывает", "уровень шума дБ(A), кавитация, шум подшипников, удары"),
   ("Микрофон", "встроенный ES8311, оцифровка 16 кГц"),
   ("Спектр на графике", "58 полос от 50 Гц до 8 кГц: выше микрофон стика не слышит"),
   ("Точность", "уровень примерно ±5 дБ", "микрофон не калиброван"),
   ("Порог тишины", "42 дБ(A): ниже полосы не показываются"),
   ("Устройства", "M5StickS3 и Cardputer ADV")],),
 detail("Подробно для специалистов", "расчёт, график, тест, код",
   tbl("Расчёт", [("Блок анализа", "стик: 1024 отсчёта, 64 мс, 15,6 Гц на линию; Cardputer: 512 отсчётов, 32 мс, 31 Гц на линию", "обновление около 10 раз в секунду"),
     ("Кавитация", "насколько широкополосен и ровен шум в полосе 1–7 кГц"), ("Подшипники", "доля полосы 3–8 кГц в звуке"), ("Удары", "эксцесс сигнала после высокочастотного фильтра"),
     ("Фон", "ожидание 2 с, запись 3 с"), ("Тест", "файл из Telegram-бота, 5 проверок: микрофон, кавитация, подшипники, удары, ступенька уровня")])
   + "<h3>График</h3><p>Масштаб времени меняется долгим нажатием синей кнопки: «сейчас» это столбики спектра, а за 1, 3 и 10 минут цветная карта (время по горизонтали, частота по вертикали, цвет по уровню 20–80 дБ от синего к красному).</p>"
   + "<h3>Пределы</h3>" + ul(["Признаки кавитации и износа подшипников — подсказка, их нужно подтверждать вибрацией и осмотром.", "У Cardputer усиление выше на 24 дБ, смещение шкалы учтено, но точность хуже."])
   + "<h3>Исходники</h3>" + srcs(["main/soundmeter.cpp", "main/soundmeter.h", "main/soundtest.cpp"])))
PAGES["sound", "en"] = compact(
 ["How to use",
  card("Machine noise", "The built-in microphone listens to the machine. It is on only on the sound level meter screens.",
       ["Choose “Sound level meter” in the menu and wait a second or two until data comes.", "Bring the device to the machine and watch the bars: cavitation, bearings, impacts. They appear only above 42 dB(A).", "Compare with a healthy machine: the difference matters, not the absolute dB."], "s05-sound-graph-now-en.png"),
  card("Room background", "So that the noise of neighbouring machines does not interfere, record the background and subtract it.",
       ["A long press of the big button (Enter on the Cardputer): after 2 seconds it records the background for 3 seconds.", "After that the background is subtracted from the reading.", "Another long press clears the background."])],
 notice("<b>This is not a calibrated sound level meter.</b> The microphone is not calibrated; the dB(A) level is good to about ±5 dB."),
 ("Main parameters", [
   ("What it shows", "noise level dB(A), cavitation, bearing noise, impacts"),
   ("Microphone", "built-in ES8311, sampled at 16 kHz"),
   ("Spectrum on the graph", "58 bands from 50 Hz to 8 kHz: above that the stick’s microphone hears nothing"),
   ("Accuracy", "level about ±5 dB", "the microphone is not calibrated"),
   ("Quiet threshold", "42 dB(A): below it the bars are not shown"),
   ("Devices", "M5StickS3 and Cardputer ADV")],),
 detail("In detail, for specialists", "calculation, graph, test, code",
   tbl("Calculation", [("Analysis block", "stick: 1024 samples, 64 ms, 15.6 Hz per line; Cardputer: 512 samples, 32 ms, 31 Hz per line", "updated about 10 times a second"),
     ("Cavitation", "how broadband and flat the noise is in the 1–7 kHz band"), ("Bearings", "share of the 3–8 kHz band in the sound"), ("Impacts", "kurtosis of the high-passed signal"),
     ("Background", "wait 2 s, record 3 s"), ("Test", "a file from the Telegram bot, 5 checks: microphone, cavitation, bearings, impacts, level step")])
   + "<h3>Graph</h3><p>The time scale changes with a long press of the blue button: “now” shows spectrum bars, and over 1, 3 and 10 minutes a coloured map (time across, frequency up, colour by level 20–80 dB from blue to red).</p>"
   + "<h3>Limits</h3>" + ul(["Signs of cavitation and bearing wear are hints; confirm them with vibration and inspection.", "The Cardputer has 24 dB more gain; the offset allows for it, but accuracy is worse."])
   + "<h3>Source</h3>" + srcs(["main/soundmeter.cpp", "main/soundmeter.h", "main/soundtest.cpp"])))

# ================================================================= BRIDGE
PAGES["bridge", "ru"] = compact(
 ["Как пользоваться",
  card("Включение", "На стике режим «Инклинометр» включается вкладкой на странице прибора в телефоне: кнопками в его экран не попасть. На Cardputer он в меню.",
       ["Откройте страницу прибора на телефоне, вкладка «Инклинометр».", "Положите прибор плашмя и твёрдо, экраном вверх. На судне передним краем к носу (или как указано в настройках).", "Нажмите «Включить режим «Инклинометр»». Замер длительный: подключите стик к зарядке или повербанку."], "s05-bridge-1-ru.png"),
  card("Экраны и выход", "Три экрана: наклон, качка (периоды, размах, ускорения, удары) и вибрация основания. Пока режим идёт, ожидание и автовыключение не работают.",
       ["Короткое нажатие большой кнопки листает экраны.", "Долгое нажатие выходит из режима; остановить можно и в браузере. Боковая кнопка ничего не делает.", "Ноль ставится одной кнопкой (на стике долгое нажатие): «Принять положение за 0»."], "s05-bridge-2-ru.png")],
 notice("<b>Профиль «Судно».</b> Расчёт GM, параметрический резонанс, период встречи с волной, ускорение в носу, данные судна, механизмы судна, IMO и судовые системы в паспорте включаются в настройках страницы: «Профиль «Судно»». По умолчанию он выключен; если данные судна уже были введены, включается сам.")
 + notice("<b>GM — грубая оценка (ошибка 20–30 % и больше).</b> Она показывает тенденцию, но не заменяет расчёт остойчивости. Работает только в профиле «Судно». Для лодки, прицепа или крана точность не проверялась."),
 ("Главные параметры", [
   ("Что показывает", "наклон по двум осям (вбок и вдоль), периоды и размах качки, вертикальное ускорение, вибрация основания"),
   ("Датчик", "встроенный акселерометр", "положение определяется по гравитации; ноль задаётся в приборе, ровная поверхность не обязательна"),
   ("Для судов: данные судна", "ширина, длина, осадка, скорость, высота прибора: вводятся в браузере", "профиль «Судно»"),
   ("Для судов: резонанс", "предупреждение о параметрическом резонансе (период качки вдвое больше периода встречи) и об обычном", "профиль «Судно»"),
   ("Для судов: GM", "грубая оценка по периоду качки", "профиль «Судно»"),
   ("Устройства", "M5StickS3 и Cardputer ADV; вибрация основания только на стике")],),
 detail("Подробно для специалистов", "расчёт, пределы, код",
   tbl("Расчёт", [("Частота движения", "4 отсчёта в секунду (средние по блокам)"), ("История", "512 отсчётов = 128 с; период качки ищется в диапазоне 2–40 с")])
   + "<h3>Пределы</h3>" + ul(["Период ищется, только когда есть заметная качка: на месте шум тоже даёт «периоды», их прибор отбрасывает.", "Параметрический резонанс считается по периоду встречи, полученному из вертикального движения: это приближение."])
   + "<h3>Исходники</h3>" + srcs(["main/bridge.cpp", "main/bridge.h", "main/bridge_mode.h", "main/orient.cpp"])))
PAGES["bridge", "en"] = compact(
 ["How to use",
  card("Switching on", "On the stick the “Inclinometer” mode is switched on by a tab on the device page in the phone: the buttons cannot reach its screen. On the Cardputer it is in the menu.",
       ["Open the device page on a phone, the “Inclinometer” tab.", "Lay the device flat and firm, screen up. On a ship its front edge towards the bow (or as set in the settings).", "Press “Switch on Inclinometer”. The reading is long: connect the stick to a charger or a power bank."], "s05-bridge-1-en.png"),
  card("Screens and leaving", "Three screens: tilt, motion (periods, amplitude, accelerations, slams) and base vibration. While the mode runs, idle mode and auto-off do not work.",
       ["A short press of the big button flips the screens.", "A long press leaves the mode; you can stop it in the browser too. The side button does nothing.", "One button sets the zero (a long press on the stick): “Take this position as 0”."], "s05-bridge-2-en.png")],
 notice("<b>The “Ship” profile.</b> The GM estimate, parametric resonance, the encounter period, the bow acceleration, the ship data, the ship’s machinery, the IMO and the ship systems in the passport are switched on in the page settings: “Ship profile”. It is off by default; if ship data were entered before, it switches on by itself.")
 + notice("<b>GM is a rough estimate (20–30 % off or more).</b> It shows the trend but does not replace a stability calculation. It works only in the “Ship” profile. For a boat, a trailer or a crane the accuracy has not been checked."),
 ("Main parameters", [
   ("What it shows", "tilt on two axes (sideways and lengthways), roll and pitch periods and amplitude, vertical acceleration, base vibration"),
   ("Sensor", "built-in accelerometer", "position from gravity; the zero is set in the device, a level surface is not required"),
   ("For ships: ship data", "beam, length, draught, speed, device height: entered in the browser", "“Ship” profile"),
   ("For ships: resonance", "a warning of parametric resonance (roll period twice the encounter period) and of ordinary resonance", "“Ship” profile"),
   ("For ships: GM", "a rough estimate from the roll period", "“Ship” profile"),
   ("Devices", "M5StickS3 and Cardputer ADV; base vibration on the stick only")],),
 detail("In detail, for specialists", "calculation, limits, code",
   tbl("Calculation", [("Motion rate", "4 samples a second (block means)"), ("History", "512 samples = 128 s; a roll period of 2–40 s is searched for")])
   + "<h3>Limits</h3>" + ul(["A period is looked for only when there is a clear swing: at rest noise has “periods” too, and the device discards them.", "Parametric resonance uses the encounter period derived from vertical motion, which is an approximation."])
   + "<h3>Source</h3>" + srcs(["main/bridge.cpp", "main/bridge.h", "main/bridge_mode.h", "main/orient.cpp"])))

# ================================================================= MEASUREMENT (manual)
def _pic(names, l, alt):
    ims = "".join(f'<img src="{{{{ROOT}}}}img/s05-{n}-{l}.png" alt="" loading="lazy" style="width:100%;border-radius:8px;border:4px solid #18222E;image-rendering:pixelated">' for n in names)
    return f'<figure style="margin:0" aria-label="{alt}"><div style="display:grid;grid-template-columns:1fr 1fr;gap:10px">{ims}</div></figure>'
def _phones(names, l, alt):
    ims = "".join(f'<img src="{{{{ROOT}}}}img/s05-{n}-{l}.png" alt="" loading="lazy" style="width:100%;border-radius:10px;border:1px solid #2a3a4c">' for n in names)
    return f'<figure style="margin:0" aria-label="{alt}"><div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;max-width:420px">{ims}</div></figure>'
PAGES["measurement", "ru"] = (
 sec("m1", "Как проходит замер", '<p>Замер ведёт страница прибора в телефоне. Стик показывает, куда его поставить, отсчёт, ход замера и результат. В меню стика пункта замера нет: замер открывается на странице, вкладка «Пошаговый замер вибрации». Пока вы выбираете замер на странице, стик показывает экран «Работа с браузером» и адрес страницы; верхняя кнопка закрывает его. Только M5StickS3.</p>'
   + '<div class="grid2" style="align-items:start">' + _pic(["meas-browser","meas-countdown","meas-running","meas-result"], "ru", "Экраны стика при замере: работа с браузером, отсчёт, ход замера, результат") + '<div>'
   + tbl("", [("1. Откройте страницу", "На телефоне, подключённом к сети KAMERTON, откройте страницу прибора и вкладку «Пошаговый замер вибрации»."), ("2. Быстрый или полный", "«Быстрый, 1 точка»: одна точка, без паспорта, замер не сохраняется. «Полный»: все точки по очереди, итог и отчёт."), ("3. Что меряем", "Насос горизонтальный, насос вертикальный или юнит (неразборный агрегат, например компрессор или кондиционер). Затем точка: мотор или насос, у муфты или с торца."), ("4. Мерить", "Кнопка «Мерить» запускает замер. «Пропустить» переходит к следующей точке, «Назад» возвращается. Когда вы нажали «Мерить», стик показывает точку красной меткой на картинке и начинает отсчёт."), ("5. Уберите руку", "Отсчёт перед замером 10 секунд (на странице можно выбрать 30 или 60). Уберите руку и не трогайте стик."), ("6. Идёт замер", "Полоса показывает ход замера. Если стик сдвинули, отсчёт начнётся заново. Верхняя кнопка стика отменяет замер."), ("7. Результат", "Буква зоны A–D, виброскорость и оценка на стике и на странице. Дальше «Ещё раз», другая точка (выбирается сверху) или «Новый замер».")])
   + '<p class="small">Если телефон погас, точка всё равно доводится до конца, а результат ждёт страницу.</p></div></div>')
 + sec("m2", "Быстрый и полный", '<div class="grid2" style="align-items:start">' + _phones(["phone-meas-choose","phone-meas-point"], "ru", "Страница прибора: выбор замера и точки") + '<div>' + tbl("", [("Быстрый", "Одна точка по вашему выбору. Без паспорта, итога и сохранения. Подходит, когда нужно быстро понять, в порядке ли агрегат, или решить, на какой механизм смотреть первым."), ("Полный", "Все точки по очереди: на насосе четыре (мотор у муфты, мотор с торца, насос у муфты, насос с торца), на юните по умолчанию одна, до четырёх по выбору на странице. После них итог и отчёт."), ("Юнит", "По умолчанию одна точка, на странице можно выбрать от одной до четырёх. Стик ставится любой стороной: прибор сам определяет положение."), ("Паспорт", "«Какой насос?»: система, номер, мощность, обороты, тип. Его можно пропустить кнопкой «Без паспорта», но с паспортом оценка точнее. Паспорт запоминается."), ("Магнитометр", "Если он подключён, на каждой точке записывается магнитное поле как справка, без вердикта. Отключить запись можно галочкой «Запись магнитометра не нужна». Подробнее: <a href=\'../magnetometer/\'>«Магнитометр»</a>.")]) + '</div></div>', alt=True)
 + sec("m3", "Кнопки стика", tbl("", [("Во время замера", "верхняя кнопка: отмена"), ("На экране «Работа с браузером» и после замера", "верхняя кнопка: выход"), ("Всё остальное", "делается на странице в телефоне")]) + '<p class="small">Подпись внизу экрана всегда показывает, что делает кнопка сейчас. Как крепить стик, нормы и пределы метода: страница <a href="../vibration/">«Вибрация»</a>. Пока подключён магнитометр, ИК-порт закрыт и тахометром пользоваться нельзя.</p>'))
PAGES["measurement", "en"] = (
 sec("m1", "How a reading goes", '<p>The device page on the phone leads the reading. The stick shows where to put it, the countdown, the progress and the result. There is no reading item in the stick menu: it opens on the page, the “Step-by-step vibration test” tab. While you set the reading up on the page, the stick shows a “Controlled by the browser” screen with the page address; the top button closes it. M5StickS3 only.</p>'
   + '<div class="grid2" style="align-items:start">' + _pic(["meas-browser","meas-countdown","meas-running","meas-result"], "en", "Stick screens during a reading: controlled by the browser, countdown, progress, result") + '<div>'
   + tbl("", [("1. Open the page", "On a phone connected to the KAMERTON network open the device page and the “Step-by-step vibration test” tab."), ("2. Quick or full", "“Quick, 1 point”: one point, no passport, the reading is not saved. “Full”: all points in turn, a summary and a report."), ("3. What to test", "A horizontal pump, a vertical pump or a unit (a sealed machine that cannot be taken apart, such as a compressor or an air-conditioning unit). Then the point: motor or pump, at the coupling or at the far end."), ("4. Measure", "“Measure” starts the reading. “Skip” goes to the next point, “Back” returns. Once you press “Measure”, the stick shows the point as a red mark in the picture and starts the countdown."), ("5. Hands off", "A 10 second countdown before the reading (30 or 60 can be chosen on the page). Take your hand away and do not touch the stick."), ("6. Measuring", "The bar shows progress. If the stick is moved, the countdown starts again. The top button of the stick cancels."), ("7. Result", "The zone letter A–D, the velocity and an assessment on the stick and on the page. Then “Again”, another point (chosen at the top) or “New reading”.")])
   + '<p class="small">If the phone goes dark, the point is still finished and the result waits for the page.</p></div></div>')
 + sec("m2", "Quick and full", '<div class="grid2" style="align-items:start">' + _phones(["phone-meas-choose","phone-meas-point"], "en", "The device page: choosing a reading and a point") + '<div>' + tbl("", [("Quick", "One point of your choice. No passport, summary or saving. Good when you need to see quickly whether a machine is fine, or to decide which machine to look at first."), ("Full", "All points in turn: four on a pump (motor at the coupling, motor far end, pump at the coupling, pump far end); on a unit one by default, up to four as chosen on the page. Then a summary and a report."), ("Unit", "One point by default; on the page you can choose from one to four. The stick can be placed any way up: the device finds its position by itself."), ("Passport", "“Which pump?”: system, number, power, speed, type. It can be skipped with “No passport”, but with a passport the assessment is more exact. The passport is remembered."), ("Magnetometer", "If connected, it records the field at each point for reference, with no verdict. Switch the recording off with the tick “No magnetometer recording”. More: <a href=\'../magnetometer/\'>“Magnetometer”</a>.")]) + '</div></div>', alt=True)
 + sec("m3", "Stick buttons", tbl("", [("During a reading", "top button: cancel"), ("On the “Controlled by the browser” screen and after a reading", "top button: leave"), ("Everything else", "is done on the page in the phone")]) + '<p class="small">The caption at the bottom of the screen always shows what the button does now. How to fix the stick, the norms and the limits of the method: the <a href="../vibration/">“Vibration”</a> page. While a magnetometer is connected, the IR port is covered and the tachometer cannot be used.</p>'))
TITLES = {"measurement": {"ru": ("Пошаговый замер вибрации", "Как провести быстрый и полный замер вибрации со страницы прибора: горизонтальный и вертикальный насос, юнит, экраны стика."),
                          "en": ("Step-by-step vibration test", "How to do a quick and a full step-by-step vibration test from the device page: horizontal and vertical pumps, units, the stick screens.")}}
