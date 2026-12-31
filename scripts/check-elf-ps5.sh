#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Checks the built PS5 program: no raw system calls, no thread segment, and %fs
# only at the offsets guest_thread.h uses.
set -euo pipefail
elf=${1:-$(dirname -- "$0")/../build/llvm-pie.elf}
d=$(mktemp); trap 'rm -f "$d"' EXIT
llvm-objdump -d --no-show-raw-insn "$elf" >"$d"
bad=0
if grep -nE '\s(syscall|sysenter|int\s+\$0x80)\b' "$d"; then echo "FAIL raw system call"; bad=1; fi
if grep '%fs:' "$d" | grep -vE '%fs:(0x0|0x30|0)?(,|$|\s)'; then echo "FAIL unexpected use of %fs"; bad=1; fi
if llvm-readelf -lW "$elf" | awk '$1=="TLS" && $6!="0x000000" {print; f=1} END {exit !f}'; then echo "FAIL a TLS segment"; bad=1; fi
if llvm-objdump -d --no-show-raw-insn --disassemble-symbols=slot_hook "$elf" | grep -E 'xmm|ymm'; then echo "FAIL slot_hook uses vector registers"; bad=1; fi
app=$(dirname -- "$elf")/eboot.elf # these libraries are not for apps
if [[ -f $app ]] && llvm-readelf -d "$app" | grep -E 'libScePosixForWebKit|libkernel_web|libkernel_sys'; then echo "FAIL a library that apps may not load"; bad=1; fi
((bad)) || echo "ok   PS5 program: no raw system calls, no TLS segment, $(grep -c '%fs:' "$d") known uses of %fs"
exit $bad
