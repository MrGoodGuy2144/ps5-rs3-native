// SPDX-License-Identifier: GPL-3.0-or-later
/* Unpacks what the PC's xz has packed, whole, cut off and damaged.
 * sources: src/ps5/lzma.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lzma.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL unpacking: line %d, %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
  static const char* const how[] = {"dict=64KiB,lc=3,lp=0,pb=2", "dict=1MiB,lc=0,lp=2,pb=0", "dict=8MiB,lc=4,lp=0,pb=4", "dict=4KiB,lc=1,lp=3,pb=1"};
  enum { MOST = 300000 };
  unsigned char *data = malloc(MOST), *pack = malloc(2 * MOST);
  char file[] = "/tmp/rs3n-lzma-XXXXXX", command[300];
  unsigned r = 1;
  CHECK(crc32_more(0, (const uint8_t*)"123456789", 9) == 0xCBF43926u && crc32_more(crc32_more(0, (const uint8_t*)"1234", 4), (const uint8_t*)"56789", 5) == 0xCBF43926u);
  int fd = mkstemp(file);
  CHECK(fd >= 0);
  for (int k = 0; k < 16; ++k) {
    size_t size = k < 4 ? (size_t)k + 1 : MOST - (size_t)k * 7919, n, done = 0;
    for (size_t i = 0; i < size; ++i) { /* text, random parts, near and far copies */
      r = r * 1103515245 + 12345;
      data[i] = i > 5000 && (i >> 9) % 3 ? data[i - ((i >> 9) % 7 ? 1 + (i >> 9) % 40 : 4999)] : (i >> 10) % 2 ? (unsigned char)(r >> 16) : (unsigned char)"some text here, "[(i + (r >> 28)) % 16];
    }
    FILE* f = fopen(file, "wb"); CHECK(f && fwrite(data, 1, size, f) == size && !fclose(f));
    snprintf(command, sizeof command, "xz --format=lzma --lzma1=%s -c %s", how[k % 4], file);
    f = popen(command, "r"); CHECK(f);
    n = fread(pack, 1, 2 * MOST, f);
    CHECK(!pclose(f) && n > 18);
    for (int i = 0; i < 8; ++i) pack[5 + i] = (unsigned char)((uint64_t)size >> 8 * i); /* xz leaves it open */
    CHECK(lzma_size(pack, n) == size);
    unsigned char* exact = malloc(n); memcpy(exact, pack, n); /* so that reading too far is seen */
    unsigned char* out = malloc(size);
    CHECK(!lzma_unpack(exact, n, out, size, &done) && done == size && !memcmp(out, data, size));
    CHECK(lzma_unpack(exact, n, out, size + 1, &done)); /* another size than it says */
    for (int j = 0; j < 40; ++j) {
      size_t cut = 18 + (size_t)(r = r * 1103515245 + 12345) % (n - 18);
      unsigned char* part = malloc(cut); memcpy(part, pack, cut);
      if (size > 1000 && cut < n - 30) CHECK(lzma_unpack(part, cut, out, size, &done));
      free(part);
      exact[13 + cut % (n - 13)] ^= (unsigned char)(1u << j % 8);
      if (!lzma_unpack(exact, n, out, size, &done)) CHECK(done == size); /* may come through: the checksum decides */
      CHECK(done <= size);
    }
    free(exact); free(out);
  }
  remove(file);
  puts("ok   unpacking and checksum");
  return 0;
}
