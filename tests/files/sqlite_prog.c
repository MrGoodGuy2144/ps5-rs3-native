/* The real SQLite on the console's files and locks: two connections, rollback journal and WAL.
 * Built only when SQLITE_DIR names an unpacked amalgamation from sqlite.org (checked with 3.55.0, whose
 * zip has the SHA3-256 d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214).
 * With FILES_HOOK its system calls go to ps5_*. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "sqlite3.h"
#ifdef FILES_HOOK
void files_set_root(const char*);
#define CALLS(X) X(open, open64) X(close, close) X(access, access) X(getcwd, getcwd) X(stat, __xstat_) X(fstat, __fxstat_) X(ftruncate, ftruncate64) X(fcntl, fcntl64) X(read, read) X(write, write) X(fchmod, fchmod) X(unlink, unlink) X(mkdir, mkdir) X(rmdir, rmdir) X(fchown, fchown) X(readlink, readlink)
int ps5___xstat64(int, const char*, void*), ps5___fxstat64(int, int, void*);
static int ps5___xstat_(const char* p, void* s) { return ps5___xstat64(1, p, s); }
static int ps5___fxstat_(int fd, void* s) { return ps5___fxstat64(1, fd, s); }
int ps5_open64(), ps5_close(), ps5_access(), ps5_ftruncate64(), ps5_fcntl64(), ps5_fchmod(), ps5_unlink(), ps5_mkdir(), ps5_rmdir(), ps5_fchown(); char* ps5_getcwd(); long ps5_read(), ps5_write(), ps5_readlink();
static void hook(void) { sqlite3_vfs* v = sqlite3_vfs_find(0);
#define X(name, own) if (v->xSetSystemCall(v, #name, (sqlite3_syscall_ptr)ps5_##own)) printf("no call " #name "\n");
  CALLS(X) }
#endif
/* The client's import list has no pread; this is what SQLite does without it. */
#ifdef FILES_HOOK
#define lseek64 ps5_lseek64
#define read ps5_read
#define write ps5_write
#endif
long lseek64(int, long, int);
long pread64(int fd, void* p, unsigned long n, long at) { return lseek64(fd, at, 0) < 0 ? -1 : read(fd, p, n); }
long pwrite64(int fd, const void* p, unsigned long n, long at) { return lseek64(fd, at, 0) < 0 ? -1 : write(fd, p, n); }
static int bad;
static void say(const char* name, int ok, sqlite3* db) { printf("%s %s", ok ? "PASS" : "FAIL", name); if (!ok) { ++bad; printf(" (%s)", db ? sqlite3_errmsg(db) : ""); } puts(""); }
static char out[200];
static int first(void* p, int n, char** v, char** names) { (void)p; (void)names; if (n && v[0]) snprintf(out, sizeof out, "%s", v[0]); return 0; }
static int run(sqlite3* db, const char* sql) { *out = 0; return sqlite3_exec(db, sql, first, 0, 0); }
int main(void) {
  char path[64] = "/tmp/sqlite-XXXXXX", other[80];
#ifdef FILES_HOOK
  static char root[] = "/tmp/files-sqlite-XXXXXX"; extern char* mkdtemp(char*); if (!mkdtemp(root)) return 1;
  files_set_root(root); snprintf(path, sizeof path, "%s/db", root); hook();
#else
  extern int mkstemp64(char*); close(mkstemp64(path));
#endif
  sqlite3 *a, *b;
  int opened = !sqlite3_open(path, &a) && !sqlite3_open(path, &b);
  say("open", opened, a);
  for (int wal = 0; wal < 2; ++wal) {
    printf("journal mode %s\n", wal ? "wal" : "delete");
    /* without shared memory (mmap) WAL needs the exclusive mode */
    if (wal) { sqlite3_close(b); say("exclusive mode", !run(a, "PRAGMA locking_mode=EXCLUSIVE; PRAGMA journal_mode=WAL") && !strcmp(out, "wal"), a); }
    say("create", !run(a, "DROP TABLE IF EXISTS t; CREATE TABLE t(id INTEGER PRIMARY KEY, x TEXT, y BLOB)"), a);
    say("insert", !run(a, "BEGIN; WITH RECURSIVE c(n) AS (SELECT 1 UNION ALL SELECT n+1 FROM c WHERE n<5000) INSERT INTO t SELECT n, 'text '||n, zeroblob(n%300) FROM c; COMMIT"), a);
    if (!wal) {
      say("other connection reads", !run(b, "SELECT count(*) FROM t") && !strcmp(out, "5000"), b);
      say("write lock", !run(a, "BEGIN IMMEDIATE; UPDATE t SET x='new' WHERE id=7"), a);
      say("other connection is refused", run(b, "UPDATE t SET x='b' WHERE id=8") == SQLITE_BUSY, b);
      say("other connection still sees the old row", !run(b, "SELECT x FROM t WHERE id=7") && !strcmp(out, "text 7"), b);
      say("commit", !run(a, "COMMIT"), a);
      say("other connection sees the new row", !run(b, "SELECT x FROM t WHERE id=7") && !strcmp(out, "new"), b);
    }
    say("rollback", !run(a, "BEGIN; DELETE FROM t; ROLLBACK") && !run(a, "SELECT count(*) FROM t") && !strcmp(out, "5000"), a);
    say("integrity", !run(a, "PRAGMA integrity_check") && !strcmp(out, "ok"), a);
    say("vacuum", !run(a, "DELETE FROM t WHERE id%2; VACUUM; PRAGMA integrity_check") && !strcmp(out, "ok"), a);
  }
  say("close", !sqlite3_close(a), a);
  opened = !sqlite3_open(path, &a) && !run(a, "PRAGMA locking_mode=EXCLUSIVE");
  say("open again", opened && !run(a, "SELECT count(*) FROM t") && !strcmp(out, "2500"), a);
  sqlite3_close(a);
  unlink(path); snprintf(other, sizeof other, "%s-journal", path);
#ifdef FILES_HOOK
  snprintf(other, sizeof other, "rm -r '%s'", root); if (__extension__ ({ extern int system(const char*); system(other); })) return 1;
#else
  say("no journal left", access(other, 0) != 0, 0);
#endif
  printf("%d failed\n", bad);
  return bad != 0;
}
