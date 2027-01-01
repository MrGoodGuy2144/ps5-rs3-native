// SPDX-License-Identifier: GPL-3.0-or-later
/* One table of the client's settings database, changed in memory by SQLite itself (third_party/sqlite, public domain).
 * SQLite never touches a file here: it gets the whole file as a block and gives a whole one back. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wunreachable-code-generic-assoc"
#endif
#define SQLITE_API static
#define SQLITE_EXTERN extern
#define SQLITE_OS_OTHER 1
#define SQLITE_THREADSAFE 0
#define SQLITE_TEMP_STORE 3
#define SQLITE_OMIT_LOAD_EXTENSION 1
#define SQLITE_OMIT_WAL 1
#define SQLITE_OMIT_SHARED_CACHE 1
#define SQLITE_DQS 0
#include "../../third_party/sqlite/sqlite3.c"
#pragma GCC diagnostic pop
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include "settings.h"

/* SQLite wants a file system even for a database in memory; this one has no files. */
static int no_open(sqlite3_vfs* v, const char* name, sqlite3_file* f, int flags, int* out) { (void)v; (void)name; (void)flags; (void)out; f->pMethods = NULL; return SQLITE_CANTOPEN; }
static int no_delete(sqlite3_vfs* v, const char* name, int sync) { (void)v; (void)name; (void)sync; return SQLITE_OK; }
static int no_access(sqlite3_vfs* v, const char* name, int flags, int* out) { (void)v; (void)name; (void)flags; *out = 0; return SQLITE_OK; }
static int same_path(sqlite3_vfs* v, const char* name, int n, char* out) { (void)v; snprintf(out, (size_t)n, "%s", name); return SQLITE_OK; }
static int no_random(sqlite3_vfs* v, int n, char* out) { (void)v; memset(out, 7, (size_t)n); return n; } /* only names of temporary files */
static int no_sleep(sqlite3_vfs* v, int us) { (void)v; return us; }
static int no_time(sqlite3_vfs* v, double* t) { (void)v; *t = 2460000.5; return SQLITE_OK; }
static sqlite3_vfs g_vfs = {.iVersion = 1, .szOsFile = sizeof(sqlite3_file), .mxPathname = 512, .zName = "none", .xOpen = no_open, .xDelete = no_delete,
                            .xAccess = no_access, .xFullPathname = same_path, .xRandomness = no_random, .xSleep = no_sleep, .xCurrentTime = no_time};
int sqlite3_os_init(void) { return sqlite3_vfs_register(&g_vfs, 1); }
int sqlite3_os_end(void) { return SQLITE_OK; }

static int fail(char* error, size_t room, const char* what, const char* why) { snprintf(error, room, "%s: %s", what, why); return -1; }

static int put_all(sqlite3* db, char names[][48], const int* values, int n) { /* how many were different; -1: error */
  sqlite3_stmt *get = NULL, *set = NULL;
  int changed = 0, bad = sqlite3_prepare_v2(db, "SELECT DATA FROM Config WHERE KEY=?1", -1, &get, NULL) ||
                         sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO Config(KEY,DATA) VALUES(?1,?2)", -1, &set, NULL);
  for (int i = 0; !bad && i < n; ++i) {
    sqlite3_bind_text(get, 1, names[i], -1, SQLITE_STATIC);
    int r = sqlite3_step(get), same = r == SQLITE_ROW && sqlite3_column_type(get, 0) != SQLITE_NULL && sqlite3_column_int(get, 0) == values[i];
    bad = r != SQLITE_ROW && r != SQLITE_DONE;
    sqlite3_reset(get);
    if (bad || same) continue;
    sqlite3_bind_text(set, 1, names[i], -1, SQLITE_STATIC);
    sqlite3_bind_int(set, 2, values[i]);
    bad = sqlite3_step(set) != SQLITE_DONE;
    sqlite3_reset(set);
    ++changed;
  }
  if (bad) changed = -1;
  return changed; /* sqlite3_close_v2 and the finalize calls below keep the message until then */
}

int settings_db_put(const char* path, char names[][48], const int* values, int n, char* error, size_t room) {
  char next[600];
  sqlite3* db = NULL;
  unsigned char *file = NULL, *now = NULL;
  int changed = -1, fd = open(path, O_RDONLY);
  sqlite3_int64 size = fd < 0 ? -1 : lseek(fd, 0, SEEK_END), got = 0;
  if (size < 512 || size > (16 << 20)) { if (fd >= 0) close(fd); return fail(error, room, "the client's settings file", fd < 0 ? strerror(errno) : "unexpected size"); }
  if (sqlite3_initialize() || !(file = sqlite3_malloc64((sqlite3_uint64)size))) { close(fd); return fail(error, room, "SQLite", "does not start"); }
  lseek(fd, 0, SEEK_SET);
  for (ssize_t r; got < size && (r = read(fd, file + got, (size_t)(size - got))) > 0;) got += r;
  close(fd);
  if (got != size) { sqlite3_free(file); return fail(error, room, "reading the client's settings file", strerror(errno)); }
  if (sqlite3_open_v2(":memory:", &db, SQLITE_OPEN_READWRITE, NULL)) fail(error, room, "SQLite", db ? sqlite3_errmsg(db) : "no memory");
  else if (sqlite3_deserialize(db, "main", file, size, size, SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE)) { file = NULL; fail(error, room, "SQLite", sqlite3_errmsg(db)); }
  else {
    file = NULL; /* belongs to db now */
    sqlite3_stmt* check = NULL;
    int sound = !sqlite3_prepare_v2(db, "PRAGMA integrity_check", -1, &check, NULL) && sqlite3_step(check) == SQLITE_ROW && !strcmp((const char*)sqlite3_column_text(check, 0), "ok");
    sqlite3_finalize(check);
    if (!sound) fail(error, room, "the client's settings file", "is damaged; left alone");
    else if (sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) || (changed = put_all(db, names, values, n)) < 0 || sqlite3_exec(db, "COMMIT", NULL, NULL, NULL)) changed = fail(error, room, "SQLite", sqlite3_errmsg(db));
    if (changed > 0 && !(now = sqlite3_serialize(db, "main", &size, 0))) changed = fail(error, room, "SQLite", "no memory");
  }
  if (now) { /* a whole new file first, then the old one is replaced in one step */
    snprintf(next, sizeof next, "%s.new", path);
    fd = open(next, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    for (got = 0; fd >= 0 && got < size;) { ssize_t w = write(fd, now + got, (size_t)(size - got)); if (w <= 0) break; got += w; }
    int bad = fd < 0 || got != size || fsync(fd);
    if (fd >= 0 && close(fd)) bad = 1;
    if (bad || rename(next, path)) { changed = fail(error, room, "writing the client's settings file", strerror(errno)); unlink(next); }
  }
  sqlite3_free(now);
  sqlite3_free(file);
  for (sqlite3_stmt* s; db && (s = sqlite3_next_stmt(db, NULL));) sqlite3_finalize(s);
  sqlite3_close(db);
  return changed;
}
