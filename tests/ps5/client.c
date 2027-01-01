// SPDX-License-Identifier: GPL-3.0-or-later
/* Updates of the client with a pretended Jagex, drive and player.
 * sources: src/ps5/lzma.c src/ps5/start_settings_parse.c */
#include <stdarg.h>
#include <stdlib.h>
#include "core_internal.h"
#undef GUEST_DIR /* not the real folder */
#define GUEST_DIR "/tmp/rs3n-client-test"
#include "../../src/ps5/client.c"

static int bad, asked, downloads, answer[8], answers, no_screen, drawn;
static enum { FINE, DAMAGED, SHORT, LONG, NO_NETWORK, NOT_FOUND, NO_PROGRAM, BIG_TLS } mode;
static unsigned char *pack; static size_t packed;
unsigned core_frames;
#define CHECK(x) do { if (!(x)) { printf("FAIL client update: line %d, %s\n", __LINE__, #x); bad = 1; } } while (0)
void core_log(const char* f, ...) { (void)f; }
void core_log_sync(const char* f, ...) { if (getenv("SHOW")) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); } }
void core_notify(const char* t) { (void)t; }
void* core_direct_alloc(size_t n, const char* w) { (void)w; CHECK(!(n & 0xffff)); return calloc(1, n); }
int screen_open(void) { return no_screen ? -1 : 0; }
void screen_page(const struct page* p) { CHECK(p->lines <= 12); }
void screen_draw(void) { ++drawn; usleep(100); }
unsigned screen_ask(struct page* p) { ++asked; CHECK(answers < 8 && answer[answers] < p->lines); p->choice = answer[answers++]; return PAD_CROSS; }
int https_ask(const char* url, const char* const* h, const char* body, char* got, size_t room, size_t* n, const char** step) {
  (void)h; (void)body;
  ++downloads;
  CHECK(strstr(url, "https://world1.runescape.com/client?binaryType=4&fileName=rs2client&crc=") == url);
  *step = "connection";
  if (mode == NO_NETWORK) { mode = FINE; return -5; }
  if (mode == NOT_FOUND) { mode = FINE; return 404; }
  size_t size = packed;
  if (mode == SHORT) size -= 100;
  if (mode == LONG) size += 100;
  CHECK(size <= room);
  memcpy(got, pack, size > packed ? packed : size);
  if (mode == DAMAGED) got[size / 2] ^= 1;
  mode = FINE;
  *n = size;
  return 200;
}
/* A program of our own making, packed by xz. */
static struct client_offer make(int seed, int kind) {
  static unsigned char b[200000];
  struct client_offer o = {0};
  memset(b, 0, sizeof b);
  Elf64_Ehdr* e = (void*)b; Elf64_Phdr* p = (void*)(b + 64);
  memcpy(e->e_ident, ELFMAG, SELFMAG); e->e_ident[EI_CLASS] = ELFCLASS64; e->e_machine = EM_X86_64; e->e_type = ET_DYN; e->e_phoff = 64; e->e_phentsize = sizeof *p; e->e_phnum = 2;
  p[0].p_type = PT_DYNAMIC; p[1].p_type = PT_TLS; p[1].p_memsz = kind == BIG_TLS ? 0xfcb0 : 0xfca0;
  if (kind == NO_PROGRAM) b[1] = 'X';
  for (size_t i = 500; i < sizeof b; ++i) b[i] = (unsigned char)((i * (unsigned)seed) >> 7);
  FILE* f = fopen(GUEST_DIR "/plain", "wb"); fwrite(b, 1, sizeof b, f); fclose(f);
  f = popen("xz --format=lzma -c " GUEST_DIR "/plain", "r");
  if (!pack) pack = malloc(1 << 20);
  packed = fread(pack, 1, 1 << 20, f); pclose(f);
  for (int i = 0; i < 8; ++i) pack[5 + i] = (unsigned char)((uint64_t)sizeof b >> 8 * i);
  o.crc = crc32_more(0, b, sizeof b); o.size = packed;
  snprintf(o.address, sizeof o.address, "https://world1.runescape.com/client?binaryType=4&fileName=rs2client&crc=%u", o.crc);
  return o;
}
static uint32_t crc_of(const char* path) { uint32_t c = 0; return file_crc(path, &c) ? 0 : c; }
static int go(const struct client_offer* o, int a0, int a1) { answer[0] = a0; answer[1] = a1; asked = answers = downloads = 0; return client_update(o); }
int main(void) {
  struct stat st;
  const struct client_offer none = {0};
  if (system("rm -rf " GUEST_DIR)) return 1;
  mkdir(GUEST_DIR, 0700);
  struct client_offer a = make(3, 0);
  CHECK(go(&a, 0, 0) == CLIENT_RESTART && !asked && downloads == 1 && crc_of(NOW) == a.crc && drawn);         /* the first ever */
  CHECK(!stat(NOW, &st) && (st.st_mode & 0100) && !exists(NEW));
  CHECK(go(&a, 0, 0) == CLIENT_GO && !downloads);
  core_frames = 900; client_watch(); for (int i = 0; i < 300 && exists(TRIAL); ++i) usleep(10000);
  CHECK(!exists(TRIAL)); core_frames = 0;
  CHECK(go(&a, 0, 0) == CLIENT_GO && !downloads && !asked);
  CHECK(go(&none, 0, 0) == CLIENT_GO && !downloads);                                                          /* no network at all */
  struct client_offer b = make(5, 0);
  for (int m = DAMAGED; m <= NOT_FOUND; ++m) {                                                                /* "play what is here" */
    mode = m;
    CHECK(go(&b, 1, 0) == CLIENT_RESTART && asked == 1 && crc_of(NOW) == a.crc && !exists(NEW) && !exists(TRIAL));
    CHECK(go(&b, 0, 0) == CLIENT_GO && !downloads && !exists(SKIP));                                          /* only this once */
  }
  mode = NO_NETWORK; CHECK(go(&b, 2, 0) == CLIENT_LEAVE && crc_of(NOW) == a.crc);
  no_screen = 1; CHECK(go(&b, 0, 0) == CLIENT_GO && !downloads); no_screen = 0;
  mode = DAMAGED; CHECK(go(&b, 0, 0) == CLIENT_RESTART && asked == 1 && downloads == 2 && crc_of(NOW) == b.crc && crc_of(OLD) == a.crc); /* again: works */
  CHECK(go(&b, 0, 0) == CLIENT_GO && !asked);                                                                 /* first start, never gets to the game */
  CHECK(go(&b, 2, 0) == CLIENT_LEAVE && asked == 1);
  CHECK(go(&b, 0, 0) == CLIENT_RESTART && asked == 1);                                                        /* one more try */
  CHECK(go(&b, 0, 0) == CLIENT_GO && !asked);
  CHECK(go(&b, 1, 0) == CLIENT_RESTART && crc_of(NOW) == a.crc);                                              /* back */
  CHECK(go(&b, 0, 0) == CLIENT_GO && !asked && !downloads && go(&b, 0, 0) == CLIENT_GO && !downloads);        /* and it stays so */
  note_write(SKIP, b.crc, "another build");
  CHECK(go(&b, 0, 0) == CLIENT_RESTART && crc_of(NOW) == b.crc);                                              /* a newer app tries it again */
  struct client_offer c = make(7, 0);
  CHECK(go(&b, 0, 0) == CLIENT_GO && go(&c, 0, 0) == CLIENT_RESTART && !asked && crc_of(NOW) == c.crc);        /* Jagex mended it meanwhile */
  struct client_offer d = make(9, NO_PROGRAM);
  CHECK(go(&d, 1, 0) == CLIENT_RESTART && asked == 1 && crc_of(NOW) == c.crc);
  d = make(9, BIG_TLS);
  CHECK(go(&d, 1, 0) == CLIENT_RESTART && strstr(g.why, "newer version of this app") && crc_of(NOW) == c.crc);
  unlink(SKIP); rename(NOW, OLD);                                                                             /* ended between the renames */
  CHECK(go(&none, 0, 0) == CLIENT_GO && crc_of(NOW) == c.crc);
  c = make(7, 0); unlink(NOW); unlink(OLD); mode = NO_NETWORK;
  CHECK(go(&c, 1, 0) == CLIENT_LEAVE && go(&c, 0, 0) == CLIENT_RESTART);                                      /* nothing here yet: no "play" */
  d = make(11, 0);
  CHECK(!chmod(GUEST_DIR "/client", 0500));                                                                   /* the drive refuses */
  CHECK(go(&d, 2, 0) == CLIENT_LEAVE && strstr(g.why, "cannot be saved") && crc_of(NOW) == c.crc);
  chmod(GUEST_DIR "/client", 0700);

  static const char good[] = "codebase=https://world70.runescape.com/\r\nbinary_name=rs2client\r\ndownload_name_0=rs2client\r\ndownload_crc_0=4294967295\r\nbinary_count=1\r\ndownload=11589651\r\nparam=1=x\r\n";
  static const char* const change[][2] = {{"world70.runescape.com/", "world70.example.com/"}, {"https:", "http:"}, {"4294967295", "4294967296"}, {"count=1", "count=2"}, {"=11589651", "=0"}, {"=11589651", "=-1589651"}, {"download_name_0=rs2client", "download_name_0=other"}, {"param=1=x", "download=1589651"}, {".com/", ".com"}};
  struct client_offer o;
  CHECK(!start_settings_offer(good, strlen(good), &o) && o.crc == 4294967295u && o.size == 11589651 && !strcmp(o.address, "https://world70.runescape.com/client?binaryType=4&fileName=rs2client&crc=4294967295"));
  for (size_t i = 0; i < sizeof change / sizeof *change; ++i) {
    char t[400]; const char* at = strstr(good, change[i][0]);
    snprintf(t, sizeof t, "%.*s%s%s", (int)(at - good), good, change[i][1], at + strlen(change[i][0]));
    CHECK(start_settings_offer(t, strlen(t), &o) && !o.address[0]);
  }
  if (system("rm -rf " GUEST_DIR)) bad = 1;
  if (!bad) puts("ok   client update (download, damage, full way back, settings)");
  return bad;
}
