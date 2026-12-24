#pragma once
// Texts of the stick's measurement screens («Замер вибрации», the tachometer plug): id, font size (14/18), Russian, English.
// ui.cpp draws them with GT(id); tools/render_guide_screens.py reads this file for the pictures of the screens and
// measures every line with the screen's fonts. The grid is the same on every screen (see guide_art.h): the
// text column is x 4..152, the picture and its caption stand to the right of it.
#define GUIDE_TEXTS(X) \
    X(UNIT,       18, "Юнит",                       "Unit") \
    X(IDLE,       18, "Замер вибрации",             "Vibration test") \
    X(START_P,    14, "старт на странице",          "start on the page") \
    X(DONE,       18, "Замер готов",                "Test done") \
    X(DONE_1,     14, "Итог и отчёт",               "Summary and report") \
    X(WHERE,      18, "Где ставим?",                "Where to place?") \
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
    X(CONN_1,     14, "Шаги и старт замера",        "Steps and start") \
    X(CONN_2,     14, "на странице прибора",        "on the device page") \
    X(UNIT_1,     18, "Поставьте стик",             "Put the stick") \
    X(UNIT_2,     18, "на корпус",                  "on the casing") \
    X(PT_N,       14, "точка ",                     "point ") \
    X(PT_OF,      14, " из ",                       " of ") \
    X(F_CANCEL,   14, "верхняя: отмена",                "top: cancel") \
    X(F_EXIT,     14, "верхняя: выход",             "top: exit") \
    X(F_FUNC,     14, "верхняя: другая функция",    "top: other function") \
    X(TACHO,      18, "Тахометр",                 "Tachometer") \
    X(TACHO_1,    18, "Отключите магнитометр:",     "Unplug the magnetometer:") \
    X(TACHO_2,    18, "он закрывает ИК-порт",       "it blocks the IR port")

namespace gtext {
#define X(id, size, ru, en) id,
enum Id { GUIDE_TEXTS(X) COUNT };
#undef X
}  // namespace gtext
