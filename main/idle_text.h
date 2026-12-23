#pragma once
// Texts of the standby screen (stick, 240x135). Every line is checked against the real font widths by
// tools/check_standby_text.py (run from tests/run.sh): a tip is two lines of at most 236 px in F14.
#define IDLE_TIPS(X)                                                                                         \
    X("Замер насоса: по точкам,", "норма ISO 10816", "Pump check: by points,", "ISO 10816 limits")          \
    X("Оборотомер: ИК-луч на метку", "вала — видно обороты", "Tachometer: IR beam on the", "shaft mark shows rpm") \
    X("Телефон: сеть KAMERTON —", "графики и отчёт", "Phone: join KAMERTON for", "charts and the report")  \
    X("Магнитометр пишется сам,", "если он подключён", "Magnetometer records by", "itself if connected")    \
    X("Мерьте каждый рейс: тренд", "важнее одной цифры", "Measure every voyage: the", "trend beats one number") \
    X("Не нужен — сам уснёт, чтобы", "не греться и беречь заряд", "Not in use: it sleeps by itself", "to stay cool and save charge")
// Other labels: ru, en
#define IDLE_TITLE "Камертон · ожидание", "Kamerton · standby"
#define IDLE_SIDE "бок. — совет", "side: next tip"
#define IDLE_WAKE "центр. — будить", "big: wake"
