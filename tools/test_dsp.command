#!/bin/bash
# Проверка математики на Mac, без стика: БПФ, виброскорость, эксцесс, обороты,
# чужие линии, когерентность двух датчиков, шестерённый насос. Нужен только компилятор
# (Xcode Command Line Tools), ни Python, ни ESP-IDF не нужны.
cd "$(dirname "$0")/.."
c++ -O2 -std=c++17 -I main tools/test_dsp.cpp main/dsp.cpp main/machine.cpp -o /tmp/vibro_test_dsp && /tmp/vibro_test_dsp
[ -t 0 ] && read -n1 || true
