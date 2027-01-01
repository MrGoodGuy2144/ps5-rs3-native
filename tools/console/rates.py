#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The frame rates of a log.txt with the driver's times per frame, one line per 10 s. usage: rates.py LOG [FROM_SECOND]"""
import re, sys
since, rate = float(sys.argv[2]) if len(sys.argv) > 2 else 0, None
for line in open(sys.argv[1], errors='replace'):
    w = line.split()
    m = re.search(r'frames: ([\d.]+) per second, longest ([\d.]+) ms, showing takes ([\d.]+)', line)
    if m: rate = m.groups()
    if 'driver, per frame' in line and rate and float(w[0]) >= since:
        parts = re.findall(r'([a-zA-Z ]+) (\d+)x ([\d.]+) ms', line.split('per frame:')[1])
        print(f'{w[0]:>8} {rate[0]:>5} fps, longest {rate[1]:>6}, show {rate[2]:>5} | ' + ' '.join(f'{n.strip()} {c}x{t}' for n, c, t in parts if float(t) >= 0.3))
