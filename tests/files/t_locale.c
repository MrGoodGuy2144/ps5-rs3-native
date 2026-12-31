// SPDX-License-Identifier: GPL-3.0-or-later
/* Types against the real headers, locale, characters, wide characters, strftime. */
#include "t.h"
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>
#include "linux_files.h"
#define SAME(a, b) _Static_assert((a) == (b), #a " / " #b)
#define FIELD(A, B, f, g) SAME(offsetof(A, f), offsetof(B, g)); SAME(sizeof(((A*)0)->f), sizeof(((B*)0)->g))
#define ST(f) FIELD(struct linux_stat, struct stat, f, f)
SAME(sizeof(struct linux_stat), sizeof(struct stat)); ST(st_dev); ST(st_ino); ST(st_nlink); ST(st_mode); ST(st_uid); ST(st_gid); ST(st_rdev); ST(st_size); ST(st_blksize); ST(st_blocks); ST(st_atim); ST(st_mtim); ST(st_ctim);
#define DE(f) FIELD(struct linux_dirent64, struct dirent64, f, f)
DE(d_ino); DE(d_off); DE(d_reclen); DE(d_type); DE(d_name);
#define FL(f) FIELD(struct linux_flock, struct flock64, f, f)
SAME(sizeof(struct linux_flock), sizeof(struct flock64)); FL(l_type); FL(l_whence); FL(l_start); FL(l_len); FL(l_pid);
#define TM(f) FIELD(struct linux_tm, struct tm, f, f)
SAME(sizeof(struct linux_tm), sizeof(struct tm)); TM(tm_sec); TM(tm_yday); TM(tm_isdst); TM(tm_gmtoff); TM(tm_zone);
#define LV(f) FIELD(struct linux_lconv, struct lconv, f, f)
SAME(sizeof(struct linux_lconv), sizeof(struct lconv)); LV(negative_sign); LV(int_frac_digits); LV(n_sign_posn); LV(int_n_sign_posn); LV(int_p_cs_precedes);
#define IO(f, g) FIELD(struct linux_file, FILE, f, g)
IO(flags, _flags); IO(read_ptr, _IO_read_ptr); IO(read_end, _IO_read_end); IO(read_base, _IO_read_base); IO(write_ptr, _IO_write_ptr); IO(buf_end, _IO_buf_end); IO(fileno, _fileno); IO(lock, _lock); IO(offset, _offset); IO(chain, _chain);
FIELD(struct linux_locale, struct __locale_struct, ctype_b, __ctype_b); FIELD(struct linux_locale, struct __locale_struct, ctype_tolower, __ctype_tolower); FIELD(struct linux_locale, struct __locale_struct, ctype_toupper, __ctype_toupper); FIELD(struct linux_locale, struct __locale_struct, names, __names);
SAME(sizeof(struct linux_locale), sizeof(struct __locale_struct)); SAME(sizeof(linux_mbstate), sizeof(mbstate_t));
SAME(LINUX_IO_EOF, _IO_EOF_SEEN); SAME(LINUX_IO_ERR, _IO_ERR_SEEN);
SAME(LINUX_O_CREAT, O_CREAT); SAME(LINUX_O_EXCL, O_EXCL); SAME(LINUX_O_NOCTTY, O_NOCTTY); SAME(LINUX_O_TRUNC, O_TRUNC); SAME(LINUX_O_APPEND, O_APPEND); SAME(LINUX_O_NONBLOCK, O_NONBLOCK); SAME(LINUX_O_DSYNC, O_DSYNC); SAME(LINUX_O_ASYNC, O_ASYNC);
SAME(LINUX_O_DIRECT, O_DIRECT); SAME(LINUX_O_DIRECTORY, O_DIRECTORY); SAME(LINUX_O_NOFOLLOW, O_NOFOLLOW); SAME(LINUX_O_NOATIME, O_NOATIME); SAME(LINUX_O_CLOEXEC, O_CLOEXEC); SAME(LINUX_O_SYNC, O_SYNC); SAME(LINUX_O_PATH, O_PATH); SAME(LINUX_O_TMPFILE, O_TMPFILE);
SAME(LINUX_F_DUPFD, F_DUPFD); SAME(LINUX_F_SETFD, F_SETFD); SAME(LINUX_F_GETFL, F_GETFL); SAME(LINUX_F_SETFL, F_SETFL); SAME(LINUX_F_GETLK, F_GETLK); SAME(LINUX_F_SETLK, F_SETLK); SAME(LINUX_F_SETLKW, F_SETLKW); SAME(LINUX_F_DUPFD_CLOEXEC, F_DUPFD_CLOEXEC);
SAME(LINUX_F_RDLCK, F_RDLCK); SAME(LINUX_F_WRLCK, F_WRLCK); SAME(LINUX_F_UNLCK, F_UNLCK); SAME(LINUX_FIONREAD, FIONREAD); SAME(LINUX_FIONBIO, FIONBIO); SAME(LINUX_FIOCLEX, FIOCLEX); SAME(LINUX_FIONCLEX, FIONCLEX);
SAME(LINUX_IOLBF, _IOLBF); SAME(LINUX_IONBF, _IONBF); SAME(LINUX_WEOF, WEOF);

const uint16_t** ps5___ctype_b_loc(void);
const int32_t **ps5___ctype_tolower_loc(void), **ps5___ctype_toupper_loc(void);
int ps5_tolower(int), ps5_toupper(int), ps5_isspace(int), ps5_isblank(int);
void *ps5___newlocale(int, const char*, void*), *ps5___uselocale(void*), *ps5___duplocale(void*);
void ps5___freelocale(void*);
char *ps5_setlocale(int, const char*), *ps5___nl_langinfo_l(int, void*);
struct lconv* ps5_localeconv(void);
size_t ps5___ctype_get_mb_cur_max(void);
size_t ps5_mbrtowc(wchar_t*, const char*, size_t, mbstate_t*), ps5_wcrtomb(char*, wchar_t, mbstate_t*), ps5_mbsnrtowcs(wchar_t*, const char**, size_t, size_t, mbstate_t*), ps5_mbsrtowcs(wchar_t*, const char**, size_t, mbstate_t*), ps5_wcsnrtombs(char*, const wchar_t**, size_t, size_t, mbstate_t*);
wint_t ps5_btowc(int), ps5___towlower_l(wint_t, void*), ps5___towupper_l(wint_t, void*);
int ps5_wctob(wint_t), ps5___iswctype_l(wint_t, uint64_t, void*);
uint64_t ps5___wctype_l(const char*, void*);
size_t ps5_strftime(char*, size_t, const char*, const struct tm*), ps5___strftime_l(char*, size_t, const char*, const struct tm*, void*), ps5___wcsftime_l(wchar_t*, size_t, const wchar_t*, const struct tm*, void*);

static void multibyte(void) {
  for (int i = 0; i < 200000; ++i) {
    char s[24];
    int n = (int)(rnd() % 16);
    for (int k = 0; k < n; ++k) s[k] = (char)(rnd() % 3 ? (uint8_t)"\xe2\x82\xac\xc3\xa9\xf0\x9f\x98\x80\xed\xa0\xf1\x90" "ab\xc0\xff\x80\x8f"[rnd() % 19] : rnd() % 128);
    s[n] = 0;
    mbstate_t m1 = {0}, m2 = {0};
    for (int at = 0; at <= n;) { /* in pieces, with the state */
      size_t len = rnd() % 5;
      if (len > (size_t)(n + 1 - at)) len = (size_t)(n + 1 - at);
      wchar_t w1 = 5, w2 = 5;
      errno = GERR = 0;
      size_t a = mbrtowc(&w1, s + at, len, &m1), b = ps5_mbrtowc(&w2, s + at, len, &m2);
      CHECK(a == b && w1 == w2 && errno == GERR && !mbsinit(&m1) == !mbsinit(&m2), "mbrtowc %zd %x errno %d, ours %zd %x errno %d", a, w1, errno, b, w2, GERR);
      if (a == (size_t)-1 || a != b || !a) break;
      at += (int)(a == (size_t)-2 ? len : a);
    }
    wchar_t d1[32] = {0}, d2[32] = {0};
    size_t lim = rnd() % 20, max = rnd() % 20;
    if (max > (size_t)n + 1) max = (size_t)n + 1;
    for (int count = 0; count < 2; ++count) {
      const char *p1 = s, *p2 = s;
      memset(&m1, 0, 8); memset(&m2, 0, 8);
      size_t a = mbsnrtowcs(count ? NULL : d1, &p1, max, lim, &m1), b = ps5_mbsnrtowcs(count ? NULL : d2, &p2, max, lim, &m2);
      CHECK(a == b && p1 == p2 && !memcmp(d1, d2, sizeof d1), "mbsnrtowcs(%d) max %zu lim %zu: %zd %td, ours %zd %td", count, max, lim, a, p1 ? p1 - s : -1, b, p2 ? p2 - s : -1);
      p1 = p2 = s; memset(&m1, 0, 8); memset(&m2, 0, 8);
      a = mbsrtowcs(count ? NULL : d1, &p1, lim, &m1); b = ps5_mbsrtowcs(count ? NULL : d2, &p2, lim, &m2);
      /* where glibc stops on an error depends on the size of its internal steps */
      CHECK(a == b && (p1 == p2 || a == (size_t)-1), "mbsrtowcs(%d) lim %zu %02x %02x %02x %02x: %zd at %td, ours %zd at %td", count, lim, s[0] & 255, s[1] & 255, s[2] & 255, s[3] & 255, a, p1 ? p1 - s : -1, b, p2 ? p2 - s : -1);
    }
    wchar_t w[12];
    int wn = (int)(rnd() % 10);
    for (int k = 0; k < wn; ++k) w[k] = (wchar_t)(rnd() % 40 ? rnd() % 0x110000 >> rnd() % 20 : rnd() | 0x80000000);
    w[wn] = 0;
    char o1[64] = {0}, o2[64] = {0};
    for (int count = 0; count < 2; ++count) {
      const wchar_t *p1 = w, *p2 = w;
      size_t wmax = rnd() % 12, blim = rnd() % 40;
      if (wmax > (size_t)wn + 1) wmax = (size_t)wn + 1;
      memset(&m1, 0, 8); memset(&m2, 0, 8);
      size_t a = wcsnrtombs(count ? NULL : o1, &p1, wmax, blim, &m1), b = ps5_wcsnrtombs(count ? NULL : o2, &p2, wmax, blim, &m2);
      CHECK(a == b && p1 == p2 && !memcmp(o1, o2, 64), "wcsnrtombs(%d) wmax %zu lim %zu: %zd %td, ours %zd %td", count, wmax, blim, a, p1 ? p1 - w : -1, b, p2 ? p2 - w : -1);
    }
  }
  for (uint32_t c = 0; c < 0x110000; ++c) { char o1[8] = {0}, o2[8] = {0}; CHECK(wcrtomb(o1, (wchar_t)c, NULL) == ps5_wcrtomb(o2, (wchar_t)c, NULL) && !memcmp(o1, o2, 8), "wcrtomb %x", c); }
  for (int c = -5; c < 260; ++c) CHECK(btowc(c) == ps5_btowc(c), "btowc %d", c);
  for (wint_t c = 0; c < 70000; ++c) CHECK(wctob(c) == ps5_wctob(c), "wctob %x", c);
  if (MB_CUR_MAX > 1) CHECK(ps5_mbrtowc(NULL, "\xf4\x90\x80\x80", 4, NULL) == (size_t)-1 && ps5_mbrtowc(NULL, "\xf8\x88", 2, NULL) == (size_t)-1 && ps5_wcrtomb((char[8]){0}, 0x110000, NULL) == (size_t)-1);
  CHECK(ps5_wctob(WEOF) == EOF && MB_CUR_MAX == ps5___ctype_get_mb_cur_max());
}

static void classes(const char* name) {
  static const char* const cls[] = {"alnum", "alpha", "blank", "cntrl", "digit", "graph", "lower", "print", "punct", "space", "upper", "xdigit"};
  locale_t g = newlocale(LC_ALL_MASK, name, NULL);
  void* o = ps5___newlocale(LC_ALL_MASK, name, NULL);
  CHECK(o != NULL);
  const uint32_t top = !strcmp(name, "C") ? 0x110000 : 0x100; /* beyond it the Unicode versions differ */
  for (int k = 0; k < 12; ++k) {
    wctype_t t1 = wctype_l(cls[k], g);
    uint64_t t2 = ps5___wctype_l(cls[k], o);
    long diff = 0;
    for (uint32_t c = 0; c < 0x110000; ++c) {
      int same = !iswctype_l(c, t1, g) == !ps5___iswctype_l(c, t2, o);
      if (c < top) CHECK(same, "%s: %s U+%04X", name, cls[k], c);
      diff += !same;
    }
    CHECK(!ps5___iswctype_l(WEOF, t2, o));
    if (diff && getenv("SHOW")) printf("     %s: %s differs from this PC's glibc for %ld of 1114112 characters\n", name, cls[k], diff);
  }
  CHECK(!ps5___wctype_l("nothing", o));
  long diff = 0;
  for (uint32_t c = 0; c < 0x110000; ++c) {
    int same = towlower_l(c, g) == ps5___towlower_l(c, o) && towupper_l(c, g) == ps5___towupper_l(c, o);
    if (c < top) CHECK(same, "%s: case of U+%04X: %x %x, ours %x %x", name, c, towlower_l(c, g), towupper_l(c, g), ps5___towlower_l(c, o), ps5___towupper_l(c, o));
    diff += !same;
  }
  if (diff && getenv("SHOW")) printf("     %s: upper/lower case differs for %ld characters\n", name, diff);
  CHECK(ps5___towlower_l(WEOF, o) == WEOF);
  static const int items[] = {CODESET, RADIXCHAR, THOUSEP, YESEXPR, NOEXPR, CRNCYSTR, D_T_FMT, D_FMT, T_FMT, T_FMT_AMPM, AM_STR, PM_STR, ERA, ERA_D_FMT, ALT_DIGITS, ERA_D_T_FMT, ERA_T_FMT, __GROUPING,
    __INT_CURR_SYMBOL, __CURRENCY_SYMBOL, __MON_DECIMAL_POINT, __MON_THOUSANDS_SEP, __MON_GROUPING, __POSITIVE_SIGN, __NEGATIVE_SIGN, __INT_FRAC_DIGITS, __FRAC_DIGITS, __P_CS_PRECEDES, __P_SEP_BY_SPACE, __N_CS_PRECEDES, __N_SEP_BY_SPACE, __P_SIGN_POSN, __N_SIGN_POSN,
    __INT_P_CS_PRECEDES, __INT_P_SEP_BY_SPACE, __INT_N_CS_PRECEDES, __INT_N_SEP_BY_SPACE, __INT_P_SIGN_POSN, __INT_N_SIGN_POSN};
  for (size_t i = 0; i < sizeof items / sizeof *items; ++i) CHECK(items[i] >= __INT_FRAC_DIGITS && items[i] <= __INT_N_SIGN_POSN && items[i] != CRNCYSTR ? *nl_langinfo_l(items[i], g) == *ps5___nl_langinfo_l(items[i], o) : !strcmp(nl_langinfo_l(items[i], g), ps5___nl_langinfo_l(items[i], o)), "%s item %#x: \"%s\", ours \"%s\"", name, items[i], nl_langinfo_l(items[i], g), ps5___nl_langinfo_l(items[i], o));
  for (int i = ABDAY_1; i <= MON_12; ++i) CHECK(!strcmp(nl_langinfo_l(i, g), ps5___nl_langinfo_l(i, o)), "item %#x", i);
  for (int i = _NL_WABDAY_1; i <= _NL_WT_FMT_AMPM; ++i) CHECK(!wcscmp((wchar_t*)nl_langinfo_l(i, g), (wchar_t*)ps5___nl_langinfo_l(i, o)), "wide item %#x", i);
  CHECK(nl_langinfo_l(_NL_NUMERIC_DECIMAL_POINT_WC, g) == ps5___nl_langinfo_l(_NL_NUMERIC_DECIMAL_POINT_WC, o) && nl_langinfo_l(_NL_NUMERIC_THOUSANDS_SEP_WC, g) == ps5___nl_langinfo_l(_NL_NUMERIC_THOUSANDS_SEP_WC, o));
  ps5___freelocale(o);
  freelocale(g);
}

static void times(void) {
  static const char conv[] = "aAbBcCdDeFgGhHIjklmMnprRsStTuUVwWxXyYzZ%PE";
  char f[40], a[300], b[300];
  wchar_t wf[40], wa[300], wb[300];
  for (int i = 0; i < 200000; ++i) {
    time_t t = (time_t)(rnd() % 8000000000ull) - 3000000000ll;
    if (i % 50 == 0) t = (time_t)(rnd() % 400000000000ull) - 100000000000ll; /* years up to five digits */
    struct tm tm;
    if (i % 3) localtime_r(&t, &tm); else gmtime_r(&t, &tm);
    char* p = f;
    p += sprintf(p, "x%%");
    if (rnd() % 3 == 0) *p++ = "_-0^#"[rnd() % 5];
    if (rnd() % 4 == 0) p += sprintf(p, "%d", (int)(rnd() % 14));
    if (rnd() % 8 == 0) *p++ = "EO"[rnd() % 2];
    *p++ = conv[rnd() % (sizeof conv - 2)];
    strcpy(p, "|");
    size_t lim = rnd() % 10 ? sizeof a : rnd() % 20;
    if (strchr(f, '#') && strchr(f, 'E')) continue; /* %#Eb, not a format: glibc prints it in capitals */
    size_t x = strftime(a, lim, f, &tm), y = ps5_strftime(b, lim, f, &tm);
    CHECK(x == y && (!x || !strcmp(a, b)), "strftime \"%s\" year %d lim %zu: %zu \"%s\", ours %zu \"%s\"", f, tm.tm_year + 1900, lim, x, x ? a : "", y, y ? b : "");
    if (i % 10 || strstr(f, "#") || (strstr(f, "Z") && strstr(f, "-"))) continue; /* glibc's wide version differs from its narrow one here */
    mbstowcs(wf, f, 40);
    x = wcsftime(wa, lim, wf, &tm); y = ps5___wcsftime_l(wb, lim, wf, &tm, (void*)-1);
    CHECK(x == y && (!x || !wcscmp(wa, wb)), "wcsftime \"%s\" year %d lim %zu: %zu \"%ls\", ours %zu \"%ls\"", f, tm.tm_year + 1900, lim, x, x ? wa : L"", y, y ? wb : L"");
  }
}

int main(void) {
  for (int c = -128; c < 256; ++c) {
    CHECK((*__ctype_b_loc())[c] == (*ps5___ctype_b_loc())[c], "class of %d: %x, ours %x", c, (*__ctype_b_loc())[c], (*ps5___ctype_b_loc())[c]);
    CHECK((*__ctype_tolower_loc())[c] == (*ps5___ctype_tolower_loc())[c] && (*__ctype_toupper_loc())[c] == (*ps5___ctype_toupper_loc())[c], "case of %d: %d %d", c, (*__ctype_tolower_loc())[c], (*ps5___ctype_tolower_loc())[c]);
    CHECK((tolower)(c) == ps5_tolower(c) && (toupper)(c) == ps5_toupper(c) && (isspace)(c) == ps5_isspace(c) && (isblank)(c) == ps5_isblank(c), "%d", c);
  }
  struct lconv *l1 = localeconv(), *l2 = ps5_localeconv();
  CHECK(!memcmp(&l1->int_frac_digits, &l2->int_frac_digits, 14));
  for (int i = 0; i < 10; ++i) CHECK(!strcmp((&l1->decimal_point)[i], (&l2->decimal_point)[i]), "lconv string %d", i);

  multibyte(); /* C */
  classes("C");
  CHECK(!strcmp(ps5_setlocale(LC_ALL, NULL), "C"));
  CHECK(ps5_setlocale(LC_ALL, "xx_YY") == NULL && ps5_setlocale(77, "C") == NULL);
  setlocale(LC_ALL, "C.UTF-8");
  CHECK(!strcmp(ps5_setlocale(LC_ALL, "C.UTF-8"), "C.UTF-8"));
  multibyte();
  classes("C.UTF-8");
  static const struct { int cat; const char* name; } set[] = {{LC_ALL, "C"}, {LC_CTYPE, "C.UTF-8"}, {LC_ALL, NULL}, {LC_NUMERIC, NULL}, {LC_CTYPE, NULL}, {LC_ALL, "POSIX"}, {LC_TIME, "C.UTF-8"}, {LC_ALL, NULL}, {LC_IDENTIFICATION, "C.UTF-8"}, {LC_ALL, NULL}, {LC_ALL, "C"}};
  for (size_t i = 0; i < sizeof set / sizeof *set; ++i) { char *a = setlocale(set[i].cat, set[i].name), *b = ps5_setlocale(set[i].cat, set[i].name); CHECK(!strcmp(a, b), "setlocale %d: %s, ours %s", set[i].cat, a, b); }
  setlocale(LC_CTYPE, "C.UTF-8");
  char* mixed = strdup(setlocale(LC_ALL, NULL));
  CHECK(ps5_setlocale(LC_ALL, mixed) && !strcmp(ps5_setlocale(LC_ALL, NULL), mixed));
  ps5_setlocale(LC_ALL, "C");

  void* u = ps5___newlocale(LC_CTYPE_MASK, "C.UTF-8", NULL);
  CHECK(u && ps5___uselocale(NULL) == LC_GLOBAL_LOCALE && ps5___uselocale(u) == LC_GLOBAL_LOCALE && ps5___uselocale(NULL) == u && ps5___ctype_get_mb_cur_max() == 6);
  CHECK(!strcmp(ps5___nl_langinfo_l(CODESET, u), "UTF-8"));
  void* dup = ps5___duplocale(u);
  CHECK(ps5___uselocale(LC_GLOBAL_LOCALE) == u && ps5___ctype_get_mb_cur_max() == 1);
  u = ps5___newlocale(LC_ALL_MASK, "C", u);
  CHECK(!strcmp(ps5___nl_langinfo_l(CODESET, u), "ANSI_X3.4-1968") && !strcmp(ps5___nl_langinfo_l(CODESET, dup), "UTF-8"));
  ps5___freelocale(u); ps5___freelocale(dup);
  GERR = 0; CHECK(!ps5___newlocale(LC_ALL_MASK, "de_DE.UTF-8", NULL) && GERR == ENOENT);
  GERR = 0; CHECK(!ps5___newlocale(1 << 20, "C", NULL) && GERR == EINVAL);
  CHECK(ps5___newlocale(1 << LC_ALL, "C", NULL) == ps5___newlocale(LC_ALL_MASK, "POSIX", NULL)); /* what libstdc++ asks for */

  setlocale(LC_ALL, "C");
  static const char* const zones[] = {"UTC0", "America/New_York", "Asia/Kolkata"};
  for (int i = 0; i < 3; ++i) { setenv("TZ", zones[i], 1); tzset(); times(); }
  return done("locale");
}
