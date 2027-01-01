#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Compiles the Linux test programs for the console and puts them, with the list
# run-tests.txt, into dist/rs3-native-data/. Its contents go to /data/rs3-native/.
# usage: build-console-tests.sh [--all|--sdl|--egl]   --all: also tests/progs (needs every area)
#   --sdl: only sdl_window, --egl: only egl_scene (both show a window and want somebody at the controller)
set -euo pipefail
cd "$(dirname -- "$0")/.."; out=dist/rs3-native-data; rm -rf "$out"; mkdir -p "$out/tests" build/tests
flags=(-O1 -fno-builtin -fPIC -pie -rdynamic -Wl,-z,now -Wl,-z,nopack-relative-relocs,-z,max-page-size=0x4000 -w)
for p in core_self core_crash core_missing threads_overflow; do
  gcc "${flags[@]}" -Wl,--unresolved-symbols=ignore-all -o "$out/tests/$p" "tests/console/$p.c" -lz
done
# The SDL test runs for 30 seconds and wants somebody at the controller: --sdl makes it the only test.
gcc "${flags[@]}" -Ithird_party/SDL2-2.0.10/include -Wl,--unresolved-symbols=ignore-all -o "$out/tests/sdl_window" tests/console/sdl_window.c
gcc "${flags[@]}" -Ithird_party/SDL2-2.0.10/include -Wl,--unresolved-symbols=ignore-all -o "$out/tests/egl_scene" tests/console/egl_scene.c tests/console/extra.c
cp tests/console/run-tests.txt "$out/run-tests.txt"
[[ ${1:-} != --sdl ]] || echo "sdl_window" >"$out/run-tests.txt"
[[ ${1:-} != --egl ]] || echo "+limit=120 egl_scene" >"$out/run-tests.txt"
if [[ ${1:-} == --all ]]; then
  for p in tests/progs/*; do
    n=$(basename "${p%.*}"); t=$out/tests/$n
    if [[ $p == *.cpp ]]; then g++ -O1 -fPIC -pie -rdynamic -Wl,-z,now -Wl,-z,nopack-relative-relocs,-z,max-page-size=0x4000 -w -DCONSOLE -static-libstdc++ -static-libgcc -o "$t" "$p" -lpthread
    else gcc -O1 -fPIC -pie -rdynamic -Wl,-z,now -Wl,-z,nopack-relative-relocs,-z,max-page-size=0x4000 -w -DCONSOLE -Dlongjmp=_longjmp -o "$t" "$p" tests/console/extra.c -lpthread -lm; fi
    (cd "$out/tests" && timeout 20 "./$n" one two words >"$n.expected" 2>/dev/null) || { echo "$n fails on the PC"; exit 1; }
    echo "$n one two words" >>"$out/run-tests.txt"
  done
  if [[ -n ${SQLITE_DIR:-} ]]; then # files and locks under the real SQLite
    gcc -O1 -fPIC -pie -rdynamic -Wl,-z,now -Wl,-z,nopack-relative-relocs,-z,max-page-size=0x4000 -w -std=gnu17 -DSQLITE_HOMEGROWN_RECURSIVE_MUTEX=1 -DSQLITE_OMIT_LOAD_EXTENSION -I"$SQLITE_DIR" -o "$out/tests/files_sqlite" tests/files/sqlite_prog.c "$SQLITE_DIR/sqlite3.c" -lpthread -lm
    (cd "$out/tests" && ./files_sqlite >files_sqlite.expected); echo files_sqlite >>"$out/run-tests.txt"
  fi
fi
python3 -I scripts/check-console-tests.py
# The client checks HTTPS servers against this list; without it every such connection fails.
install -Dm644 /etc/ssl/certs/ca-certificates.crt "$out/root/etc/ssl/certs/ca-certificates.crt"
echo "Test data: $PWD/$out ($(ls "$out/tests" | wc -l) files)"
