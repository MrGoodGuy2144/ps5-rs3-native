# SPDX-License-Identifier: GPL-3.0-or-later
"""Internet for the sandbox with a hard download limit.
outside SOCK CAP_MB RATE_KBS LOG   runs next to the sandbox, has the network; only *.runescape.com and *.jagex.com
inside SOCK HOSTSFILE PORT...      runs in the sandbox, one listener per host address and port"""
import os, socket, sys, threading, time
lock = threading.Lock(); got = 0; t0 = time.time()
def pump(a, b, take=None):
    try:
        while True:
            d = a.recv(16384)
            if not d or (take and not take(len(d))): break
            b.sendall(d)
    except OSError: pass
    for s in (a, b):
        try: s.shutdown(socket.SHUT_RDWR)
        except OSError: pass
def join(a, b, take=None):
    t = threading.Thread(target=pump, args=(a, b), daemon=True); t.start(); pump(b, a, take); t.join(); a.close(); b.close()
def outside(path, cap, rate, log):
    cap = float(cap) * 1e6; rate = float(rate) * 1e3; log = open(log, "w", buffering=1)
    def take(n):
        global got
        with lock:
            if got + n > cap: print(f"{time.time()-t0:.1f} limit reached at {got} bytes", file=log); return False
            got += n; wait = got / rate - (time.time() - t0) - 5 # five seconds' worth may come at once
        if wait > 0: time.sleep(wait)
        return True
    def serve(c):
        line = b""
        while not line.endswith(b"\n") and len(line) < 300:
            x = c.recv(1)
            if not x: return c.close()
            line += x
        host, port = line.decode().split()
        ok = host.endswith((".runescape.com", ".jagex.com")) and got < cap
        print(f"{time.time()-t0:.1f} {host}:{port} {'open' if ok else 'refused'} total {got}", file=log)
        try: u = socket.create_connection(tuple(os.environ["CAPNET_TEST"].split(":")) if "CAPNET_TEST" in os.environ else (host, int(port)), 10) if ok else None
        except OSError as e: print(host, e, file=log); u = None
        if not u: return c.close()
        u.settimeout(None); join(c, u, take); print(f"{time.time()-t0:.1f} {host}:{port} closed total {got}", file=log)
    s = socket.socket(socket.AF_UNIX); s.bind(path); s.listen(64)
    while True: threading.Thread(target=serve, args=(s.accept()[0],), daemon=True).start()
def inside(path, hosts, *ports):
    def serve(l, host, port):
        while True:
            c, _ = l.accept(); u = socket.socket(socket.AF_UNIX); u.connect(path); u.sendall(f"{host} {port}\n".encode()); threading.Thread(target=join, args=(c, u), daemon=True).start()
    for line in open(hosts):
        ip, host = line.split()
        if ip.startswith("127."): continue
        for p in map(int, ports):
            l = socket.socket(); l.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); l.bind((ip, p)); l.listen(64); threading.Thread(target=serve, args=(l, host, p), daemon=True).start()
    threading.Event().wait()
{"outside": outside, "inside": inside}[sys.argv[1]](*sys.argv[2:])
