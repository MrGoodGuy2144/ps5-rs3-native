#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the OpenGL driver for the app into .local/gl-sdk (ignored by git): the released ps5-opengl 1.0.5 SDK, its draw
# path rebuilt with driver/patches, and its C library calls that need special care renamed to gldrv_* (egl_driver.c).
# PGO=gen: with counters, and Mesa from .local/mesa/gen (driver/README.md); the app then writes driver-counts.bin.
# PGO=use: built around those counts (.local/pgo/driver.profdata), with Mesa from .local/mesa/use.
# usage: driver/build.sh   Needs the two folders named in driver/README.md.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd); cd "$root"
base=$(readlink -f "${GL_SOURCE:-.local/src-1.0.5}") old=$(readlink -f "${GL_RELEASE:-.local/gl105/ps5-opengl-sdk-1.0.5}")
src=$root/.local/driver out=$root/.local/gl-sdk commit=ad0d38a
[[ -d $base/.git && -f $old/sdk/lib/libps5_opengl_core33.a ]] || { echo "no driver source or release; see driver/README.md" >&2; exit 2; }
(cd "$old" && sha256sum --check --quiet --strict SHA256SUMS) || { echo "the released SDK is not intact" >&2; exit 2; }
mesa=$base/third_party/mesa-26.2.8 mb=$base/build/mesa-host psbc=$base/third_party/opengnm-psbc
PGO=${PGO:-} own= pgo=()
case $PGO in
  '') ;;
  gen) own=$root/.local/mesa/gen; pgo=(-fprofile-instr-generate) ;;
  use) own=$root/.local/mesa/use; profile=$root/.local/pgo/driver.profdata
    [[ -f $profile ]] || { echo "no $profile; see driver/README.md" >&2; exit 2; }
    pgo=("-fprofile-instr-use=$profile" -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date) ;;
  *) echo "PGO can only be gen or use" >&2; exit 2 ;;
esac
[[ -z $own || -f $own/src/mesa/libmesa.a ]] || { echo "no Mesa in $own; see driver/README.md" >&2; exit 2; }
want=$PGO$(cat driver/patches/*.patch driver/psbc/*.patch driver/build.sh ${profile:+"$profile"} | sha256sum | cut -c1-16)
[[ $(cat "$out/built" 2>/dev/null) != "$want" ]] || { echo "$out is up to date"; exit 0; }
rm -rf "$src" "$out"
git clone -q --no-checkout "$base" "$src" && git -C "$src" checkout -q -b app "$commit"
git -C "$src" -c user.name=build -c user.email=build@localhost am -q "$root"/driver/patches/*.patch
mkdir -p "$out/sdk/lib" "$out/psbc"; cp "$psbc"/libpsbc/psbc_compile.[ch] "$out/psbc/"
for p in "$root"/driver/psbc/*.patch; do patch -s -d "$out/psbc" -p1 <"$p"; done
cp -a "$old/sdk/include" "$out/sdk/include"; cp "$old/LICENSE" "$old/THIRD_PARTY_NOTICES.md" "$out/"
candidates=$(sed -n 4p "$old/runtime-config.txt") runtime=$(sed -n 5p "$old/runtime-config.txt")
runtime=${runtime/-DPS5_DRAW_PROFILE=1/}  # the released build times every draw with lfence
name="1.0.5 + $(git -C "$src" rev-list --count "$commit"..HEAD) patches"
# The patches only add vertex formats, with new numbers: the cache of compiled shaders keeps the release's name.
printf '#define PS5_SHADER_CACHE_BUILD_ID "%s"\n' 12eac602b405704d0cf2a28dedd4ba74303a519728a492fda8f3051aef9e3fac >"$out/id.h"
common=(-std=c11 -O3 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -femulated-tls -DHAVE_FUNC_ATTRIBUTE_PACKED=1
  -DHAVE_PTHREAD=1 -DHAVE_STRUCT_TIMESPEC=1 -Wno-unused-parameter -Wno-unused-function -Wno-missing-field-initializers
  -I"$mb/src" -I"$mesa/src" -I"$mesa/include" -I"$mesa/src/gallium/include" -I"$src/src/gallium/ps5" -I"$src/src/platform" -I"$mesa/src/gallium/auxiliary"
  -iquote"$psbc/src" -I"$out/psbc" -I"$psbc/src" $runtime "-DPS5_PATCHES=\"$name\"")
# The names of this PC's folders do not belong into messages.
plain=("-fmacro-prefix-map=$base/=" "-fmacro-prefix-map=$src/=" "-fmacro-prefix-map=$root/=")
cc() { PS5_PAYLOAD_SDK=$root/.deps/native/ps5-payload-sdk PS5_CLANG=${PS5_CLANG:-/usr/bin/clang} nice -n 19 sh "$root/tooling/prospero-clang18" "${common[@]}" "${plain[@]}" "${pgo[@]}" "$@"; }
# The shader compiler's front, with the flags of toolchain/opengnm-psbc-ps5.mak.
psbc_cc() { # source object
  local i; local -a dirs=()
  for i in include ../opengnm/include ../Vulkan-Headers/include src src/amd{,/common,/common/nir,/compiler,/vulkan,/vulkan/nir} src/vulkan/{runtime,runtime/bvh,util} \
    src/compiler{,/nir,/spirv} src/gallium/include src/mesa{,/main} src/util cmd/psbc include/mesa; do dirs+=("-I$psbc/$i"); done
  PS5_PAYLOAD_SDK=$root/.deps/native/ps5-payload-sdk PS5_CLANG=${PS5_CLANG:-/usr/bin/clang} nice -n 19 sh "$root/tooling/prospero-clang18" \
    "${plain[@]}" -std=gnu11 -O2 -fPIC -ffunction-sections -fdata-sections -DNDEBUG -DOPENGNM_PSBC_ORBIS=1 -I"$(dirname "$1")" "${dirs[@]}" -D_GNU_SOURCE -DUTIL_ARCH_LITTLE_ENDIAN=1 -DUTIL_ARCH_BIG_ENDIAN=0 \
    -DHAVE_STRUCT_TIMESPEC=1 -DHAVE_PTHREAD=1 -DHAVE_SYSCONF=1 -DHAVE_FUNC_ATTRIBUTE_PACKED=1 -Dalloca=__builtin_alloca -include strings.h -DBLAKE3_NO_SSE2 \
    -DBLAKE3_NO_SSE41 -DBLAKE3_NO_AVX2 -DBLAKE3_NO_AVX512 -Dstatic_assert=_Static_assert -w -c "$1" -o "$2"
}
psbc_cc "$out/psbc/psbc_compile.c" "$out/psbc_compile.ps5.o"
cc $candidates -include "$out/id.h" -c -o "$out/ps5_screen.o" "$src/src/gallium/ps5/ps5_screen.c" &
cc -Dmain=ps5_agc_gate2_run -DAGC_TRIANGLE_SUBMIT=1 -DAGC_RUNTIME_PACKAGES=1 -c -o "$out/ps5_agc_runtime_backend.o" "$src/src/platform/ps5_agc_runtime_backend.c"
wait $!
# NDEBUG as in the released Mesa: without it the last fields of its struct gl_context are 8 bytes off.
cc $candidates -DNDEBUG -Wno-unused-variable -Wno-unreachable-code-generic-assoc -DPS5_ENABLE_COMPRESSED_FALLBACK_CANDIDATE=1 -DPS5_ENABLE_CORE_CONTEXT_CANDIDATE=1 -I"$mesa/src/mesa" -I"$mb/src/mesa/glapi/glapi/gen" \
  -c -o "$out/ps5_egl.o" "$src/src/egl/ps5_egl.c"
# One rename list for all archives: memory, output, settings, ending the process, and things an app cannot do.
renames=()
[[ $PGO != gen ]] || renames+=(--remove-section=.deplibs) # core_counts.c does the work of the library they ask for
for f in _Znwm=new _Znam=new _ZnwmRKSt9nothrow_t=new_nothrow _ZdlPv=delete _ZdaPv=delete _ZdlPvm=delete_sized; do
  renames+=(--redefine-sym "${f%=*}=gldrv_${f#*=}")
done
for f in malloc calloc realloc free posix_memalign malloc_usable_size sceKernelAllocateDirectMemory sceKernelReleaseDirectMemory \
  printf vprintf fprintf vfprintf puts fputs putchar fflush getenv _Exit exit abort system popen pclose isatty mkstemp mkstemps openlog syslog __assert pthread_create memcmp; do
  renames+=(--redefine-sym "$f=gldrv_$f")
done
for a in "$old"/sdk/lib/*.a; do
  n=$(basename "$a")
  if [[ $n == libPS5OpenGL.a ]]; then cp "$a" "$out/sdk/lib/"; continue; fi
  [[ $n != libPS5OpenGLCore33.a ]] || continue
  rm -f "$out/work.a"
  new=; [[ -z $own ]] || new=$(find "$own/src" -name "$n" -print -quit)
  if [[ -n $new ]]; then (cd "$own" && llvm-ar qcL "$out/work.a" "$new"); else cp "$a" "$out/work.a"; fi
  [[ $n != libps5_opengl_core33.a ]] || llvm-ar r "$out/work.a" "$out"/ps5_{screen,agc_runtime_backend,egl}.o
  [[ $n != libpsbc.ps5.a ]] || llvm-ar r "$out/work.a" "$out/psbc_compile.ps5.o"
  nice -n 19 llvm-objcopy --strip-debug "${renames[@]}" "$out/work.a" "$out/sdk/lib/$n"
done
rm -f "$out/work.a" "$out"/ps5_*.o "$out"/psbc_compile.ps5.o
echo "$want" >"$out/built"
echo "$out: ps5-opengl $name"
