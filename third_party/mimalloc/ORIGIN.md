mimalloc v3.7.3, https://github.com/microsoft/mimalloc (MIT, see LICENSE)

- Source: `archive/refs/tags/v3.7.3.tar.gz`,
  SHA-256 `c588f4c202a6e009258125f163b4964a435aa2c9abc0f158de2a7c8d2682e684`
- Taken: `include/`, `src/` without the Windows, macOS, Emscripten and WASI folders.
- Changed: only `src/prim/prim.c`, which can now include our memory layer
  (`MI_PRIM_CUSTOM`, set to `src/ps5/core_heap_os.h` by `src/ps5/core_heap.c`).
