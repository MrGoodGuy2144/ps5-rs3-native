// SPDX-License-Identifier: GPL-3.0-or-later
/* The whole sign-in with a pretended browser, Jagex and player. All names and keys in here are made up.
 * sources: src/ps5/signin_parse.c src/ps5/sdl_menu.c */
#include <stdarg.h>
#include "core_internal.h"
#undef GUEST_DIR /* not the real folder */
#define GUEST_DIR "/tmp/rs3n-signin-test"
#include "../../src/ps5/signin.c"

int padmap_describe(const struct padmap_profile* p, unsigned i, struct padmap_row* r) { (void)p; (void)i; (void)r; return 0; }
static int bad, asked_token, asked_session, asked_list, browser_calls, pages, people, list_status, wrong, closed;
static unsigned keys[8];
static int key_at, pick;
static char state[64], nonce[64], challenge[64], got_env[3][700], log_text[20000];
static int envs;
#define CHECK(x) do { if (!(x)) { printf("FAIL sign-in: line %d, %s\n", __LINE__, #x); bad = 1; } } while (0)
enum { WRONG_NONE, WRONG_STATE, WRONG_NONCE, WRONG_TOKEN, WRONG_OLD, WRONG_ERROR, WRONG_LONG };

void core_log_sync(const char* f, ...) { va_list a; size_t n = strlen(log_text); va_start(a, f); vsnprintf(log_text + n, sizeof log_text - n, f, a); va_end(a); }
void core_notify(const char* t) { (void)t; }
void core_random(void* b, size_t n) { static unsigned char x; for (size_t i = 0; i < n; ++i) ((unsigned char*)b)[i] = (unsigned char)(x += 37); }
int screen_open(void) { return 0; }
void screen_page(const struct page* p) { (void)p; }
void screen_draw(void) {}
unsigned screen_ask(struct page* p) { ++pages; CHECK(p->lines <= 12); if (p->choice >= 0) { CHECK(p->lines == people); p->choice = pick; } return keys[key_at++]; }
static void token(const char* json, char* out) { char b[600]; base64url((const uint8_t*)json, strlen(json), b); sprintf(out, "HEAD.%s.SIGN", b); }
int browser_ask(const char* url, const char* until, char* got, size_t room, void (*draw)(void)) {
  char t[900], j[200];
  (void)draw;
  ++browser_calls;
  CHECK(strlen(url) < 2048 && !strchr(url, ' '));
  if (closed) return 0;
  CHECK(address_value(url, "state", state, sizeof state) == 43);
  if (wrong == WRONG_STATE) state[3] ^= 1;
  if (!strcmp(until, "https://secure.runescape.com/m=weblogin/launcher-redirect")) {
    CHECK(address_value(url, "code_challenge", challenge, sizeof challenge) == 43 && strstr(url, "code_challenge_method=S256"));
    if (wrong == WRONG_ERROR) snprintf(got, room, "%s?error=access_denied&state=%s", until, state);
    else snprintf(got, room, "%s?code=CODE%%2F1&state=%s&intent=social_auth", until, state);
  } else {
    CHECK(!strcmp(until, "http://localhost") && address_value(url, "nonce", nonce, sizeof nonce) == 43);
    CHECK((address_value(url, "id_token_hint", t, sizeof t) > 0) == (wrong != WRONG_LONG));
    snprintf(j, sizeof j, "{\"nonce\":\"%s\"}", wrong == WRONG_NONCE ? "other" : nonce);
    token(j, t);
    snprintf(got, room, "http://localhost/#code=x&id_token=%s&state=%s", t, state);
  }
  return 1;
}
int https_ask(const char* url, const char* const* headers, const char* body, char* got, size_t room, size_t* n, const char** step) {
  int status = 200;
  char t[3000], b[3000], v[64], c[64];
  uint8_t h[32];
  *step = "pretended";
  if (strstr(url, "/oauth2/token")) {
    ++asked_token;
    snprintf(b, sizeof b, "?%s", body);
    CHECK(address_value(b, "code", t, sizeof t) == 6 && !strcmp(t, "CODE/1") && address_value(b, "code_verifier", v, sizeof v) == 43);
    sha256(v, 43, h); base64url(h, 32, c);
    CHECK(!strcmp(c, challenge)); /* only who started it can use the code */
    if (wrong == WRONG_TOKEN) { status = 400; snprintf(got, room, "{\"error\":\"invalid_grant\"}"); }
    else if (wrong == WRONG_LONG) { memset(t, 'A', 2500); t[2500] = 0; snprintf(got, room, "{\"id_token\":\"a.%s.b\"}", t); }
    else { token(wrong == WRONG_OLD ? "{\"login_provider\":\"runescape\"}" : "{\"sub\":\"1\"}", t); snprintf(got, room, "{\"access_token\":\"SECRETACCESS\",\"refresh_token\":\"SECRETREFRESH\",\"id_token\":\"%s\",\"expires_in\":5}", t); }
  } else if (strstr(url, "/sessions")) {
    ++asked_session;
    CHECK(json_text(body, strlen(body), "idToken", t, sizeof t) > 0 && token_text(t, "nonce", c, sizeof c) == 43);
    snprintf(got, room, "{\"sessionId\":\"SECRETSESSION2\"}");
  } else {
    ++asked_list;
    CHECK(strstr(url, "/accounts") && !strncmp(headers[3], "Bearer SECRETSESSION", 20));
    status = !strcmp(headers[3], "Bearer SECRETSESSION2") ? 200 : list_status;
    size_t k = (size_t)snprintf(got, room, "[");
    for (int i = 0; i < people; ++i) k += (size_t)snprintf(got + k, room - k, "%s{\"accountId\":\"10%d\",\"displayName\":%s,\"membership\":[]}", i ? "," : "", i, i == 1 ? "null" : i ? "\"Third one\"" : "\"First one\"");
    snprintf(got + k, room - k, "]");
  }
  *n = strlen(got);
  return status;
}
static void set(const char* line) { snprintf(got_env[envs++], 700, "%s", line); }
static void file(const char* path, const char* text) { FILE* f = fopen(path, "w"); fputs(text, f); fclose(f); }
static int run(int had, unsigned k0, unsigned k1, unsigned k2) {
  keys[0] = k0; keys[1] = k1; keys[2] = k2; keys[3] = PAD_CIRCLE;
  key_at = envs = asked_token = asked_session = asked_list = browser_calls = pages = 0;
  memset(&g_kept, 0, sizeof g_kept);
  g_characters = 0; g_why[0] = 0;
  return signin(had, set);
}
static int kept(const char* want) { char b[800] = ""; FILE* f = fopen(KEPT, "r"); if (!f) return 0; size_t n = fread(b, 1, sizeof b - 1, f); b[n] = 0; fclose(f); return strstr(b, want) != NULL; }
#define OLD "JX_SESSION_ID=SECRETSESSION1\nJX_CHARACTER_ID=100\nJX_DISPLAY_NAME=First one\n"
int main(void) {
  struct stat st;
  mkdir(GUEST_DIR, 0700); unlink(KEPT); unlink(MENU);
  people = 1; list_status = 200;
  CHECK(run(1, 0, 0, 0) == SIGNIN_GO && !envs && !asked_list);                                    /* env.txt's own session */
  CHECK(run(0, PAD_CIRCLE, 0, 0) == SIGNIN_LEAVE && !browser_calls);
  CHECK(run(0, PAD_CROSS, 0, 0) == SIGNIN_RESTART && browser_calls == 2 && asked_token == 1 && asked_session == 1 && pages == 1);
  CHECK(kept("JX_SESSION_ID=SECRETSESSION2\n") && kept("JX_CHARACTER_ID=100\n") && kept("JX_DISPLAY_NAME=First one\n") && !kept("ACCESS") && !kept("REFRESH"));
  CHECK(!stat(KEPT, &st) && (st.st_mode & 0777) == 0600);
  CHECK(run(1, 0, 0, 0) == SIGNIN_GO && envs == 3 && !pages && !strcmp(got_env[0], "JX_SESSION_ID=SECRETSESSION2") && !strcmp(got_env[1], "JX_CHARACTER_ID=100")); /* and the next start */
  for (wrong = WRONG_STATE; wrong <= WRONG_ERROR; ++wrong) {
    unlink(KEPT);
    CHECK(run(0, PAD_CROSS, PAD_CIRCLE, 0) == SIGNIN_LEAVE && g_why[0] && !asked_session && stat(KEPT, &st));
    CHECK((wrong != WRONG_STATE && wrong != WRONG_ERROR) || !asked_token);
  }
  CHECK(run(0, PAD_CROSS, 0, 0) == SIGNIN_RESTART);                                               /* a token too long for the address */
  wrong = WRONG_NONE;
  unlink(KEPT); closed = 1;
  CHECK(run(0, PAD_CROSS, PAD_CIRCLE, 0) == SIGNIN_LEAVE && strstr(g_why, "closed")); closed = 0;
  file(KEPT, OLD); list_status = 401;                                                             /* the session has ended */
  CHECK(run(0, PAD_CROSS, 0, 0) == SIGNIN_RESTART && kept("SECRETSESSION2"));
  file(KEPT, OLD); list_status = -1;                                                              /* no network */
  CHECK(run(0, 0, 0, 0) == SIGNIN_GO && envs == 3 && !pages && kept("SECRETSESSION1"));
  list_status = 200; people = 3; pick = 2;                                                        /* several characters */
  CHECK(run(0, 0, 0, 0) == SIGNIN_GO && !pages && !strcmp(got_env[1], "JX_CHARACTER_ID=100"));
  file(MENU, "account=choose\nwindow_size=1440p\n");
  CHECK(run(0, PAD_CROSS, 0, 0) == SIGNIN_RESTART && pages == 1 && kept("JX_CHARACTER_ID=102\n") && kept("Third one"));
  CHECK(run(0, 0, 0, 0) == SIGNIN_GO && !pages && !strcmp(got_env[1], "JX_CHARACTER_ID=102"));    /* asked only once */
  file(MENU, "account=sign_out\nwindow_size=1440p\n"); pick = 1;
  CHECK(run(1, PAD_CROSS, PAD_CROSS, 0) == SIGNIN_RESTART && browser_calls == 2 && pages == 2 && kept("JX_CHARACTER_ID=101\n"));
  struct game_menu_settings m = {0};
  CHECK(!game_menu_settings_load(&m, MENU) && !m.account && m.window == 3);                       /* the rest of the menu is kept */
  people = 0; unlink(KEPT);
  CHECK(run(0, PAD_CROSS, PAD_CIRCLE, 0) == SIGNIN_LEAVE && strstr(g_why, "no character"));
  CHECK(!strstr(log_text, "SECRET") && !strstr(log_text, "CODE") && !strstr(log_text, "First one"));
  for (size_t i = 0; i < sizeof g_answer; ++i) if (g_answer[i]) { CHECK(!"the answers are wiped"); break; }
  CHECK(!g_token[0] && !g_code[0] && !g_address[0]);
  unlink(KEPT); unlink(MENU); rmdir(GUEST_DIR);
  if (!bad) puts("ok   sign-in (whole way, wrong answers, several characters, sign out)");
  return bad;
}
