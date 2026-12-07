#!/bin/bash
# Ставит ESP-IDF v5.5.6 в ~/esp/esp-idf-5.5 (тот же, что для Анны 2; если уже стоит — ничего не делает).
set -e
mkdir -p ~/esp && cd ~/esp
[ -d esp-idf-5.5 ] || git clone --depth 1 --branch v5.5.6 --recurse-submodules --shallow-submodules \
  https://github.com/espressif/esp-idf.git esp-idf-5.5
cd esp-idf-5.5 && ./install.sh esp32s3
echo "== ESP-IDF 5.5.6 готов =="
read -n1
