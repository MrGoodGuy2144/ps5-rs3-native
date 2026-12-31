#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Every import of src/loader/imports.def (client, libssl, libcrypto) must be in
exactly one src/ps5/*.def. Also: every OWN needs a definition ps5_<name> in
src/ps5. usage: check-fragments.py [--status]"""
import collections, pathlib, re, sys
root = pathlib.Path(__file__).resolve().parent.parent; bad = 0
want = set(re.findall(r"^(?:PASS|OWN|REFUSE|DATA)\(\w+, (\w+)\)|^OPTIONAL\((\w+)\)", (root/"src/loader/imports.def").read_text(), re.M)); want = {a or b for a, b in want}
where = collections.defaultdict(list); status = {}
code = "\n".join(p.read_text() for p in sorted((root/"src/ps5").rglob("*.[chS]")) if p.name != "imports_ps5.c")
for f in sorted((root/"src/ps5").glob("*.def")):
    c = collections.Counter()
    for n, l in enumerate(f.read_text().splitlines(), 1):
        if not l.strip() or re.match(r"\s*(//|/\*|\*|#)", l): continue
        m = re.match(r"(OWN|HOST|STUB|DATA|OPTIONAL)\((\w+)\)\s*(//.*)?$", l)
        if not m: print(f"{f.name}:{n}: not understood: {l}"); bad = 1; continue
        where[m[2]].append(f.name); c[m[1]] += 1
        if m[1] == "OWN" and not re.search(rf"\bps5_{m[2]}\b", code): print(f"{f.name}:{n}: no ps5_{m[2]} in src/ps5"); bad = 1
    status[f.name] = c
for n in sorted(want - set(where)): print(f"missing in every fragment: {n}"); bad = 1
for n, fs in sorted(where.items()):
    if len(fs) > 1: print(f"{n} is in {', '.join(fs)}"); bad = 1
if "--status" in sys.argv:
    for f, c in status.items(): print(f"{f:14}" + "  ".join(f"{k} {c[k]}" for k in ("OWN", "HOST", "DATA", "STUB", "OPTIONAL")))
sys.exit(bad)
