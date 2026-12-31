// SPDX-License-Identifier: GPL-3.0-or-later
/* A Linux program with the client's SDL functions, all of them. For 30 seconds it prints every event and plays a soft
 * tone (2 s on, 1 s silent, five times). Needs only write() and usleep() besides SDL.
 * With an argument: 2 seconds, and what the dummy drivers of the real SDL cannot do is no error. */
#define SDL_VIDEO_DRIVER_X11 1
#include <SDL.h>
#include <SDL_syswm.h>
#include <unistd.h>

static int bad, events, watched, filtered;
static volatile int frames, callbacks;     /* counted in the audio callback: also the clock of this program */

/* --- output without stdio: line("x", 5, " y ", 7, NULL) would need varargs, so one item at a time --- */
static char out[400];
static int used;
static void text(const char *s) { while (*s && used < 398) out[used++] = *s++; }
static void number(long long v)
{
    char d[24]; int n = 0; unsigned long long u = v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v;
    do d[n++] = (char)('0' + u % 10); while (u /= 10);
    if (v < 0) d[n++] = '-';
    text(" ");
    while (n && used < 398) out[used++] = d[--n];
}
static void end(void) { out[used++] = '\n'; if (write(1, out, (size_t)used) != used) bad++; used = 0; }
static void need(int good, const char *what) { if (!good) { bad++; text("BAD "); text(what); end(); } }
static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

/* A sine from a turning pointer, so that no libm is needed; the level glides, so that starts and ends are soft. */
static void SDLCALL tone(void *data, Uint8 *stream, int bytes)
{
    static double c = 1, s = 0, level = 0;
    const double turn_c = 0.99803566, turn_s = 0.06264832;      /* 440 Hz at 44100 */
    Sint16 *p = (Sint16 *)(void *)stream;
    int want_on = (frames / 44100) % 3 < 2;
    for (int i = 0; i < bytes / 4; i++)
    {
        double n = c * turn_c - s * turn_s; s = s * turn_c + c * turn_s; c = n;
        double fix = 1.5 - 0.5 * (c * c + s * s); c *= fix; s *= fix;
        level += ((want_on ? 2500.0 : 0.0) - level) * 0.001;
        p[2 * i] = p[2 * i + 1] = (Sint16)(s * level);
    }
    frames += bytes / 4;
    callbacks++;
    (void)data;
}
static int SDLCALL watch(void *data, SDL_Event *e) { (void)e; (*(int *)data)++; return 0; }
static int SDLCALL filter(void *data, SDL_Event *e) { (void)e; (*(int *)data)++; return 1; }

static void show(const SDL_Event *e)
{
    static int moves;
    events++;
    if (e->type == SDL_MOUSEMOTION && moves++ % 25) return;     /* the pointer moves up to 250 times a second */
    number(frames / 44); text(" ms:");
    switch (e->type)
    {
    case SDL_WINDOWEVENT: text(" window event"); number(e->window.event); number(e->window.data1); number(e->window.data2); break;
    case SDL_KEYDOWN: case SDL_KEYUP: text(e->type == SDL_KEYDOWN ? " key down, scancode" : " key up, scancode"); number(e->key.keysym.scancode);
        text(" sym"); number(e->key.keysym.sym); text(" mod"); number(e->key.keysym.mod); if (e->key.repeat) text(" repeat"); break;
    case SDL_TEXTINPUT: text(" text "); text(e->text.text); break;
    case SDL_MOUSEMOTION: text(" pointer at"); number(e->motion.x); number(e->motion.y); break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: text(e->type == SDL_MOUSEBUTTONDOWN ? " button down" : " button up"); number(e->button.button);
        text(" clicks"); number(e->button.clicks); break;
    case SDL_MOUSEWHEEL: text(" wheel"); number(e->wheel.x); number(e->wheel.y); break;
    default: text(" event type"); number(e->type);
    }
    end();
}

int main(int argc, char **argv)
{
    int full = argc < 2, w = 0, h = 0, x = 0, y = 0, seconds = full ? 30 : 2;
    (void)argv;
    need(!SDL_Init(0) && !SDL_Init(SDL_INIT_VIDEO), "init");
    SDL_DisplayMode mode = {0}; SDL_Rect area = {0};
    need(SDL_GetNumVideoDisplays() == 1 && !SDL_GetCurrentDisplayMode(0, &mode) && !SDL_GetDisplayBounds(0, &area) && area.w == mode.w, "display");
    text("display"); number(mode.w); number(mode.h); number(mode.refresh_rate); text(" Hz"); end();
    int gl = SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *win = SDL_CreateWindow("SDL test", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
    if (!win && !full) win = SDL_CreateWindow("SDL test", 0, 0, 1280, 720, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
    need(win != NULL, "window");
    if (!win) return 1;
    SDL_GLContext context = full ? SDL_GL_CreateContext(win) : NULL;
    if (full) need(!gl && context, "OpenGL context");
    if (context) SDL_GL_DeleteContext(context);
    SDL_SysWMinfo info; SDL_VERSION(&info.version);
    int known = SDL_GetWindowWMInfo(win, &info);
    if (full) need(known && info.subsystem == SDL_SYSWM_X11 && info.info.x11.display && info.info.x11.window, "X11 handles");
    static Uint32 pixels[32 * 32];
    for (int i = 0; i < 32 * 32; i++) pixels[i] = i % 32 < i / 32 ? 0xffff8000u : 0;
    SDL_Surface *picture = SDL_CreateRGBSurfaceFrom(pixels, 32, 32, 32, 128, 0xff0000, 0xff00, 0xff, 0xff000000);
    need(picture != NULL, "surface");
    SDL_SetWindowIcon(win, picture);
    SDL_Cursor *coloured = SDL_CreateColorCursor(picture, 1, 1), *arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
    if (full) need(coloured && arrow, "cursors");
    SDL_FreeSurface(picture);
    if (coloured) SDL_SetCursor(coloured);
    SDL_SetWindowMinimumSize(win, 640, 480);
    SDL_ShowWindow(win);
    SDL_RaiseWindow(win);
    need(!SDL_SetWindowFullscreen(win, 0) && SDL_GetWindowDisplayIndex(win) == 0, "window calls");
    SDL_AddEventWatch(watch, &watched);
    SDL_SetEventFilter(filter, &filtered);
    SDL_StopTextInput(); SDL_StartTextInput();
    need(SDL_EventState(SDL_TEXTINPUT, SDL_QUERY) == 1, "text input");
    need(SDL_JoystickEventState(SDL_ENABLE) == 1 && SDL_NumJoysticks() == 0 && !SDL_JoystickOpen(0), "no joysticks");
    need(!SDL_SetClipboardText("copied"), "copy");
    char *pasted = SDL_GetClipboardText(); need(pasted && same(pasted, "copied"), "paste"); SDL_free(pasted);
    SDL_Rect other = {1, 1, 2, 2}; need(SDL_HasIntersection(&area, &other), "rectangles");

    need(!SDL_InitSubSystem(SDL_INIT_AUDIO), "audio init");
    SDL_AudioSpec want = {.freq = 44100, .format = AUDIO_S16LSB, .channels = 2, .samples = 1024, .callback = tone}, got;
    SDL_AudioDeviceID sound = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
    need(sound && got.freq == 44100 && got.size == 4096, "audio device");
    usleep(200000);
    need(!callbacks, "sound starts paused");
    SDL_PauseAudioDevice(sound, 0);
    text("playing; use the controller, keyboard, mouse, L3 + R3 for the on-screen keyboard, the PS button"); end();
    int rounds = 0, focus = 0;
    for (; frames < 44100 * seconds && rounds < (seconds + 5) * 250; rounds++)
    {
        SDL_Event e;
        while (SDL_PollEvent(&e)) show(&e);
        focus |= SDL_GetKeyboardFocus() == win;
        usleep(4000);
    }
    need(frames >= 44100 * seconds, "the sound is too slow or stands still");
    SDL_PauseAudioDevice(sound, 1);
    int paused = callbacks; usleep(200000); need(paused == callbacks, "callback while paused");
    SDL_CloseAudioDevice(sound);
    Uint32 buttons = SDL_GetMouseState(&x, &y);
    SDL_GetWindowSize(win, &w, &h);
    text("window"); number(w); number(h); SDL_GetWindowPosition(win, &w, &h); text(" at"); number(w); number(h);
    text(" pointer"); number(x); number(y); text(" buttons"); number(buttons); end();
    text("events"); number(events); text(" watched"); number(watched); text(" filtered"); number(filtered); text(" callbacks"); number(callbacks);
    text(" rounds"); number(rounds); end();
    if (full) need(focus && watched >= events / 2, "focus or watch");
    if (arrow) SDL_SetCursor(arrow);
    SDL_FreeCursor(coloured); SDL_FreeCursor(arrow);
    SDL_DestroyWindow(win);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SDL_Quit();
    text(bad ? "sdl_window: FAILED" : "sdl_window: all good"); end();
    return bad != 0;
}
