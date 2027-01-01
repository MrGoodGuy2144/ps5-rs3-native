// SPDX-License-Identifier: GPL-3.0-or-later
/* getaddrinfo and its relatives. A lookup that fails makes the client try again
 * at once and without end, eating memory; so answers are kept, old ones are
 * better than none, and failures are slowed down. */
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include "core.h"
#include "linux_net.h"
#include "net.h"
#include "threads.h"

#define SECOND 1000000000ll
#define OUR_NAME "ps5"

/* ---- addresses of a name, with memory ---- */
static struct entry { char name[256]; uint32_t ip[DNS_MAX]; int n; int64_t until, retry, used; } g_known[32];
static uint32_t g_lock;

/* The entry of a name; with make = 1 the least used one makes room. Call with the lock. */
static struct entry* entry(const char* name, int make) {
  struct entry* old = &g_known[0];
  for (int i = 0; i < 32; ++i) {
    if (!strcasecmp(g_known[i].name, name)) return &g_known[i];
    if (g_known[i].used < old->used) old = &g_known[i];
  }
  if (!make) return NULL;
  memset(old, 0, sizeof *old);
  strcpy(old->name, name);
  return old;
}
/* Number of IPv4 addresses, or a Linux EAI_ number. */
static int lookup(const char* name, uint32_t* ip) {
  uint32_t mask, ttl = 60;
  size_t len = strlen(name);
  if (!len || len > 253) return LINUX_EAI_NONAME;
  int local = !strcasecmp(name, "localhost") || !strcasecmp(name, "localhost.");
  if (local || !strcasecmp(name, OUR_NAME)) {
    if (local || !host_own_address(&ip[0], &mask)) ip[0] = htonl(0x7f000001);
    return 1;
  }
  int64_t now = clock_ns(LINUX_CLOCK_MONOTONIC), wait = 0;
  int n = 0;
  low_lock(&g_lock);
  struct entry* e = entry(name, 0);
  if (e) {
    e->used = now;
    if (e->n && (now < e->until || now < e->retry)) { memcpy(ip, e->ip, sizeof e->ip); n = e->n; }
    else if (now < e->retry) wait = e->retry - now;
  }
  low_unlock(&g_lock);
  if (n) return n;
  if (wait) { /* it failed a moment ago */
    struct linux_timespec t = {wait / SECOND, wait % SECOND};
    ps5_nanosleep(&t, NULL);
  }
  int r = dns_lookup(name, ip, DNS_MAX, &ttl);
  if (r < 0 && r != LINUX_EAI_NONAME && r != LINUX_EAI_NODATA) { /* no answer: let the system try */
    int s = host_lookup(name, ip, DNS_MAX);
    if (s > 0) r = s;
  }
  now = clock_ns(LINUX_CLOCK_MONOTONIC);
  low_lock(&g_lock);
  e = entry(name, 1);
  e->used = now;
  if (r > 0) {
    memcpy(e->ip, ip, sizeof e->ip);
    e->n = r;
    e->retry = 0;
    e->until = now + (ttl < 60 ? 60 : ttl > 3600 ? 3600 : ttl) * SECOND;
  } else {
    e->retry = now + 2 * SECOND;
    if (e->n) { memcpy(ip, e->ip, sizeof e->ip); r = e->n; CORE_LOG_ONCE("name lookup fails now, using earlier addresses"); }
  }
  low_unlock(&g_lock);
  if (r <= 0) CORE_LOG_ONCE("name lookup failed (%d); later failures are not logged", r);
  return r;
}

/* ---- services ---- */
static const struct { const char* name; uint16_t port; uint8_t tcp, udp; } g_services[] = {
    {"https", 443, 1, 1}, {"http", 80, 1, 0}, {"domain", 53, 1, 1}, {"ftp", 21, 1, 0}, {"ssh", 22, 1, 0},
    {"smtp", 25, 1, 0}, {"ntp", 123, 0, 1}, {"imaps", 993, 1, 0}, {"pop3", 110, 1, 0}};
#define NSERVICES (sizeof g_services / sizeof *g_services)
/* Port, or -1. */
static int port_number(const char* s) {
  char* end;
  if (*s < '0' || *s > '9') return -1;
  long v = strtol(s, &end, 10);
  return *end || v > 65535 ? -1 : (int)v;
}

/* ---- getaddrinfo ---- */
static const struct { int type, protocol; } g_types[] = {{LINUX_SOCK_STREAM, LINUX_IPPROTO_TCP}, {LINUX_SOCK_DGRAM, LINUX_IPPROTO_UDP}, {LINUX_SOCK_RAW, 0}};
struct result { struct linux_addrinfo info; union { struct linux_sockaddr_in v4; struct linux_sockaddr_in6 v6; } address; char name[]; };

void ps5_freeaddrinfo(struct linux_addrinfo* a) { while (a) { struct linux_addrinfo* next = a->next; ps5_free(a); a = next; } }

struct address { uint32_t v4; const uint8_t* v6; uint32_t scope; int as6; }; /* v6 NULL: IPv4; as6: written as ::ffff:a.b.c.d */
static int add(struct linux_addrinfo*** tail, const struct linux_addrinfo* h, struct address a, const int port[3], const char* name) {
  for (int k = 0; k < 3; ++k) {
    if (port[k] < 0) continue;
    struct result* r = ps5_calloc(1, sizeof *r + (name ? strlen(name) + 1 : 0));
    if (!r) return LINUX_EAI_MEMORY;
    r->info.flags = h->flags;
    r->info.socktype = g_types[k].type;
    r->info.protocol = g_types[k].protocol ? g_types[k].protocol : h->protocol;
    r->info.addr = &r->address;
    if (a.v6 || a.as6) {
      struct linux_sockaddr_in6* to = &r->address.v6;
      r->info.family = to->family = LINUX_AF_INET6;
      r->info.addrlen = sizeof *to;
      to->port = htons((uint16_t)port[k]);
      to->scope = a.scope;
      if (a.v6) memcpy(to->addr, a.v6, 16);
      else { memset(to->addr + 10, 0xff, 2); memcpy(to->addr + 12, &a.v4, 4); }
    } else {
      struct linux_sockaddr_in* to = &r->address.v4;
      r->info.family = to->family = LINUX_AF_INET;
      r->info.addrlen = sizeof *to;
      to->port = htons((uint16_t)port[k]);
      to->addr = a.v4;
    }
    if (name) r->info.canonname = strcpy(r->name, name);
    name = NULL; /* only the first one has it */
    **tail = &r->info;
    *tail = &r->info.next;
  }
  return 0;
}
int ps5_getaddrinfo(const char* node, const char* service, const struct linux_addrinfo* hints, struct linux_addrinfo** out) {
  static const struct linux_addrinfo none = {.flags = LINUX_AI_V4MAPPED | LINUX_AI_ADDRCONFIG};
  static const uint8_t v6_any[16], v6_loop[16] = {[15] = 1};
  struct linux_addrinfo h = hints ? *hints : none, *list = NULL, **tail = &list;
  int port[3] = {-1, -1, -1}, types = 0, r = 0;
  if (!node && !service) return LINUX_EAI_NONAME;
  if ((h.flags & ~0x7ff) || (!node && (h.flags & LINUX_AI_CANONNAME))) return LINUX_EAI_BADFLAGS;
  if (h.family != LINUX_AF_UNSPEC && h.family != LINUX_AF_INET && h.family != LINUX_AF_INET6) return LINUX_EAI_FAMILY;
  for (int k = 0; k < 3; ++k) {
    if (h.socktype && h.socktype != g_types[k].type) continue;
    if (h.protocol && g_types[k].protocol && h.protocol != g_types[k].protocol) continue;
    if (h.protocol && !h.socktype && k == 2 && types) continue;
    ++types;
    if (!service) { port[k] = 0; continue; }
    port[k] = port_number(service);
    if (port[k] >= 0) continue;
    if (h.flags & LINUX_AI_NUMERICSERV) return LINUX_EAI_NONAME;
    for (size_t i = 0; i < NSERVICES; ++i)
      if (!strcmp(g_services[i].name, service) && (k == 0 ? g_services[i].tcp : k == 1 && g_services[i].udp)) port[k] = g_services[i].port;
  }
  if (!types) return LINUX_EAI_SOCKTYPE;
  if (port[0] < 0 && port[1] < 0 && port[2] < 0) return LINUX_EAI_SERVICE;

  const int want6 = h.family == LINUX_AF_INET6, mapped = h.flags & LINUX_AI_V4MAPPED;
  const char* canonical = h.flags & LINUX_AI_CANONNAME ? node : NULL;
  uint32_t ip[DNS_MAX];
  uint8_t v6[16];
  if (!node) {
    int passive = h.flags & LINUX_AI_PASSIVE;
    struct address a = {passive ? 0 : htonl(0x7f000001), want6 ? passive ? v6_any : v6_loop : NULL, 0, 0};
    r = add(&tail, &h, a, port, NULL);
  } else if (inet_pton(AF_INET, node, ip) == 1) {
    if (want6 && !mapped) return LINUX_EAI_ADDRFAMILY;
    r = add(&tail, &h, (struct address){ip[0], NULL, 0, want6}, port, canonical);
  } else if (strchr(node, ':')) {
    char b[64];
    uint32_t scope = 0;
    snprintf(b, sizeof b, "%s", node);
    char* percent = strchr(b, '%');
    if (percent) { *percent = 0; scope = (uint32_t)atoi(percent + 1); }
    if (inet_pton(AF_INET6, b, v6) != 1) return LINUX_EAI_NONAME;
    if (h.family == LINUX_AF_INET) return LINUX_EAI_ADDRFAMILY;
    r = add(&tail, &h, (struct address){0, v6, scope, 0}, port, canonical);
  } else {
    if (h.flags & LINUX_AI_NUMERICHOST) return LINUX_EAI_NONAME;
    /* The console has no IPv6: names have IPv4 addresses only. */
    if (want6 && !mapped) return LINUX_EAI_NODATA;
    int n = lookup(node, ip);
    if (core_debug()) core_log("net: name %.100s: %d", node, n);
    if (n < 0) return n;
    for (int i = 0; i < n && !r; ++i) r = add(&tail, &h, (struct address){ip[i], NULL, 0, want6}, port, i ? NULL : canonical);
  }
  if (r) { ps5_freeaddrinfo(list); return r; }
  *out = list;
  return 0;
}
const char* ps5_gai_strerror(int e) {
  switch (e) {
    case 0: return "Success";
    case LINUX_EAI_BADFLAGS: return "Bad value for ai_flags";
    case LINUX_EAI_NONAME: return "Name or service not known";
    case LINUX_EAI_AGAIN: return "Temporary failure in name resolution";
    case LINUX_EAI_FAIL: return "Non-recoverable failure in name resolution";
    case LINUX_EAI_NODATA: return "No address associated with hostname";
    case LINUX_EAI_FAMILY: return "ai_family not supported";
    case LINUX_EAI_SOCKTYPE: return "ai_socktype not supported";
    case LINUX_EAI_SERVICE: return "Servname not supported for ai_socktype";
    case LINUX_EAI_ADDRFAMILY: return "Address family for hostname not supported";
    case LINUX_EAI_MEMORY: return "Memory allocation failure";
    case LINUX_EAI_SYSTEM: return "System error";
    case LINUX_EAI_OVERFLOW: return "Argument buffer overflow";
  }
  return "Unknown error";
}

/* Addresses are given as numbers: no lookup from address to name. */
int ps5_getnameinfo(const void* address, uint32_t n, char* host, uint32_t host_size, char* service, uint32_t service_size, int flags) {
  uint16_t family = 0, port = 0;
  char b[64];
  if (flags & ~0x1f) return LINUX_EAI_BADFLAGS;
  if (address && n >= 2) memcpy(&family, address, 2);
  if (family == LINUX_AF_INET ? n < 16 : family != LINUX_AF_INET6 || n < 28) return LINUX_EAI_FAMILY;
  memcpy(&port, (const char*)address + 2, 2);
  port = ntohs(port);
  if ((!host || !host_size) && (!service || !service_size)) return LINUX_EAI_NONAME;
  if (host && host_size) {
    if (flags & LINUX_NI_NAMEREQD) return LINUX_EAI_NONAME;
    int v4 = family == LINUX_AF_INET;
    if (!inet_ntop(v4 ? AF_INET : AF_INET6, (const char*)address + (v4 ? 4 : 8), b, sizeof b)) return LINUX_EAI_FAIL;
    if (strlen(b) >= host_size) return LINUX_EAI_OVERFLOW;
    strcpy(host, b);
  }
  if (service && service_size) {
    snprintf(b, sizeof b, "%u", port);
    for (size_t i = 0; i < NSERVICES && !(flags & LINUX_NI_NUMERICSERV); ++i)
      if (g_services[i].port == port && (flags & LINUX_NI_DGRAM ? g_services[i].udp : g_services[i].tcp)) strcpy(b, g_services[i].name);
    if (strlen(b) >= service_size) return LINUX_EAI_OVERFLOW;
    strcpy(service, b);
  }
  return 0;
}
struct linux_hostent* ps5_gethostbyname(const char* name) { /* one static result, as in glibc */
  static struct linux_hostent h;
  static char host[256], *list[DNS_MAX + 1], *no_alias[1];
  static uint32_t ip[DNS_MAX];
  uint32_t found[DNS_MAX] = {0};
  int n = inet_pton(AF_INET, name, found) == 1 ? 1 : lookup(name, found);
  if (n <= 0) return NULL;
  snprintf(host, sizeof host, "%s", name);
  memcpy(ip, found, sizeof ip);
  for (int i = 0; i <= DNS_MAX; ++i) list[i] = i < n ? (char*)&ip[i] : NULL;
  h = (struct linux_hostent){host, no_alias, LINUX_AF_INET, 4, list};
  return &h;
}
int ps5_gethostname(char* name, size_t n) {
  if (n < sizeof OUR_NAME) { guest_set_errno(LINUX_ENAMETOOLONG); return -1; }
  strcpy(name, OUR_NAME);
  return 0;
}

/* ---- interfaces: loopback and the active connection, with Linux's usual names ---- */
struct interfaces { struct linux_ifaddrs a[2]; struct linux_sockaddr_in in[2][3]; };
int ps5_getifaddrs(struct linux_ifaddrs** out) {
  uint32_t ip = 0, mask = 0;
  struct interfaces* f = ps5_calloc(1, sizeof *f);
  if (!f) { guest_set_errno(LINUX_ENOMEM); return -1; }
  int n = host_own_address(&ip, &mask) ? 2 : 1;
  const uint32_t address[2][3] = {{htonl(0x7f000001), htonl(0xff000000), htonl(0x7f000001)}, {ip, mask, ip | ~mask}};
  for (int i = 0; i < n; ++i) {
    for (int k = 0; k < 3; ++k) { f->in[i][k].family = LINUX_AF_INET; f->in[i][k].addr = address[i][k]; }
    f->a[i].name = i ? "eth0" : "lo";
    f->a[i].flags = LINUX_IFF_UP | LINUX_IFF_RUNNING | (i ? LINUX_IFF_BROADCAST | LINUX_IFF_MULTICAST : LINUX_IFF_LOOPBACK);
    f->a[i].addr = &f->in[i][0];
    f->a[i].netmask = &f->in[i][1];
    f->a[i].broadcast = &f->in[i][2];
    if (i) f->a[0].next = &f->a[1];
  }
  *out = f->a;
  return 0;
}
void ps5_freeifaddrs(struct linux_ifaddrs* a) { ps5_free(a); }
uint32_t ps5_if_nametoindex(const char* name) {
  if (!strcmp(name, "lo")) return 1;
  if (!strcmp(name, "eth0")) return 2;
  guest_set_errno(LINUX_ENODEV);
  return 0;
}

/* ---- numbers and text ---- */
static int text_family(int f) {
  if (f == LINUX_AF_INET) return AF_INET;
  if (f == LINUX_AF_INET6) return AF_INET6;
  guest_set_errno(LINUX_EAFNOSUPPORT);
  return -1;
}
int ps5_inet_pton(int family, const char* text, void* out) { int f = text_family(family); return f < 0 ? -1 : inet_pton(f, text, out) == 1; }
const char* ps5_inet_ntop(int family, const void* in, char* out, uint32_t size) {
  int f = text_family(family);
  char b[64];
  if (f < 0 || !inet_ntop(f, in, b, sizeof b)) return NULL;
  if (strlen(b) >= size) { guest_set_errno(LINUX_ENOSPC); return NULL; }
  return strcpy(out, b);
}
char* ps5_inet_ntoa(uint32_t in) { /* struct in_addr by value; one text per thread */
  char* b = (char*)guest_self()->net_private;
  inet_ntop(AF_INET, &in, b, sizeof guest_self()->net_private);
  return b;
}
