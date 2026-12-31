# SPDX-License-Identifier: GPL-3.0-or-later
"""Silent stand-in for the game servers inside the offline sandbox: accepts
connections, notes port and byte counts, never answers. usage: sink.py LOG PORT..."""
import selectors, socket, sys, time
log = open(sys.argv[1], "w", buffering=1); t0 = time.time(); sel = selectors.DefaultSelector()
for p in map(int, sys.argv[2:]):
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("127.0.0.1", p)); s.listen(64); sel.register(s, 1, ("listen", p))
while True:
    for k, _ in sel.select():
        kind, p = k.data
        if kind == "listen": c, _ = k.fileobj.accept(); sel.register(c, 1, ("data", p)); print(f"{time.time()-t0:.2f} port {p} connected", file=log); continue
        try: d = k.fileobj.recv(65536)
        except OSError: d = b""
        print(f"{time.time()-t0:.2f} port {p} {len(d)} bytes" + (" (closed)" if not d else ", TLS hello" if d[:1] == b"\x16" else ""), file=log)
        if not d: sel.unregister(k.fileobj); k.fileobj.close()
