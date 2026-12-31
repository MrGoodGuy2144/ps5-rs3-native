/* Local copy until the core branch is merged; then src/ps5/linux_abi.h is used and this file can go. */
// SPDX-License-Identifier: GPL-3.0-or-later
/* What the Linux program means by its numbers and types (x86-64, glibc).
 * Console code never includes Linux headers; it uses these names. Each area adds
 * its own part in src/ps5/linux_<area>.h. On the PC, tests/abi_check.c compares
 * everything with the real headers. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* ---- basic types ---- */
typedef int64_t linux_long, linux_time_t, linux_off_t, linux_ssize_t, linux_suseconds_t, linux_clock_t;
typedef uint64_t linux_ulong, linux_size_t, linux_ino_t, linux_dev_t, linux_nlink_t;
typedef uint32_t linux_mode_t, linux_uid_t, linux_gid_t, linux_socklen_t;
typedef int32_t linux_pid_t, linux_clockid_t;
typedef uint64_t linux_pthread_t;
struct linux_timespec { linux_time_t tv_sec; linux_long tv_nsec; };
struct linux_timeval { linux_time_t tv_sec; linux_suseconds_t tv_usec; };
struct linux_iovec { void* iov_base; linux_size_t iov_len; };

/* ---- errno: X(name, Linux number, console number; 0 = the console has no such error) ---- */
#define LINUX_ERRNO_LIST(X) \
  X(EPERM, 1, 1) X(ENOENT, 2, 2) X(ESRCH, 3, 3) X(EINTR, 4, 4) X(EIO, 5, 5) X(ENXIO, 6, 6) X(E2BIG, 7, 7) \
  X(ENOEXEC, 8, 8) X(EBADF, 9, 9) X(ECHILD, 10, 10) X(EAGAIN, 11, 35) X(ENOMEM, 12, 12) X(EACCES, 13, 13) \
  X(EFAULT, 14, 14) X(ENOTBLK, 15, 15) X(EBUSY, 16, 16) X(EEXIST, 17, 17) X(EXDEV, 18, 18) X(ENODEV, 19, 19) \
  X(ENOTDIR, 20, 20) X(EISDIR, 21, 21) X(EINVAL, 22, 22) X(ENFILE, 23, 23) X(EMFILE, 24, 24) X(ENOTTY, 25, 25) \
  X(ETXTBSY, 26, 26) X(EFBIG, 27, 27) X(ENOSPC, 28, 28) X(ESPIPE, 29, 29) X(EROFS, 30, 30) X(EMLINK, 31, 31) \
  X(EPIPE, 32, 32) X(EDOM, 33, 33) X(ERANGE, 34, 34) X(EDEADLK, 35, 11) X(ENAMETOOLONG, 36, 63) X(ENOLCK, 37, 77) \
  X(ENOSYS, 38, 78) X(ENOTEMPTY, 39, 66) X(ELOOP, 40, 62) X(ENOMSG, 42, 83) X(EIDRM, 43, 82) X(ENODATA, 61, 0) \
  X(ETIME, 62, 0) X(EREMOTE, 66, 71) X(ENOLINK, 67, 91) X(EPROTO, 71, 92) X(EMULTIHOP, 72, 90) X(EBADMSG, 74, 89) \
  X(EOVERFLOW, 75, 84) X(EILSEQ, 84, 86) X(EUSERS, 87, 68) X(ENOTSOCK, 88, 38) X(EDESTADDRREQ, 89, 39) \
  X(EMSGSIZE, 90, 40) X(EPROTOTYPE, 91, 41) X(ENOPROTOOPT, 92, 42) X(EPROTONOSUPPORT, 93, 43) \
  X(ESOCKTNOSUPPORT, 94, 44) X(EOPNOTSUPP, 95, 45) X(EPFNOSUPPORT, 96, 46) X(EAFNOSUPPORT, 97, 47) \
  X(EADDRINUSE, 98, 48) X(EADDRNOTAVAIL, 99, 49) X(ENETDOWN, 100, 50) X(ENETUNREACH, 101, 51) X(ENETRESET, 102, 52) \
  X(ECONNABORTED, 103, 53) X(ECONNRESET, 104, 54) X(ENOBUFS, 105, 55) X(EISCONN, 106, 56) X(ENOTCONN, 107, 57) \
  X(ESHUTDOWN, 108, 58) X(ETOOMANYREFS, 109, 59) X(ETIMEDOUT, 110, 60) X(ECONNREFUSED, 111, 61) X(EHOSTDOWN, 112, 64) \
  X(EHOSTUNREACH, 113, 65) X(EALREADY, 114, 37) X(EINPROGRESS, 115, 36) X(ESTALE, 116, 70) X(EDQUOT, 122, 69) \
  X(ECANCELED, 125, 85) X(EOWNERDEAD, 130, 96) X(ENOTRECOVERABLE, 131, 95)
enum {
#define X(name, linux_nr, console) LINUX_##name = linux_nr,
  LINUX_ERRNO_LIST(X)
#undef X
  LINUX_EWOULDBLOCK = LINUX_EAGAIN, LINUX_ENOTSUP = LINUX_EOPNOTSUPP
};
int linux_errno(int console_number); /* 0 stays 0; unknown numbers become EIO */
int host_errno(int linux_number);    /* the other way, for errors the guest passes in */
const char* linux_strerror(int linux_number); /* glibc's English texts */
