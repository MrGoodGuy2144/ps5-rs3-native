// SPDX-License-Identifier: GPL-3.0-or-later
/* Random bytes from the kernel. */
#include "core.h"
#ifdef __linux__
#include <sys/random.h>
static size_t some_random(void* buf, size_t n) {
  ssize_t got = getrandom(buf, n, 0);
  return got < 0 ? 0 : (size_t)got;
}
#else
#include <fcntl.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <unistd.h>
static size_t some_random(void* buf, size_t n) {
  int name[2] = {CTL_KERN, KERN_ARND};
  size_t got = n;
  if (!sysctl(name, 2, buf, &got, NULL, 0) && got) return got;
  int fd = open("/dev/urandom", O_RDONLY);
  if (fd < 0) return 0;
  ssize_t k = read(fd, buf, n);
  close(fd);
  CORE_LOG_ONCE("random: from /dev/urandom, sysctl gave nothing");
  return k < 0 ? 0 : (size_t)k;
}
#endif
void core_random(void* buf, size_t n) {
  uint8_t* p = buf;
  while (n) {
    size_t want = n < 128 ? n : 128, got = some_random(p, want);
    if (!got || got > want) core_die("the kernel gives no random bytes");
    p += got;
    n -= got;
  }
}
