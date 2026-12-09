#!/bin/bash
# Прошивка Виброскопа на M5StickS3 по кабелю (macOS / Linux). Flashes Vibroscope over USB.
# Перед первой прошивкой сохраняет полную копию флеша стика в ../backup/ (вернуть всё как было).
# Виброскоп хранит свои настройки в отдельном разделе NVS ("vibro") и чужие не трогает.
cd "$(dirname "$0")"
VENV="../tools/.venv"
[ -d "$VENV" ] || python3 -m venv "$VENV"
. "$VENV/bin/activate"
python3 -c "import esptool, serial" 2>/dev/null || pip install -q esptool pyserial

PORT=$(ls /dev/cu.usbmodem* 2>/dev/null | head -1)
if [ -z "$PORT" ]; then
  echo "Стик не найден / stick not found."
  echo "Если прошивка на стике заняла USB, держите кнопку питания до входа в режим загрузки и запустите снова."
  echo "If the current firmware uses USB, enter download mode (hold the power button) and run this again."
  read -n1; exit 1
fi
echo "Порт: $PORT"

mkdir -p ../backup
BK=../backup/before-vibroscope-8MB.bin
if [ ! -f "$BK" ]; then
  echo "== Полная копия того, что сейчас на стике (один раз, ~1 мин) =="
  python3 -m esptool --chip esp32s3 -p "$PORT" -b 1500000 read-flash 0 0x800000 "$BK" || { echo "Не удалось прочитать флеш"; read -n1; exit 1; }
fi

echo "== Прошивка Виброскопа =="
python3 -m esptool --chip esp32s3 -p "$PORT" -b 1500000 --before default-reset --after watchdog-reset write-flash \
  --flash-mode keep --flash-freq keep --flash-size 8MB \
  0x0 bootloader.bin 0x8000 partition-table.bin 0xd000 ota_data_initial.bin 0x20000 vibroscope.bin \
  || { echo "Ошибка прошивки"; read -n1; exit 1; }

echo
echo "== Готово =="
echo "Подключите телефон к Wi-Fi сети VIBROMETER (пароль 12345678) и откройте http://192.168.4.1"
echo "Join the Wi-Fi network VIBROMETER (password 12345678) with your phone and open http://192.168.4.1"
read -n1
