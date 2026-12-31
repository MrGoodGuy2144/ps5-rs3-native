/* Everything the SDL area asks of the machine. sdl_console.c does it on the PS5, tests/sdl/fake_console.c in the tests.
 * Input records follow the user's RS3 Wine app (title/input.h). SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SDL_CONSOLE_H
#define SDL_CONSOLE_H
#include <stdint.h>

/* ScePad button bits. */
#define PAD_CREATE    0x00000001u
#define PAD_L3        0x00000002u
#define PAD_R3        0x00000004u
#define PAD_OPTIONS   0x00000008u
#define PAD_UP        0x00000010u
#define PAD_RIGHT     0x00000020u
#define PAD_DOWN      0x00000040u
#define PAD_LEFT      0x00000080u
#define PAD_L2        0x00000100u
#define PAD_R2        0x00000200u
#define PAD_L1        0x00000400u
#define PAD_R1        0x00000800u
#define PAD_TRIANGLE  0x00001000u
#define PAD_CIRCLE    0x00002000u
#define PAD_CROSS     0x00004000u
#define PAD_SQUARE    0x00008000u
#define PAD_TOUCHPAD  0x00100000u
#define PAD_INTERCEPTED 0x80000000u /* the system has the pad (PS menu, on-screen keyboard) */

#define MOUSE_LEFT    0x01u
#define MOUSE_RIGHT   0x02u
#define MOUSE_MIDDLE  0x04u
#define MOUSE_X1      0x08u
#define MOUSE_X2      0x10u

enum input_kind
{
    INPUT_KEY,          /* code: USB HID usage; down */
    INPUT_MOUSE_MOVE,   /* dx, dy */
    INPUT_MOUSE_BUTTON, /* code: MOUSE_*; down */
    INPUT_MOUSE_WHEEL,  /* dy: vertical, dx: horizontal, in detents */
    INPUT_PAD,          /* code: buttons; sticks 0-255, 128 centred; first finger on the touchpad */
};
struct input_event
{
    enum input_kind kind;
    uint32_t code;
    int down, connected, dx, dy;
    uint8_t lx, ly, rx, ry, l2, r2, touches, touch_id;
    uint16_t touch_x, touch_y;
};

/* On-screen keyboard: delete `erase` characters before the caret, type `length` UTF-16 units, then Enter. */
#define IME_MAX_TEXT 512
struct ime_edit { unsigned erase, length; uint16_t text[IME_MAX_TEXT]; int enter; };

const char *con_data_dir(void);            /* "/data/rs3-native" */
void con_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
uint64_t con_time_us(void);                /* monotonic */
void con_sleep_us(unsigned us);
void con_audio_priority(void);             /* raises the calling thread */

void con_input_open(void);
void con_input_poll(void (*handler)(const struct input_event *, void *), void *context);
int con_system_overlay(void);              /* 1: PS menu over the app, 0: not, -1: cannot tell */

int con_ime_open(void);                    /* 0 or the failing call's result; keeps the last text */
int con_ime_is_open(void);
int con_ime_poll(struct ime_edit *edit);   /* nonzero: something to do */

#define CON_AUDIO_RATE 48000
#define CON_AUDIO_FRAMES 256
int con_audio_open(void);                  /* a 48 kHz S16 stereo port, or < 0 */
int con_audio_write(int port, const int16_t *frames); /* CON_AUDIO_FRAMES frames; waits for room; < 0: port lost */
void con_audio_close(int port);            /* after what was written has played */
#endif
