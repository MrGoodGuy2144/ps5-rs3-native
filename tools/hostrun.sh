#!/usr/bin/env bash
# Runs the PC test version off-screen on Mesa's software OpenGL (the console's OpenGL is Mesa too).
#
# usage: tools/hostrun.sh OUTPUT_FOLDER SCRIPT [SECONDS]
#   Pictures and log.txt go to OUTPUT_FOLDER. The game data is build/data/OpenWheels, seen through a
#   private folder with its own saves. BIN picks another binary, SAVE a UserDefault.xml to start from,
#   RES the picture height, DRIVER=native the PC's own graphics driver.
#   GAME_DATA is another game data folder; KEEP=1 starts again with the last run's saves.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
out=$1 script=$(realpath "$2") limit=${3:-100}
mkdir -p "$out"
out=$(realpath "$out")
data=$out/data
[[ ${KEEP:-0} == 1 ]] || rm -rf -- "$data"
rm -f -- "$out"/*.png
mkdir -p "$data/save"
for part in "${GAME_DATA:-$root/build/data/OpenWheels}"/*; do
    [[ ! -e $data/${part##*/} ]] || continue
    case ${part##*/} in save|shader-cache|settings.ini|log*.txt) ;; *) ln -s "$part" "$data/" ;; esac
done
echo "resolution=${RES:-1080}" > "$data/settings.ini"
[[ -z ${SAVE:-} ]] || cp "$SAVE" "$data/save/UserDefault.xml"
export OW_DATA=$data/ OW_APP=$root/assets/ OW_SCRIPT=$script ALSOFT_DRIVERS=${ALSOFT_DRIVERS:-null}
export OW_TJF_BASE=${OW_TJF_BASE:-http://127.0.0.1:9/}   # tests never reach the real level site
if [[ ${DRIVER:-mesa} == mesa ]]; then
    export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json LIBGL_ALWAYS_SOFTWARE=1
fi
cd "$out"
status=0
timeout "$limit" "${BIN:-$root/build/host/openwheels-host}" > log.txt 2>&1 || status=$?
grep -E '^host:|FAILED|damaged|ERROR|runtime error|Assert' log.txt | cut -c1-${WIDTH:-300} | tail -${LINES_SHOWN:-25} || true
[[ $status == 0 ]] || echo "exit status $status"
exit "$status"
