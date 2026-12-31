/* Shared inside the SDL area. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SDL_LOCAL_H
#define SDL_LOCAL_H
#include <stddef.h>
#include <stdint.h>
#include "linux_sdl.h"
#include "ps5_sdl.h"
#include "sdl_console.h"

/* From the core area; the stand-in only has the names. */
#if defined(__has_include) && __has_include("guest_thread.h")
#include "guest_thread.h"
#else
void guest_thread_enter(void);
void guest_thread_leave(void);
#endif

extern const int32_t sdl_keymap[LINUX_SDL_NUM_SCANCODES];

/* sdl_input.c: the device thread and its queue to the client's thread. */
enum sdl_raw_kind { RAW_MOVE, RAW_BUTTON, RAW_WHEEL, RAW_KEY, RAW_TEXT, RAW_FOCUS, RAW_SIZE, RAW_RESET, RAW_QUIT };
struct sdl_raw
{
    enum sdl_raw_kind kind;
    int down;
    uint32_t code;         /* MOUSE_* or HID usage */
    int x, y;              /* position, size, or wheel in 120ths of a detent (x: right, y: up) */
    char text[32];         /* UTF-8 */
};
void sdl_input_start(void);
void sdl_input_stop(void);
int sdl_input_next(struct sdl_raw *out);
void sdl_input_tick(uint64_t now);        /* one round of the device thread */
void sdl_input_setup(void);               /* settings and mapping; done by every user, once */
int sdl_input_pointer(int *x, int *y);    /* returns 0 while the pointer rests and is hidden */

/* sdl_events.c */
struct sdl_window
{
    uint32_t id, flags;
    int w, h, min_w, min_h;
    int greet;             /* shown, but the window manager's events are still to come */
    int focused;           /* this window has the keyboard */
};
extern struct sdl_window *sdl_main_window;   /* the one on the screen, NULL before it is made */
void sdl_events_reset(void);
int sdl_push(union linux_sdl_event *event);
void sdl_window_event(struct sdl_window *window, int event, int data1, int data2);
void sdl_window_gone(struct sdl_window *window);

/* sdl_window.c */
int sdl_was_init(uint32_t flag);
struct sdl_window *sdl_next_window(struct sdl_window *after);  /* NULL: the first */
/* Logs a refused call once per text and returns -1. */
int sdl_refuse(const char *text);

/* sdl_cursor.c, sdl_audio.c */
void sdl_cursor_quit(void);
void sdl_audio_quit(void);
#endif
