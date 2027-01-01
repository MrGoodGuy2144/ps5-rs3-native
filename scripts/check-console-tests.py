#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Every import of the test programs in dist/rs3-native-data must be in src/ps5/*.def,
or the console stops them. The PC tests do not notice that."""
import pathlib, re, subprocess, sys
root = pathlib.Path(__file__).resolve().parent.parent; bad = 0
have = {n for f in (root/"src/ps5").glob("*.def") for n in re.findall(r"^(?:OWN|HOST|STUB|DATA|OPTIONAL)\((\w+)\)", f.read_text(), re.M)}
unused = {"arc4random", "__read_chk"}  # of libstdc++'s random_device: linked in, never called
for t in sorted((root/"dist/rs3-native-data/tests").iterdir()):
    if t.suffix or t.name == "core_missing": continue
    for l in subprocess.run(["readelf", "--dyn-syms", "-W", str(t)], capture_output=True, text=True).stdout.splitlines():
        w = l.split()
        if len(w) > 7 and w[6] == "UND" and w[4] != "WEAK" and (n := w[7].split("@")[0]) not in have | unused: print(f"FAIL {t.name}: {n} is in no fragment"); bad = 1
sys.exit(bad)
