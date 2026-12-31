#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the real client in a closed-off, CPU-only sandbox on a hidden screen.
# Only /usr, /etc and parts of this worktree are visible inside: no home folder,
# no network shares, no GPU, no desktop sockets, own process list. HOME is
# .local/home (kept between runs so that game data is downloaded once).
# usage: sandbox-run.sh NAME SECONDS normal|loader [extra loader options]
#   ARGSFILE=file  one client argument per line     results: .local/out/NAME/
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd); L=$root/.local; name=$1 secs=$2 mode=$3; shift 3
mkdir -p "$L/out/$name" "$L/home"; echo 0123456789abcdef0123456789abcdef >"$L/machine-id"; : >"$L/noargs"
# NET=off (default)  no network
# NET=sink           offline; server names lead to a silent local listener (sink.py)
# NET=capped         internet through capnet.py, at most CAP_MB (default 20) at
#                    RATE_KBS (default 1000). Without a limit the client prefetches
#                    its whole cache: 578 MB in one 60 s run.
net=(); pre=(); hosts=(); relay=
if [[ ${NET:-off} != off ]]; then
  { echo "127.0.0.1 localhost"; grep -oE '[a-z0-9.-]+\.(runescape|jagex)\.com' "${ARGSFILE:-$L/noargs}" | sed 's/^\.*//' | grep '\..*\.' | sort -u | awk '{print "192.0.2." NR, $1}'; } >"$L/hosts"
  hosts=(--ro-bind "$L/hosts" /etc/hosts --setenv NET "$NET")
  # An own, unconnected network with addresses besides 127.*: the client asks for
  # AI_ADDRCONFIG and would not get an answer otherwise.
  net=(--share-net --uid 1000 --gid 1000)
  pre=(unshare -rn bash -c 'ip link set lo up; ip addr add 192.0.2.1/24 dev lo; for i in {2..40}; do ip addr add 192.0.2.$i/24 dev lo; done; echo 80 >/proc/sys/net/ipv4/ip_unprivileged_port_start; exec "$@"' x)
  if [[ $NET == capped ]]; then
    d=$(mktemp -d); python3 -I "$root/scripts/capnet.py" outside "$d/s" "${CAP_MB:-20}" "${RATE_KBS:-1000}" "$L/out/$name/net.log" & relay=$!
    trap 'kill $relay 2>/dev/null; rm -rf "$d"' EXIT; sleep .5
    hosts+=(--ro-bind "$d" /tmp/net)
  fi
fi
b=(--unshare-all "${net[@]}" --die-with-parent --new-session --dev /dev --proc /proc --tmpfs /tmp --perms 1777 --dir /tmp/.X11-unix
  --ro-bind /usr /usr --ro-bind /etc /etc --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib /lib64 --symlink usr/bin /sbin
  --ro-bind "$L/machine-id" /etc/machine-id --ro-bind /run/systemd/resolve/stub-resolv.conf /run/systemd/resolve/stub-resolv.conf
  --ro-bind "$L/app/squashfs-root/usr" /box/usr --ro-bind "$root/build" /box/build --ro-bind "$root/scripts" /box/scripts
  --ro-bind "${ARGSFILE:-$L/noargs}" /box/args --bind "$L/home" /box/home --bind "$L/out/$name" /box/out
  --perms 0700 --dir /tmp/run --clearenv --setenv PATH /usr/bin --setenv HOME /box/home --setenv XDG_RUNTIME_DIR /tmp/run --setenv LANG C.UTF-8
  --setenv LIBGL_ALWAYS_SOFTWARE 1 --setenv GALLIUM_DRIVER llvmpipe --setenv LP_NUM_THREADS 3 --setenv XWAYLAND_NO_GLAMOR 1
  --setenv __EGL_VENDOR_LIBRARY_FILENAMES /usr/share/glvnd/egl_vendor.d/50_mesa.json --setenv SDL_AUDIODRIVER dummy
  "${hosts[@]}" --setenv SECS "$secs" --setenv MODE "$mode" --setenv LOPTS "$*" --chdir /box/home)
ulimit -c 0
nice -n 15 timeout -k 5 $((secs + 40)) "${pre[@]}" bwrap "${b[@]}" bash /box/scripts/inside.sh
