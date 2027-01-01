// SPDX-License-Identifier: GPL-3.0-or-later
/* Finding the client's settings in memory and putting them into its database.
 * sources: src/ps5/settings.c src/ps5/settings_db.c -w */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "settings.h"

static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL settings line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
struct entry { const void *table, *owner; const char* name; int value, least, most, lower; char rest[0x68]; }; /* 0x90 bytes, as in the client */
static char text[4096], image[4096];
static const char* names[30];
static const char* anchor;

static void make(uint8_t* at, int first_value) { /* 30 entries, the owner behind them */
  struct entry* e = (struct entry*)at;
  for (int i = 0; i < 30; ++i) e[i] = (struct entry){image + 8 * i, e + 30, names[i], (first_value + i) % 4, 0, 3, 3, {0}};
}
static int find(const uint8_t* m, size_t n, const uint8_t* from, struct settings_list* l) {
  return settings_find(m, n, from, (const uint8_t*)anchor, (uint8_t*)text, (uint8_t*)text + sizeof text, (uint8_t*)image, (uint8_t*)image + sizeof image, l);
}
static int sql(const char* db, const char* what, char* out, size_t room) { /* with the PC's own SQLite */
  char c[1000];
  snprintf(c, sizeof c, "sqlite3 %s \"%s\" 2>&1", db, what);
  FILE* p = popen(c, "r");
  size_t n = fread(out, 1, room - 1, p);
  out[n] = 0;
  return pclose(p);
}

int main(void) {
  static struct settings_list l, k;
  static char got[200][48], out[4000], error[200];
  static int values[200];
  char dir[] = "/tmp/settings-XXXXXX", db[100], kept[100], b[300];
  int at = 1;
  for (int i = 0; i < 30; ++i) {
    names[i] = text + at;
    at += 1 + (i == 11 ? sprintf(text + at, "GameRenderScale") : i == 12 ? sprintf(text + at, "DeviceCapOverrides") : sprintf(text + at, "Name%c%c", 'A' + i / 26, 'a' + i % 26));
  }
  anchor = names[11];
  const size_t size = 1 << 20;
  uint8_t* m = aligned_alloc(64, size);
  memset(m, 0x5a, size);
  CHECK(!find(m, size, NULL, &l));
  ((const void**)m)[100] = anchor; /* the name alone is no list */
  CHECK(!find(m, size, NULL, &l));
  const size_t places[] = {0, 16, 4096 + 16, size - 31 * sizeof(struct entry)};
  for (int i = 0; i < 4; ++i) {
    memset(m, 0x5a, size);
    make(m + places[i], 1);
    CHECK(find(m, size, NULL, &l) && l.n == 29);
    CHECK(!strcmp(l.s[0].name, "NameAa") && l.s[0].value == 1 && l.s[1].value == 2 && l.s[0].lower == 3);
    CHECK(!strcmp(l.s[11].name, "GameRenderScale") && !strcmp(l.s[12].name, "NameAn")); /* DeviceCapOverrides is left out */
    CHECK(!find(m, size, l.at, &k));
  }
  make(m + 65536, 2); /* two lists */
  CHECK(find(m, size, NULL, &l) && find(m, size, l.at, &k) && k.at != l.at && !find(m, size, k.at, &k));
  memset(m + 65536, 0, 20 * sizeof(struct entry)); /* given back and used for something else */
  CHECK(!find(m + 65536 - 1024, 32768, NULL, &k));
  memset(m, 0, size);
  make(m, 1);

  CHECK(mkdtemp(dir) != NULL);
  snprintf(db, sizeof db, "%s/Settings.jcache", dir);
  snprintf(kept, sizeof kept, "%s/kept.txt", dir);
  CHECK(settings_read(kept, got, values, 200) == -1);
  CHECK(find(m, size, NULL, &l) && !settings_write(kept, &l));
  int n = settings_read(kept, got, values, 200);
  CHECK(n == 1 + 2 * 29 && !strcmp(got[0], "Version") && values[0] == 10 && !strcmp(got[1], "NameAa") && values[1] == 1 && !strcmp(got[2], "NameAa_MaxLower") && values[2] == 3);

  CHECK(settings_db_put(db, got, values, n, error, sizeof error) == -1); /* no file: nothing is made */
  CHECK(access(db, F_OK));
  for (int page = 1024; page <= 4096; page *= 4) {
    unlink(db);
    snprintf(b, sizeof b, "PRAGMA page_size=%d; CREATE TABLE 'Config'(KEY STRING PRIMARY KEY UNIQUE,DATA TEXT); CREATE TABLE 'Plugins'(KEY STRING PRIMARY KEY UNIQUE,DATA TEXT);"
             "INSERT INTO Config VALUES('Language',0),('NameAa',0),('NameAb',2); INSERT INTO Plugins VALUES('x','keep');", page);
    CHECK(!sql(db, b, out, sizeof out) && !*out);
    CHECK(settings_db_put(db, got, values, n, error, sizeof error) == n - 1); /* NameAb was right */
    CHECK(settings_db_put(db, got, values, n, error, sizeof error) == 0);
    CHECK(!sql(db, "PRAGMA integrity_check; SELECT count(*) FROM Config; SELECT KEY,DATA,typeof(DATA) FROM Config WHERE KEY IN('NameAa','Language','Version') ORDER BY KEY; SELECT DATA FROM Plugins", out, sizeof out));
    snprintf(b, sizeof b, "ok\n%d\nLanguage|0|text\nNameAa|1|text\nVersion|10|text\nkeep\n", n + 1);
    CHECK(!strcmp(out, b));
  }
  CHECK(!sql(db, "DROP TABLE Config", out, sizeof out));
  CHECK(settings_db_put(db, got, values, n, error, sizeof error) == -1 && strstr(error, "no such table"));
  CHECK(!truncate(db, 3000) && settings_db_put(db, got, values, n, error, sizeof error) == -1); /* damaged: left alone */
  CHECK(!truncate(db, 0) && settings_db_put(db, got, values, n, error, sizeof error) == -1);
  snprintf(b, sizeof b, "%s.new", db);
  CHECK(access(b, F_OK));
  unlink(db); unlink(kept); rmdir(dir);
  free(m);
  if (!bad) puts("ok   settings (found in memory, kept, put back)");
  return bad != 0;
}
