# Running the Linux client on the PS5: design and rules

Measured on the user's console, firmware 8.40 (`docs/probe-tls-result.txt`), unless marked "assumed".

## Facts
- `mmap(MAP_ANON)` RW, copy the image, `mprotect(R|X)`: code runs. RWX by mprotect works too; mapping RWX at once does not.
- Only 448 MB "flexible" memory (mmap, malloc's default source); one mmap of 512 MB is refused. 11.7 GB direct memory
  (`sceKernelAllocateDirectMemory` + `sceKernelMapDirectMemory`, RW, type 12). `sceKernelReserveVirtualRange` works for 4 GB.
  So the guest heap and large guest mmaps must use direct memory.
- `%fs` base B points to a 0x40-byte record: 0 = T, 8 = TLS table, 0x10 = thread, 0x28 = abort code, 0x38 = B. The system
  libraries use only 0x10, 0x28 and 0x38 through `%fs`. Moving the base costs 1.2 us; the kernel keeps it per thread
  across switches and signals; 200 threads ended fine with and without moving it back.
- No `dl_iterate_phdr`. `ioctl(FIONREAD)` on sockets is refused for apps (EACCES): use recvmsg with MSG_PEEK.
- Pages are 16 KB. No raw `syscall` instruction in our code: go through libkernel.

## Threads and %fs ("shift C")
Every thread that runs guest code gets one heap block: `[guest TLS 0xfca0 zero bytes][struct guest_thread]`.
N = address of `struct guest_thread` = the new %fs base, 64-byte aligned:
```c
struct guest_thread {        /* %fs:0 */
  uint64_t self;             /* 0x00 = N, what Linux code expects */
  uint64_t copied[5];        /* 0x08..0x2f copied from B (0x28 = guest canary, 0) */
  uint64_t magic;            /* 0x30 = GUEST_MAGIC: this thread has entered */
  uint64_t host_base;        /* 0x38 = B, copied */
  int guest_errno;           /* 0x40, Linux numbers */
  /* our own per-thread fields follow */
};
```
- `guest_thread_enter()` is cheap when already entered (reads %fs:0x30). Any callback from a host thread into guest code
  calls it first (audio, signals, GL debug). Move %fs back to B before the thread ends, after guest destructors ran.
- (Measured: all of this passes on the console.) No client instruction is patched on the PS5 (`fsredirect.c` is for the PC only).
- Host code never uses real thread-locals (-femulated-tls only) and never `%fs:0`.

## Imports on the PS5
Each area has a fragment `src/ps5/<area>.def`; the table is built from all of them:
- `OWN(name)`: our function `ps5_<name>` with the exact Linux x86-64 signature.
- `HOST(name)`: the console library's function is used directly. Only if types, constants, struct layouts, errno use and
  variadic behaviour are identical.
- `STUB(name)`: known, not implemented: stops the program with its name at the first call.
Every import of `src/loader/imports.def` must be in exactly one fragment (checked by a script).
Guest errno: `__errno_location` returns `&guest_errno`. Every function that can fail translates the host's errno to Linux
numbers (`linux_errno(int)`), and only sets it on failure.

| Area | Files | Content |
|---|---|---|
| core | src/ps5/core*.c, platform_ps5.c, core.def | start-up, logging, image memory, heap, mmap family, dl*, exit, process things |
| threads | src/ps5/threads*.c, threads.def | pthread_*, futex/gettid via syscall(), signals, sem, sched, time and sleep |
| net | src/ps5/net*.c, net.def | sockets, select/poll, getaddrinfo, interfaces, ioctl on sockets |
| files | src/ps5/files*.c, files.def | open/stat/dir/fcntl (locks!), FILE functions, locale, ctype, wide characters, strings, printf/scanf, iconv, gettext, math |
| sdl | src/ps5/sdl*.c, sdl.def | the 42 SDL functions: window, events, cursor, clipboard, audio |
| egl | src/ps5/egl*.c, egl.def | EGL layer and OpenGL lookup |

## Rules
- Linux types in our code come from `src/ps5/linux_abi.h` (names with a `linux_` prefix; layouts proven with static
  asserts and compared on the PC with the real headers). Never include Linux headers in console code.
- Never return a false success. Log refusals once per kind.
- No contents of network traffic, no environment values and no `JX_*` data in any log.
- Guest files live in `/data/rs3-native`; guest HOME = `/data/rs3-native/home`.
- Every function has a test. Conversions are tested on the PC; behaviour is tested on the console by guest test programs.
