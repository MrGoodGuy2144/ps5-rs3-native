// SPDX-License-Identifier: GPL-3.0-or-later
/* Signing in with a Jagex account, as Jagex's launcher does it: the system's browser shows Jagex's own pages (the password
 * never comes here), then
 *   the code from the browser -> a token of the account -> a second page for the game -> a game session -> the characters.
 * Only the game session is kept, in signin.txt, with the character. Never log what comes back, only names and sizes. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "browser.h"
#include "core.h"
#include "core_internal.h"
#include "https.h"
#include "screen.h"
#include "sdl_console.h"
#include "sdl_menu.h"
#include "signin.h"
#include "signin_parse.h"

#define ACCOUNT "https://account.jagex.com/oauth2/"
#define BACK "https://secure.runescape.com/m=weblogin/launcher-redirect"
#define BACK_ESCAPED "https%3A%2F%2Fsecure.runescape.com%2Fm%3Dweblogin%2Flauncher-redirect"
#define SESSIONS "https://auth.jagex.com/game-session/v1/"
#define KEPT GUEST_DIR "/signin.txt"
#define MENU GUEST_DIR "/menu.txt"
enum { CHARACTERS = 11, URL_ROOM = 2048 }; /* the browser window takes at most 2047 characters */

static struct { char session[512], id[64], name[64]; } g_kept;
static struct { char id[64], name[64]; } g_character[CHARACTERS];
static int g_characters;
static char g_answer[128 << 10], g_address[16384], g_code[4096], g_token[8192];
static char g_why[160]; /* for the user */

static void forget(void) {
  memset(g_answer, 0, sizeof g_answer);
  memset(g_address, 0, sizeof g_address);
  memset(g_code, 0, sizeof g_code);
  memset(g_token, 0, sizeof g_token);
  __asm__ volatile("" : : : "memory");
}
static int failed(const char* step, int code) {
  core_log_sync("sign-in: %s failed (%d, %#x)", step, code, (unsigned)code);
  snprintf(g_why, sizeof g_why, "%s did not work (%d).", step, code);
  return -1;
}

static void load_kept(void) {
  char line[600];
  FILE* f = fopen(KEPT, "r");
  memset(&g_kept, 0, sizeof g_kept);
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    if (!strncmp(line, "JX_SESSION_ID=", 14)) snprintf(g_kept.session, sizeof g_kept.session, "%s", line + 14);
    if (!strncmp(line, "JX_CHARACTER_ID=", 16)) snprintf(g_kept.id, sizeof g_kept.id, "%s", line + 16);
    if (!strncmp(line, "JX_DISPLAY_NAME=", 16)) snprintf(g_kept.name, sizeof g_kept.name, "%s", line + 16);
  }
  fclose(f);
  memset(line, 0, sizeof line);
}
static int save_kept(void) {
  char text[800];
  int n = snprintf(text, sizeof text, "JX_SESSION_ID=%s\nJX_CHARACTER_ID=%s\nJX_DISPLAY_NAME=%s\n", g_kept.session, g_kept.id, g_kept.name);
  int fd = open(KEPT ".new", O_WRONLY | O_CREAT | O_TRUNC, 0600), bad = fd < 0 || write(fd, text, (size_t)n) != n;
  if (fd >= 0) { fchmod(fd, 0600); if (fsync(fd)) bad = 1; if (close(fd)) bad = 1; }
  memset(text, 0, sizeof text);
  if (bad || rename(KEPT ".new", KEPT)) { unlink(KEPT ".new"); return failed("Saving the sign-in", errno); }
  return 0;
}

/* 1: got them, 0: the session is no longer valid, -1: no answer. */
static int ask_characters(void) {
  char bearer[600];
  const char* headers[] = {"Accept", "application/json", "Authorization", bearer, NULL};
  const char *step = "", *e;
  size_t n, at = 0, size;
  snprintf(bearer, sizeof bearer, "Bearer %s", g_kept.session);
  int status = https_ask(SESSIONS "accounts", headers, NULL, g_answer, sizeof g_answer, &n, &step);
  memset(bearer, 0, sizeof bearer);
  if (status == 401 || status == 403) { core_log_sync("sign-in: the session has ended (%d)", status); forget(); return 0; }
  if (status != 200) { failed(status < 0 ? step : "Asking for your characters", status); forget(); return -1; }
  for (g_characters = 0; g_characters < CHARACTERS && (e = json_element(g_answer, n, &at, &size));) {
    if (json_text(e, size, "accountId", g_character[g_characters].id, sizeof g_character->id) <= 0) continue;
    if (json_text(e, size, "displayName", g_character[g_characters].name, sizeof g_character->name) < 0) g_character[g_characters].name[0] = 0;
    ++g_characters;
  }
  core_log_sync("sign-in: %d characters", g_characters);
  forget();
  return 1;
}

static void random_text(char out[44]) { uint8_t b[32]; core_random(b, sizeof b); base64url(b, sizeof b, out); }

/* The browser's answer with our own mark on it: `want` goes to g_code. */
static int ask_browser(const char* url, const char* until, const char* state, const char* want) {
  char back[64], error[64];
  int e = browser_ask(url, until, g_address, sizeof g_address, screen_draw);
  if (e < 0) return failed("The browser window", e);
  if (!e) { snprintf(g_why, sizeof g_why, "The browser window was closed."); return -1; }
  if (address_value(g_address, "error", error, sizeof error) >= 0) { core_log_sync("sign-in: the page says %s", error); return failed("Jagex's page", 1); }
  if (address_value(g_address, "state", back, sizeof back) < 0 || strcmp(back, state)) return failed("Checking Jagex's answer", 2);
  if (address_value(g_address, want, g_code, sizeof g_code) <= 0) return failed("Reading Jagex's answer", 3);
  memset(g_address, 0, sizeof g_address);
  return 0;
}
static int sign_in(void) {
  static char url[URL_ROOM + 8192], body[8192];
  static const char* const form[] = {"Content-Type", "application/x-www-form-urlencoded", "Accept", "application/json", NULL};
  static const char* const json[] = {"Content-Type", "application/json", "Accept", "application/json", NULL};
  static struct page wait = {.title = "RuneScape", .line = {"Talking to Jagex..."}, .lines = 1, .choice = -1, .footer = ""};
  char verifier[44], challenge[44], state[44], nonce[44], back[64];
  uint8_t hash[32];
  const char* step = "";
  size_t n;
  int status;

  screen_page(&wait);
  random_text(verifier);
  random_text(state);
  sha256(verifier, strlen(verifier), hash);
  base64url(hash, sizeof hash, challenge);
  snprintf(url, sizeof url, "%sauth?client_id=com_jagex_auth_desktop_launcher&redirect_uri=%s&response_type=code&scope=openid%%20offline%%20gamesso.token.create%%20user.profile.read"
           "&state=%s&code_challenge=%s&code_challenge_method=S256&prompt=login", ACCOUNT, BACK_ESCAPED, state, challenge);
  if (ask_browser(url, BACK, state, "code")) return -1;

  for (int i = 0; i < 2; ++i) screen_draw();
  n = (size_t)snprintf(body, sizeof body, "grant_type=authorization_code&client_id=com_jagex_auth_desktop_launcher&code_verifier=%s&redirect_uri=%s&code=", verifier, BACK_ESCAPED);
  if (address_escape(g_code, body + n, sizeof body - n) < 0) return failed("Reading Jagex's answer", 4);
  status = https_ask(ACCOUNT "token", form, body, g_answer, sizeof g_answer, &n, &step);
  memset(body, 0, sizeof body);
  if (status != 200) return failed(status < 0 ? step : "Getting the token", status);
  if (json_text(g_answer, n, "id_token", g_token, sizeof g_token) <= 0) return failed("Reading the token", 5);
  if (token_text(g_token, "login_provider", back, sizeof back) > 0 && !strcmp(back, "runescape")) {
    core_log_sync("sign-in: an old RuneScape account");
    snprintf(g_why, sizeof g_why, "Old RuneScape accounts do not work here yet, only Jagex accounts.");
    return -1;
  }

  random_text(state);
  random_text(nonce);
  n = (size_t)snprintf(url, sizeof url, "%sauth?client_id=1fddee4e-b100-4f4e-b2b0-097f9088f9d2&redirect_uri=http%%3A%%2F%%2Flocalhost&response_type=id_token%%20code&scope=openid%%20offline"
                       "&state=%s&nonce=%s&prompt=consent", ACCOUNT, state, nonce);
  if (n + 15 + strlen(g_token) < URL_ROOM) snprintf(url + n, sizeof url - n, "&id_token_hint=%s", g_token); /* only says who it is */
  core_log_sync("sign-in: token of %zu characters, second address %zu", strlen(g_token), strlen(url));
  if (ask_browser(url, "http://localhost", state, "id_token")) return -1;
  memset(url, 0, sizeof url);
  if (token_text(g_code, "nonce", back, sizeof back) < 0 || strcmp(back, nonce)) return failed("Checking Jagex's answer", 6);

  for (int i = 0; i < 2; ++i) screen_draw();
  if (strspn(g_code, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.=") != strlen(g_code)) return failed("Reading Jagex's answer", 7);
  snprintf(body, sizeof body, "{\"idToken\":\"%s\"}", g_code);
  status = https_ask(SESSIONS "sessions", json, body, g_answer, sizeof g_answer, &n, &step);
  memset(body, 0, sizeof body);
  if (status < 200 || status > 299) return failed(status < 0 ? step : "Getting the game session", status);
  memset(&g_kept, 0, sizeof g_kept);
  if (json_text(g_answer, n, "sessionId", g_kept.session, sizeof g_kept.session) <= 0) return failed("Reading the game session", 8);
  core_log_sync("sign-in: done");
  return 0;
}

static int known_character(void) {
  for (int i = 0; i < g_characters; ++i) if (!strcmp(g_character[i].id, g_kept.id)) return i;
  return -1;
}
static int ask_which(void) {
  static const char unnamed[] = "(no name yet)";
  struct page p = {.title = "Choose your character", .footer = "D-pad: choose     Cross: play     Circle: quit", .lines = g_characters};
  int now = known_character();
  p.choice = now < 0 ? 0 : now;
  for (int i = 0; i < g_characters; ++i) p.line[i] = g_character[i].name[0] ? g_character[i].name : unnamed;
  return screen_ask(&p) == PAD_CROSS ? p.choice : -1;
}

int signin(int had, void (*set)(const char* line)) {
  struct game_menu_settings menu = {.invert_x = 1, .window = GAME_MENU_WINDOW_DEFAULT, .hz60 = 1}; /* as in sdl_input.c */
  int used_screen = 0, wish = GAME_MENU_ACCOUNT_KEEP, have = 0, which;
  char line[600];
  if (!game_menu_settings_load(&menu, MENU) && (wish = menu.account)) {
    menu.account = GAME_MENU_ACCOUNT_KEEP;
    game_menu_settings_save(&menu, MENU);
  }
  if (wish == GAME_MENU_ACCOUNT_SIGN_OUT) { unlink(KEPT); core_log_sync("sign-in: signed out"); }
  load_kept();
  if (!g_kept.session[0] && had && wish == GAME_MENU_ACCOUNT_KEEP) { core_log_sync("sign-in: the session of env.txt"); return SIGNIN_GO; }
  if (g_kept.session[0]) {
    have = ask_characters();
    if (have < 0 && g_kept.id[0]) { core_log_sync("sign-in: Jagex does not answer, trying the last character"); goto go; }
  }
  while (have != 1 || !g_characters) {
    struct page p = {.title = "Sign in to RuneScape", .footer = "Cross: sign in     Circle: quit", .choice = -1,
                     .line = {"Jagex's own sign-in page opens in the PS5's browser.", "This app never sees your password.", "",
                              "IMPORTANT: if Cloudflare checks whether you are human, keep",
                              "moving the mouse pointer until it has finished.",
                              "Otherwise it may take you for a bot and start over again and again.",
                              "The check can take half a minute.", "", g_why}, .lines = 9};
    if (have == 1) snprintf(g_why, sizeof g_why, "This account has no character yet. Make one on Jagex's website first.");
    used_screen = 1;
    if (screen_open()) { core_notify("RuneScape needs you to sign in, but the screen cannot be opened."); return SIGNIN_LEAVE; }
    if (screen_ask(&p) != PAD_CROSS) return SIGNIN_LEAVE;
    g_why[0] = 0;
    have = sign_in() ? -1 : ask_characters();
    forget();
  }
  which = known_character();
  if (which < 0 && g_characters == 1) which = 0;
  if (which < 0 || (wish == GAME_MENU_ACCOUNT_CHOOSE && g_characters > 1)) {
    used_screen = 1;
    if (screen_open() || (which = ask_which()) < 0) return SIGNIN_LEAVE;
  }
  snprintf(g_kept.id, sizeof g_kept.id, "%s", g_character[which].id);
  snprintf(g_kept.name, sizeof g_kept.name, "%s", g_character[which].name);
  if (save_kept() && used_screen) {
    struct page p = {.title = "Sign in to RuneScape", .footer = "Circle: quit", .choice = -1, .line = {"You are signed in, but that cannot be saved:", g_why}, .lines = 2};
    screen_ask(&p);
    return SIGNIN_LEAVE;
  }
  if (used_screen) {
    struct page p = {.title = "RuneScape", .footer = "", .choice = -1, .line = {"Signed in. The game starts now..."}, .lines = 1};
    screen_page(&p);
    for (int i = 0; i < 60; ++i) screen_draw();
    return SIGNIN_RESTART;
  }
go:
  snprintf(line, sizeof line, "JX_SESSION_ID=%s", g_kept.session); set(line);
  snprintf(line, sizeof line, "JX_CHARACTER_ID=%s", g_kept.id); set(line);
  snprintf(line, sizeof line, "JX_DISPLAY_NAME=%s", g_kept.name); set(line);
  memset(line, 0, sizeof line);
  return SIGNIN_GO;
}
