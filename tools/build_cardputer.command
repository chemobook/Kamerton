#!/bin/bash
# Build Vibroscope for the M5Cardputer ADV (same sources as the stick, VIBRO_BOARD=cardputer).
# Result in release/cardputer/:
#   vibroscope-cardputer.bin       app only: for M5Launcher (SD card or OTA) and for updates over Wi-Fi
#   vibroscope-cardputer-full.bin  whole flash from 0x0 (bootloader, partitions, app): esptool / web installer
set -e
cd "$(dirname "$0")/.."
. tools/idf_env.sh || { read -n1; exit 1; }
B=build_cardputer
idf.py -B $B -DSDKCONFIG=$B/sdkconfig -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.cardputer" \
       -DVIBRO_BOARD=cardputer set-target esp32s3 >/dev/null 2>&1 || true
idf.py -B $B -DSDKCONFIG=$B/sdkconfig -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.cardputer" \
       -DVIBRO_BOARD=cardputer build
mkdir -p release/cardputer
cp $B/vibroscope.bin release/cardputer/vibroscope-cardputer.bin
(cd $B && python -m esptool --chip esp32s3 merge_bin -o ../release/cardputer/vibroscope-cardputer-full.bin \
   --flash_mode dio --flash_freq 80m --flash_size 8MB \
   0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin \
   0xd000 ota_data_initial.bin 0x20000 vibroscope.bin)
gzip -9 -c $B/vibroscope.elf > release/cardputer/vibroscope-cardputer.elf.gz
(cd release/cardputer && shasum -a 256 vibroscope-cardputer.bin vibroscope-cardputer-full.bin > SHA256.txt)
echo "== Готово: release/cardputer/ =="
[ -t 0 ] && read -n1 || true
