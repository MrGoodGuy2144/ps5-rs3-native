#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the OpenGL driver for the app into .local/gl-sdk (ignored by git): the released ps5-opengl 1.0.5 SDK, its draw
# path rebuilt with driver/patches, and its C library calls that need special care renamed to gldrv_* (egl_driver.c).
# usage: driver/build.sh   Needs the two folders named in driver/README.md.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd); cd "$root"
base=$(readlink -f "${GL_SOURCE:-.local/src-1.0.5}") old=$(readlink -f "${GL_RELEASE:-.local/gl105/ps5-opengl-sdk-1.0.5}")
src=$root/.local/driver out=$root/.local/gl-sdk commit=ad0d38a
[[ -d $base/.git && -f $old/sdk/lib/libps5_opengl_core33.a ]] || { echo "no driver source or release; see driver/README.md" >&2; exit 2; }
(cd "$old" && sha256sum --check --quiet --strict SHA256SUMS) || { echo "the released SDK is not intact" >&2; exit 2; }
mesa=$base/third_party/mesa-26.2.8 mb=$base/build/mesa-host psbc=$base/third_party/opengnm-psbc
want=$(cat driver/patches/*.patch driver/build.sh | sha256sum | cut -c1-16)
[[ $(cat "$out/built" 2>/dev/null) != "$want" ]] || { echo "$out is up to date"; exit 0; }
rm -rf "$src" "$out"
git clone -q --no-checkout "$base" "$src" && git -C "$src" checkout -q -b app "$commit"
git -C "$src" -c user.name=build -c user.email=build@localhost am -q "$root"/driver/patches/*.patch
mkdir -p "$out/sdk/lib"; cp -a "$old/sdk/include" "$out/sdk/include"; cp "$old/LICENSE" "$old/THIRD_PARTY_NOTICES.md" "$out/"
candidates=$(sed -n 4p "$old/runtime-config.txt") runtime=$(sed -n 5p "$old/runtime-config.txt")
runtime=${runtime/-DPS5_DRAW_PROFILE=1/}  # the released build times every draw with lfence
name="1.0.5 + $(git -C "$src" rev-list --count "$commit"..HEAD) patches"
# The patches do not touch shader compilation: the cache of compiled shaders keeps the release's name.
printf '#define PS5_SHADER_CACHE_BUILD_ID "%s"\n' 12eac602b405704d0cf2a28dedd4ba74303a519728a492fda8f3051aef9e3fac >"$out/id.h"
common=(-std=c11 -O3 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -femulated-tls -DHAVE_FUNC_ATTRIBUTE_PACKED=1
  -DHAVE_PTHREAD=1 -DHAVE_STRUCT_TIMESPEC=1 -Wno-unused-parameter -Wno-unused-function -Wno-missing-field-initializers
  -I"$mb/src" -I"$mesa/src" -I"$mesa/include" -I"$mesa/src/gallium/include" -I"$src/src/gallium/ps5" -I"$src/src/platform" -I"$mesa/src/gallium/auxiliary"
  -iquote"$psbc/src" -I"$psbc/libpsbc" -I"$psbc/src" $runtime "-DPS5_PATCHES=\"$name\"")
cc() { PS5_PAYLOAD_SDK=$root/.deps/native/ps5-payload-sdk PS5_CLANG=${PS5_CLANG:-/usr/bin/clang} nice -n 19 sh "$root/tooling/prospero-clang18" "${common[@]}" "$@"; }
cc $candidates -include "$out/id.h" -c -o "$out/ps5_screen.o" "$src/src/gallium/ps5/ps5_screen.c" &
cc -Dmain=ps5_agc_gate2_run -DAGC_TRIANGLE_SUBMIT=1 -DAGC_RUNTIME_PACKAGES=1 -c -o "$out/ps5_agc_runtime_backend.o" "$src/src/platform/ps5_agc_runtime_backend.c"
wait $!
cc $candidates -Wno-unreachable-code-generic-assoc -DPS5_ENABLE_COMPRESSED_FALLBACK_CANDIDATE=1 -DPS5_ENABLE_CORE_CONTEXT_CANDIDATE=1 -I"$mesa/src/mesa" \
  -c -o "$out/ps5_egl.o" "$src/src/egl/ps5_egl.c"
# One rename list for all archives: memory, output, settings, ending the process, and things an app cannot do.
renames=()
for f in _Znwm=new _Znam=new _ZnwmRKSt9nothrow_t=new_nothrow _ZdlPv=delete _ZdaPv=delete _ZdlPvm=delete_sized; do
  renames+=(--redefine-sym "${f%=*}=gldrv_${f#*=}")
done
for f in malloc calloc realloc free posix_memalign malloc_usable_size sceKernelAllocateDirectMemory sceKernelReleaseDirectMemory \
  printf vprintf fprintf vfprintf puts fputs putchar fflush getenv _Exit exit abort system popen pclose isatty mkstemp mkstemps openlog syslog __assert pthread_create; do
  renames+=(--redefine-sym "$f=gldrv_$f")
done
for a in "$old"/sdk/lib/*.a; do
  n=$(basename "$a")
  if [[ $n == libPS5OpenGL.a ]]; then cp "$a" "$out/sdk/lib/"; continue; fi
  [[ $n != libPS5OpenGLCore33.a ]] || continue
  cp "$a" "$out/work.a"
  [[ $n != libps5_opengl_core33.a ]] || llvm-ar r "$out/work.a" "$out"/ps5_{screen,agc_runtime_backend,egl}.o
  nice -n 19 llvm-objcopy --strip-debug "${renames[@]}" "$out/work.a" "$out/sdk/lib/$n"
done
rm -f "$out/work.a" "$out"/ps5_*.o
echo "$want" >"$out/built"
echo "$out: ps5-opengl $name"
