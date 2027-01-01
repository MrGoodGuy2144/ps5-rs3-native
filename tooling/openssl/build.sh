#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the two Linux libraries that Jagex's client expects beside it, from OpenSSL's own source, into .local/openssl/lib.
# They are programs for Linux: the app loads them for the client and does not use them itself.
set -euo pipefail
cd "$(dirname -- "$0")/../.."; out=$PWD/.local/openssl; v=openssl-1.1.1w
sum=cf3098950cb4d853ad95c0841f1f9c6d3dc102dccfcacd521d93925208b76ac8
want=$v-$(sha256sum "$0" | cut -c1-16)
[[ $(cat "$out/built" 2>/dev/null) != "$want" ]] || { echo "$out/lib is up to date"; exit 0; }
mkdir -p "$out"; cd "$out"
[[ -f $v.tar.gz ]] || curl -fsSL --max-time 300 -o $v.tar.gz "https://github.com/openssl/openssl/releases/download/OpenSSL_1_1_1w/$v.tar.gz"
echo "$sum  $v.tar.gz" | sha256sum --check --quiet --strict
rm -rf "$v" lib built; tar xzf $v.tar.gz; cd $v
# The folders are those of Debian and Ubuntu, as in the libraries of Jagex's package. 16 KB pages: the PS5's.
nice -n 19 ./Configure linux-x86_64 shared no-tests no-ssl3 no-async no-afalgeng --prefix=/usr --openssldir=/usr/lib/ssl \
  -std=gnu11 -D_FORTIFY_SOURCE=0 -fno-stack-protector -Wl,-z,max-page-size=0x4000 >../configure.log 2>&1
nice -n 19 /usr/bin/make build_generated >../make.log 2>&1
nice -n 19 /usr/bin/make -j"${BUILD_JOBS:-4}" libcrypto.so.1.1 libssl.so.1.1 >>../make.log 2>&1 || { tail -5 ../make.log; exit 1; }
mkdir ../lib; for f in libcrypto.so.1.1 libssl.so.1.1; do strip --strip-unneeded -o ../lib/$f $f; done; cp LICENSE ../LICENSE
cd ..; rm -rf "$v"; echo "$want" >built; ls -la lib
