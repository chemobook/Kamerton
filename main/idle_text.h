#pragma once
// Texts of the standby screen (stick, 240x135). Each tip is one string per language: the screen breaks it into
// lines of at most 232 px (F14, word by word, centred), at most 4 lines. tools/check_standby_text.py does the same
// with the real font widths and fails the tests when a tip is too long. 30 tips x 20 s = 10 minutes without a repeat.
// Every statement must be true of the current firmware and page.
#define IDLE_TIPS(X)  \
    X("Замер вибрации: стик ведёт по точкам и сравнивает вибрацию с нормой ISO 10816", \
      "Vibration test: the stick walks you through the points and compares the vibration with ISO 10816") \
    X("Экспресс-замер: одна точка по вашему выбору, ответ сразу на экране, телефон не нужен", \
      "Express check: one point of your choice, the answer right on the screen, no phone needed") \
    X("Полный замер: паспорт на телефоне, все точки и итог по агрегату", \
      "Full test: the passport on the phone, all points and a summary of the unit") \
    X("Точки замера: у муфты (подшипник рядом с муфтой) и с торца (дальний конец мотора)", \
      "Points: at the coupling (the bearing next to it) and at the far end of the motor") \
    X("Ставьте стик на твёрдый металл у подшипника, вдоль вала. Не на кожух вентилятора и не на тонкий лист", \
      "Put the stick on solid metal by the bearing, along the shaft. Not on the fan cover or thin sheet metal") \
    X("Лучше всего держит неодимовый магнит на головке болта крышки подшипника", \
      "A neodymium magnet on the head of a bearing cover bolt holds the stick best") \
    X("Во время замера прибор не трогайте: идут отсчёт и запись", \
      "Do not touch the device during a check: the countdown and the recording are running") \
    X("Отсчёт перед замером можно выбрать 10, 30 или 60 секунд: успеете отойти от насоса", \
      "The countdown before a check can be 10, 30 or 60 seconds: time to step away from the pump") \
    X("В «Настройках» на стике есть QR-код: наведите камеру телефона и подключитесь к Wi-Fi стика", \
      "In the stick's Settings there is a QR code: point the phone camera at it to join the stick's Wi-Fi") \
    X("Виброметр без гайда: живая вибрация, когда нужно просто посмотреть", \
      "Vibration meter without the guide: live vibration, when you just want to look") \
    X("Оборотомер: направьте ИК-луч на метку на валу и смотрите обороты", \
      "Tachometer: aim the IR beam at a mark on the shaft and read the speed") \
    X("Оборотомер показывает среднее и разброс: ровные ли обороты", \
      "The tachometer shows the average and the spread: is the speed steady") \
    X("Для асинхронного двигателя оборотомер оценивает скольжение", \
      "For an induction motor the tachometer estimates the slip") \
    X("Магнитометр, если он подключён, пишется сам во время замера", \
      "A magnetometer, if connected, records by itself during a check") \
    X("Телефон: подключитесь к сети KAMERTON и откройте страницу стика", \
      "Phone: join the KAMERTON network and open the stick's page") \
    X("Графики и замеры на странице идут без интернета: нужен только Wi-Fi самого стика", \
      "Charts and checks on the page run without the internet: only the stick's own Wi-Fi is needed") \
    X("Отчёт: отметьте замеры на странице и отправьте на анализ, Telegram-бот пришлёт PDF", \
      "Report: tick the checks on the page and send them for analysis, the Telegram bot sends a PDF") \
    X("Нормы ISO 10816-3 зависят от мощности и жёсткости фундамента: группу выберите в настройках страницы", \
      "The ISO 10816-3 limits depend on the power and the stiffness of the foundation: choose the group in the page settings") \
    X("На странице можно задать своё имя стика в сети (.local) и свой пароль для Wi-Fi KAMERTON", \
      "On the page you can set the stick's own network name (.local) and your own password for the KAMERTON Wi-Fi") \
    X("Вибрацию основания можно записать как фон и вычесть из замера: настройка на странице", \
      "The vibration of the base can be recorded as a background and subtracted: a setting on the page") \
    X("Мерьте регулярно, в одном и том же месте: тренд по одному агрегату важнее одной цифры", \
      "Measure regularly, at the same place: the trend of one machine matters more than one number") \
    X("Звукометр: сравнивайте шум с прошлым замером того же агрегата", \
      "Sound meter: compare the noise with the last check of the same machine") \
    X("Экран можно повернуть на 180° в настройках на странице стика", \
      "The screen can be turned by 180° in the settings on the stick's page") \
    X("Яркость экрана меняется в настройках на странице стика", \
      "The screen brightness is set in the settings on the stick's page") \
    X("Прошивку можно обновить с телефона прямо со страницы стика", \
      "The firmware can be updated from the phone, right on the stick's page") \
    X("Стик можно подключить к вашему Wi-Fi: страница откроется и там", \
      "The stick can join your Wi-Fi: the page opens there too") \
    X("Записанный сигнал и спектр можно скачать со страницы файлом CSV", \
      "The recorded signal and the spectrum can be downloaded from the page as a CSV file") \
    X("Боковая кнопка листает режимы, большая листает экраны", \
      "The side button steps through the functions, the big one through the screens") \
    X("Не нужен: через 5 минут стик покажет это ожидание, через 10 минут выключится или погаснет на зарядке", \
      "Not in use: after 5 minutes the stick shows this screen, after 10 it switches off, or goes dark when charging") \
    X("Стик сам выключается, чтобы беречь батарею. Включить: кнопка питания", \
      "The stick switches itself off to save the battery. To switch it on: the power key")
// Other labels: ru, en
#define IDLE_TITLE "Камертон · ожидание", "Kamerton · standby"
#define IDLE_WAKE "центр. — будить", "big: wake"
