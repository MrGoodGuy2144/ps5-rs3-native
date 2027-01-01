#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Compiles tests/progs/*, runs each one normally and through the loader (plain
# and traced) and compares output and exit code. usage: tests/run.sh
ulimit -c 0
cd "$(dirname -- "$0")" || exit 2
root=$PWD/..; L=$root/build/rs3-loader; O=$root/build/tests; mkdir -p "$O"
"$root/scripts/build.sh" || exit 1
one() {
  p=$1; n=$(basename "${p%.*}"); d=$O/$n; mkdir -p "$d"
  f=(-O1 -g -fPIC -pie -rdynamic -Wl,-z,now -Wl,-z,nopack-relative-relocs,-z,max-page-size=0x4000 -w)
  if [[ $p == *.cpp ]]; then g++ "${f[@]}" -static-libstdc++ -static-libgcc -o "$d/prog" "$p" -lpthread || { echo "FAIL $n (compile)"; return; }
  else gcc "${f[@]}" -o "$d/prog" "$p" -lpthread -lm || { echo "FAIL $n (compile)"; return; }; fi
  cd "$d" || return
  timeout 20 ./prog one "two words" >ref.out 2>ref.err; r=$?
  timeout 20 "$L" --allow-unlisted ./prog one "two words" >ldr.out 2>ldr.err; a=$?
  timeout 20 "$L" --allow-unlisted --trace "$d" ./prog one "two words" >trc.out 2>trc.err; b=$?
  if [[ $r == 0 && $a == 0 && $b == 0 ]] && cmp -s ref.out ldr.out && cmp -s ref.out trc.out && [[ -s trace.tsv ]]; then echo "ok   $n"; else echo "FAIL $n (normal $r, loader $a, traced $b; see $d)"; fi
}
# Programs the loader must refuse with a clear message.
refuse() { # name, expected text, extra gcc flags
  d=$O/$1; mkdir -p "$d"
  gcc -O1 -fPIE -pie -Wl,-z,now -w ${3:-} -o "$d/prog" "refused/$1.c" || { echo "FAIL $1 (compile)"; return; }
  timeout 20 "$L" "$d/prog" >"$d/out" 2>&1; r=$?
  if [[ $r == 126 ]] && grep -q "$2" "$d/out"; then echo "ok   $1 (refused as expected)"; else echo "FAIL $1 (exit $r; see $d/out)"; fi
}
unit() { gcc -Wall -Wextra -I"$root/src/loader" -o "$O/pageprot" pageprot_test.c "$root/src/loader/pageprot.c" && "$O/pageprot" && echo "ok   pageprot (unit)" || echo "FAIL pageprot"; }
# The bundled libcrypto/libssl through our loader (needs the unpacked client).
openssl() {
  lib=$root/.local/app/squashfs-root/usr/lib; d=$O/openssl; mkdir -p "$d"
  [[ -f $lib/libssl.so.1.1 ]] || { echo "skip openssl (no unpacked client)"; return; }
  gcc -O1 -g -fPIC -pie -w -Wl,-z,now -Wl,-z,nopack-relative-relocs,-z,max-page-size=0x4000 -Wl,--allow-shlib-undefined -o "$d/prog" openssl_bundled.c "$lib/libssl.so.1.1" "$lib/libcrypto.so.1.1" -lpthread || { echo "FAIL openssl (compile)"; return; }
  LD_LIBRARY_PATH=$lib timeout 20 "$d/prog" >"$d/ref.out" 2>"$d/ref.err"; r=$?
  timeout 20 "$L" --allow-unlisted --trace "$d" --lib "$lib/libcrypto.so.1.1" --lib "$lib/libssl.so.1.1" "$d/prog" >"$d/ldr.out" 2>"$d/ldr.err"; a=$?
  if [[ $r == 0 && $a == 0 ]] && cmp -s "$d/ref.out" "$d/ldr.out"; then echo "ok   openssl (bundled 1.1, TLS handshake)"; else echo "FAIL openssl (normal $r, loader $a; see $d)"; fi
}
# The redirected thread pointer, and the instruction decoder against objdump.
slot() { d=$O/tp_slot; mkdir -p "$d"; gcc -O1 -fPIC -pie -w -Wl,-z,now -o "$d/prog" tp_slot.c -lpthread && timeout 20 "$L" --allow-unlisted "$d/prog" >"$d/out" 2>&1 && echo "ok   tp_slot" || echo "FAIL tp_slot (see $d/out)"; }
decoder() {
  d=$O/x86len; mkdir -p "$d"; gcc -O2 -Wall -I"$root/src/loader" -o "$d/check" x86len_check.c "$root/src/loader/x86len.c" || { echo "FAIL x86len (compile)"; return; }
  for f in "$root/.local/app/squashfs-root/usr/lib/libssl.so.1.1" "$L" $DECODER_EXTRA; do [[ -f $f ]] && { objdump -d --insn-width=16 -j .text "$f" | "$d/check" || { echo "FAIL x86len ($f)"; return; }; }; done >"$d/out"
  grep -q '^FAIL' "$d/out" && echo "FAIL x86len (see $d/out)" || echo "ok   x86len (against objdump)"
}
# The platform-neutral parts of the PS5 version: every tests/ps5/<name>.c, with the
# sources it needs in a first-lines comment "sources: ...".
ps5() {
  n=$(basename "$1" .c); extra=$(sed -n 's|.*sources: \(.*\)\*/.*|\1|p' "$1"); mkdir -p "$O/ps5"
  (cd "$root" && gcc -O1 -g -Wall -Wextra -Wno-enum-compare -Wno-infinite-recursion -Isrc/ps5 -Isrc/loader -o "$O/ps5/$n" "tests/$1" $extra -lpthread -lm) || { echo "FAIL ps5 $n (compile)"; return; }
  timeout 60 "$O/ps5/$n" || echo "FAIL ps5 $n (exit $?)"
}
# The programs for the console, here on the PC: normally and through the PC loader.
console() {
  d=$root/dist/rs3-native-data/tests
  "$root/scripts/build-console-tests.sh" >/dev/null || { echo "FAIL console tests (compile)"; return; }
  "$d/core_self"; r=$?; timeout 30 "$L" --allow-unlisted "$d/core_self" 2>/dev/null; a=$?
  timeout 30 "$L" --allow-unlisted "$d/core_missing" 2>/dev/null; b=$?
  [[ $r$a == 00 && $b == 126 ]] && echo "ok   console programs (core_self, core_missing)" || echo "FAIL console programs (line $r, loader $a, missing $b)"
}
# The SDL area, after the console programs are built (one of them is part of it).
sdl() { bash "$root/tests/sdl/run.sh"; }
# The EGL area, also with one of the console programs.
egl() { bash "$root/tests/egl/run.sh"; }
# Writing files behind the program's back, under the thread checker.
disk() {
  local o=$root/build/tests/disk; rm -rf "$o"; mkdir -p "$o/disk-data"; cp "$root"/src/ps5/disk.[ch] "$root"/src/ps5/files_cache.h "$o/" # a copy, so that it finds the test's core.h
  cd "$o" && gcc -O1 -g -fsanitize=thread -I. -I"$root/tests/disk/fake" -o t_disk "$root/tests/disk/t_disk.c" disk.c -lpthread || { echo "FAIL disk (compile)"; return; }
  nice -n 15 timeout 60 ./t_disk >out.txt 2>&1 && ! grep -q WARNING out.txt && echo "ok   disk" || echo "FAIL disk (see $o/out.txt)"
}
# The files area against glibc (tests/files). With SQLITE_DIR=<unpacked amalgamation> also under the real SQLite.
files() {
  cd "$root"; nice -n 15 bash tests/files/build.sh || { echo "FAIL files (compile)"; return; }
  ls build/tests/files/t_* | nice -n 15 xargs -P4 -I{} sh -c 'timeout 100 {} || echo "FAIL {}"'
  [[ -n ${SQLITE_DIR:-} ]] || { echo "skip files sqlite (SQLITE_DIR is not set)"; return; }
  timeout 60 build/tests/files/sqlite >build/tests/files/sqlite.out && echo "ok   files sqlite" || echo "FAIL files sqlite (see build/tests/files/sqlite.out)"
}
fragments() { python3 -I "$root/scripts/check-fragments.py" && echo "ok   fragments (every import exactly once)" || echo "FAIL fragments"; }
export -f one refuse ps5; export L O root
{ fragments & files & disk & { console; sdl & egl & wait; } & unit & openssl & slot & decoder & for t in \
    "refuse unlisted_import 'without an implementation was called: getppid'" \
    "refuse tls_initialised 'TLS has .* initialised bytes'" \
    "refuse fs0_unknown 'is used by an unknown instruction'" \
    "refuse tls_too_big 'does not fit the loader'"; do bash -c "$t" & done
  printf '%s\n' ps5/*.c | nice -n 15 xargs -P2 -I{} bash -c 'ps5 {}' &
  printf '%s\n' progs/* | nice -n 15 xargs -P4 -I{} bash -c 'one {}'; wait; } | sort | tee "$O/result.txt"
! grep -q '^FAIL' "$O/result.txt"
