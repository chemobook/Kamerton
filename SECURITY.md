# Безопасность / Security

Нашли уязвимость в прошивке, веб-интерфейсе прибора или на сайте? Не публикуйте её в открытом issue.
*Found a vulnerability in the firmware, the device's web interface or the site? Please do not post it in a public issue.*

Напишите через **Security → Report a vulnerability** на странице репозитория (закрытое обращение GitHub).
*Use **Security → Report a vulnerability** on the repository page (a private GitHub report).*

В обращении укажите версию прошивки, прибор (M5StickS3 или Cardputer ADV) и шаги воспроизведения. Это проект одного автора, бесплатный для судовых механиков, поэтому срок ответа — как получится, обычно несколько дней.
*Please give the firmware version, the device and the steps to reproduce. This is a one-person project; replies usually take a few days.*

## Что мы считаем границей / Scope
- Прибор работает в собственной сети KAMERTON с паролем, у каждой прошивки он свой (см. [CHANGELOG](CHANGELOG.md), 0.3.5). Подключённый к сети человек — доверенный пользователь прибора, но запись, обновление и настройки закрыты паролем.
- Известные ограничения: [KNOWN-ISSUES.md](KNOWN-ISSUES.md).

Поддерживается последняя выпущенная версия. / Only the latest release is supported.
