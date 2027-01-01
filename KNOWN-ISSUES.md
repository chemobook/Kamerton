# Известные ограничения и проблемы / Known issues

Актуально для **0.5.4**. Обновляется при каждом релизе. / Current for **0.5.4**. Updated with every release.

## Точность и метод / Accuracy and method
- **Сверка с поверенным прибором ещё не проведена.** Тесты проверяют расчёт, а не датчик (его чувствительность, фильтр, крепление). См. [docs/verification.md](docs/verification.md).
  *Not yet checked against a calibrated instrument. Tests check the calculation, not the sensor.*
- Выше 740 Гц стик не измеряет; у границы фильтр датчика уже занижает (около −30 % на 740 Гц).
- Выше 800 Гц возможно «отражение» частот в рабочую полосу; насколько фильтр датчика подавляет их, не измерено.
- Граница 10 Гц: машина на 600 об/мин может занизить до −25 %. Обходной путь — нижняя граница 5 Гц в настройках.
- БПФ 512 занижает виброскорость внизу полосы (до −12 % на 12,5 Гц). Для виброскорости используйте значение по умолчанию.
- Высота линии на спектре между отсчётами занижается до 15 %. На скорость и зону не влияет.

## Устройства / Devices
- **Cardputer ADV:** виброметра нет (с 0.3.6). Вернётся с внешним датчиком на проводе.
- **M5StickS3:** около 120 КБ свободной памяти после старта. В 0.3.5 под нагрузкой (два живых графика, частые загрузки страницы) память на Cardputer почти кончалась; в 0.3.7 отдельного теста нагрузки нет.
- **Долговременная работа 24–72 часа** на обоих приборах ещё не проверена. Тест под нагрузкой дольше часа был только на 0.3.5.
- Веб-интерфейс: защита от перебора пароля есть (5 неверных попыток — блокировка на 30 с, тесты в tests/test_server.cpp). Отладочная сборка (`sdkconfig.debug`) в релизы не входит.
  *Web interface: password brute-force protection is in place (5 wrong tries lock for 30 s). The debug build is not released.*

## Новое в 0.5.2 / New in 0.5.2
- **Паузы живого графика на стике:** до ~1,8 с раз в несколько минут; причина не подтверждена. В 0.5.4 сокращены ожидания веб-сервера (вероятная причина, проверка на приборе: прогон 0.5.4). Расчёт замера не затронут.
  *Live graph stalls on the stick: up to ~1.8 s every few minutes; cause not confirmed. 0.5.4 shortens the web server's waits (the likely cause; being checked on the device). Measurements are not affected.*
- **Ожидание стика:** на батарее стик засыпает через 15 минут после последнего действия; на кабеле питания открытая и видимая страница с графиком его держит (0.5.4; проверено сутками на стике).
  *Stick standby: on the battery the stick sleeps 15 minutes after the last action; on USB an open, visible graph page keeps it awake (0.5.4; checked for 24 hours on the stick).*
- **Память стика:** минимум свободной внутренней памяти за время работы около 15 КБ (при нескольких открытых страницах).
  *Stick memory: the lowest free internal memory seen in use is about 15 KB (with several pages open).*
- **Медленная страница:** большой пакет спектра (S, ~25 КБ) для медленного клиента может задержать отправку до ~0,43 с; клиент, который не читает 10 с, отключается.
  *Slow page: a large spectrum packet (S, ~25 KB) can delay sending to a slow client by up to ~0.43 s; a client that does not read for 10 s is dropped.*
- **Cardputer ADV 0.5.4 на приборе не проверялась** (сборка и тесты на компьютере проходят; проверен только стик). Обновление по воздуху 0.5.3 → 0.5.4 на приборе не проверялось.
  *Cardputer ADV 0.5.4 has not been tried on the device (it builds and passes the computer tests; only the stick was checked). The over-the-air update 0.5.3 → 0.5.4 has not been tried on a device.*
- **Страница иногда переподключается к стику** (примерно раз в час за сутки прогона), один сбой связи около 10 с за сутки; возвращается сама. Разбирается.
  *The page reconnects to the stick now and then (about once an hour in a 24-hour run); one link loss of about 10 s in 24 hours, recovered on its own. Being investigated.*
- **Версия 0.5.2 (не ставьте её): карта частот шумомера сдвинута** (исправлено в 0.5.3). Расчёт дБ(А) и полос не затронут. На Cardputer в 0.5.2 карта шумомера почти не получала кадров (исправлено в 0.5.3).
  *Version 0.5.2 (do not install): the sound level meter's frequency map is shifted; fixed in 0.5.3. dB(A) and band values are not affected. On the Cardputer the 0.5.2 map also got almost no frames (fixed in 0.5.3).*
- **Подвисания живого графика вибрации:** в сборке 0.5.2-c8 раз в ~5 минут поток замирал на 0,7–3,9 с при чистом пинге; в последнем прогоне (0.5.2, 30 минут) не повторилось, кроме паузы, когда Chrome усыпил скрытую вкладку. Причина не доказана. Расчёт замера вибрации это не затрагивает.
  *Live vibration graph stalls: in build c8 the stream froze for 0.7–3.9 s about every 5 minutes with clean ping; not seen in the last 30-minute run except when Chrome put a hidden tab to sleep. Cause not proven; measurements are not affected.*
- **Cardputer:** две открытые страницы держит, третья переподключается каждые 2 секунды (правка готова, будет в следующей версии). Шаг спектра звука 31,25 Гц (на стике 15,6 Гц).
  *Cardputer keeps two open pages; a third reconnects every 2 s (fix is ready for the next version). Sound spectrum step is 31.25 Hz (stick: 15.6 Hz).*
- **Стик:** при открытии второй страницы свободная память кратковременно падает примерно до 10 КБ.
  *Stick: opening a second page briefly drops free memory to about 10 KB.*
- **Не проверено:** обновление по воздуху 0.5.1 → 0.5.2 (проверим после публикации); частота магнитометра; перегруз микрофона на железе.
  *Not checked: over-the-air update 0.5.1 → 0.5.2; magnetometer rate; microphone overload on hardware.*
- **Ожидание при открытой странице:** стик уходит в ожидание через 15 минут после последнего действия на самом стике или на странице (открытая страница сверх этого срока его не держит); страница пишет «Стик в ожидании: графики остановлены» и кнопку «Разбудить». Так задумано (бережёт от нагрева), но для длинной записи с одной открытой страницей это неудобно. Наблюдали на сборке 0.5.2-c8.
  *With a page open the stick still enters standby 15 minutes after the last action on the stick or in the page; the page shows "Разбудить" (wake). By design (heat), but inconvenient for a long unattended recording.*

## Новое в 0.5.1, не проверено / New in 0.5.1, not yet checked
- **Проверено владельцем на стике:** графики страницы (сборка 0.5.1-c12). Остальное ниже на живом приборе не проверялось или проверялось не до конца.
  *Checked by the owner on the stick: the page graphs (build 0.5.1-c12). The rest below was not checked, or not fully.*
- **График вибрации** в части секунд повторяет предыдущее значение (поток приходит неровно; самая длинная пауза в проверке 216 мс).
  *The vibration graph repeats the previous value in some seconds (the stream arrives unevenly; the longest gap in the check was 216 ms).*
- **Предупреждение о перегрузе микрофона** не проверено на громком звуке; пороги перегруза подобраны по сигналу, не по поверенному источнику.
  *The microphone overload warning has not been tried on a loud sound.*
- **Ручной замер со стика** (долгое нажатие синей кнопки), хранение десяти замеров и переход в карточку: на вибрации, магнитометре и звуке пробован владельцем на ранних сборках (c4–c5), на тахометре не пробовался, после c5 не повторялся.
  *The manual measurement from the stick and its path into the card were tried by the owner on vibration, magnetometer and sound in early builds (c4–c5), not on the tachometer, and not repeated since c5.*
- **Карточка:** файл ZIP формата 3 проверен тестами на компьютере и браузером; на телефонах разных марок и с большими фотографиями (до 10 штук по 400 КБ) не пробовалась.
  *The device card was tested on a computer and in a browser; not on phones of several makes or with ten photos.*
- **Cardputer ADV:** 0.5.1 на приборе не запускали: прошивка собирается и проходит тесты на компьютере; карточка и графики есть в странице, ручного замера на нём нет.
  *Cardputer ADV: 0.5.1 has not been run on the device.*
- **Карта частот шумомера** показывает до 26 кадров в секунду (по умолчанию; на стике на деле около 23); если страница на вашем телефоне тормозит, переключите на 10.
  *The sound map shows up to 26 frames a second (the default; about 23 on the stick in practice); if the page is slow on your phone, switch to 10.*

## Новое в 0.5.0, не проверено на железе / New in 0.5.0, not yet checked on hardware
- **QR-код сети** (в «Настройках», модуль 4 px) читается камерой телефона: проверено владельцем на стике.
  *The Wi-Fi QR code in Settings is read by a phone camera: checked by the owner on the stick.*
- **Тахометр:** критерии «устойчивого сигнала» проверены только на синтетических потоках, на настоящем стике с меткой не проверены; задержка первого числа и ложные числа при сильном солнце или лампе неизвестны. Раз в час возможно одно короткое ложное число в очень шумных условиях.
  *The steady-signal criteria of the tachometer were tested on synthetic streams only, not on a real stick with a mark.*
- **«Инклинометр» на стике** открывается только командой со страницы; открытие и живой график на железе не проверены.
  *The Inclinometer screens open from the page only; not verified on the device.*
- **Профиль «Судно»** хранится в браузере (localStorage); в другом браузере он включится сам, только если данные судна есть в приборе.
  *The "Ship" profile is kept in the browser; another browser switches it on only if ship data is stored on the device.*
- **Юнит:** число точек выбирается на странице и не хранится на приборе между перезапусками.
  *The number of unit points is chosen on the page; it is not kept across restarts.*
- **Замер вибрации ведёт страница:** экраны стика («Работа с браузера» с адресом, отсчёт, ход, результат) показываются по команде страницы; на железе не проверены. Если страница замолчала (телефон погас) в начатой точке, точка доводится до конца, результат ждёт страницу; если страница молчит больше 3 минут и ничего не мерится, стик возвращается к «Виброметру». Сторож времени проверен только тестом на компьютере.
  *The page drives the vibration test: the stick shows "controlled from the browser" with the address, then the countdown, the progress and the result; not verified on the device. A started point finishes even if the phone goes dark, and the result waits for the page; after more than 3 minutes of silence with nothing measured the stick goes back to the Vibration screen. The timer is tested on a computer only.*
- **Магнитометр:** на настоящем насосе (поле от двигателя, шум от питания) не проверялся. Частота выборки около 260 Гц (по замеру), а не 200 Гц.
  *Magnetometer: not yet checked on a real pump (motor field, supply noise). The sample rate is about 260 Hz (measured), not 200 Hz.*
- **Cardputer ADV:** в 0.5.0 у него нет новых функций (замера вибрации, магнитометра, графиков, режима ожидания; виброметра на нём нет с 0.3.6). Обновилась только веб-страница; прошивка собирается и проходит тесты на компьютере, но на самом приборе эту версию не запускали.
  *Cardputer ADV: no new functions in 0.5.0 (no Vibration test, Magnetometer, graphs or standby on it; no vibration meter since 0.3.6). Only the web page is updated; the firmware builds and passes the computer tests, but this version has not been run on the device.*
- **Режим ожидания** (5 минут: экран тускнеет, датчики стоят, 80 МГц; 10 минут: на батарее выключение, на USB заглушка без радио и экрана): долговременная работа (часы и сутки) не проверялась; что делает микросхема питания на USB при выключении, неизвестно, поэтому на USB стик не выключается, а только гасит экран и радио.
  *Standby (5 min: screen dims, sensors stop, 80 MHz; 10 min: off on the battery, a radio-and-screen-off stub on USB): long runs have not been checked; what the power chip does on USB when told to switch off is not known, so on USB the stick only turns the screen and radio off.*

## Сеть и безопасность / Network and security
- Пароль собственной сети генерируется при первом запуске каждой прошивки и показывается на экране (см. 0.3.5 в CHANGELOG).

## Анализ и отчёт / Analysis and report
- Бот и сервер разбора из прибора убраны (0.5.1). Разбор делает ваш ИИ по файлу карточки; ИИ — помощник, а не гарантия: разделяйте измерения, вывод ИИ и рекомендацию специалиста.
  *The bot and the analysis server are gone from the device (0.5.1). Your own AI analyses the card file; an AI is a helper, not a guarantee.*
- **Текст-инструкция для ИИ проверен не во всех чатах:** разные ассистенты читают файл по-разному (некоторые не открывают ZIP; тогда вставьте card.json текстом).
  *The AI instruction text has not been tried in every assistant; some do not open a ZIP, then paste card.json as text.*
