#pragma once
// Texts of the standby screen (stick, 240x135). Each tip is one string per language: the screen breaks it into
// lines of at most 232 px (F14, word by word, centred), at most 4 lines. tools/check_standby_text.py does the same
// with the real font widths and fails the tests when a tip is too long. 30 tips x 20 s = 10 minutes without a repeat.
// Every statement must be true of the current firmware and page.
#define IDLE_TIPS(X)                                                                                                                   \
    X("Замер насоса: стик ведёт по точкам и сравнивает вибрацию с нормой ISO 10816",                                                  \
      "Pump check: the stick walks you through the points and compares the vibration with ISO 10816")                                  \
    X("Экспресс-замер: одна точка по вашему выбору, без итога и сохранения",                                                           \
      "Express check: one point of your choice, no summary and nothing saved")                                                         \
    X("Полный замер: паспорт насоса на телефоне, все точки и итог по агрегату",                                                        \
      "Full check: the pump passport on the phone, all points and a summary of the unit")                                              \
    X("Точка A: подшипник у муфты. Точка B: дальний конец мотора",                                                                     \
      "Point A: the bearing at the coupling. Point B: the far end of the motor")                                                       \
    X("Ставьте стик на твёрдый металл у подшипника, вдоль вала, не на кожух вентилятора",                                              \
      "Put the stick on solid metal by the bearing, along the shaft, not on the fan cover")                                            \
    X("Лучше всего держит неодимовый магнит на головке болта крышки подшипника",                                                       \
      "A neodymium magnet on the head of a bearing cover bolt holds the stick best")                                                   \
    X("Во время замера прибор не трогайте: идут отсчёт и запись",                                                                      \
      "Do not touch the device during a check: the countdown and the recording are running")                                           \
    X("Отсчёт перед замером можно выбрать 10, 30 или 60 секунд: успеете отойти от насоса",                                             \
      "The countdown before a check can be 10, 30 or 60 seconds: time to step away from the pump")                                     \
    X("Экспресс-замер удобен, когда нужно быстро проверить одну точку",                                                                \
      "Express check is handy when one point has to be checked quickly")                                                               \
    X("Виброметр без гайда: живая вибрация, когда нужно просто посмотреть",                                                            \
      "Vibration meter without the guide: live vibration, when you just want to look")                                                 \
    X("Оборотомер: направьте ИК-луч на метку на валу и смотрите обороты",                                                              \
      "Tachometer: aim the IR beam at a mark on the shaft and read the speed")                                                         \
    X("Оборотомер показывает среднее и разброс: ровные ли обороты",                                                                    \
      "The tachometer shows the average and the spread: is the speed steady")                                                          \
    X("Для асинхронного двигателя оборотомер оценивает скольжение",                                                                    \
      "For an induction motor the tachometer estimates the slip")                                                                      \
    X("Магнитометр, если он подключён, пишется сам во время замера",                                                                   \
      "A magnetometer, if connected, records by itself during a check")                                                                \
    X("Телефон: подключитесь к сети KAMERTON и откройте страницу стика",                                                               \
      "Phone: join the KAMERTON network and open the stick's page")                                                                    \
    X("Графики и замеры на странице идут без интернета: нужен только Wi-Fi самого стика",                                                        \
      "Charts and checks on the page run without the internet: only the stick's own Wi-Fi is needed")                                             \
    X("Отчёт: отметьте замеры на странице и отправьте на анализ, Telegram-бот пришлёт PDF",                                                      \
      "Report: tick the checks on the page and send them for analysis, the Telegram bot sends a PDF")                                                          \
    X("В настройках страницы выберите норму ISO 10816 по группе машин и фундаменту",                                                   \
      "In the page settings choose the ISO 10816 limits for the machine group and the foundation")                                     \
    X("Нормы ISO 10816-3 зависят от мощности и жёсткости фундамента",                                                                  \
      "The ISO 10816-3 limits depend on the power and on how stiff the foundation is")                                                 \
    X("Вибрацию судна можно записать как фон и вычесть из замера: настройка на странице",                                              \
      "The vibration of the ship can be recorded as a background and subtracted: a setting on the page")                               \
    X("Мерьте на каждом рейсе: тренд по одному агрегату важнее одной цифры",                                                           \
      "Measure on every voyage: the trend of one machine matters more than one number")                                                \
    X("Звукометр: сравнивайте шум с прошлым замером того же агрегата",                                                                 \
      "Sound meter: compare the noise with the last check of the same machine")                                                        \
    X("Экран можно повернуть на 180° в настройках на странице стика",                                                                  \
      "The screen can be turned by 180° in the settings on the stick's page")                                                          \
    X("Яркость экрана меняется в настройках на странице стика",                                                                        \
      "The screen brightness is set in the settings on the stick's page")                                                              \
    X("Прошивку можно обновить с телефона прямо со страницы стика",                                                                    \
      "The firmware can be updated from the phone, right on the stick's page")                                                         \
    X("Стик можно подключить к Wi-Fi судна: страница откроется и там",                                                                 \
      "The stick can join the ship's Wi-Fi: the page opens there too")                                                                 \
    X("Записанный сигнал и спектр можно скачать со страницы файлом CSV",                                                               \
      "The recorded signal and the spectrum can be downloaded from the page as a CSV file")                                            \
    X("Нажали не ту кнопку: боковая листает режимы, большая листает экраны",                                                           \
      "Wrong button? The side one steps through the functions, the big one through the screens")                                       \
    X("Не нужен: через 5 минут стик покажет это ожидание, через 10 минут выключится или погаснет на зарядке",                           \
      "Not in use: after 5 minutes the stick shows this screen, after 10 it switches off, or goes dark when charging")                 \
    X("Включить стик после выключения: кнопка питания. Заряд батареи в ноль не уйдёт",                                                 \
      "To switch the stick on again: the power key. The battery is not drained to zero")
// Other labels: ru, en
#define IDLE_TITLE "Камертон · ожидание", "Kamerton · standby"
#define IDLE_WAKE "центр. — будить", "big: wake"
