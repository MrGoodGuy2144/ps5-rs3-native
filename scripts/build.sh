#!/usr/bin/env bash
# Builds build/rs3-loader (PC). usage: scripts/build.sh
set -euo pipefail
cd "$(dirname -- "$0")/.."; mkdir -p build/obj
CC=${CC:-gcc}; F=(-std=gnu11 -O2 -g -Wall -Wextra -fno-stack-protector -fPIE -Isrc/loader)
s=src/loader; pids=()
for f in pageprot platform_linux tls x86len fsredirect image trace imports own trace_args main; do echo "$f"; done |
  nice -n 15 xargs -P4 -I{} "$CC" "${F[@]}" -c $s/{}.c -o build/obj/{}.o
"$CC" "${F[@]}" -mgeneral-regs-only -c $s/hook.c -o build/obj/hook.o
"$CC" -c $s/stubs.S -o build/obj/stubs.o
"$CC" -pie -Wl,-z,now -o build/rs3-loader build/obj/{pageprot,platform_linux,tls,x86len,fsredirect,image,trace,imports,own,trace_args,main,hook,stubs}.o -ldl -lpthread
# The program's thread block must be the only TLS in the executable.
readelf -lW build/rs3-loader | awk '$1=="TLS"{n++; if($5!="0x000000"||$6!="0x00fcb0") bad=1} END{if(n!=1||bad){print "unexpected TLS segment"; exit 1}}'
