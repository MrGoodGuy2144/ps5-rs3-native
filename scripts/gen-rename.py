#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Prints a header that sends a test program's calls to our ps5_* functions, so
the same program checks the console code on the PC. usage: gen-rename.py src/ps5/threads.def src/ps5/net.def > tests/ps5/pc/rename.h"""
import re, sys
names = [n for f in sys.argv[1:] for n in re.findall(r"^OWN\((\w+)\)", open(f).read(), re.M)]
print("/* Made by scripts/gen-rename.py. */")
for n in names:
    if n.startswith("__"): continue
    print(f"__typeof__({n}) ps5_{n};\n#define {n}(...) ps5_{n}(__VA_ARGS__)")
