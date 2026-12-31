#!/usr/bin/env bash
# Builds the probe for this PC (its only TLS is the same block) and runs it; then checks that a
# run that ended inside a step is continued after it.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/host/run
flags=(-O2 -Wall -Wextra -femulated-tls -fno-stack-protector -pthread)
clang++ "${flags[@]}" -c src/cpp.cpp -o build/host/cpp.o
clang -std=gnu11 -D_GNU_SOURCE "${flags[@]}" src/*.c build/host/cpp.o -lstdc++ -o build/host/probe
rm -f build/host/run/*
export PROBE_DIR=build/host/run
log=$PROBE_DIR/rs3n-probe-tls.txt
timeout 60 build/host/probe >/dev/null || { grep -E 'FAIL|SKIP|CRASH' "$log"; exit 1; }
tail -1 "$log"
echo '5 use the system, no shift' >$PROBE_DIR/rs3n-probe-tls2.state
timeout 60 build/host/probe >/dev/null && exit 1
grep -q '^SKIP 5 use the system, no shift' "$log" && [[ ! -e $PROBE_DIR/rs3n-probe-tls2.state && $(grep -c ^DONE "$log") == 2 ]]
echo "continuing after a crash works"
