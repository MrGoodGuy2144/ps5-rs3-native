// SPDX-License-Identifier: GPL-3.0-or-later
/* Linux x86-64 / glibc types and numbers of the files area. tests/files/abi.c
 * compares them with the real headers. */
#pragma once
#include <stddef.h>
#include <stdint.h>

struct linux_stat { /* struct stat and struct stat64 are the same on x86-64 */
  uint64_t st_dev, st_ino, st_nlink;
  uint32_t st_mode, st_uid, st_gid, pad0;
  uint64_t st_rdev;
  int64_t st_size, st_blksize, st_blocks;
  int64_t st_atim[2], st_mtim[2], st_ctim[2];
  int64_t unused[3];
};
struct linux_dirent64 { uint64_t d_ino; int64_t d_off; uint16_t d_reclen; uint8_t d_type; char d_name[256]; };
struct linux_flock { int16_t l_type, l_whence; int32_t pad0; int64_t l_start, l_len; int32_t l_pid, pad1; };
struct linux_tm {
  int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
  int64_t tm_gmtoff;
  const char* tm_zone;
};
struct linux_lconv {
  char *decimal_point, *thousands_sep, *grouping, *int_curr_symbol, *currency_symbol, *mon_decimal_point,
      *mon_thousands_sep, *mon_grouping, *positive_sign, *negative_sign;
  char int_frac_digits, frac_digits, p_cs_precedes, p_sep_by_space, n_cs_precedes, n_sep_by_space, p_sign_posn,
      n_sign_posn, int_p_cs_precedes, int_p_sep_by_space, int_n_cs_precedes, int_n_sep_by_space, int_p_sign_posn,
      int_n_sign_posn;
};
typedef struct { int count; uint32_t value; } linux_mbstate; /* mbstate_t */

/* glibc's locale_t. libstdc++ reads the three ctype pointers directly. */
struct linux_locale {
  void* locales[13];
  const uint16_t* ctype_b;
  const int32_t *ctype_tolower, *ctype_toupper;
  const char* names[13];
};

/* glibc's FILE (struct _IO_FILE_plus). The program reads _flags and _IO_read_* itself. */
struct linux_file {
  int flags;
  unsigned char *read_ptr, *read_end, *read_base;
  char *write_base, *write_ptr, *write_end, *buf_base, *buf_end;
  char *save_base, *backup_base, *save_end;
  void* markers;
  struct linux_file* chain;
  int fileno, flags2;
  int64_t old_offset;
  uint16_t cur_column;
  signed char vtable_offset;
  char shortbuf[1];
  void* lock;
  int64_t offset;
  void *codecvt, *wide_data, *freeres_list, *freeres_buf;
  size_t pad5;
  int mode;
  char unused2[20];
  const void* vtable;
};
#define LINUX_IO_MAGIC 0xfbad0000
#define LINUX_IO_EOF 0x10
#define LINUX_IO_ERR 0x20
#define LINUX_EOF (-1)
#define LINUX_WEOF 0xffffffffu

_Static_assert(sizeof(struct linux_stat) == 144 && offsetof(struct linux_stat, st_size) == 48, "stat");
_Static_assert(offsetof(struct linux_dirent64, d_name) == 19, "dirent64");
_Static_assert(sizeof(struct linux_flock) == 32 && offsetof(struct linux_flock, l_start) == 8, "flock");
_Static_assert(sizeof(struct linux_tm) == 56, "tm");
_Static_assert(sizeof(struct linux_lconv) == 96, "lconv");
_Static_assert(sizeof(struct linux_locale) == 232, "locale_t");
_Static_assert(sizeof(struct linux_file) == 224 && offsetof(struct linux_file, fileno) == 112 &&
               offsetof(struct linux_file, lock) == 136 && offsetof(struct linux_file, mode) == 192, "FILE");

/* open() */
#define LINUX_O_ACCMODE 3
#define LINUX_O_WRONLY 1
#define LINUX_O_RDWR 2
#define LINUX_O_CREAT 0x40
#define LINUX_O_EXCL 0x80
#define LINUX_O_NOCTTY 0x100
#define LINUX_O_TRUNC 0x200
#define LINUX_O_APPEND 0x400
#define LINUX_O_NONBLOCK 0x800
#define LINUX_O_DSYNC 0x1000
#define LINUX_O_ASYNC 0x2000
#define LINUX_O_DIRECT 0x4000
#define LINUX_O_LARGEFILE 0x8000
#define LINUX_O_DIRECTORY 0x10000
#define LINUX_O_NOFOLLOW 0x20000
#define LINUX_O_NOATIME 0x40000
#define LINUX_O_CLOEXEC 0x80000
#define LINUX_O_SYNC 0x101000
#define LINUX_O_PATH 0x200000
#define LINUX_O_TMPFILE 0x410000
/* fcntl() */
enum { LINUX_F_DUPFD, LINUX_F_GETFD, LINUX_F_SETFD, LINUX_F_GETFL, LINUX_F_SETFL, LINUX_F_GETLK, LINUX_F_SETLK, LINUX_F_SETLKW,
       LINUX_F_DUPFD_CLOEXEC = 1030 };
enum { LINUX_F_RDLCK, LINUX_F_WRLCK, LINUX_F_UNLCK };
/* ioctl() */
#define LINUX_FIONREAD 0x541b
#define LINUX_FIONBIO 0x5421
#define LINUX_FIONCLEX 0x5450
#define LINUX_FIOCLEX 0x5451
/* setvbuf(), fseek() */
enum { LINUX_IOFBF, LINUX_IOLBF, LINUX_IONBF };
