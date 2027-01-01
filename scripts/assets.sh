#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# What the app brings along, into .local/assets: the libraries and certificates for the client, and all licenses.
set -euo pipefail
cd "$(dirname -- "$0")/.."; bash tooling/openssl/build.sh
o=.local/assets; rm -rf "$o"; mkdir -p "$o/lib" "$o/licenses"
cp .local/openssl/lib/lib{crypto,ssl}.so.1.1 "$o/lib/"
cp third_party/ca-certificates/cacert.pem "$o/ca-certificates.crt"
l=$o/licenses
cp LICENSE "$l/RS3-Native-GPL-3.0.txt"; cp .local/openssl/LICENSE "$l/OpenSSL.txt"; cp third_party/ca-certificates/README.md "$l/ca-certificates.md"
cp .local/gl-sdk/LICENSE "$l/ps5-opengl.txt"; cp .local/gl-sdk/THIRD_PARTY_NOTICES.md "$l/ps5-opengl-third-party.md"
cp third_party/mimalloc/LICENSE "$l/mimalloc.txt"; cp third_party/musl/COPYRIGHT "$l/musl.txt"; cp third_party/noto-sans/LICENSE "$l/Noto-Sans.txt"
cat >"$l/README.txt" <<'T'
RS3 Native is free software under the GPL, version 3 or later. Its source: https://github.com/MrGoodGuy2144/ps5-rs3-native
It contains parts of other projects; their licenses are in this folder. SQLite is in the public domain.
This product includes software developed by the OpenSSL Project for use in the OpenSSL Toolkit (https://www.openssl.org/).
This product includes cryptographic software written by Eric Young (eay@cryptsoft.com).
Unofficial: not affiliated with Jagex or Sony. Jagex's client is not included; the app downloads it from Jagex.
T
