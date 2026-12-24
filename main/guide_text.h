#pragma once
// Texts of the stick's measurement screens («Замер вибрации», the tachometer plug): id, font size (14/18), Russian, English.
// ui.cpp draws them with GT(id); tools/render_guide_screens.py reads this file for the pictures of the screens and
// measures every line with the screen's fonts. The grid is the same on every screen (see guide_art.h): the
// text column is x 4..152, the picture and its caption stand to the right of it.
#define GUIDE_TEXTS(X) \
    X(CHOOSE,     18, "Что меряем?",                "What to test?") \
    X(HORIZ,      18, "Горизонтальный",             "Horizontal") \
    X(VERT,       18, "Вертикальный",               "Vertical") \
    X(UNIT,       18, "Юнит",                       "Unit") \
    X(WHERE,      18, "Где ставим?",                "Where to place?") \
    X(GO,         18, "Мерить",                     "Measure") \
    X(OTHER,      18, "Другая точка",               "Another point") \
    X(BACK,       18, "Назад",                      "Back") \
    X(HOW,        18, "Как меряем?",                "How to measure?") \
    X(EXPRESS,    18, "Экспресс",                   "Express") \
    X(FULL,       18, "Полный",                     "Full") \
    X(CAP_1PT,    14, "1 точка",                    "1 point") \
    X(CAP_10S,    14, "10 с",                       "10 s") \
    X(CAP_4PT,    14, "4 точки",                    "4 points") \
    X(CAP_2T,     14, "2 замера",                   "2 tests") \
    X(CAP_REPORT, 14, "отчёт",                      "report") \
    X(MOTOR,      14, "Мотор",                      "Motor") \
    X(PUMP,       14, "Насос",                      "Pump") \
    X(AT_COUPL,   14, "у муфты",                    "at coupling") \
    X(FAR_END,    14, "с торца",                    "far end") \
    X(CAP_UNIT,   14, "Юнит",                       "Unit") \
    X(HANDS,      18, "Уберите руку",               "Hands off") \
    X(MOVED,      18, "Стик сдвинули",              "Stick moved") \
    X(MOVED_1,    18, "Отсчёт",                     "Counting") \
    X(MOVED_2,    18, "заново",                     "starts again") \
    X(ALONG,      18, "Поверните стик",             "Turn the stick") \
    X(ALONG_1,    18, "Вдоль вала,",                "Along the shaft,") \
    X(ALONG_2,    18, "как на рисунке",             "as in the picture") \
    X(NOSENS,     18, "Датчик",                     "Sensor") \
    X(NOSENS_2,   18, "не отвечает",                "is silent") \
    X(MEASURING,  18, "Идёт замер",                 "Measuring") \
    X(STILL,      14, "Не трогайте стик",           "Do not touch the stick") \
    X(RESULT,     18, "Результат",                  "Result") \
    X(MMS,        14, "мм/с",                       "mm/s") \
    X(V_OK,       18, "Можно работать",             "Fit to run") \
    X(V_WATCH,    18, "Следить",                    "Watch it") \
    X(V_WATCH2,   14, "готовьте ремонт",            "plan a repair") \
    X(V_BAD,      18, "Нужен ремонт",               "Needs repair") \
    X(V_OVER,     18, "Перегрузка",                 "Overload") \
    X(V_OVER2,    14, "показание занижено",         "reading too low") \
    X(V_NONORM,   18, "Норма не задана",            "Norm not set") \
    X(AX_V,       14, "Вертикально",                "Vertical") \
    X(AX_X,       14, "Поперёк вала",               "Across shaft") \
    X(AX_X1,      14, "Поперёк 1",                  "Across 1") \
    X(AX_X2,      14, "Поперёк 2",                  "Across 2") \
    X(AX_A,       14, "Вдоль вала",                 "Along shaft") \
    X(NEXT,       18, "Что дальше?",                "What next?") \
    X(AGAIN,      18, "Ещё раз",                    "Once more") \
    X(RESTART,    18, "Заново",                     "Restart") \
    X(PHONE,      18, "Телефон",                    "Phone") \
    X(NET,        14, "Сеть",                       "Network") \
    X(QR_CAM,     14, "Камеру на QR",               "Camera on QR") \
    X(PASS,       14, "Пароль",                     "Password") \
    X(CONN,       18, "Продолжите",                 "Continue") \
    X(CONN_0,     18, "на телефоне",                "on the phone") \
    X(CONN_1,     14, "Шаги и старт замера",        "Steps and start") \
    X(CONN_2,     14, "на странице прибора",        "on the device page") \
    X(OPEN,       18, "Откройте",                   "Open") \
    X(OPEN_1,     18, "страницу",                   "the page") \
    X(OPEN_2,     14, "на телефоне",                "on the phone") \
    X(UNIT_1,     18, "Поставьте стик",             "Stand the stick") \
    X(UNIT_2,     18, "USB вниз",                   "USB port down") \
    X(UNIT2_N,    14, "замер 2 из 2",               "measurement 2 of 2") \
    X(UNIT2_1,    18, "Положите стик",              "Lay the stick") \
    X(UNIT2_2,    18, "на бок, USB",                "on its side, USB") \
    X(UNIT2_3,    18, "к мотору",                   "to the motor") \
    X(F_SEL,      14, "синяя: дальше, держать: выбор", "blue: next, hold: select") \
    X(F_CANCEL,   14, "синяя: отмена, верхняя: выход", "blue: cancel, top: exit") \
    X(F_NEXT,     14, "синяя: дальше, верхняя: выход", "blue: next, top: exit") \
    X(F_GO,       14, "синяя: мерить, верхняя: выход", "blue: measure, top: exit") \
    X(F_EXIT,     14, "верхняя: выход",             "top: exit") \
    X(F_FUNC,     14, "верхняя: другая функция",    "top: other function") \
    X(TACHO,      18, "Оборотомер",                 "Tachometer") \
    X(TACHO_1,    18, "Отключите магнитометр:",     "Unplug the magnetometer:") \
    X(TACHO_2,    18, "он закрывает ИК-порт",       "it blocks the IR port")

namespace gtext {
#define X(id, size, ru, en) id,
enum Id { GUIDE_TEXTS(X) COUNT };
#undef X
}  // namespace gtext
