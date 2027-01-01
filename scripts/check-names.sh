#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# A function of ours with the same name as one in the driver's archives replaces it there without any message. (Our
# futex_wait had other parameters than Mesa's: its locks never slept, and the whole app stood still.)
# usage: check-names.sh OBJECT_FOLDER ARCHIVE...
set -euo pipefail
export LC_ALL=C; objects=$1; shift
names() { llvm-nm --defined-only -g "$@" 2>/dev/null | awk 'NF==3 && $2 ~ /^[TDBRVWC]$/ {print $3}' | sort -u; }
mapfile -t own < <(find "$objects" -name '*.o')
((${#own[@]} && $#)) || { echo "FAIL names: nothing to compare"; exit 1; }
both=$(comm -12 <(names "${own[@]}") <(names "$@"))
[[ -z $both ]] || { echo "FAIL names: both in our code and in the graphics driver:" $both; exit 1; }
echo "ok   names: none of ours hides one of the graphics driver"
