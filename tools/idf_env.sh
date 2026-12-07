# Подключает ESP-IDF 5.5 (общий с Анной 2). Подключается из build.command: . tools/idf_env.sh
# Если для текущего python3 нет окружения IDF (например, пришёл python 3.15, а IDF ставился
# под 3.14), берёт python3.14 и его готовое окружение — без переустановки IDF.
IDF=~/esp/esp-idf-5.5
[ -f "$IDF/export.sh" ] || { echo "Сначала запустите tools/setup_idf55.command"; return 1; }
PYV=$(python3 -c 'import sys;print("%d.%d"%sys.version_info[:2])' 2>/dev/null)
if [ ! -d "$HOME/.espressif/python_env/idf5.5_py${PYV}_env" ]; then
  for v in 3.14 3.13 3.12 3.11; do
    P=$(command -v python$v) || continue
    [ -d "$HOME/.espressif/python_env/idf5.5_py${v}_env" ] || continue
    SHIM="${TMPDIR:-/tmp}/vibro_py$v"; mkdir -p "$SHIM"
    ln -sf "$P" "$SHIM/python3"; ln -sf "$P" "$SHIM/python"
    export PATH="$SHIM:$PATH"
    export IDF_PYTHON_ENV_PATH="$HOME/.espressif/python_env/idf5.5_py${v}_env"
    echo "python3 $PYV без окружения IDF, беру python$v"
    break
  done
fi
. "$IDF/export.sh" >/dev/null 2>&1 || { echo "ESP-IDF не подключился"; return 1; }
