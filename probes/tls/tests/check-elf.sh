#!/usr/bin/env bash
# Checks the built eboot: the TLS header, the %fs offset of the block, the segments.
set -euo pipefail
cd "$(dirname "$0")/.."
python3 tools/check-segments.py build/eboot.elf
python3 - build/eboot.elf <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()
at, = struct.unpack_from('<Q', d, 0x20)
size, count = struct.unpack_from('<HH', d, 0x36)
headers = [struct.unpack_from('<IIQQQQQQ', d, at + i * size) for i in range(count)]
tls = [h for h in headers if h[0] == 7]
assert len(tls) == 1, 'exactly one PT_TLS expected'
_, _, offset, address, _, filesz, memsz, align = tls[0]
assert (filesz, memsz) == (0, 0xfd00), (hex(filesz), hex(memsz))
assert align in (0x10, 0x20, 0x40) and offset % align == 0 and address % align == 0 and offset <= len(d)
assert (memsz + align - 1) & -align == 0xfd00
print(f'PT_TLS: offset {offset:#x} address {address:#x} filesz {filesz:#x} memsz {memsz:#x} align {align:#x}')
PY
llvm-objdump -d --disassemble-symbols=tls_block build/llvm-pie.elf | tee /dev/stderr | grep -q -- '-0xfd00(%rax)'
