/* Start and end, windows, the display, clipboard and the small rest of the 42 functions.
 * One window is the screen: the first one. Others exist for the client but are never shown and never get input.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "sdl_local.h"

#define MAX_WINDOWS 8
#define X11_WINDOW 0x05200000u      /* looks like an X11 id; the low bits are the SDL window id */

typedef struct sdl_window window_t;

static window_t *windows[MAX_WINDOWS];
static uint32_t next_id = 1;
static pthread_mutex_t windows_lock = PTHREAD_MUTEX_INITIALIZER;  /* the EGL layer asks from other threads */
static int users[16];                 /* per SDL_INIT_ bit */
static char *clipboard;
/* Real memory, in case somebody looks into the "Display". */
static uint64_t x11_display[512];

int sdl_thread(pthread_t *thread, void *(*run)(void *), void *argument)
{
    pthread_attr_t attributes;
    int error = pthread_attr_init(&attributes);
    if (error) return error;
    pthread_attr_setstacksize(&attributes, 2u << 20);
    error = pthread_create(thread, &attributes, run, argument);
    pthread_attr_destroy(&attributes);
    return error;
}

int sdl_refuse(const char *text)
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static const char *said[64];
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < 64; i++)
    {
        if (said[i] == text) break;
        if (said[i]) continue;
        said[i] = text;
        con_log("sdl: %s", text);
        break;
    }
    pthread_mutex_unlock(&lock);
    return -1;
}

/* --- start and end ------------------------------------------------------------------------------------------- */
int sdl_was_init(uint32_t flag) { return users[__builtin_ctz(flag)] > 0; }

static uint32_t with_implied(uint32_t flags)
{
    if (flags & LINUX_SDL_INIT_GAMECONTROLLER) flags |= LINUX_SDL_INIT_JOYSTICK;
    if (flags & (LINUX_SDL_INIT_VIDEO | LINUX_SDL_INIT_JOYSTICK)) flags |= LINUX_SDL_INIT_EVENTS;
    return flags;
}

void ps5_SDL_StartTextInput(void);
int ps5_SDL_InitSubSystem(uint32_t flags)
{
    static const uint32_t known = LINUX_SDL_INIT_TIMER | LINUX_SDL_INIT_AUDIO | LINUX_SDL_INIT_VIDEO | LINUX_SDL_INIT_JOYSTICK |
                                  LINUX_SDL_INIT_GAMECONTROLLER | LINUX_SDL_INIT_EVENTS | LINUX_SDL_INIT_SENSOR;
    if (flags & LINUX_SDL_INIT_HAPTIC) return sdl_refuse("SDL_Init: force feedback refused");
    flags = with_implied(flags & known);
    for (int bit = 15; bit >= 0; bit--)      /* events (bit 14) before video (bit 5) */
    {
        if (!(flags >> bit & 1) || users[bit]++) continue;
        if (1u << bit == LINUX_SDL_INIT_EVENTS) sdl_events_reset();
        if (1u << bit == LINUX_SDL_INIT_AUDIO)
        {   /* the one output, device 0 */
            union linux_sdl_event e = {.adevice = {.type = LINUX_SDL_AUDIODEVICEADDED}};
            sdl_push(&e);
        }
        if (1u << bit != LINUX_SDL_INIT_VIDEO) continue;
        ps5_SDL_StartTextInput();      /* SDL does this on systems without an on-screen keyboard of its own */
        sdl_input_start();
    }
    return 0;
}
int ps5_SDL_Init(uint32_t flags) { return ps5_SDL_InitSubSystem(flags); }

void ps5_SDL_DestroyWindow(window_t *w);
static void stop(uint32_t flag)
{
    if (flag == LINUX_SDL_INIT_AUDIO) sdl_audio_quit();
    if (flag == LINUX_SDL_INIT_EVENTS) sdl_events_reset();
    if (flag != LINUX_SDL_INIT_VIDEO) return;
    for (int i = 0; i < MAX_WINDOWS; i++) if (windows[i]) ps5_SDL_DestroyWindow(windows[i]);
    sdl_cursor_quit();
    sdl_input_stop();
}

void ps5_SDL_QuitSubSystem(uint32_t flags)
{
    flags = with_implied(flags);
    for (int bit = 0; bit < 16; bit++)
        if ((flags >> bit & 1) && users[bit] && --users[bit] == 0) stop(1u << bit);
}

void ps5_SDL_Quit(void)
{
    for (int bit = 0; bit < 16; bit++)
        if (users[bit]) { users[bit] = 0; stop(1u << bit); }
    free(clipboard);
    clipboard = NULL;
}

/* --- windows ------------------------------------------------------------------------------------------------- */
static int known(const window_t *w, const char *text)
{
    for (int i = 0; w && i < MAX_WINDOWS; i++) if (windows[i] == w) return 1;
    sdl_refuse(text);
    return 0;
}
#define CHECK(w, result) do { if (!known(w, __func__)) return result; } while (0)

struct sdl_window *sdl_next_window(struct sdl_window *after)
{
    int i = 0;
    while (after && i < MAX_WINDOWS && windows[i] != after) i++;
    for (i += after != NULL; i < MAX_WINDOWS; i++) if (windows[i]) return windows[i];
    return NULL;
}

void ps5_SDL_ShowWindow(window_t *w)
{
    CHECK(w, );
    if (w->flags & LINUX_SDL_WINDOW_SHOWN) return;
    w->flags = (w->flags & ~(uint32_t)LINUX_SDL_WINDOW_HIDDEN) | LINUX_SDL_WINDOW_SHOWN;
    w->greet = 1;
    sdl_window_event(w, LINUX_SDL_WINDOWEVENT_SHOWN, 0, 0);
}

window_t *ps5_SDL_CreateWindow(const char *title, int x, int y, int width, int height, uint32_t flags)
{
    (void)title; (void)x; (void)y;
    if (!sdl_was_init(LINUX_SDL_INIT_VIDEO) && ps5_SDL_InitSubSystem(LINUX_SDL_INIT_VIDEO)) return NULL;
    if (width > 16384 || height > 16384) { sdl_refuse("SDL_CreateWindow: too large"); return NULL; }
    int slot = 0;
    while (slot < MAX_WINDOWS && windows[slot]) slot++;
    window_t *w = slot < MAX_WINDOWS ? calloc(1, sizeof(*w)) : NULL;
    if (!w) { sdl_refuse("SDL_CreateWindow: no room"); return NULL; }
    w->id = next_id++;
    w->flags = (flags & (LINUX_SDL_WINDOW_FULLSCREEN_DESKTOP | LINUX_SDL_WINDOW_OPENGL)) | LINUX_SDL_WINDOW_HIDDEN;
    w->w = width < 1 ? 1 : width;
    w->h = height < 1 ? 1 : height;
    if (!sdl_main_window)
    {
        /* As under a window manager that makes every window as large as the screen. */
        ps5_sdl_output_size(&w->w, &w->h);
        sdl_main_window = w;
    }
    pthread_mutex_lock(&windows_lock);
    windows[slot] = w;
    pthread_mutex_unlock(&windows_lock);
    con_log("sdl: window %u, asked for %dx%d flags %#x, is %dx%d%s", w->id, width, height, flags, w->w, w->h,
            w == sdl_main_window ? "" : " (not on the screen)");
    if (!(flags & LINUX_SDL_WINDOW_HIDDEN)) ps5_SDL_ShowWindow(w);
    return w;
}

void ps5_SDL_DestroyWindow(window_t *w)
{
    CHECK(w, );
    int shown = !!(w->flags & LINUX_SDL_WINDOW_SHOWN);
    w->flags = (w->flags & ~(uint32_t)LINUX_SDL_WINDOW_SHOWN) | LINUX_SDL_WINDOW_HIDDEN;
    if (shown) sdl_window_event(w, LINUX_SDL_WINDOWEVENT_HIDDEN, 0, 0);
    sdl_window_gone(w);
    pthread_mutex_lock(&windows_lock);
    for (int i = 0; i < MAX_WINDOWS; i++) if (windows[i] == w) windows[i] = NULL;
    pthread_mutex_unlock(&windows_lock);
    free(w);
}

void ps5_SDL_GetWindowSize(window_t *w, int *width, int *height)
{
    CHECK(w, );
    if (width) *width = w->w;
    if (height) *height = w->h;
}
void ps5_SDL_GetWindowPosition(window_t *w, int *x, int *y)
{
    CHECK(w, );
    if (x) *x = 0;
    if (y) *y = 0;
}
/* The size belongs to the menu, so a minimum is only remembered. */
void ps5_SDL_SetWindowMinimumSize(window_t *w, int width, int height)
{
    CHECK(w, );
    if (width <= 0 || height <= 0) { sdl_refuse("SDL_SetWindowMinimumSize: bad size"); return; }
    w->min_w = width;
    w->min_h = height;
    if (width > w->w || height > w->h) con_log("sdl: window %u is smaller than its minimum %dx%d", w->id, width, height);
    sdl_window_event(w, LINUX_SDL_WINDOWEVENT_SIZE_CHANGED, w->w, w->h);   /* as SDL does, although nothing changed */
}
int ps5_SDL_SetWindowFullscreen(window_t *w, uint32_t flags)
{
    CHECK(w, -1);
    flags &= LINUX_SDL_WINDOW_FULLSCREEN_DESKTOP;
    if ((w->flags & LINUX_SDL_WINDOW_FULLSCREEN_DESKTOP) == flags) return 0;
    w->flags = (w->flags & ~(uint32_t)LINUX_SDL_WINDOW_FULLSCREEN_DESKTOP) | flags;
    /* It always fills the screen. SDL tells the size again when it stays the same. */
    if (w->flags & LINUX_SDL_WINDOW_SHOWN) sdl_window_event(w, LINUX_SDL_WINDOWEVENT_SIZE_CHANGED, w->w, w->h);
    return 0;
}
void ps5_SDL_RaiseWindow(window_t *w) { CHECK(w, ); }     /* the main window is always in front */
void ps5_SDL_SetWindowIcon(window_t *w, struct linux_sdl_surface *icon) { (void)icon; CHECK(w, ); }  /* no place for one */

int ps5_SDL_GetWindowWMInfo(window_t *w, struct linux_sdl_syswm_info *info)
{
    CHECK(w, 0);
    if (!info || info->major != 2 || info->minor != 0) { sdl_refuse("SDL_GetWindowWMInfo: other SDL version"); return 0; }
    info->subsystem = LINUX_SDL_SYSWM_X11;
    info->info.x11.display = x11_display;
    info->info.x11.window = X11_WINDOW | w->id;
    return 1;
}

/* --- for the EGL layer --------------------------------------------------------------------------------------- */
static int look_up(uint32_t id, int *width, int *height, int *is_main)
{
    int found = 0;
    pthread_mutex_lock(&windows_lock);
    for (int i = 0; i < MAX_WINDOWS; i++)
        if (windows[i] && windows[i]->id == id)
        {
            found = 1;
            if (width) *width = windows[i]->w;
            if (height) *height = windows[i]->h;
            if (is_main) *is_main = windows[i] == sdl_main_window;
        }
    pthread_mutex_unlock(&windows_lock);
    return found;
}
int ps5_sdl_window_from_native(uint64_t handle)
{
    uint32_t id = (uint32_t)(handle & 0xfffff);
    return handle >> 20 == X11_WINDOW >> 20 && look_up(id, NULL, NULL, NULL) ? (int)id : 0;
}
int ps5_sdl_is_native_display(const void *display) { return display == x11_display; }
int ps5_sdl_window_is_main(int id)
{
    int is_main = 0;
    look_up((uint32_t)id, NULL, NULL, &is_main);
    return is_main;
}
int ps5_sdl_window_size(int id, int *width, int *height) { return look_up((uint32_t)id, width, height, NULL) ? 0 : -1; }

/* --- display ------------------------------------------------------------------------------------------------- */
int ps5_SDL_GetNumVideoDisplays(void) { return sdl_was_init(LINUX_SDL_INIT_VIDEO) ? 1 : 0; }
int ps5_SDL_GetWindowDisplayIndex(window_t *w) { CHECK(w, -1); return 0; }
int ps5_SDL_GetDisplayBounds(int display, struct linux_sdl_rect *rect)
{
    if (display || !sdl_was_init(LINUX_SDL_INIT_VIDEO)) return sdl_refuse("SDL_GetDisplayBounds: no such display");
    if (!rect) return sdl_refuse("SDL_GetDisplayBounds: no rect");
    rect->x = rect->y = 0;
    ps5_sdl_output_size(&rect->w, &rect->h);
    return 0;
}
int ps5_SDL_GetCurrentDisplayMode(int display, struct linux_sdl_display_mode *mode)
{
    if (display || !sdl_was_init(LINUX_SDL_INIT_VIDEO)) return sdl_refuse("SDL_GetCurrentDisplayMode: no such display");
    if (!mode) return 0;
    *mode = (struct linux_sdl_display_mode){.format = LINUX_SDL_PIXELFORMAT_RGB888, .refresh_rate = ps5_sdl_refresh_rate()};
    ps5_sdl_output_size(&mode->w, &mode->h);
    return 0;
}

/* --- OpenGL -------------------------------------------------------------------------------------------------- */
/* The client makes this context, deletes it at once and then uses EGL itself (docs/imports.md). So the attributes have
 * no reader and the context is only a name: nothing can be drawn with it. */
int ps5_SDL_GL_SetAttribute(int attribute, int value)
{
    (void)value;
    return attribute >= 0 && attribute < 26 ? 0 : sdl_refuse("SDL_GL_SetAttribute: unknown attribute");
}
void *ps5_SDL_GL_CreateContext(window_t *w)
{
    CHECK(w, NULL);
    if (!(w->flags & LINUX_SDL_WINDOW_OPENGL)) { sdl_refuse("SDL_GL_CreateContext: not an OpenGL window"); return NULL; }
    sdl_refuse("SDL_GL_CreateContext: a name only, no real context");
    return calloc(1, 16);
}
void ps5_SDL_GL_DeleteContext(void *context) { free(context); }

/* --- the rest ------------------------------------------------------------------------------------------------ */
int ps5_SDL_NumJoysticks(void) { return 0; }                  /* the pad is mouse and keyboard */
void *ps5_SDL_JoystickOpen(int index) { (void)index; sdl_refuse("SDL_JoystickOpen: there are none"); return NULL; }
int ps5_SDL_JoystickEventState(int state)
{
    uint8_t ps5_SDL_EventState(uint32_t type, int state);
    int now = 0;
    for (uint32_t type = LINUX_SDL_JOYAXISMOTION; type <= LINUX_SDL_JOYDEVICEREMOVED; type++) now |= ps5_SDL_EventState(type, state);
    return state == -1 ? now : state;
}

int ps5_SDL_SetClipboardText(const char *text)
{
    char *copy = strdup(text ? text : "");
    if (!copy) return sdl_refuse("SDL_SetClipboardText: no memory");
    free(clipboard);
    clipboard = copy;
    return 0;
}
char *ps5_SDL_GetClipboardText(void) { return strdup(clipboard ? clipboard : ""); }
void ps5_SDL_free(void *memory) { free(memory); }

int ps5_SDL_HasIntersection(const struct linux_sdl_rect *a, const struct linux_sdl_rect *b)
{
    if (!a || !b || a->w <= 0 || a->h <= 0 || b->w <= 0 || b->h <= 0) return 0;
    int left = a->x > b->x ? a->x : b->x, top = a->y > b->y ? a->y : b->y;
    int right = a->x + a->w < b->x + b->w ? a->x + a->w : b->x + b->w;
    int bottom = a->y + a->h < b->y + b->h ? a->y + a->h : b->y + b->h;
    return right > left && bottom > top;
}
