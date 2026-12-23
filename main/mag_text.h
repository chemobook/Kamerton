#pragma once
// Texts of the Magnetometer screens on the stick (240x135): id, font size (14/18/26), Russian, English.
// tools/check_mag_text.py measures every line (with the widest numbers put in for %s and %d) with the
// fonts of the screen and fails when one is wider than its place. %s is a number such as 1,25 or 12.3,
// %d a whole number, %% a percent sign.
#define MAG_TEXTS(X) \
    X(MENU_VIEW,   18, "Просмотр",                  "Live view") \
    X(MENU_VIEW_S, 14, "текущие данные",            "current readings") \
    X(MENU_SOL,    18, "Соленоид",                  "Solenoid") \
    X(MENU_SOL_S,  14, "катушка, клапан",           "coil, valve") \
    X(HINT_MENU,   14, "А: выбрать   Б: далее",     "A: select   B: next") \
    X(V_FIELD,     26, "Поле %s Гс",                "Field %s G") \
    X(V_AC,        18, "Тип: переменное",           "Type: alternating") \
    X(V_DC,        18, "Тип: постоянное",           "Type: constant") \
    X(V_HZ,        18, "%s Гц",                     "%s Hz") \
    X(V_XYZ,       14, "X %s  Y %s  Z %s",          "X %s  Y %s  Z %s") \
    X(V_REC,       14, "ЗАПИСЬ %d с",               "REC %d s") \
    X(V_FULL,      14, "память записи полна",       "recording memory full") \
    X(HINT_VIEW,   14, "А: ноль   Б: запись",       "A: zero   B: record") \
    X(HINT_VIEW_R, 14, "А: ноль   Б: стоп",         "A: zero   B: stop") \
    X(ZERO,        18, "Берём ноль…",               "Zeroing…") \
    X(ZERO_S,      14, "катушку пока не подносите", "keep the coil away for now") \
    X(TOO_STRONG,  18, "Поле слишком сильное",      "Field too strong") \
    X(NO_SENSOR,   18, "Датчик не найден",          "Sensor not found") \
    X(WIRES_0,     14, "Проверьте провода:",         "Check the wires:") \
    X(WIRES_1,     14, "SCL G1, SDA G2",            "SCL G1, SDA G2") \
    X(WIRES_2,     14, "G1 у наклейки, G2 у экрана", "G1 by the label, G2 by the screen") \
    X(WIRES_3,     14, "питание: 3V3_L2 и GND",     "power: 3V3_L2 and GND") \
    X(HINT_MENU_L, 14, "долго Б: выход",            "hold B: exit") \
    X(HINT_VIEW_L, 14, "А долго: меню   Б долго: выход", "A hold: menu   B hold: exit") \
    X(HINT_SOL_L,  14, "А долго: сброс эталона",    "A hold: clear reference") \
    X(S_OK,        26, "ПОЛЕ ЕСТЬ",                 "FIELD OK") \
    X(S_WEAK,      26, "СЛАБОЕ ПОЛЕ",               "WEAK FIELD") \
    X(S_NONE,      26, "ПОЛЯ НЕТ",                  "NO FIELD") \
    X(S_AC,        18, "Переменное %s Гц",          "Alternating %s Hz") \
    X(S_DC,        18, "Постоянное",                "Constant") \
    X(S_FIELD,     18, "Поле %s Гс",                "Field %s G") \
    X(S_NOREF,     14, "Эталона нет",               "No reference") \
    X(S_SAVE,      14, "Б: запомнить как исправную", "B: save as a good one") \
    X(S_REF,       18, "Эталон %s Гс",              "Reference %s G") \
    X(S_REF_S,     14, "Эталон %s Гс",              "Reference %s G") \
    X(S_WEAKER,    18, "Слабее на %d %%",           "Weaker by %d %%") \
    X(S_CHECK,     14, "Проверьте питание и катушку", "Check the power and the coil") \
    X(S_LESS,      18, "меньше 0,05 Гс",            "under 0.05 G") \
    X(S_MAYBE_1,   14, "Возможно: нет питания,",    "Maybe: no power,") \
    X(S_MAYBE_2,   14, "обрыв катушки, датчик далеко", "broken coil, sensor too far") \
    X(S_NOPROOF,   14, "Поле не доказывает ход штока", "A field is no proof of motion") \
    X(HINT_SOL,    14, "А: назад   Б: эталон",      "A: back   B: reference") \
    X(TOAST_REF,   18, "Эталон принят",             "Reference saved") \
    X(TOAST_NOREF, 18, "Поля нет", "No field to save") \
    X(TOAST_CLR,   18, "Эталон сброшен",            "Reference cleared") \
    X(TOAST_ZERO,  18, "Ноль заново",               "Zeroing again") \
    X(TOAST_REC,   18, "Запись пошла",              "Recording") \
    X(TOAST_STOP,  18, "Запись остановлена",        "Recording stopped") \
    X(TOAST_NOSEN, 18, "Датчик не найден",          "Sensor not found")
