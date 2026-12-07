#!/bin/bash
# Сборка Виброскопа на Mac. Нужен ESP-IDF v5.5.6 (tools/setup_idf55.command, общий с Анной 2).
# Результат: ../release/vibroscope.bin и остальные файлы для flash.command.
set -e
cd "$(dirname "$0")/.."
. tools/idf_env.sh || { read -n1; exit 1; }
idf.py set-target esp32s3 >/dev/null 2>&1 || true
idf.py build
cp build/bootloader/bootloader.bin build/partition_table/partition-table.bin build/ota_data_initial.bin build/vibroscope.bin release/
gzip -9 -c build/vibroscope.elf > release/vibroscope.elf.gz
(cd release && shasum -a 256 vibroscope.bin bootloader.bin partition-table.bin ota_data_initial.bin > SHA256.txt)
echo "== Готово: release/vibroscope.bin =="
[ -t 0 ] && read -n1 || true
