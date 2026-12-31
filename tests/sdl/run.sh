#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The SDL area on the PC, without a window, sound or input device. Called by tests/run.sh; about 20 seconds.
# usage: tests/sdl/run.sh   Needs dist/rs3-native-data/tests/sdl_window for the last test (scripts/build-console-tests.sh).
cd "$(dirname -- "$0")/../.." || exit 2
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy     # for everything below, also the real SDL
o=$PWD/build/tests/sdl; mkdir -p "$o"; export TMPDIR=$o
lib=$PWD/.local/app/squashfs-root/usr/lib; real=$lib/libSDL2-2.0.so.0
include=(-Isrc/ps5 -Isrc/loader -Itests/sdl -Ithird_party/SDL2-2.0.10/include)
mapfile -t ours < <(ls src/ps5/sdl_*.c | grep -v console); ours+=(tests/sdl/fake_console.c)
cc() { nice -n 19 gcc -std=gnu11 -g -O1 -Wall -Wextra "${include[@]}" "$@"; }
check() { # name, file, what to say
  cc -fsanitize=address,undefined -o "$o/$1" "$2" "${ours[@]}" -lm -lpthread || { echo "FAIL sdl $1 (compile)"; return; }
  if timeout 50 "$o/$1" >"$o/$1.out" 2>&1; then echo "ok   sdl $1 ($3)"; else echo "FAIL sdl $1 (see $o/$1.out)"; fi
}
layout() { cc -fsyntax-only tests/sdl/layout.c && echo "ok   sdl layout (types and constants of the SDL headers)" || echo "FAIL sdl layout"; }
# The same calls to our functions and to the client's own SDL.
compare() {
  [[ -f $real ]] || { echo "skip sdl compare (no unpacked client)"; return; }
  cc -o "$o/compare" tests/sdl/compare_real.c "${ours[@]}" "$real" -Wl,--allow-shlib-undefined -lm -lpthread || { echo "FAIL sdl compare (compile)"; return; }
  if LD_LIBRARY_PATH=$lib timeout 50 "$o/compare" >"$o/compare.out" 2>&1; then echo "ok   sdl compare (against the client's SDL 2.0.10)"; else echo "FAIL sdl compare (see $o/compare.out)"; fi
}
# The console program: once with our functions linked in, once as it is through the PC loader with the real SDL.
program() {
  sed -n 's/^OWN(\(\w*\)).*/#define \1 ps5_\1/p' src/ps5/sdl.def >"$o/rename.h"
  if cc -w -include "$o/rename.h" -o "$o/program" tests/console/sdl_window.c "${ours[@]}" tests/sdl/real_clock.c -lm -lpthread && timeout 20 "$o/program" short >"$o/program.out" 2>&1
  then echo "ok   sdl_window (with our functions)"; else echo "FAIL sdl_window (with our functions; see $o/program.out)"; fi
  [[ -f $real ]] || { echo "skip sdl_window (no unpacked client)"; return; }
  if LD_LIBRARY_PATH=$lib timeout 20 build/rs3-loader --allow-unlisted --sdl "$real" dist/rs3-native-data/tests/sdl_window short >"$o/loader.out" 2>&1
  then echo "ok   sdl_window (PC loader, the client's SDL)"; else echo "FAIL sdl_window (PC loader; see $o/loader.out)"; fi
}
layout & compare & program & check events tests/sdl/events_test.c "scripted input against expected events" &
check audio tests/sdl/audio_test.c "rate change quality, timing, clicks"
wait
