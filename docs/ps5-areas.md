# How the areas of the PS5 version fit together

Read `docs/ps5-design.md` for the reasons. This page is the practical part.

- `src/ps5/<area>.def` lists every import of the client and its two libraries exactly once.
  To implement `foo`, write `ps5_foo` in `src/ps5/<area>*.c` with the exact Linux signature and
  change `STUB(foo)` to `OWN(foo)`. `HOST(foo)` binds the console's function directly.
  `python3 scripts/check-fragments.py --status` shows the progress and any mistakes.
- `src/ps5/linux_abi.h` has the basic types and errno; add your structures and constants in
  `src/ps5/linux_<area>.h`. A test in `tests/ps5/abi_<area>.c` compares them with the real headers.
- `src/ps5/guest_thread.h`: the per-thread block, `guest_thread_enter()`, `guest_thread_leave()`,
  `guest_self()`, `guest_fail()`, `guest_result()`.
- `src/ps5/core.h`: logging, the program's heap, direct memory, `core_import()`, `core_stub()`.
- Console prototypes that the SDK headers lack go into `src/ps5/sce.h` or your own file.
- Each `tests/ps5/<name>.c` is compiled on the PC with the sources named in its
  `sources: ... */` comment line and must print `ok ...` lines and return 0.
- `make app` builds the app (`dist/PPSA84173`), `make test` runs every check on the PC.
  Use `command make -j1` if your shell adds `-j` by itself; `BUILD_JOBS` sets the compile jobs.
