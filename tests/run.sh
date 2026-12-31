#!/bin/bash
# Tests on a computer: the maths, the sensors, the web server and the firmware update, for both devices.
# --doc: also writes the tables of docs/verification.md.
# Needs only a C++ compiler and node: cJSON is vendored in tests/vendor/cjson (MIT, same as ESP-IDF's copy).
set -e
cd "$(dirname "$0")/.."
CJ="tests/vendor/cjson"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F="-g -O1 -Wall -Wno-unused-function -Wno-unused-const-variable -fsanitize=address,undefined -fno-sanitize-recover=undefined"
${CC:-cc} -g -c "$CJ/cJSON.c" -o "$T/cjson.o"
echo "== page: firmware update check"
node tests/ota_check.js
echo "== firmware version: the image header says what the device reports (release, candidate, test build)"
# After a rollback the device reports the header version of the rejected image (upd_failed); the page compares it
# with the version it reports. tools/version.cmake (header) and main/config.h (device) must agree for every build.
if command -v cmake >/dev/null; then
    printf '#include "config.h"\n#include <cstdio>\nint main(){std::puts(VIBRO_VERSION);}\n' > "$T/ver.cpp"
    for build in "" "KMTN_BUILD_TAG=-c1" "KMTN_MAG_BOOT_TEST=ON" "KMTN_MAG_BOOT_TEST=ON KMTN_BUILD_TAG=-c12"; do
        C=(); D=()   # cmake -D as idf.py gets it; the compiler -D as main/CMakeLists.txt passes it
        for kv in $build; do
            C+=("-D$kv")
            case "$kv" in KMTN_BUILD_TAG=*) D+=("-DKMTN_BUILD_TAG=\"${kv#*=}\"");; *) D+=("-D${kv%%=*}=1");; esac
        done
        head=$(cmake "${C[@]}" -P tools/version.cmake)
        ${CXX:-c++} -std=gnu++17 "${D[@]}" -I tests/stubs -I main "$T/ver.cpp" -o "$T/ver"
        dev=$("$T/ver")
        [ "$head" = "$dev" ] || { echo "FAIL ${build:-release}: image header $head, device reports $dev"; exit 1; }
        echo "  ${build:-release}: $dev"
    done
else
    echo "  skipped: no cmake here (CI runs it)"
fi
echo "== page: device card"
node tests/card_check.js
for board in "" "-DBOARD_CARDPUTER=1"; do
    echo "== ${board:+Cardputer ADV}${board:-M5StickS3}" | sed 's/-DBOARD.*//'
    ${CXX:-c++} -std=gnu++17 $F $board -I tests/stubs -I tests -I main -I "$CJ" \
        tests/*.cpp main/web.cpp main/webauth.cpp main/settings.cpp main/orient.cpp main/guide.cpp main/meas.cpp main/oui.cpp main/sensor_bmi270.cpp main/sensor_lis3dsh.cpp "$T/cjson.o" -o "$T/tests"
    ASAN_OPTIONS=detect_leaks=$([ "$(uname)" = Linux ] && echo 1 || echo 0) "$T/tests"
done
echo "== standby screen texts (real font widths)"
python3 tools/check_standby_text.py
echo "== function names (old names left in the sources)"
python3 tools/check_names.py
python3 tools/check_tabs.py
echo "== big number font (glyphs the stick draws in it)"
python3 tools/check_big_glyphs.py
python3 tools/render_meas_screens.py "$T/meas" | tail -1
echo "== web page translations (en, de, fil)"
python3 tools/check_i18n.py
echo "== maths"
${CXX:-c++} -O2 -std=c++17 -I main tools/test_dsp.cpp main/dsp.cpp main/machine.cpp -o "$T/dsp"
"$T/dsp" > "$T/dsp.log" || { cat "$T/dsp.log"; exit 1; }
tail -1 "$T/dsp.log"
echo "== reference signals (docs/verification.md)"
${CXX:-c++} -O2 -std=c++17 -I main tools/test_reference.cpp main/dsp.cpp main/machine.cpp -o "$T/ref"
"$T/ref" > "$T/ref.log" || { cat "$T/ref.log"; exit 1; }
tail -1 "$T/ref.log"
if [ "$1" = --doc ]; then "$T/ref" --md > "$T/ref.md"; python3 tools/verification.py "$T/ref.md"; fi
