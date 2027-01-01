#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tables from profile.txt (see core_watch.c). usage: profile.py PROFILE ELF [d|m]   ELF: build/llvm-pie.elf of that build"""
import bisect, collections, subprocess, sys
path, elf, kind = sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'd'
names = []
for l in subprocess.run(['llvm-nm', '--defined-only', '-n', elf], capture_output=True, text=True, check=True).stdout.splitlines():
    a, t, n = l.split(' ', 2)
    if t in 'tTwW': names.append((int(a, 16), n))
base = next(a for a, n in names if n == '__rs3n_text_start') if any(n == '__rs3n_text_start' for _, n in names) else 0
starts = [a for a, _ in names]
def name(w, caller):
    if w[0] == 'a': return names[max(bisect.bisect_right(starts, int(w[1:], 16) + base - caller) - 1, 0)][1]
    return 'RS3' if w[0] == 'r' else 'system ' + w
own, total, rs, n = collections.Counter(), collections.Counter(), collections.Counter(), 0
for l in open(path):
    w = l.split()
    if len(w) < 2 or w[0] != kind or not l.endswith('\n') or 'a' in w or 'r' in w: continue  # cut off
    n += 1
    f = [name(x, i > 0) for i, x in enumerate(w[1:])]
    own[f[0] if not f[0].startswith('system') or len(f) < 2 else f[0] + ' < ' + f[1]] += 1
    for x in set(f): total[x] += 1
    for x in w[1:]:
        if x[0] == 'r': rs[x] += 1; break
if not n: sys.exit('no samples')
for title, c in ('in the function itself', own), ('with everything it calls', total), ('called from the client at', rs):
    print(f'\n{n} samples, {title}:')
    for k, v in c.most_common(45 if c is total else 28): print(f'{100 * v / n:6.1f} %  {k}')
