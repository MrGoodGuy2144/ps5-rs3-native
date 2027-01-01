#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The EGL area on the PC with Mesa's software driver only: no window, and a /dev without any graphics card, because
# Mesa's surfaceless platform looks at /dev/dri even when told to use software. Called by tests/run.sh.
# usage: tests/egl/run.sh   The last test needs scripts/build-console-tests.sh and scripts/build.sh.
cd "$(dirname -- "$0")/../.." || exit 2
o=$PWD/build/tests/egl; mkdir -p "$o"; export TMPDIR=$o
command -v bwrap >/dev/null || { echo "skip egl (no bwrap)"; exit; }
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe LP_NUM_THREADS=2 EGL_PLATFORM=surfaceless
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json MESA_SHADER_CACHE_DISABLE=true
unset DISPLAY WAYLAND_DISPLAY
box() { nice -n 19 timeout 55 bwrap --dev-bind / / --dev /dev --die-with-parent "$@"; }
cc() { nice -n 19 gcc -std=gnu11 -g -O1 -Wall -Wextra -Isrc/ps5 -Isrc/loader -Itests/egl -Itests/sdl -Ithird_party/SDL2-2.0.10/include "$@"; }
layer=(src/ps5/egl.c src/ps5/egl_show.c tests/egl/pc.c)
mapfile -t sdl < <(ls src/ps5/sdl_*.c | grep -v console)
test_layer() {
  cc -o "$o/layer" tests/egl/layer_test.c "${layer[@]}" -lEGL -lOpenGL -lpthread || { echo "FAIL egl layer (compile)"; return; }
  box "$o/layer" >"$o/layer.out" 2>&1 & box "$o/layer" direct >"$o/direct.out" 2>&1 & box "$o/layer" later >"$o/later.out" 2>&1 & box "$o/layer" broken >"$o/broken.out" 2>&1; wait
  for n in layer direct later broken; do tail -1 "$o/$n.out" | grep '^ok' || echo "FAIL egl $n (see $o/$n.out)"; done
}
tls() {
  nice -n 19 "${PS5_CLANG:-clang}" -O1 -g -femulated-tls -c -o "$o/tls_vars.o" tests/egl/tls_vars.c && cc -fsanitize=address,undefined -Wl,-z,muldefs -o "$o/tls" tests/egl/tls_test.c "$o/tls_vars.o" src/ps5/egl_tls.c -lpthread || { echo "FAIL egl thread variables (compile)"; return; }
  timeout 30 "$o/tls" >"$o/tls.out" 2>&1; tail -1 "$o/tls.out" | grep '^ok' || echo "FAIL egl thread variables (see $o/tls.out)"
}
# The console program with our SDL and EGL functions, and as it is through the PC loader on plain Mesa.
scene() {
  sed -n 's/^OWN(\(\w*\)).*/#define \1 ps5_\1/p' src/ps5/sdl.def src/ps5/egl.def >"$o/rename.h"
  if cc -include "$o/rename.h" -c -o "$o/scene.o" tests/console/egl_scene.c && cc -o "$o/scene" "$o/scene.o" "${layer[@]}" "${sdl[@]}" tests/sdl/fake_console.c tests/sdl/real_clock.c -lEGL -lOpenGL -lm -lpthread \
    && box "$o/scene" short >"$o/scene.out" 2>&1; then echo "ok   egl_scene (with our functions)"; else echo "FAIL egl_scene (with our functions; see $o/scene.out)"; fi
}
scene_loader() {
  real=$PWD/.local/app/squashfs-root/usr/lib/libSDL2-2.0.so.0
  [[ -f $real ]] || { echo "skip egl_scene (no unpacked client)"; return; }
  if LD_LIBRARY_PATH=${real%/*} box build/rs3-loader --allow-unlisted --sdl "$real" dist/rs3-native-data/tests/egl_scene short >"$o/loader.out" 2>&1
  then echo "ok   egl_scene (PC loader, plain Mesa)"; else echo "FAIL egl_scene (PC loader; see $o/loader.out)"; fi
}
test_layer & tls & scene & scene_loader & wait
