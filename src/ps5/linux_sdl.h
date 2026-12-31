/* SDL 2.0.10 types as the Linux client sees them (x86-64). Our own spelling of the public headers in
 * third_party/SDL2-2.0.10; tests/sdl/layout.c proves that they are the same.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LINUX_SDL_H
#define LINUX_SDL_H
#include <stdint.h>

enum { LINUX_SDL_INIT_TIMER = 1, LINUX_SDL_INIT_AUDIO = 0x10, LINUX_SDL_INIT_VIDEO = 0x20, LINUX_SDL_INIT_JOYSTICK = 0x200,
       LINUX_SDL_INIT_HAPTIC = 0x1000, LINUX_SDL_INIT_GAMECONTROLLER = 0x2000, LINUX_SDL_INIT_EVENTS = 0x4000, LINUX_SDL_INIT_SENSOR = 0x8000 };

enum { LINUX_SDL_QUIT = 0x100, LINUX_SDL_WINDOWEVENT = 0x200, LINUX_SDL_SYSWMEVENT = 0x201, LINUX_SDL_KEYDOWN = 0x300, LINUX_SDL_KEYUP,
       LINUX_SDL_TEXTEDITING, LINUX_SDL_TEXTINPUT, LINUX_SDL_MOUSEMOTION = 0x400, LINUX_SDL_MOUSEBUTTONDOWN, LINUX_SDL_MOUSEBUTTONUP,
       LINUX_SDL_MOUSEWHEEL, LINUX_SDL_JOYAXISMOTION = 0x600, LINUX_SDL_JOYDEVICEREMOVED = 0x606, LINUX_SDL_AUDIODEVICEADDED = 0x1100 };

enum { LINUX_SDL_WINDOWEVENT_SHOWN = 1, LINUX_SDL_WINDOWEVENT_HIDDEN, LINUX_SDL_WINDOWEVENT_EXPOSED, LINUX_SDL_WINDOWEVENT_MOVED,
       LINUX_SDL_WINDOWEVENT_RESIZED, LINUX_SDL_WINDOWEVENT_SIZE_CHANGED, LINUX_SDL_WINDOWEVENT_MINIMIZED, LINUX_SDL_WINDOWEVENT_MAXIMIZED,
       LINUX_SDL_WINDOWEVENT_RESTORED, LINUX_SDL_WINDOWEVENT_ENTER, LINUX_SDL_WINDOWEVENT_LEAVE, LINUX_SDL_WINDOWEVENT_FOCUS_GAINED,
       LINUX_SDL_WINDOWEVENT_FOCUS_LOST, LINUX_SDL_WINDOWEVENT_CLOSE };

enum { LINUX_SDL_WINDOW_FULLSCREEN = 1, LINUX_SDL_WINDOW_OPENGL = 2, LINUX_SDL_WINDOW_SHOWN = 4, LINUX_SDL_WINDOW_HIDDEN = 8,
       LINUX_SDL_WINDOW_FULLSCREEN_DESKTOP = 0x1001 };

enum { LINUX_KMOD_LSHIFT = 1, LINUX_KMOD_RSHIFT = 2, LINUX_KMOD_LCTRL = 0x40, LINUX_KMOD_RCTRL = 0x80, LINUX_KMOD_LALT = 0x100,
       LINUX_KMOD_RALT = 0x200, LINUX_KMOD_LGUI = 0x400, LINUX_KMOD_RGUI = 0x800, LINUX_KMOD_NUM = 0x1000, LINUX_KMOD_CAPS = 0x2000 };

enum { LINUX_SDL_BUTTON_LEFT = 1, LINUX_SDL_BUTTON_MIDDLE, LINUX_SDL_BUTTON_RIGHT, LINUX_SDL_BUTTON_X1, LINUX_SDL_BUTTON_X2 };
enum { LINUX_SDL_SYSWM_X11 = 2, LINUX_SDL_NUM_SCANCODES = 512, LINUX_SDL_PREALLOC = 1, LINUX_SDL_SYSTEM_CURSORS = 12,
       LINUX_SDL_PIXELFORMAT_RGB888 = 0x16161804 };
enum { LINUX_AUDIO_S16 = 0x8010, LINUX_AUDIO_F32 = 0x8120 };

struct linux_sdl_window_event { uint32_t type, timestamp, windowID; uint8_t event, padding[3]; int32_t data1, data2; };
struct linux_sdl_keysym { int32_t scancode, sym; uint16_t mod; uint32_t unused; };
struct linux_sdl_key_event { uint32_t type, timestamp, windowID; uint8_t state, repeat, padding[2]; struct linux_sdl_keysym keysym; };
struct linux_sdl_text_event { uint32_t type, timestamp, windowID; char text[32]; };
struct linux_sdl_motion_event { uint32_t type, timestamp, windowID, which, state; int32_t x, y, xrel, yrel; };
struct linux_sdl_button_event { uint32_t type, timestamp, windowID, which; uint8_t button, state, clicks, padding; int32_t x, y; };
struct linux_sdl_wheel_event { uint32_t type, timestamp, windowID, which; int32_t x, y; uint32_t direction; };
struct linux_sdl_audio_device_event { uint32_t type, timestamp, which; uint8_t iscapture, padding[3]; };
union linux_sdl_event
{
    uint32_t type;
    struct { uint32_t type, timestamp; } common;
    struct linux_sdl_window_event window;
    struct linux_sdl_key_event key;
    struct linux_sdl_text_event text;
    struct linux_sdl_motion_event motion;
    struct linux_sdl_button_event button;
    struct linux_sdl_wheel_event wheel;
    struct linux_sdl_audio_device_event adevice;
    uint64_t padding[7];
};
typedef int (*linux_sdl_event_filter)(void *userdata, union linux_sdl_event *event);

struct linux_sdl_rect { int32_t x, y, w, h; };
struct linux_sdl_display_mode { uint32_t format; int32_t w, h, refresh_rate; void *driverdata; };
struct linux_sdl_syswm_info
{
    uint8_t major, minor, patch;
    int32_t subsystem;
    union { struct { void *display; uint64_t window; } x11; uint8_t dummy[64]; } info;
};

typedef void (*linux_sdl_audio_callback)(void *userdata, uint8_t *stream, int len);
struct linux_sdl_audio_spec
{
    int32_t freq;
    uint16_t format;
    uint8_t channels, silence;
    uint16_t samples, padding;
    uint32_t size;
    linux_sdl_audio_callback callback;
    void *userdata;
};

struct linux_sdl_pixel_format
{
    uint32_t format;
    void *palette;
    uint8_t BitsPerPixel, BytesPerPixel, padding[2];
    uint32_t Rmask, Gmask, Bmask, Amask;
    uint8_t Rloss, Gloss, Bloss, Aloss, Rshift, Gshift, Bshift, Ashift;
    int32_t refcount;
    struct linux_sdl_pixel_format *next;
};
struct linux_sdl_surface
{
    uint32_t flags;
    struct linux_sdl_pixel_format *format;
    int32_t w, h, pitch;
    void *pixels, *userdata;
    int32_t locked;
    void *lock_data;
    struct linux_sdl_rect clip_rect;
    void *map;
    int32_t refcount;
};

_Static_assert(sizeof(union linux_sdl_event) == 56, "SDL_Event");
_Static_assert(sizeof(struct linux_sdl_syswm_info) == 72, "SDL_SysWMinfo");
_Static_assert(sizeof(struct linux_sdl_audio_spec) == 32, "SDL_AudioSpec");
_Static_assert(sizeof(struct linux_sdl_display_mode) == 24, "SDL_DisplayMode");
_Static_assert(sizeof(struct linux_sdl_pixel_format) == 56, "SDL_PixelFormat");
_Static_assert(sizeof(struct linux_sdl_surface) == 96, "SDL_Surface");
#endif
