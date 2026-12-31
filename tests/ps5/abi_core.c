// SPDX-License-Identifier: GPL-3.0-or-later
/* The Linux numbers of linux_abi.h against the real headers, and the layout of a thread block.
 * sources: src/ps5/linux_errno.c */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <link.h>
#include <malloc.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/sysinfo.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <sys/uio.h>
#include <time.h>
#include "core_layout.h"
#include "linux_core.h"
#define SAME(a, b) _Static_assert((a) == (b), #a " / " #b)
#define X(name, linux_nr, console) SAME(name, linux_nr);
LINUX_ERRNO_LIST(X)
#undef X
SAME(sizeof(struct linux_timespec), sizeof(struct timespec));
SAME(sizeof(struct linux_timeval), sizeof(struct timeval));
SAME(sizeof(struct linux_iovec), sizeof(struct iovec));
SAME(sizeof(linux_long), sizeof(long));
#define FIELD(a, b, f) SAME(offsetof(a, f), offsetof(b, f))
SAME(sizeof(struct linux_sysinfo), sizeof(struct sysinfo));
FIELD(struct linux_sysinfo, struct sysinfo, totalram); FIELD(struct linux_sysinfo, struct sysinfo, freeram);
FIELD(struct linux_sysinfo, struct sysinfo, procs); FIELD(struct linux_sysinfo, struct sysinfo, mem_unit);
SAME(sizeof(struct linux_utsname), sizeof(struct utsname)); FIELD(struct linux_utsname, struct utsname, machine);
SAME(sizeof(struct linux_passwd), sizeof(struct passwd)); FIELD(struct linux_passwd, struct passwd, pw_uid); FIELD(struct linux_passwd, struct passwd, pw_dir);
SAME(sizeof(struct linux_dl_info), sizeof(Dl_info));
SAME(sizeof(struct linux_dl_phdr_info), sizeof(struct dl_phdr_info)); FIELD(struct linux_dl_phdr_info, struct dl_phdr_info, dlpi_phnum);
FIELD(struct linux_dl_phdr_info, struct dl_phdr_info, dlpi_adds); FIELD(struct linux_dl_phdr_info, struct dl_phdr_info, dlpi_tls_data);
SAME(sizeof(struct linux_dl_find_object), sizeof(struct dl_find_object));
SAME(offsetof(struct linux_dl_find_object, map_end), offsetof(struct dl_find_object, dlfo_map_end));
SAME(offsetof(struct linux_dl_find_object, eh_frame), offsetof(struct dl_find_object, dlfo_eh_frame));
SAME(sizeof(struct mallinfo), 40);
SAME(LINUX_MAP_SHARED, MAP_SHARED); SAME(LINUX_MAP_PRIVATE, MAP_PRIVATE); SAME(LINUX_MAP_FIXED, MAP_FIXED); SAME(LINUX_MAP_ANONYMOUS, MAP_ANONYMOUS);
SAME(LINUX_MAP_FIXED_NOREPLACE, MAP_FIXED_NOREPLACE); SAME(LINUX_MREMAP_MAYMOVE, MREMAP_MAYMOVE); SAME(LINUX_MADV_DONTNEED, MADV_DONTNEED);
SAME(LINUX_SC_CLK_TCK, _SC_CLK_TCK); SAME(LINUX_SC_OPEN_MAX, _SC_OPEN_MAX); SAME(LINUX_SC_PAGESIZE, _SC_PAGESIZE); SAME(LINUX_SC_GETPW_R_SIZE_MAX, _SC_GETPW_R_SIZE_MAX);
SAME(LINUX_SC_NPROCESSORS_CONF, _SC_NPROCESSORS_CONF); SAME(LINUX_SC_NPROCESSORS_ONLN, _SC_NPROCESSORS_ONLN);
SAME(LINUX_SC_PHYS_PAGES, _SC_PHYS_PAGES); SAME(LINUX_SC_AVPHYS_PAGES, _SC_AVPHYS_PAGES);
SAME(PROT_READ, 1); SAME(PROT_WRITE, 2); SAME(PROT_EXEC, 4);
SAME(MADV_FREE, 8); SAME(MADV_MERGEABLE, 12); SAME(MADV_DODUMP, 17);
static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL abi_core line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
int main(void) {
#define X(name, linux_nr, console) \
  if (console) { CHECK(linux_errno(console) == linux_nr); CHECK(host_errno(linux_nr) == console); } \
  CHECK(!strcmp(linux_strerror(linux_nr), strerror(linux_nr)));
  LINUX_ERRNO_LIST(X)
#undef X
  CHECK(linux_errno(0) == 0 && host_errno(0) == 0 && linux_errno(9999) == EIO);
  uint64_t host[8];
  for (int i = 0; i < 8; ++i) host[i] = 0x1111111111111111ull * (uint64_t)(i + 1);
  host[5] = 0;
  void* block = NULL;
  CHECK(!posix_memalign(&block, 64, GUEST_BLOCK_BYTES));
  memset(block, 0xff, GUEST_BLOCK_BYTES);
  struct guest_thread* t = guest_block_prepare(block, host, 7);
  CHECK(((uintptr_t)t & 63) == 0 && (char*)t - (char*)block >= (long)GUEST_TLS_BYTES);
  CHECK(t->self == (uint64_t)t && t->copied[0] == host[1] && t->copied[1] == host[2] && t->copied[4] == 0);
  CHECK(t->magic == GUEST_MAGIC && t->host_base == (uint64_t)host && t->guest_errno == 0 && t->number == 7);
  for (char* p = (char*)t - GUEST_TLS_BYTES; p < (char*)t; ++p) if (*p) { CHECK(!"thread variables are zero"); break; }
  if (!bad) puts("ok   ps5 abi_core (errno, thread block)");
  return bad;
}
