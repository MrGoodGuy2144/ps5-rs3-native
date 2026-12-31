#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the real client in a closed-off, CPU-only sandbox on a hidden screen.
# Only /usr, /etc and parts of this worktree are visible inside: no home folder,
# no network shares, no GPU, no desktop sockets, own process list. HOME is
# .local/home (kept between runs so that game data is downloaded once).
# usage: sandbox-run.sh NAME SECONDS normal|loader [extra loader options]
#   NET=on  allow internet    ARGSFILE=file  one client argument per line     results: .local/out/NAME/
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd); L=$root/.local; name=$1 secs=$2 mode=$3; shift 3
mkdir -p "$L/out/$name" "$L/home"; echo 0123456789abcdef0123456789abcdef >"$L/machine-id"; : >"$L/noargs"
# Offline unless NET=on: the client prefetches its whole cache without a limit
# (578 MB in one 60 s run), so only go online with a traffic budget in mind.
net=(); [[ ${NET:-off} == on ]] && net=(--share-net)
b=(--unshare-all "${net[@]}" --die-with-parent --new-session --dev /dev --proc /proc --tmpfs /tmp --perms 1777 --dir /tmp/.X11-unix
  --ro-bind /usr /usr --ro-bind /etc /etc --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib /lib64 --symlink usr/bin /sbin
  --ro-bind "$L/machine-id" /etc/machine-id --ro-bind /run/systemd/resolve/stub-resolv.conf /run/systemd/resolve/stub-resolv.conf
  --ro-bind "$L/app/squashfs-root/usr" /box/usr --ro-bind "$root/build" /box/build --ro-bind "$root/scripts" /box/scripts
  --ro-bind "${ARGSFILE:-$L/noargs}" /box/args --bind "$L/home" /box/home --bind "$L/out/$name" /box/out
  --perms 0700 --dir /tmp/run --clearenv --setenv PATH /usr/bin --setenv HOME /box/home --setenv XDG_RUNTIME_DIR /tmp/run --setenv LANG C.UTF-8
  --setenv LIBGL_ALWAYS_SOFTWARE 1 --setenv GALLIUM_DRIVER llvmpipe --setenv LP_NUM_THREADS 3 --setenv XWAYLAND_NO_GLAMOR 1
  --setenv __EGL_VENDOR_LIBRARY_FILENAMES /usr/share/glvnd/egl_vendor.d/50_mesa.json --setenv SDL_AUDIODRIVER dummy
  --setenv SECS "$secs" --setenv MODE "$mode" --setenv LOPTS "$*" --chdir /box/home)
ulimit -c 0
exec nice -n 15 timeout -k 5 $((secs + 40)) bwrap "${b[@]}" bash /box/scripts/inside.sh
