/* Our functions and the client's own SDL 2.0.10 side by side in one process, the latter with its dummy drivers: no window,
 * no sound. usage: compare_real; needs the unpacked client's libSDL2. SPDX-License-Identifier: GPL-3.0-or-later */
#include <SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fake_console.h"

static int failures, checks;
#define SAME(a, b, ...) do { long long a_ = (long long)(a), b_ = (long long)(b); checks++; \
    if (a_ != b_) { failures++; printf("FAIL "); printf(__VA_ARGS__); printf(": ours %lld, SDL %lld\n", a_, b_); } } while (0)

static void keys(void)
{
    for (int i = 0; i < SDL_NUM_SCANCODES; i++) SAME(sdl_keymap[i], SDL_GetKeyFromScancode((SDL_Scancode)i), "key of scancode %d", i);
}

static void rectangles(void)
{
    srand(1);
    for (int i = 0; i < 20000; i++)
    {
        int v[8];
        for (int k = 0; k < 8; k++) v[k] = rand() % 12 - 2;
        SAME(ps5_SDL_HasIntersection((void *)v, (void *)(v + 4)), SDL_HasIntersection((void *)v, (void *)(v + 4)), "HasIntersection %d", i);
    }
    SDL_Rect r = {0, 0, 4, 4};
    SAME(ps5_SDL_HasIntersection(NULL, (void *)&r), SDL_HasIntersection(NULL, &r), "HasIntersection with NULL");
}

static void surfaces(void)
{
    static const uint32_t masks[][5] = {{32, 0xff0000, 0xff00, 0xff, 0xff000000}, {32, 0xff, 0xff00, 0xff0000, 0xff000000}, {32, 0xff0000, 0xff00, 0xff, 0},
                                        {32, 0xff000000, 0xff0000, 0xff00, 0xff}, {24, 0xff, 0xff00, 0xff0000, 0}, {24, 0xff0000, 0xff00, 0xff, 0}};
    static uint32_t pixels[64];
    int made = 0;
    for (unsigned i = 0; i < sizeof(masks) / sizeof(masks[0]); i++)
    {
        const uint32_t *m = masks[i];
        struct linux_sdl_surface *a = ps5_SDL_CreateRGBSurfaceFrom(pixels, 8, 8, (int)m[0], 32, m[1], m[2], m[3], m[4]);
        SDL_Surface *b = SDL_CreateRGBSurfaceFrom(pixels, 8, 8, (int)m[0], 32, m[1], m[2], m[3], m[4]);
        if (!a) { printf("  refused by ours only: %u bits, masks %#x %#x %#x %#x\n", m[0], m[1], m[2], m[3], m[4]); SDL_FreeSurface(b); continue; }
        made++;
        SDL_Surface *c = (void *)a;    /* same layout, see layout.c */
#define F(x) SAME(c->x, b->x, "surface %u " #x, i);
        F(flags) F(w) F(h) F(pitch) F(refcount) F(locked) F(clip_rect.w) F(clip_rect.h) F(format->format) F(format->BitsPerPixel) F(format->BytesPerPixel)
        F(format->Rmask) F(format->Gmask) F(format->Bmask) F(format->Amask) F(format->Rloss) F(format->Gloss) F(format->Bloss) F(format->Aloss)
        F(format->Rshift) F(format->Gshift) F(format->Bshift) F(format->Ashift)
        F(pixels == pixels) F(format->palette == NULL)
        ps5_SDL_FreeSurface(a); SDL_FreeSurface(b);
    }
    SAME(made >= 4, 1, "surfaces made");
    ps5_SDL_FreeSurface(NULL); SDL_FreeSurface(NULL);
}

static void clipboard(void)
{
    static const char *const texts[] = {"abc", "", "gr\u00fcn \U0001f600", NULL};
    for (int i = -1; i < 4; i++)
    {
        if (i >= 0) SAME(ps5_SDL_SetClipboardText(texts[i]), SDL_SetClipboardText(texts[i]), "SetClipboardText %d", i);
        char *a = ps5_SDL_GetClipboardText(), *b = SDL_GetClipboardText();
        SAME(a != NULL, b != NULL, "clipboard %d", i);
        if (a && b) SAME(strcmp(a, b), 0, "clipboard text %d", i);
        ps5_SDL_free(a); SDL_free(b);
    }
}

/* --- events: both get the same calls and the same pushed events, and write down what the client sees --- */
struct story { char text[6000]; };
static struct story ours, real;
static void tell(struct story *s, const char *format, ...)
{
    va_list args; size_t n = strlen(s->text);
    va_start(args, format); vsnprintf(s->text + n, sizeof(s->text) - n, format, args); va_end(args);
}
static int keep = 1;
static int filter(void *who, SDL_Event *e)
{
    if (e->type == SDL_WINDOWEVENT) tell(who, " filter:window%d", e->window.event); else tell(who, " filter:%x", e->type);
    return e->type != SDL_USEREVENT + 5 && keep;
}
static int watch(void *who, SDL_Event *e) { tell(who, " watch:%x", e->type); return 0; }
static int recorder(const SDL_Event *e) { return e->type == SDL_AUDIODEVICEADDED && e->adevice.iscapture; }   /* ours has none */
static void drain(void)
{
    SDL_Event a, b;
    while (ps5_SDL_PollEvent((void *)&a)) if (a.type == SDL_WINDOWEVENT) tell(&ours, " window%d/%d/%d@%u", a.window.event, a.window.data1, a.window.data2, a.window.windowID); else tell(&ours, " %x", a.type);
    while (SDL_PollEvent(&b)) if (recorder(&b)) continue; else if (b.type == SDL_WINDOWEVENT) tell(&real, " window%d/%d/%d@%u", b.window.event, b.window.data1, b.window.data2, b.window.windowID); else tell(&real, " %x", b.type);
}
static void push(uint32_t type)
{
    SDL_Event a = {0}, b = {0};
    a.type = b.type = type;
    /* sdl_push is what our device events go through; SDL's own go through SDL_PushEvent as well */
    int x = sdl_push((void *)&a), y = SDL_PushEvent(&b);
    SAME(x > 0, y > 0, "push %#x", type);
}
static void told(const char *what)
{
    checks++;
    if (strcmp(ours.text, real.text)) { failures++; printf("FAIL %s\n  ours:%s\n  SDL: %s\n", what, ours.text, real.text); }
    ours.text[0] = real.text[0] = 0;
}

static void event_rules(void)
{
    static const uint32_t types[] = {SDL_QUIT, SDL_WINDOWEVENT, SDL_SYSWMEVENT, SDL_KEYDOWN, SDL_TEXTINPUT, SDL_TEXTEDITING, SDL_MOUSEMOTION, SDL_JOYAXISMOTION, SDL_DROPFILE, SDL_USEREVENT};
    for (unsigned i = 0; i < 10; i++) SAME(ps5_SDL_EventState(types[i], SDL_QUERY), SDL_EventState(types[i], SDL_QUERY), "EventState %#x", types[i]);
    ps5_SDL_StopTextInput(); SDL_StopTextInput();
    SAME(ps5_SDL_EventState(SDL_TEXTINPUT, SDL_QUERY), SDL_EventState(SDL_TEXTINPUT, SDL_QUERY), "EventState after StopTextInput");
    ps5_SDL_StartTextInput(); SDL_StartTextInput();
    SAME(ps5_SDL_EventState(SDL_TEXTINPUT, SDL_QUERY), SDL_EventState(SDL_TEXTINPUT, SDL_QUERY), "EventState after StartTextInput");
    drain(); ours.text[0] = real.text[0] = 0;

    push(SDL_USEREVENT); push(SDL_USEREVENT + 1); drain(); told("order");
    ps5_SDL_AddEventWatch((linux_sdl_event_filter)watch, &ours); SDL_AddEventWatch(watch, &real);
    push(SDL_USEREVENT); told("watch at once"); drain(); told("watch, then the queue");
    push(SDL_USEREVENT + 2);
    ps5_SDL_SetEventFilter((linux_sdl_event_filter)filter, &ours); SDL_SetEventFilter(filter, &real);
    drain(); told("a new filter empties the queue");
    push(SDL_USEREVENT); push(SDL_USEREVENT + 5); drain(); told("filter before watch, refused events reach nobody");
    SAME(ps5_SDL_EventState(SDL_QUIT, SDL_IGNORE), SDL_EventState(SDL_QUIT, SDL_IGNORE), "EventState QUIT off");
    SAME(ps5_SDL_EventState(SDL_QUIT, SDL_QUERY), SDL_EventState(SDL_QUIT, SDL_QUERY), "EventState QUIT");
    push(SDL_USEREVENT + 6); ps5_SDL_EventState(SDL_USEREVENT + 6, 0); SDL_EventState(SDL_USEREVENT + 6, 0); drain(); told("switching a type off flushes it");
    ps5_SDL_SetEventFilter(NULL, NULL); SDL_SetEventFilter(NULL, NULL);
    ps5_SDL_EventState(SDL_QUIT, 1); SDL_EventState(SDL_QUIT, 1);
}

static void windows(void)
{
    /* The dummy driver has no OpenGL and no window manager: the same calls without the OpenGL flag. */
    uint32_t flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE;
    struct sdl_window *a = ps5_SDL_CreateWindow("x", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1920, 1080, flags);
    SDL_Window *b = SDL_CreateWindow("x", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1920, 1080, flags);
    SAME(a != NULL, b != NULL, "CreateWindow");
    if (!a || !b) return;
    drain(); printf("  hidden window, ours:%s | SDL dummy:%s\n", ours.text, real.text); told("events of a hidden window");
    SAME(ps5_SDL_GetKeyboardFocus() == a, SDL_GetKeyboardFocus() == b, "focus while hidden");
    ps5_SDL_ShowWindow(a); SDL_ShowWindow(b);
    drain(); printf("  after ShowWindow, ours:%s | SDL dummy:%s\n", ours.text, real.text);
    /* A window manager adds the rest (exposed, size, focus, enter): checked from the source of SDL's X11 driver in events_test. */
    char first[40]; snprintf(first, sizeof(first), " window%d/0/0@1", SDL_WINDOWEVENT_SHOWN);
    SAME(strncmp(strstr(ours.text, " window") ? strstr(ours.text, " window") : "", first, strlen(first)), strncmp(strstr(real.text, " window") ? strstr(real.text, " window") : "", first, strlen(first)), "first event is SHOWN");
    ours.text[0] = real.text[0] = 0;
    ps5_SDL_ShowWindow(a); SDL_ShowWindow(b); drain(); told("ShowWindow twice");
    int w = 0, h = 0, x = 0, y = 0;
    ps5_SDL_GetWindowSize(a, &w, &h); SDL_GetWindowSize(b, &x, &y); SAME(w, x, "width"); SAME(h, y, "height");
    SAME(ps5_SDL_GetWindowDisplayIndex(a), SDL_GetWindowDisplayIndex(b), "GetWindowDisplayIndex");
    SAME(ps5_SDL_GetWindowDisplayIndex(NULL), SDL_GetWindowDisplayIndex(NULL), "GetWindowDisplayIndex of NULL");
    SAME(ps5_SDL_SetWindowFullscreen(a, 0), SDL_SetWindowFullscreen(b, 0), "SetWindowFullscreen(0)"); drain(); told("SetWindowFullscreen(0)");
    ps5_SDL_SetWindowMinimumSize(a, 640, 480); SDL_SetWindowMinimumSize(b, 640, 480); drain(); told("SetWindowMinimumSize");
    struct linux_sdl_display_mode m; SDL_DisplayMode n;
    SAME(ps5_SDL_GetCurrentDisplayMode(0, &m), SDL_GetCurrentDisplayMode(0, &n), "GetCurrentDisplayMode"); SAME(m.format, n.format, "display format");
    SAME(ps5_SDL_GetCurrentDisplayMode(3, &m), SDL_GetCurrentDisplayMode(3, &n), "GetCurrentDisplayMode(3)");
    SAME(ps5_SDL_GetDisplayBounds(-1, NULL), SDL_GetDisplayBounds(-1, NULL), "GetDisplayBounds(-1)");
    SAME(ps5_SDL_GetNumVideoDisplays(), SDL_GetNumVideoDisplays(), "GetNumVideoDisplays");
    ps5_SDL_DestroyWindow(a); SDL_DestroyWindow(b);
    SAME(ps5_SDL_GetKeyboardFocus() != NULL, SDL_GetKeyboardFocus() != NULL, "focus without a window");
    /* Ours had the focus and the pointer and loses them (as in SDL_DestroyWindow); the dummy window never had them. */
    drain(); ours.text[0] = real.text[0] = 0;
}

static void SDLCALL silent(void *data, Uint8 *stream, int bytes) { (void)data; memset(stream, 0, (size_t)bytes); }
static void sound(void)
{
    static const struct { int freq; uint16_t format; uint8_t channels; uint16_t samples; } wants[] = {{44100, AUDIO_S16LSB, 2, 1024}, {48000, AUDIO_F32LSB, 2, 512}, {22050, AUDIO_S16LSB, 1, 0},
        {44100, AUDIO_S16LSB, 2, 0}, {44100, 0, 0, 1024}, {48000, AUDIO_S16LSB, 2, 0}};
    SAME(ps5_SDL_InitSubSystem(SDL_INIT_AUDIO), SDL_InitSubSystem(SDL_INIT_AUDIO), "InitSubSystem(audio)");
    drain(); printf("  after audio init, ours:%s | SDL:%s\n", ours.text, real.text); told("events after audio init");
    for (unsigned i = 0; i < sizeof(wants) / sizeof(wants[0]); i++)
    {
        SDL_AudioSpec want = {.freq = wants[i].freq, .format = wants[i].format, .channels = wants[i].channels, .samples = wants[i].samples, .callback = silent}, a, b;
        uint32_t x = ps5_SDL_OpenAudioDevice(NULL, 0, (void *)&want, (void *)&a, 0), y = SDL_OpenAudioDevice(NULL, 0, &want, &b, 0);
        SAME(x, y, "audio device id %u", i);
        if (!x || !y) continue;
#define G(f) SAME(a.f, b.f, "audio spec %u " #f, i);
        G(freq) G(format) G(channels) G(samples) G(size) G(silence)
        ps5_SDL_CloseAudioDevice(x); SDL_CloseAudioDevice(y);
    }
    ps5_SDL_QuitSubSystem(SDL_INIT_AUDIO); SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

int main(void)
{
    setenv("SDL_VIDEODRIVER", "dummy", 1); setenv("SDL_AUDIODRIVER", "dummy", 1);
    SDL_version v; SDL_GetVersion(&v);
    printf("  bundled SDL %d.%d.%d\n", v.major, v.minor, v.patch);
    if (v.major != 2 || v.minor || v.patch != 10) { puts("FAIL sdl compare: not the client's SDL"); return 1; }
    fake_start(); fake_fast = 0;
    SAME(ps5_SDL_Init(0), SDL_Init(0), "Init(0)");
    SAME(ps5_SDL_NumJoysticks(), SDL_NumJoysticks(), "NumJoysticks");
    SAME(ps5_SDL_Init(SDL_INIT_VIDEO), SDL_Init(SDL_INIT_VIDEO), "Init(VIDEO)");
    if (strcmp(SDL_GetCurrentVideoDriver(), "dummy")) { puts("FAIL sdl compare: not the dummy driver"); return 1; }
    drain(); printf("  after Init, ours:%s | SDL:%s\n", ours.text, real.text); told("events after Init");
    int x = -1, y = -1, p = -1, q = -1;
    SAME(ps5_SDL_GetMouseState(&x, &y), SDL_GetMouseState(&p, &q), "GetMouseState");
    for (int s = -1; s < 2; s++) SAME(ps5_SDL_JoystickEventState(s), SDL_JoystickEventState(s), "JoystickEventState(%d)", s);
    keys(); rectangles(); surfaces(); clipboard(); windows(); sound(); event_rules();
    SDL_Quit(); ps5_SDL_Quit();
    char command[300]; snprintf(command, sizeof(command), "rm -r '%s'", fake_dir); if (system(command)) failures++;
    printf("  %d comparisons\n", checks);
    if (!failures) puts("ok   sdl compared with the client's own SDL 2.0.10");
    return failures != 0;
}
