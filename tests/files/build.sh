#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds build/tests/files/libfiles.a: the files area as compiled for the PS5, with
# its system calls renamed to bsd_* (tests/files/host.c), and all test programs.
set -euo pipefail
cd "$(dirname -- "$0")/../.."; out=build/tests/files; mkdir -p "$out"
export PS5_CLANG=${PS5_CLANG:-/usr/bin/clang} PS5_PAYLOAD_SDK=$PWD/.deps/native/ps5-payload-sdk
renamed="open close read write lseek fsync ftruncate dup2 fcntl stat lstat fstat access chmod fchmod utimes unlink rename mkdir rmdir getdents __error
  pthread_mutex_init pthread_mutex_destroy pthread_mutex_lock pthread_mutex_trylock pthread_mutex_unlock"
for n in $renamed; do echo "$n bsd_$n"; done >"$out/names"
one() {
  o=$out/$(basename "$1" .c).o
  sh tooling/prospero-clang18 -std=gnu11 -O2 -g -Wall -Wextra -Werror -DFILES_PC_TEST -Isrc/loader -Isrc/ps5 -c "$1" -o "$o.ps5" || exit 1
  objcopy --redefine-syms="$out/names" "$o.ps5" "$o"
}
export -f one; export out
printf '%s\n' src/ps5/files_*.c | xargs -P4 -I{} bash -c 'one {}'
# Nothing else of the console may be used: a new name must be looked at first.
extra=$(nm -u "$out"/files_*.o | awk '/ U /{print $2}' | sort -u | grep -vE '^(ps5_|disk_|cache_|bsd_|files_|core_|utf8_|is_socket$|net_|linux_errno$|g_guest_path$|mem(cpy|set|move|cmp)$)' |
  grep -vxE 'a(cos|sin)f?|cosf?|expf?|fmodf?|ldexpf|log(2|10|f)?|powf?|sin(cos)?f?|tanf?|strlen' || true)
[[ -z $extra ]] || { echo "unexpected console functions: $extra"; exit 1; }
rm -f "$out/libfiles.a"; ar rcs "$out/libfiles.a" "$out"/files_*.o
gcc -O1 -g -Wall -Wextra -Isrc/ps5 -c tests/files/host.c -o "$out/host.o"
gcc -O1 -Isrc/ps5 -c src/ps5/linux_errno.c -o "$out/errno.o"
test1() { gcc -O1 -g -Wall -Wextra -fno-builtin -Wno-format -Wno-nonnull -Wno-deprecated-declarations -Isrc/ps5 -o "$out/$(basename "$1" .c)" "$1" "$out/host.o" "$out/errno.o" "$out/libfiles.a" -lpthread -lm; }
export -f test1
printf '%s\n' tests/files/t_*.c | xargs -P4 -I{} bash -c 'test1 {} || exit 255'
if [[ -n ${SQLITE_DIR:-} ]]; then
  gcc -O1 -w -std=gnu17 -DFILES_HOOK -DSQLITE_HOMEGROWN_RECURSIVE_MUTEX=1 -DSQLITE_OMIT_LOAD_EXTENSION -I"$SQLITE_DIR" -o "$out/sqlite" tests/files/sqlite_prog.c "$SQLITE_DIR/sqlite3.c" "$out/host.o" "$out/errno.o" "$out/libfiles.a" -lpthread -lm
fi
