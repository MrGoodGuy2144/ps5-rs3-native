#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The counters that an app built with PGO=gen wrote (driver-counts.bin) + its ELF -> a .profraw for llvm-profdata.
usage: profraw.py llvm-pie.elf driver-counts.bin out.profraw"""
import struct, subprocess, sys
elf, counts, out = sys.argv[1:4]
d = open(elf, 'rb').read(); c = open(counts, 'rb').read()
shoff, = struct.unpack_from('<Q', d, 40); n, strndx = struct.unpack_from('<HH', d, 60)
sh = [struct.unpack_from('<IIQQQQIIQQ', d, shoff + 64 * i) for i in range(n)]
name = lambda s: d[sh[strndx][4] + s[0]:].split(b'\0', 1)[0].decode()
sec = {name(s): s for s in sh}
body = lambda s: d[s[4]:s[4] + s[5]]
data, cnts, names = (sec['__llvm_prf_' + x] for x in ('data', 'cnts', 'names'))
assert len(c) == cnts[5], f'{len(c)} bytes of counters, the program has {cnts[5]}: another build?'
RECORD, VERSION = 72, 11  # INSTR_PROF_DATA and INSTR_PROF_RAW_VERSION in LLVM 23's InstrProfData.inc; no variant bits for -fprofile-instr-generate
assert data[5] % RECORD == 0, 'other LLVM version: see InstrProfData.inc'
pad = -len(body(names)) % 8
magic = 255 << 56 | ord('l') << 48 | ord('p') << 40 | ord('r') << 32 | ord('o') << 24 | ord('f') << 16 | ord('r') << 8 | 129
kinds = 2  # IPVK_Last
# binary ids, records, padding, counters, padding, bitmap, padding, 3 x uniform counters, names, distance of the counters, of the bitmap, names, 2 x vtables
head = [magic, VERSION, 0, data[5] // RECORD, 0, cnts[5] // 8, 0, 0, 0, 0, 0, 0, names[5], cnts[3] - data[3], 0, names[3], 0, 0, kinds]
open(out, 'wb').write(struct.pack('<19Q', *(x & (1 << 64) - 1 for x in head)) + body(data) + c + body(names) + b'\0' * pad)
print(data[5] // RECORD, 'functions,', cnts[5] // 8, 'counters')
