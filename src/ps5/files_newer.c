// SPDX-License-Identifier: GPL-3.0-or-later
/* The same functions under the names that programs built with a current glibc
 * import. The client does not use them; the test programs do. */
#include "files_internal.h"
extern void* ps5_data_stdout;

int ps5_fprintf(void* f, const char* fmt, ...) { va_list ap; va_start(ap, fmt); int r = files_file_vprintf(f, fmt, ap); va_end(ap); return r; }
int ps5_printf(const char* fmt, ...) { va_list ap; va_start(ap, fmt); int r = files_file_vprintf(ps5_data_stdout, fmt, ap); va_end(ap); return r; }
int ps5_vfprintf(void* f, const char* fmt, va_list ap) { return files_file_vprintf(f, fmt, ap); }
int ps5_vprintf(const char* fmt, va_list ap) { return files_file_vprintf(ps5_data_stdout, fmt, ap); }
int ps5_vsprintf(char* s, const char* fmt, va_list ap) { return ps5_vsnprintf(s, SIZE_MAX, fmt, ap); }
int ps5_sprintf(char* s, const char* fmt, ...) { va_list ap; va_start(ap, fmt); int r = ps5_vsnprintf(s, SIZE_MAX, fmt, ap); va_end(ap); return r; }
int ps5_puts(const char* s) { return ps5_printf("%s\n", s) < 0 ? LINUX_EOF : 1; }
int ps5_fputc(int c, void* f);
int ps5_putchar(int c) { return ps5_fputc(c, ps5_data_stdout); }
uint32_t ps5_putwc(int32_t c, void* f);
uint32_t ps5_fputwc(int32_t c, void* f) { return ps5_putwc(c, f); }

int ps5_sscanf(const char* s, const char* fmt, ...) { va_list ap; va_start(ap, fmt); int r = files_vsscanf(s, fmt, ap); va_end(ap); return r; }
int ps5___isoc23_sscanf(const char* s, const char* fmt, ...) { va_list ap; va_start(ap, fmt); int r = files_vsscanf(s, fmt, ap); va_end(ap); return r; }
int64_t ps5_strtol(const char* restrict s, char** restrict end, int base);
int64_t ps5___isoc23_strtol(const char* s, char** e, int b) { return ps5_strtol(s, e, b); }
int64_t ps5___isoc23_strtoll(const char* s, char** e, int b) { return ps5_strtol(s, e, b); }
uint64_t ps5___isoc23_strtoul(const char* s, char** e, int b) { return ps5_strtoul(s, e, b); }
uint64_t ps5___isoc23_strtoull(const char* s, char** e, int b) { return ps5_strtoul(s, e, b); }
long double ps5_strtold_l(const char* restrict s, char** restrict end, void* l);
long double ps5_strtold(const char* s, char** e) { return ps5_strtold_l(s, e, NULL); }
double ps5___strtod_l(const char* restrict s, char** restrict end, void* l);
float ps5___strtof_l(const char* restrict s, char** restrict end, void* l);
double ps5_strtod_l(const char* s, char** e, void* l) { return ps5___strtod_l(s, e, l); }
float ps5_strtof_l(const char* s, char** e, void* l) { return ps5___strtof_l(s, e, l); }

int ps5_stat(const char* p, struct linux_stat* s) { return ps5___xstat64(1, p, s); }
int ps5_stat64(const char* p, struct linux_stat* s) { return ps5___xstat64(1, p, s); }
int ps5_lstat(const char* p, struct linux_stat* s) { return ps5___lxstat64(1, p, s); }
int ps5_lstat64(const char* p, struct linux_stat* s) { return ps5___lxstat64(1, p, s); }
int ps5_fstat(int fd, struct linux_stat* s) { return ps5___fxstat64(1, fd, s); }
int ps5_fstat64(int fd, struct linux_stat* s) { return ps5___fxstat64(1, fd, s); }
int ps5_fcntl(int fd, int cmd, ...) { va_list ap; va_start(ap, cmd); void* a = va_arg(ap, void*); va_end(ap); return ps5_fcntl64(fd, cmd, a); }
int ps5_ftruncate64(int fd, int64_t n);
int ps5_ftruncate(int fd, int64_t n) { return ps5_ftruncate64(fd, n); }
int ps5_mkstemp(char* p) { return ps5_mkstemp64(p); }
void* ps5_tmpfile64(void);
void* ps5_tmpfile(void) { return ps5_tmpfile64(); }
int ps5_fseeko64(void* f, int64_t off, int whence);
int64_t ps5_ftello64(void* f);
int ps5_fseeko(void* f, int64_t off, int whence) { return ps5_fseeko64(f, off, whence); }
int64_t ps5_ftello(void* f) { return ps5_ftello64(f); }

size_t ps5_strnlen(const char* s, size_t n) { return files_strnlen(s, n); }
char* ps5_strncat(char* d, const char* s, size_t n) {
  size_t a = ps5_strlen(d), k = files_strnlen(s, n);
  ps5_memcpy(d + a, s, k);
  d[a + k] = 0;
  return d;
}
void *ps5___newlocale(int, const char*, void*), *ps5___uselocale(void*), *ps5___duplocale(void*);
void ps5___freelocale(void*);
void* ps5_newlocale(int mask, const char* name, void* base) { return ps5___newlocale(mask, name, base); }
void* ps5_uselocale(void* l) { return ps5___uselocale(l); }
void* ps5_duplocale(void* l) { return ps5___duplocale(l); }
void ps5_freelocale(void* l) { ps5___freelocale(l); }
char* ps5_nl_langinfo_l(int item, void* l) { return ps5___nl_langinfo_l(item, l); }
char* ps5_nl_langinfo(int item) { return ps5___nl_langinfo_l(item, ps5___uselocale(NULL)); }
int ps5___iswctype_l(uint32_t c, uint64_t type, void* l);
uint64_t ps5___wctype_l(const char* name, void* l);
uint32_t ps5___towlower_l(uint32_t c, void* l), ps5___towupper_l(uint32_t c, void* l);
int ps5_iswctype_l(uint32_t c, uint64_t t, void* l) { return ps5___iswctype_l(c, t, l); }
uint64_t ps5_wctype_l(const char* n, void* l) { return ps5___wctype_l(n, l); }
uint32_t ps5_towlower_l(uint32_t c, void* l) { return ps5___towlower_l(c, l); }
uint32_t ps5_towupper_l(uint32_t c, void* l) { return ps5___towupper_l(c, l); }
size_t ps5___strftime_l(char* restrict s, size_t n, const char* restrict f, const struct linux_tm* restrict tm, void* loc);
size_t ps5_strftime_l(char* s, size_t n, const char* f, const struct linux_tm* tm, void* l) { return ps5___strftime_l(s, n, f, tm, l); }

const uint16_t** ps5___ctype_b_loc(void);
#define IS(name, bit) int name(int c) { return (*ps5___ctype_b_loc())[c] & 1 << bit; }
IS(ps5_isupper, 8) IS(ps5_islower, 9) IS(ps5_isalpha, 10) IS(ps5_isdigit, 11) IS(ps5_isxdigit, 12) IS(ps5_isprint, 14) IS(ps5_isgraph, 15) IS(ps5_iscntrl, 1) IS(ps5_ispunct, 2) IS(ps5_isalnum, 3)
