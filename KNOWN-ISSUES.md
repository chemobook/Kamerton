# Известные ограничения и проблемы / Known issues

Актуально для **0.5.0**. Обновляется при каждом релизе. / Current for **0.5.0**. Updated with every release.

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

## Новое в 0.5.0, не проверено на железе / New in 0.5.0, not yet checked on hardware
- **QR-код сети в полном замере** (модуль 4 px) читается камерой телефона: проверено владельцем на стике.
  *The Wi-Fi QR code of the full walk is read by a phone camera: checked by the owner on the stick.*
- **Оборотомер:** критерии «устойчивого сигнала» проверены только на синтетических потоках, на настоящем стике с меткой не проверены; задержка первого числа и ложные числа при сильном солнце или лампе неизвестны. Раз в час возможно одно короткое ложное число в очень шумных условиях.
  *The steady-signal criteria of the tachometer were tested on synthetic streams only, not on a real stick with a mark.*
- **«Наклон и качка» на стике** открывается только командой со страницы; открытие и живой график на железе не проверены.
  *The Tilt and motion screens open from the page only; not verified on the device.*
- **Профиль «Судно»** хранится в браузере (localStorage); в другом браузере он включится сам, только если данные судна есть в приборе.
  *The "Ship" profile is kept in the browser; another browser switches it on only if ship data is stored on the device.*
- **Юнит:** число точек выбирается на странице и не хранится на приборе между перезапусками.
  *The number of unit points is chosen on the page; it is not kept across restarts.*
- **Какой экран стик показывает в полном замере:** «Продолжите на телефоне» (страница открыта и опрашивает прибор), «Откройте страницу на телефоне» с QR-адресом (телефон в сети стика, страницы нет) или QR сети (никого). Страница, которую телефон усыпил, через 6 секунд считается закрытой. Стик не видит телефоны в домашней сети (он считает только подключённых к его собственной сети KAMERTON), поэтому в домашней сети без собственной показывает «Откройте страницу» всегда, пока страница не откроется. Автопереход страницы на вкладку замера и три экрана на приборе не проверены.
  *The stick tells three cases apart in a full walk: the page is open and polling ("Continue on the phone"), a phone on its own network without the page ("Open the page on the phone", a QR with the address), or nobody (the Wi-Fi QR). A page the phone put to sleep counts as closed after 6 s. The stick cannot see phones on a home network (it counts only stations of its own KAMERTON network), so on a home network alone it shows "Open the page" until the page is open. The page's jump to the measurement tab and the three screens have not been checked on the device.*
- **Магнитометр:** на настоящем насосе (поле от двигателя, шум от питания) не проверялся. Частота выборки около 260 Гц (по замеру), а не 200 Гц.
  *Magnetometer: not yet checked on a real pump (motor field, supply noise). The sample rate is about 260 Hz (measured), not 200 Hz.*
- **Cardputer ADV:** в 0.5.0 у него нет новых функций (замера вибрации, магнитометра, графиков, режима ожидания; виброметра на нём нет с 0.3.6). Обновилась только веб-страница; прошивка собирается и проходит тесты на компьютере, но на самом приборе эту версию не запускали.
  *Cardputer ADV: no new functions in 0.5.0 (no Vibration test, Magnetometer, graphs or standby on it; no vibration meter since 0.3.6). Only the web page is updated; the firmware builds and passes the computer tests, but this version has not been run on the device.*
- **Режим ожидания** (5 минут: экран тускнеет, датчики стоят, 80 МГц; 10 минут: на батарее выключение, на USB заглушка без радио и экрана): долговременная работа (часы и сутки) не проверялась; что делает микросхема питания на USB при выключении, неизвестно, поэтому на USB стик не выключается, а только гасит экран и радио.
  *Standby (5 min: screen dims, sensors stop, 80 MHz; 10 min: off on the battery, a radio-and-screen-off stub on USB): long runs have not been checked; what the power chip does on USB when told to switch off is not known, so on USB the stick only turns the screen and radio off.*

## Сеть и безопасность / Network and security
- Пароль собственной сети генерируется при первом запуске каждой прошивки и показывается на экране (см. 0.3.5 в CHANGELOG).

## Анализ и отчёт / Analysis and report
- Отчёт ИИ — помощник, а не гарантия качества: разделяйте измерения, вывод автоматики и рекомендацию специалиста.
- Отправка на анализ требует связи с сервером. Повторная отправка при обрыве связи не списывает второй отчёт (с 0.3.8: сервер возвращает уже принятый); на реальном приборе при обрыве связи это ещё не проверялось руками.
  *A resend after a dropped link is not charged twice (since 0.3.8); not yet checked by hand on a real device with a real dropped link.*
