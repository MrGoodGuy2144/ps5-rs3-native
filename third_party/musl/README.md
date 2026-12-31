# Parts of musl 1.2.6 (MIT, see COPYRIGHT)

From https://musl.libc.org/releases/musl-1.2.6.tar.gz
sha256 `d585fd3b613c66151fc3249e8ed44f77020cb5e6c1e635a616d3f9f82460512a`, signature checked with musl.pub from the same site.

The files here are unchanged copies. They are included by `src/ps5/files_*.c`, which define the few names they need
(errno, a string reader in place of `FILE`). `files_printf.c` and `files_scan.c` contain changed copies of
`vfprintf.c` and `vfscanf.c`; the changes follow glibc's behaviour.

Not from musl: `shgetc.h`, `libm.h` and `time_impl.h`, small stand-ins for its internal headers.
