#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Gets the client's start settings from Jagex and puts them on the console as args.txt. They go stale: with a copy
some hours old the game says "this session has ended". usage: PS5_HOST=... fresh_args.py [FOLDER]"""
import ftplib, io, os, sys, urllib.request

URL = "https://rs.config.runescape.com/l=0/jav_config.ws?binaryType=4"  # 4: Linux

def settings():
    request = urllib.request.Request(URL, headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(request, timeout=20) as r:
        text = r.read().decode("latin-1")
    out = []
    for line in text.splitlines():
        if line.startswith("param="):
            out += line[6:].split("=", 1)
    if len(out) < 40 or len(out) % 2 or "binary_name=rs2client" not in text:
        sys.exit("unexpected answer from Jagex")
    return "".join(x + "\n" for x in out).encode("latin-1")

def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else "/data/rs3-native"
    data = settings()
    with ftplib.FTP() as ftp:
        ftp.connect(os.environ["PS5_HOST"], 2121, timeout=15)
        ftp.login()
        ftp.storbinary(f"STOR {folder}/args.txt", io.BytesIO(data))
        back = io.BytesIO()
        ftp.retrbinary(f"RETR {folder}/args.txt", back.write)
    if back.getvalue() != data:
        sys.exit("args.txt on the console differs")
    print("args.txt renewed,", data.count(b"\n"), "lines")

main()
