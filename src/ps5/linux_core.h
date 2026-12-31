// SPDX-License-Identifier: GPL-3.0-or-later
/* Linux structures and constants the core uses; checked by tests/ps5/abi_core.c. */
#pragma once
#include "linux_abi.h"

enum { LINUX_MAP_SHARED = 1, LINUX_MAP_PRIVATE = 2, LINUX_MAP_FIXED = 0x10, LINUX_MAP_ANONYMOUS = 0x20, LINUX_MAP_FIXED_NOREPLACE = 0x100000 };
enum { LINUX_MREMAP_MAYMOVE = 1, LINUX_MADV_DONTNEED = 4 };
enum { LINUX_SC_CLK_TCK = 2, LINUX_SC_OPEN_MAX = 4, LINUX_SC_PAGESIZE = 30, LINUX_SC_GETPW_R_SIZE_MAX = 70,
       LINUX_SC_NPROCESSORS_CONF = 83, LINUX_SC_NPROCESSORS_ONLN = 84, LINUX_SC_PHYS_PAGES = 85, LINUX_SC_AVPHYS_PAGES = 86 };

struct linux_sysinfo {
  linux_long uptime;
  linux_ulong loads[3], totalram, freeram, sharedram, bufferram, totalswap, freeswap;
  uint16_t procs, pad;
  linux_ulong totalhigh, freehigh;
  uint32_t mem_unit;
};
struct linux_utsname { char sysname[65], nodename[65], release[65], version[65], machine[65], domainname[65]; };
struct linux_passwd { char *pw_name, *pw_passwd; linux_uid_t pw_uid; linux_gid_t pw_gid; char *pw_gecos, *pw_dir, *pw_shell; };
struct linux_dl_info { const char* dli_fname; void* dli_fbase; const char* dli_sname; void* dli_saddr; };
struct linux_dl_phdr_info {
  uint64_t dlpi_addr;
  const char* dlpi_name;
  const void* dlpi_phdr;
  uint16_t dlpi_phnum;
  uint64_t dlpi_adds, dlpi_subs;
  size_t dlpi_tls_modid;
  void* dlpi_tls_data;
};
struct linux_dl_find_object { uint64_t flags; void *map_start, *map_end; void* link_map; void* eh_frame; uint64_t reserved[7]; };
struct linux_tls_index { uint64_t module, offset; };
