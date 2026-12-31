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
- `src/ps5/net.h`: `is_socket()`, `net_get_nonblock()`, `net_set_nonblock()` for `fcntl` on sockets (files area).
- Threads: mutexes, conditions, rwlocks, once and futex live inside the program's own objects (`threads_sync.c`). Stacks
  are direct memory, used again after a thread ended. While a thread has no signal stack of its own it uses one of ours,
  so that a stack overflow is reported. `threads_thread_ends()` and `threads_program_starts()` are called by the core.
- `tests/progs/t_*.c` print PASS/FAIL and run four ways: normally, through the PC loader, against the console's code
  on the PC (`tests/ps5/run_*.c`), and on the console. After adding an `OWN` to threads.def or net.def, renew
  `tests/ps5/pc/rename_<area>.h` with `scripts/gen-rename.py`.
- EGL: every window of the program is an off-screen surface; `egl_show.c` copies the main window's to the screen in an OpenGL
  context of our own and adds pointer, menu and frame counter there. Settings in env.txt: `RS3N_DIRECT=1` draws directly to the
  screen when the window has its size (saves the copy, but copies from or to the window then run on the CPU);
  `RS3N_DEBUG=1` logs frame times and memory every 10 s and shows OpenGL calls in crash reports; `PS5GL_FAST` see
  `driver/README.md`. `driver.txt` has what the driver prints, `shader-cache/` the compiled shaders of earlier runs.
- Thread variables (`__thread`) work everywhere through `egl_tls.c`; it must stay linked in, the compiler's version is wrong here.
- Console prototypes that the SDK headers lack go into `src/ps5/sce.h` or your own file.
- Each `tests/ps5/<name>.c` is compiled on the PC with the sources named in its
  `sources: ... */` comment line and must print `ok ...` lines and return 0.
- `make app` builds the app (`dist/PPSA84173`), `make test` runs every check on the PC.
  Use `command make -j1` if your shell adds `-j` by itself; `BUILD_JOBS` sets the compile jobs.

## Running it on the console

1. `make app` and `scripts/build-console-tests.sh` (`--all` adds `tests/progs`, once every area is in).
2. Install `dist/PPSA84173`; copy the contents of `dist/rs3-native-data/` to `/data/rs3-native/`.
   `--sdl` or `--egl` instead makes `sdl_window` or `egl_scene` the only test: they show something and want somebody to try
   pointer and menu.
   With `run-tests.txt` there the app runs the tests, without it the client in `client/`.
3. `/data/rs3-native/log.txt` is the log of the last start, `log-before.txt` of the one before. Columns: seconds,
   program thread (0 = none), text. Look for `PASS`, `FAIL`, `CRASH`, `STOPPED`, and `DONE` at the end.
   A failed `core_self` ends with the line number in `tests/console/core_self.c`.
   After a crash: registers, likely callers as `image+offset`, and the thread's last import calls
   (functions in `is_hot()` of `imports_ps5.c` are not listed). The app stays open after tests; close it from the PS menu.
4. Optional: `args.txt` (one argument per line) and `env.txt` (`NAME=value` per line). Neither content is ever logged.
