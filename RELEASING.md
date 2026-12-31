# Как выпускается прошивка / How a release is made

## Ветки / Branches
- **`main`** — стабильная ветка. Из неё берутся релизы и файлы для сайта. Защищена: изменения через pull request, проверки CI обязательны.
- **`beta`** — следующая версия перед выпуском. Сюда идут проверенные изменения, из неё делаются предварительные сборки.
- Рабочие ветки — `feat/...`, `fix/...`. Идут в `beta` через pull request.
- Изменения DSP (расчёты), сети и безопасности — только через pull request, даже если автор один.

## Выпуск / Steps
1. Версия в коде, в `CHANGELOG.md` и в `docs/firmware/ota.json` совпадает.
2. Тесты на компьютере: `bash tests/run.sh` (на каждое изменение это делает CI).
3. Сборка обоих приборов: `build` (M5StickS3) и `build_cardputer` (Cardputer ADV).
4. Файлы в `docs/firmware/`; контрольные суммы SHA-256 в `SHA256.txt` (`shasum -a 256 *.bin`).
5. Хеш коммита, из которого собрано, записывается в описание релиза.
6. Таблица устройств и «Известные ограничения» — из [KNOWN-ISSUES.md](KNOWN-ISSUES.md) и [README](README.md#what-works-on-which).
7. Релиз на GitHub: тег `vX.Y.Z` на коммите из `main` запускает `.github/workflows/release.yml`: он прогоняет тесты (`tests/run.sh`; если они не прошли, ничего не собирается и не публикуется), собирает оба прибора, считает SHA-256, берёт «Что нового» из `CHANGELOG.md` и создаёт релиз с файлами. Файлы для сайта (`docs/firmware/`) берутся из этого релиза, чтобы суммы совпадали.
   *A tag `vX.Y.Z` on a `main` commit triggers the release workflow: it runs the tests (nothing is built or published if they fail), builds both devices, writes SHA-256 sums and publishes the release from CHANGELOG.md. Take the site files from that release.*

## Кандидаты / Release candidates
Сборка-кандидат: `idf.py -DKMTN_BUILD_TAG=-c1 build`. Метка входит и в версию на экране и в `/api/state` (например `0.5.3-c1`), и в заголовок образа (`tools/version.cmake`), поэтому откат кандидата страница показывает как ошибку обновления.
*A candidate build: `idf.py -DKMTN_BUILD_TAG=-c1 build`. The tag is in the version the device shows and reports and in the image header, so a rolled-back candidate shows as a failed update.*

## Шаблон описания релиза / Release description template

```markdown
**Установка из браузера / Install from the browser:** https://chemobook.github.io/Kamerton/

**Коммит / Commit:** `<полный хеш>`   **Тег / Tag:** `vX.Y.Z`

### Что нового / What's new
- …

### Совместимость / Compatibility
| Прибор / Device | Файл / File | SHA-256 |
|---|---|---|
| M5StickS3 | `kamerton.bin` | `…` |
| Cardputer ADV | `kamerton-cardputer.bin` | `…` |

Полная таблица: [What works on which](README.md#what-works-on-which).

### Известные ограничения / Known issues
См. [KNOWN-ISSUES.md](KNOWN-ISSUES.md). Ограничения этой версии: …

### Обновление и миграция / Update and migration
- Обновление из браузера: Настройки → Прошивка. Файл для стика: `kamerton.bin`, для Cardputer: `kamerton-cardputer.bin`.
- Настройки и сохранённые замеры сохраняются: … (или указать, что сбрасывается).
- Пароль собственной сети меняется при первом запуске: … 

### Изменения / Changelog
См. [CHANGELOG.md](CHANGELOG.md).
```

## Проверка перед публикацией / Before publishing
- Файлы на сайте (`docs/firmware/`) совпадают с файлами релиза (сравнить SHA-256).
- Прошивка загружена на оба прибора и запустилась; обновление из браузера проверено.
- Старые релизы помечены «устарела / outdated» в заголовке, если они содержат известные проблемы.
