// SPDX-License-Identifier: GPL-3.0-or-later
/* Shared by the files_*.c files. */
#pragma once
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "core.h"
#include "linux_files.h"
#ifdef FILES_PC_TEST /* on the PC %fs is not ours; tests/files/host.c has the block */
struct guest_thread* files_test_self(void);
#define guest_self files_test_self
static inline int64_t files_test_result(int64_t r) { if (r == -1) guest_self()->guest_errno = linux_errno(errno); return r; }
#define guest_result files_test_result
#define guest_fail() ((int)files_test_result(-1))
#endif
#define g_errno (guest_self()->guest_errno)
#define files_private() (guest_self()->files_private)


/* ---- per thread: slots of files_private ---- */
enum { FP_LOCALE, FP_CTYPE_B, FP_TOLOWER, FP_TOUPPER, FP_SCRATCH };
struct files_scratch { char error[64], signal[64]; linux_mbstate mb[6]; };
struct files_scratch* files_scratch(void); /* never NULL */

/* ---- characters: the C locale, never the console's ctype tables ---- */
static inline int c_isspace(int c) { return c == ' ' || (unsigned)c - 9 < 5; }
static inline int c_isdigit(int c) { return (unsigned)c - '0' < 10; }
static inline int c_lower(int c) { return (unsigned)c - 'A' < 26 ? c + 32 : c; }
int files_is_utf8(void);                   /* character set of the current locale */
int files_locale_is_utf8(const void* locale);
int utf8_decode(uint32_t* wc, const unsigned char* s, size_t n);  /* length, 0 = incomplete, -1 = invalid */
int utf8_encode(unsigned char* s, uint32_t wc);                   /* length, 0 = invalid */

/* ---- strings ---- */
void* ps5_memcpy(void* restrict d, const void* restrict s, size_t n);
void* ps5_memmove(void* d, const void* s, size_t n);
void* ps5_memset(void* d, int c, size_t n);
int ps5_memcmp(const void* a, const void* b, size_t n);
void* ps5_memchr(const void* s, int c, size_t n);
size_t ps5_strlen(const char* s);
int ps5_strcmp(const char* a, const char* b);
int ps5_strncmp(const char* a, const char* b, size_t n);
char* ps5_strchr(const char* s, int c);
char* ps5_strrchr(const char* s, int c);
char* ps5_strdup(const char* s);
size_t ps5_strcspn(const char* s, const char* set);
size_t files_strnlen(const char* s, size_t n);
_Noreturn void files_overflow(const char* function); /* a failed _chk */

/* ---- text output ---- */
char* ps5_strstr(const char* s, const char* what);
int ps5_strncasecmp(const char* a, const char* b, size_t n);

struct sink { struct guest_file* file; char* s; size_t room; }; /* room: bytes that still fit into s */
int files_vformat(struct sink* o, const char* fmt, va_list ap); /* characters produced, or -1 with errno */
int ps5_vsnprintf(char* s, size_t n, const char* fmt, va_list ap);
int ps5_snprintf(char* s, size_t n, const char* fmt, ...);
int files_file_vprintf(void* f, const char* fmt, va_list ap);
void files_file_put(struct guest_file* g, const char* s, size_t n); /* locked by the caller */
int files_vsscanf(const char* s, const char* fmt, va_list ap);

/* ---- errors ---- */
const char* files_strerror(int linux_number); /* NULL when unknown */

/* ---- descriptors ---- */
const char* files_host_path(const char* guest, char out[1024]); /* NULL with errno set on error */
int ps5_open64(const char* path, int flags, ...);
int64_t ps5_read(int fd, void* p, size_t n);
int64_t ps5_write(int fd, const void* p, size_t n);
int ps5_close(int fd);
int64_t ps5_lseek64(int fd, int64_t off, int whence);
int ps5_fcntl64(int fd, int cmd, ...);
int ps5___fxstat64(int ver, int fd, struct linux_stat* st);
int ps5___lxstat64(int ver, const char* path, struct linux_stat* st);
int ps5___xstat64(int ver, const char* path, struct linux_stat* st);
int ps5_unlink(const char* path);
int ps5_mkstemp64(char* path);
int ps5_getentropy(void* p, size_t n); /* core */

/* ---- locale and conversions ---- */
char* ps5___nl_langinfo_l(int item, struct linux_locale* l);
uint64_t ps5_strtoul(const char* restrict s, char** restrict end, int base);
size_t ps5_wcrtomb(char* restrict s, int32_t wc, void* restrict st);
size_t ps5_mbrtowc(int32_t* restrict out, const char* restrict s, size_t n, void* restrict st);
int ps5___fprintf_chk(void* f, int flag, const char* fmt, ...);
