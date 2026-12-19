# Как помочь / Contributing

Спасибо! Проект маленький, один автор; полезнее всего **отчёты о замерах и ошибках** с версией прошивки и описанием прибора — шаблоны в [Issues](../../issues/new/choose).
*Thanks! The most useful help is a **report of a measurement or a bug** with the firmware version and the device; templates are in Issues.*

## Правки кода / Code changes
- Ветка от `beta`, pull request в `beta`; в `main` попадает только выпуск. Расчёты (DSP), сеть и безопасность — только через pull request. См. [RELEASING.md](RELEASING.md).
- Перед PR: `bash tests/run.sh` (нужны только компилятор C++ и node). CI делает то же и собирает оба прибора.
- Новые тексты — на русском и английском (экран: ru/en; веб: ru/en/de/fil, `tools/i18n_src.py`).
- Лицензия MIT. / MIT licence.
