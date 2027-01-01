// SPDX-License-Identifier: GPL-3.0-or-later
/* Locales "C"/"POSIX" and "C.UTF-8", in glibc's locale_t layout. They differ only
 * in the character set (LC_CTYPE); the byte tables are the same for both. */
#include "files_internal.h"

/* ---- <ctype.h> tables, index -128..255 ---- */
enum { UPPER = 1 << 8, LOWER = 1 << 9, ALPHA = 1 << 10, DIGIT = 1 << 11, XDIGIT = 1 << 12, SPACE = 1 << 13, PRINT = 1 << 14,
       GRAPH = 1 << 15, BLANK = 1 << 0, CNTRL = 1 << 1, PUNCT = 1 << 2, ALNUM = 1 << 3 };
#define IN(c, a, b) ((c) >= (a) && (c) <= (b))
#define CLASS(c) (uint16_t)( \
  (IN(c, 'A', 'Z') ? UPPER | ALPHA | ALNUM : 0) | (IN(c, 'a', 'z') ? LOWER | ALPHA | ALNUM : 0) | (IN(c, '0', '9') ? DIGIT | ALNUM : 0) | \
  (IN(c, '0', '9') || IN(c, 'A', 'F') || IN(c, 'a', 'f') ? XDIGIT : 0) | ((c) == ' ' || IN(c, 9, 13) ? SPACE : 0) | \
  (IN(c, 32, 126) ? PRINT : 0) | (IN(c, 33, 126) ? GRAPH : 0) | ((c) == ' ' || (c) == 9 ? BLANK : 0) | (IN(c, 0, 31) || (c) == 127 ? CNTRL : 0) | \
  (IN(c, 33, 47) || IN(c, 58, 64) || IN(c, 91, 96) || IN(c, 123, 126) ? PUNCT : 0))
#define LOW(c) (IN(c, 'A', 'Z') ? (c) + 32 : (c))
#define UPP(c) (IN(c, 'a', 'z') ? (c) - 32 : (c))
#define R4(F, c) F(c), F(c + 1), F(c + 2), F(c + 3)
#define R16(F, c) R4(F, c), R4(F, c + 4), R4(F, c + 8), R4(F, c + 12)
#define R64(F, c) R16(F, c), R16(F, c + 16), R16(F, c + 32), R16(F, c + 48)
/* glibc maps -128..-2 like the byte 128..254 and -1 (EOF) to itself; no case there */
#define NEG(c) ((c) == -1 ? -1 : (c) + 256)
#define ZERO(c) 0
static const uint16_t table_b[384] = {R64(ZERO, 0), R64(ZERO, 0), R64(CLASS, 0), R64(CLASS, 64), R64(ZERO, 0), R64(ZERO, 0)};
static const int32_t table_lower[384] = {R64(NEG, -128), R64(NEG, -64), R64(LOW, 0), R64(LOW, 64), R64(LOW, 128), R64(LOW, 192)};
static const int32_t table_upper[384] = {R64(NEG, -128), R64(NEG, -64), R64(UPP, 0), R64(UPP, 64), R64(UPP, 128), R64(UPP, 192)};

/* The program wants the address of a per-thread pointer. */
static void* loc_slot(int slot, const void* table) {
  void** p = &files_private()[slot];
  *p = (void*)table;
  return p;
}
const uint16_t** ps5___ctype_b_loc(void) { return loc_slot(FP_CTYPE_B, table_b + 128); }
const int32_t** ps5___ctype_tolower_loc(void) { return loc_slot(FP_TOLOWER, table_lower + 128); }
const int32_t** ps5___ctype_toupper_loc(void) { return loc_slot(FP_TOUPPER, table_upper + 128); }
int ps5_tolower(int c) { return c >= -128 && c < 256 ? table_lower[c + 128] : c; }
int ps5_toupper(int c) { return c >= -128 && c < 256 ? table_upper[c + 128] : c; }
int ps5_isspace(int c) { return table_b[c + 128] & SPACE; }
int ps5_isblank(int c) { return table_b[c + 128] & BLANK; }

/* ---- locale objects ---- */
enum { LC_CTYPE_ = 0, LC_ALL_ = 6, CATEGORIES = 13, ALL_MASK = 0x1fbf };
static const char name_c[] = "C", name_utf8[] = "C.UTF-8";
static uint64_t no_data[32]; /* stands in for glibc's private category data */
#define N1(i) (void*)no_data
#define LOCALE_INIT(n) {{N1(0), N1(1), N1(2), N1(3), N1(4), N1(5), N1(6), N1(7), N1(8), N1(9), N1(10), N1(11), N1(12)}, \
  table_b + 128, table_lower + 128, table_upper + 128, {n, n, n, n, n, n, n, n, n, n, n, n, n}}
#define GLOBAL_HANDLE ((struct linux_locale*)-1) /* LC_GLOBAL_LOCALE */
static struct linux_locale locale_c = LOCALE_INIT(name_c), locale_utf8 = LOCALE_INIT(name_utf8), global = LOCALE_INIT(name_c);

static struct linux_locale* current(void) {
  struct linux_locale* l = files_private()[FP_LOCALE];
  return l ? l : &global;
}
static int utf8_of(const struct linux_locale* l) { return l->names[LC_CTYPE_] == name_utf8; }
int files_is_utf8(void) { return utf8_of(current()); }
int files_locale_is_utf8(const void* l) { return utf8_of(l == GLOBAL_HANDLE ? &global : l); }

/* Our constant for a locale name, or NULL. "" asks the environment. */
static const char* known_name(const char* s, int category) {
  static const char* const variable[CATEGORIES] = {"LC_CTYPE", "LC_NUMERIC", "LC_TIME", "LC_COLLATE", "LC_MONETARY", "LC_MESSAGES", "LC_ALL",
    "LC_PAPER", "LC_NAME", "LC_ADDRESS", "LC_TELEPHONE", "LC_MEASUREMENT", "LC_IDENTIFICATION"};
  if (!*s) {
    s = core_getenv("LC_ALL");
    if (!s || !*s) s = core_getenv(variable[category]);
    if (!s || !*s) s = core_getenv("LANG");
    if (!s || !*s) return name_c;
    /* there are no language locales here: keep at least the character set */
    if (ps5_strstr(s, "UTF-8") || ps5_strstr(s, "utf8") || ps5_strstr(s, "UTF8") || ps5_strstr(s, "utf-8")) return name_utf8;
    return name_c;
  }
  if (!ps5_strcmp(s, "C") || !ps5_strcmp(s, "POSIX")) return name_c;
  if (!ps5_strcmp(s, "C.UTF-8") || !ps5_strcmp(s, "C.utf8") || !ps5_strcmp(s, "C.UTF8")) return name_utf8;
  CORE_LOG_ONCE("the program asks for the locale \"%.40s\"; only C and C.UTF-8 exist", s);
  return NULL;
}
/* Sets out[] for all categories in `mask` from a plain or composite name. */
static int parse(const char* s, int mask, const char* out[CATEGORIES]) {
  static const char* const label[CATEGORIES] = {"LC_CTYPE=", "LC_NUMERIC=", "LC_TIME=", "LC_COLLATE=", "LC_MONETARY=", "LC_MESSAGES=", "?",
    "LC_PAPER=", "LC_NAME=", "LC_ADDRESS=", "LC_TELEPHONE=", "LC_MEASUREMENT=", "LC_IDENTIFICATION="};
  for (int i = 0; i < CATEGORIES; ++i) {
    if (!(mask >> i & 1)) continue;
    if (ps5_strchr(s, '=')) {
      char one[32];
      const char* p = ps5_strstr(s, label[i]);
      if (!p) return -1;
      p += ps5_strlen(label[i]);
      const char* e = ps5_strchr(p, ';');
      size_t n = e ? (size_t)(e - p) : ps5_strlen(p);
      if (n >= sizeof one) return -1;
      ps5_memcpy(one, p, n);
      one[n] = 0;
      if (!(out[i] = known_name(one, i))) return -1;
    } else if (!(out[i] = known_name(s, i))) return -1;
  }
  return 0;
}

void* ps5___newlocale(int mask, const char* name, struct linux_locale* base) {
  if (mask == 1 << LC_ALL_) mask = ALL_MASK;
  if (!name || (mask & ~ALL_MASK)) { g_errno = LINUX_EINVAL; return NULL; }
  struct linux_locale l = base ? *base : locale_c;
  if (parse(name, mask, l.names)) { g_errno = LINUX_ENOENT; return NULL; }
  if (!base) { /* the two plain ones are shared, like glibc's "C" */
    int c = 0, u = 0;
    for (int i = 0; i < CATEGORIES; ++i) if (i != LC_ALL_) l.names[i] == name_c ? ++c : ++u;
    if (!u) return &locale_c;
    if (!c) return &locale_utf8;
  }
  if (!base || base == &locale_c || base == &locale_utf8) base = ps5_malloc(sizeof *base);
  if (base) *base = l;
  return base;
}
void ps5___freelocale(struct linux_locale* l) { if (l != &locale_c && l != &locale_utf8 && l != &global && l != GLOBAL_HANDLE) ps5_free(l); }
void* ps5___duplocale(struct linux_locale* l) {
  if (l == &locale_c || l == &locale_utf8) return l;
  if (l == GLOBAL_HANDLE) l = &global;
  struct linux_locale* n = ps5_malloc(sizeof *n);
  if (n) *n = *l;
  return n;
}
void* ps5___uselocale(struct linux_locale* l) {
  void** slot = &files_private()[FP_LOCALE];
  void* old = *slot ? *slot : GLOBAL_HANDLE;
  if (l) *slot = l == GLOBAL_HANDLE ? NULL : l;
  return old;
}

char* ps5_setlocale(int category, const char* name) {
  static char all[512]; /* like glibc, valid until the next call */
  if (category < 0 || category >= CATEGORIES) { g_errno = LINUX_EINVAL; return NULL; }
  int mask = category == LC_ALL_ ? ALL_MASK : 1 << category;
  if (name) {
    const char* n[CATEGORIES];
    ps5_memcpy(n, global.names, sizeof n);
    if (parse(name, mask, n)) return NULL;
    ps5_memcpy(global.names, n, sizeof n);
  }
  if (category != LC_ALL_) return (char*)global.names[category];
  int same = 1;
  for (int i = 1; i < CATEGORIES; ++i) if (i != LC_ALL_ && global.names[i] != global.names[0]) same = 0;
  if (same) return (char*)global.names[0];
  const char* const* g = global.names;
  ps5_snprintf(all, sizeof all, "LC_CTYPE=%s;LC_NUMERIC=%s;LC_TIME=%s;LC_COLLATE=%s;LC_MONETARY=%s;LC_MESSAGES=%s;LC_PAPER=%s;LC_NAME=%s;"
               "LC_ADDRESS=%s;LC_TELEPHONE=%s;LC_MEASUREMENT=%s;LC_IDENTIFICATION=%s", g[0], g[1], g[2], g[3], g[4], g[5], g[7], g[8], g[9], g[10], g[11], g[12]);
  return all;
}

struct linux_lconv* ps5_localeconv(void) {
#define E (char*)""
#define NONE CHAR_MAX
  static struct linux_lconv c = {(char*)".", E, E, E, E, E, E, E, E, E, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE};
  return &c;
}
size_t ps5___ctype_get_mb_cur_max(void) { return files_is_utf8() ? 6 : 1; }

/* ---- nl_langinfo_l: item = category << 16 | index ---- */
#define DAYS(X) X("Sun") X("Mon") X("Tue") X("Wed") X("Thu") X("Fri") X("Sat") \
  X("Sunday") X("Monday") X("Tuesday") X("Wednesday") X("Thursday") X("Friday") X("Saturday")
#define MONTHS(X) X("Jan") X("Feb") X("Mar") X("Apr") X("May") X("Jun") X("Jul") X("Aug") X("Sep") X("Oct") X("Nov") X("Dec") \
  X("January") X("February") X("March") X("April") X("May") X("June") X("July") X("August") X("September") X("October") X("November") X("December")
#define FORMATS(X) X("AM") X("PM") X("%a %b %e %H:%M:%S %Y") X("%m/%d/%y") X("%H:%M:%S") X("%I:%M:%S %p")
char* ps5___nl_langinfo_l(int item, struct linux_locale* l) {
#define NARROW(s) s,
#define WIDE(s) U##s, /* the console's wchar_t has 16 bits */
  static const char* const time[] = {DAYS(NARROW) MONTHS(NARROW) FORMATS(NARROW) "", "", "", "", "", ""}; /* then the ERA items */
  static const uint_least32_t* const wide[] = {DAYS(WIDE) MONTHS(WIDE) FORMATS(WIDE)};
  static const char* const messages[] = {"^[yY]", "^[nN]", "", ""};
  if (l == GLOBAL_HANDLE) l = &global;
  unsigned i = item & 0xffff;
  switch (item >> 16) {
    case 0: if (i == 14) return (char*)(utf8_of(l) ? "UTF-8" : "ANSI_X3.4-1968"); break;
    case 1: /* RADIXCHAR, THOUSEP, GROUPING, decimal point and separator as wide characters */
      if (i == 0) return (char*)".";
      if (i == 3) return (char*)(uintptr_t)'.';
      if (i == 4) return NULL;
      break;
    case 2:
      if (i < 50) return (char*)time[i];
      if (i >= 52 && i < 52 + 44) return (char*)wide[i - 52];
      break;
    case 4: /* the numbers are "not specified"; 15 is CRNCYSTR */
      if (i >= 7 && i <= 14) return (char*)"\377";
      if (i == 15) return (char*)"-";
      if (i >= 16 && i <= 21) return (char*)"\377";
      break;
    case 5: if (i < 4) return (char*)messages[i]; break;
  }
  return (char*)"";
}

struct files_scratch* files_scratch(void) {
  static struct files_scratch shared; /* only when there is no memory */
  void** slot = &files_private()[FP_SCRATCH];
  if (!*slot) *slot = ps5_calloc(1, sizeof(struct files_scratch));
  return *slot ? *slot : &shared;
}
void files_thread_end(void) { void** p = files_private(); ps5_free(p[FP_SCRATCH]); p[FP_SCRATCH] = NULL; }

/* A new program starts in the C locale. */
void files_locale_reset(void) { for (int i = 0; i < CATEGORIES; ++i) global.names[i] = name_c; }
