/* Menu opened by holding OPTIONS for three seconds, and the frame counter: state, settings file and pictures.
 * From the user's RS3 Wine app (title/game-menu.h); sdl_input.c feeds it. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SDL_MENU_H
#define SDL_MENU_H
#include <stddef.h>
#include <stdint.h>
#include "ps5_sdl.h"
#include "sdl_padmap.h"

#define GAME_MENU_HOLD_US 3000000u

enum game_menu_page { GAME_MENU_MAIN, GAME_MENU_CONTROLS };
enum game_menu_row
{
    GAME_MENU_ROW_FPS, GAME_MENU_ROW_INVERT_X, GAME_MENU_ROW_INVERT_Y, GAME_MENU_ROW_WINDOW,
    GAME_MENU_ROW_REFRESH, GAME_MENU_ROW_ACCOUNT, GAME_MENU_ROW_CONTROLS, GAME_MENU_ROW_CLOSE, GAME_MENU_ROWS
};
/* What one pad sample did. CONSUMED samples must not reach the game. */
enum { GAME_MENU_CONSUMED = 1, GAME_MENU_OPENED = 2, GAME_MENU_CLOSED = 4,
       GAME_MENU_REDRAW = 8, GAME_MENU_SETTINGS = 16 };
enum { GAME_MENU_LAYER_MENU = PS5_SDL_LAYER_MENU, GAME_MENU_LAYER_FPS = PS5_SDL_LAYER_FPS, GAME_MENU_LAYERS = PS5_SDL_LAYERS };

/* invert_*: turned round from the stick direction in pad-mapping.properties. window: index of a size.
 * hz60: 60 Hz output instead of 120, read once when the app starts. */
#define GAME_MENU_WINDOW_SIZES 6u
#define GAME_MENU_WINDOW_DEFAULT 2u /* 1920 x 1080 */
/* account: what the next start does; signin.c sets it back. */
enum { GAME_MENU_ACCOUNT_KEEP, GAME_MENU_ACCOUNT_CHOOSE, GAME_MENU_ACCOUNT_SIGN_OUT, GAME_MENU_ACCOUNTS };
struct game_menu_settings { unsigned char fps, invert_x, invert_y, window, hz60, account; };
struct game_menu
{
    struct game_menu_settings settings;
    unsigned char open, page, row, stick, draining;
    uint32_t previous;
    uint64_t held_since; /* 0: OPTIONS is not held alone */
};

/* Unknown lines and values are ignored and leave *settings as it was. */
void game_menu_settings_parse(struct game_menu_settings *settings, const char *text, size_t size);
/* 0, or errno. A missing file is ENOENT and leaves *settings unchanged. */
int game_menu_settings_load(struct game_menu_settings *settings, const char *path);
int game_menu_settings_save(const struct game_menu_settings *settings, const char *path);
unsigned game_menu_input(struct game_menu *menu, const struct input_event *event, uint64_t now);
void game_menu_close(struct game_menu *menu);
/* width << 16 | height */
unsigned game_menu_window_size(const struct game_menu_settings *settings);
/* Zero size when the surface is too small. */
void game_menu_layout(unsigned layer, unsigned surface_w, unsigned surface_h,
                      unsigned *x, unsigned *y, unsigned *w, unsigned *h);
/* w * h RGBA pixels, with the size game_menu_layout() gave. */
int game_menu_render(unsigned layer, const struct game_menu *menu, const struct padmap_profile *profile, unsigned fps,
                     unsigned w, unsigned h, uint32_t *out);
/* A page in the same style, for the time before the client starts. choice: the marked line, or -1. */
void game_menu_page_size(unsigned *w, unsigned *h);
void game_menu_render_page(const char *title, const char *const *line, int lines, int choice, const char *footer,
                           unsigned w, unsigned h, uint32_t *out);
#endif
