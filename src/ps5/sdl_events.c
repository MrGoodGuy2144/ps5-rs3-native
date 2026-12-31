/* Event queue, filter and watches, and the keyboard and mouse state behind them, with the rules of SDL 2.0.10 on X11
 * (src/events, src/video/x11 of SDL, zlib licence). All of it runs on the thread that calls SDL_PollEvent, so the
 * client's callbacks are only ever called from its own thread.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <pthread.h>
#include <string.h>
#include "sdl_local.h"

#define QUEUE_SIZE 4096u
#define MAX_WATCHES 16
#define REPEAT_DELAY_US 500000u    /* as a Linux desktop repeats a held key */
#define REPEAT_INTERVAL_US 33000u
#define DOUBLE_CLICK_MS 500u
#define DOUBLE_CLICK_RADIUS 32

typedef union linux_sdl_event event_t;

/* Recursive: callbacks may call SDL again. */
static pthread_mutex_t lock;
static pthread_once_t lock_once = PTHREAD_ONCE_INIT;
static event_t queue[QUEUE_SIZE];
static unsigned first, count;
static uint8_t disabled[0x10000 / 8];
static struct { linux_sdl_event_filter call; void *data; } filter, watches[MAX_WATCHES];
static int watch_count;

struct sdl_window *sdl_main_window;
static int system_focus = 1;

static uint8_t keys[LINUX_SDL_NUM_SCANCODES];
static uint16_t mods = LINUX_KMOD_NUM;
static uint32_t repeat_key;
static uint64_t repeat_at;

static int mouse_x, mouse_y, mouse_inside, wheel_x, wheel_y;
static uint32_t mouse_buttons;
static struct { uint32_t at; int x, y; uint8_t clicks; } click[LINUX_SDL_BUTTON_X2 + 1];

static void make_lock(void)
{
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&lock, &attr);
    pthread_mutexattr_destroy(&attr);
}
static void enter(void) { pthread_once(&lock_once, make_lock); pthread_mutex_lock(&lock); }
static void leave(void) { pthread_mutex_unlock(&lock); }

static uint32_t ticks(void)
{
    static uint64_t start;
    uint64_t now = con_time_us();
    if (!start) start = now;
    return (uint32_t)((now - start) / 1000);
}

/* --- queue --------------------------------------------------------------------------------------------------- */
static int is_disabled(uint32_t type) { return disabled[(type & 0xffff) / 8] >> (type & 7) & 1; }

/* Removes waiting events of a type; window events only of this window and kind. */
static void drop(uint32_t type, uint32_t window, int kind)
{
    unsigned kept = 0;
    for (unsigned i = 0; i < count; i++)
    {
        event_t e = queue[(first + i) % QUEUE_SIZE];
        if (e.type == type && (!window || (e.window.windowID == window && e.window.event == kind))) continue;
        queue[(first + kept++) % QUEUE_SIZE] = e;
    }
    count = kept;
}

int sdl_push(event_t *event)
{
    if (is_disabled(event->type)) return 0;
    enter();
    event->common.timestamp = ticks();
    if (filter.call && !filter.call(filter.data, event)) { leave(); return 0; }
    int calls = watch_count;       /* a watch added by a watch waits for the next event */
    for (int i = 0; i < calls; i++) watches[i].call(watches[i].data, event);
    int result = -1;
    if (count < QUEUE_SIZE)
    {
        queue[(first + count++) % QUEUE_SIZE] = *event;
        result = 1;
    }
    else sdl_refuse("event queue full, event lost");
    leave();
    return result;
}

void ps5_SDL_SetEventFilter(linux_sdl_event_filter call, void *data)
{
    enter();
    filter.call = call;
    filter.data = data;
    first = count = 0;             /* SDL discards what waits */
    leave();
}

void ps5_SDL_AddEventWatch(linux_sdl_event_filter call, void *data)
{
    enter();
    if (call && watch_count < MAX_WATCHES)
    {
        watches[watch_count].call = call;
        watches[watch_count++].data = data;
    }
    else sdl_refuse("SDL_AddEventWatch: no room");
    leave();
}

uint8_t ps5_SDL_EventState(uint32_t type, int state)
{
    enter();
    type &= 0xffff;
    int was = !is_disabled(type);
    if (state == 0 && was)
    {
        disabled[type / 8] |= (uint8_t)(1u << (type & 7));
        drop(type, 0, 0);
    }
    else if (state == 1 && !was) disabled[type / 8] &= (uint8_t)~(1u << (type & 7));
    leave();
    return (uint8_t)was;
}

void sdl_events_reset(void)
{
    enter();
    first = count = 0;
    memset(disabled, 0, sizeof(disabled));
    ps5_SDL_EventState(LINUX_SDL_TEXTINPUT, 0);
    ps5_SDL_EventState(LINUX_SDL_TEXTEDITING, 0);
    ps5_SDL_EventState(LINUX_SDL_SYSWMEVENT, 0);
    watch_count = 0;
    memset(&filter, 0, sizeof(filter));
    leave();
}

/* --- windows ------------------------------------------------------------------------------------------------- */
void sdl_window_event(struct sdl_window *w, int kind, int data1, int data2)
{
    event_t e = {.window = {.type = LINUX_SDL_WINDOWEVENT, .windowID = w->id, .event = (uint8_t)kind, .data1 = data1, .data2 = data2}};
    enter();
    /* Only the newest size and expose event matters. */
    if (kind == LINUX_SDL_WINDOWEVENT_SIZE_CHANGED)
    {
        drop(LINUX_SDL_WINDOWEVENT, w->id, LINUX_SDL_WINDOWEVENT_SIZE_CHANGED);
        drop(LINUX_SDL_WINDOWEVENT, w->id, LINUX_SDL_WINDOWEVENT_RESIZED);
    }
    if (kind == LINUX_SDL_WINDOWEVENT_EXPOSED) drop(LINUX_SDL_WINDOWEVENT, w->id, kind);
    sdl_push(&e);
    leave();
}

static void send_size(struct sdl_window *w)
{
    sdl_window_event(w, LINUX_SDL_WINDOWEVENT_SIZE_CHANGED, w->w, w->h);
    sdl_window_event(w, LINUX_SDL_WINDOWEVENT_RESIZED, w->w, w->h);
}

/* --- keyboard ------------------------------------------------------------------------------------------------ */
static uint16_t modifier(uint32_t scancode)
{
    static const uint16_t bits[8] = {LINUX_KMOD_LCTRL, LINUX_KMOD_LSHIFT, LINUX_KMOD_LALT, LINUX_KMOD_LGUI,
                                     LINUX_KMOD_RCTRL, LINUX_KMOD_RSHIFT, LINUX_KMOD_RALT, LINUX_KMOD_RGUI};
    return scancode >= 0xe0 && scancode < 0xe8 ? bits[scancode - 0xe0] : 0;
}

static void send_key(uint32_t scancode, int down)
{
    int was = keys[scancode];
    if (!down && !was) return;
    keys[scancode] = (uint8_t)down;
    if (!down) mods &= (uint16_t)~modifier(scancode);
    else if (scancode == 0x53) mods ^= LINUX_KMOD_NUM;
    else if (scancode == 0x39) mods ^= LINUX_KMOD_CAPS;
    else mods |= modifier(scancode);
    event_t e = {.key = {.type = down ? LINUX_SDL_KEYDOWN : LINUX_SDL_KEYUP, .state = (uint8_t)down, .repeat = down && was,
                         .windowID = sdl_main_window && sdl_main_window->focused ? sdl_main_window->id : 0,
                         .keysym = {.scancode = (int32_t)scancode, .sym = sdl_keymap[scancode], .mod = mods}}};
    sdl_push(&e);
}

static void send_text(const char *text)
{
    if ((uint8_t)*text < ' ' || *text == 127) return;
    event_t e = {.text = {.type = LINUX_SDL_TEXTINPUT,
                          .windowID = sdl_main_window && sdl_main_window->focused ? sdl_main_window->id : 0}};
    strncpy(e.text.text, text, sizeof(e.text.text) - 1);
    sdl_push(&e);
}

/* What a US keyboard types on Linux; 0 for nothing. */
static char typed(uint32_t scancode)
{
    static const char plain[] = "1234567890\n\033\b\t -=[]\\\\;'`,./", shifted[] = "!@#$%^&*()\n\033\b\t _+{}||:\"~<>?";
    static const char pad[] = "/*-+\n1234567890.";
    int shift = !!(mods & (LINUX_KMOD_LSHIFT | LINUX_KMOD_RSHIFT));
    char c = 0;
    if (scancode >= 4 && scancode <= 29) c = (char)((shift != !!(mods & LINUX_KMOD_CAPS) ? 'A' : 'a') + (int)scancode - 4);
    else if (scancode >= 30 && scancode <= 56) c = (shift ? shifted : plain)[scancode - 30];
    else if (scancode == 100) c = shift ? '>' : '<';
    else if (scancode == 103) c = '=';
    else if (scancode >= 84 && scancode <= 99 && (scancode < 89 || (!!(mods & LINUX_KMOD_NUM) && !shift))) c = pad[scancode - 84];
    /* With Ctrl, X11 turns most characters into control characters, which SDL does not send. */
    if ((mods & (LINUX_KMOD_LCTRL | LINUX_KMOD_RCTRL)) && (c >= '@' || c == ' ' || (c >= '2' && c <= '8') || c == '/')) c = 0;
    return c >= ' ' ? c : 0;
}

static void press(uint32_t scancode)
{
    char text[2] = {0};
    send_key(scancode, 1);
    text[0] = typed(scancode);
    send_text(text);
}

static void key(uint32_t usage, int down)
{
    if (usage < 4 || usage >= 0xe8) return;
    if (usage == 0x32) usage = 0x31;       /* the ISO key next to Enter: SDL on Linux calls it backslash */
    if (down)
    {
        if (keys[usage]) return;           /* a second device holds it already */
        press(usage);
        if (!modifier(usage) && usage != 0x39 && usage != 0x53)
        {
            repeat_key = usage;
            repeat_at = con_time_us() + REPEAT_DELAY_US;
        }
    }
    else
    {
        if (repeat_key == usage) repeat_key = 0;
        send_key(usage, 0);
    }
}

static void release_keys(void)
{
    repeat_key = 0;
    for (uint32_t i = 0; i < LINUX_SDL_NUM_SCANCODES; i++) if (keys[i]) send_key(i, 0);
}

static void set_focus(struct sdl_window *w, int focused)
{
    if (w->focused == focused) return;
    if (!focused) release_keys();
    w->focused = focused;
    sdl_window_event(w, focused ? LINUX_SDL_WINDOWEVENT_FOCUS_GAINED : LINUX_SDL_WINDOWEVENT_FOCUS_LOST, 0, 0);
}

struct sdl_window *ps5_SDL_GetKeyboardFocus(void) { return sdl_main_window && sdl_main_window->focused ? sdl_main_window : NULL; }

void ps5_SDL_StartTextInput(void)
{
    ps5_SDL_EventState(LINUX_SDL_TEXTINPUT, 1);
    ps5_SDL_EventState(LINUX_SDL_TEXTEDITING, 1);
}
void ps5_SDL_StopTextInput(void)
{
    ps5_SDL_EventState(LINUX_SDL_TEXTINPUT, 0);
    ps5_SDL_EventState(LINUX_SDL_TEXTEDITING, 0);
}

/* --- mouse --------------------------------------------------------------------------------------------------- */
static void move(int x, int y, int entering)
{
    int dx = x - mouse_x, dy = y - mouse_y;
    mouse_x = x;
    mouse_y = y;
    if (!mouse_inside || (!dx && !dy && !entering)) return;
    event_t e = {.motion = {.type = LINUX_SDL_MOUSEMOTION, .windowID = sdl_main_window->id, .state = mouse_buttons,
                            .x = x, .y = y, .xrel = entering ? 0 : dx, .yrel = entering ? 0 : dy}};
    sdl_push(&e);
}

static void button(uint32_t code, int down)
{
    int b = code == MOUSE_LEFT ? LINUX_SDL_BUTTON_LEFT : code == MOUSE_RIGHT ? LINUX_SDL_BUTTON_RIGHT :
            code == MOUSE_MIDDLE ? LINUX_SDL_BUTTON_MIDDLE : code == MOUSE_X1 ? LINUX_SDL_BUTTON_X1 :
            code == MOUSE_X2 ? LINUX_SDL_BUTTON_X2 : 0;
    uint32_t bit = b ? 1u << (b - 1) : 0;
    if (!b || !!(mouse_buttons & bit) == !!down) return;
    mouse_buttons ^= bit;
    if (down)
    {
        uint32_t now = ticks();
        int dx = mouse_x - click[b].x, dy = mouse_y - click[b].y;
        if (now - click[b].at >= DOUBLE_CLICK_MS || dx > DOUBLE_CLICK_RADIUS || dx < -DOUBLE_CLICK_RADIUS ||
            dy > DOUBLE_CLICK_RADIUS || dy < -DOUBLE_CLICK_RADIUS) click[b].clicks = 0;
        click[b].at = now;
        click[b].x = mouse_x;
        click[b].y = mouse_y;
        if (click[b].clicks < 255) click[b].clicks++;
    }
    event_t e = {.button = {.type = down ? LINUX_SDL_MOUSEBUTTONDOWN : LINUX_SDL_MOUSEBUTTONUP, .windowID = sdl_main_window->id,
                            .button = (uint8_t)b, .state = (uint8_t)!!down, .clicks = click[b].clicks, .x = mouse_x, .y = mouse_y}};
    sdl_push(&e);
}

static void release_buttons(void)
{
    for (uint32_t code = MOUSE_LEFT; code <= MOUSE_X2; code <<= 1) button(code, 0);
}

static void wheel(int x, int y)
{
    wheel_x += x;
    wheel_y += y;
    int sx = wheel_x / 120, sy = wheel_y / 120;
    wheel_x -= sx * 120;
    wheel_y -= sy * 120;
    if (!sx && !sy) return;
    event_t e = {.wheel = {.type = LINUX_SDL_MOUSEWHEEL, .windowID = sdl_main_window->id,
                           .x = -sx, .y = sy}};     /* SDL 2.0.10 on X11 counts left as positive */
    sdl_push(&e);
}

uint32_t ps5_SDL_GetMouseState(int *x, int *y)
{
    if (x) *x = mouse_x;
    if (y) *y = mouse_y;
    return mouse_buttons;
}

/* --- pump ---------------------------------------------------------------------------------------------------- */
/* What a window manager does after SDL_ShowWindow. */
static void greet(struct sdl_window *w)
{
    w->greet = 0;
    sdl_window_event(w, LINUX_SDL_WINDOWEVENT_EXPOSED, 0, 0);
    if (w != sdl_main_window) return;
    send_size(w);
    if (system_focus) set_focus(w, 1);
    sdl_window_event(w, LINUX_SDL_WINDOWEVENT_ENTER, 0, 0);
    mouse_inside = 1;
    sdl_input_pointer(&mouse_x, &mouse_y);
    move(mouse_x, mouse_y, 1);
}

static void handle(const struct sdl_raw *raw)
{
    struct sdl_window *w = sdl_main_window;
    if (raw->kind == RAW_FOCUS) system_focus = raw->down;
    if (raw->kind == RAW_SIZE && w && (w->w != raw->x || w->h != raw->y))
    {
        w->w = raw->x;
        w->h = raw->y;
        if (mouse_inside)
        {
            send_size(w);
            sdl_window_event(w, LINUX_SDL_WINDOWEVENT_EXPOSED, 0, 0);
            /* The device thread has moved the pointer to the same place of the new size. */
            int x, y;
            sdl_input_pointer(&x, &y);
            move(x, y, 0);
        }
        return;
    }
    if (!w || !mouse_inside) return;       /* nobody to tell yet */
    switch (raw->kind)
    {
    case RAW_MOVE: move(raw->x, raw->y, 0); break;
    case RAW_BUTTON: button(raw->code, raw->down); break;
    case RAW_WHEEL: wheel(raw->x, raw->y); break;
    case RAW_KEY: key(raw->code, raw->down); break;
    case RAW_TEXT: send_text(raw->text); break;
    case RAW_FOCUS: set_focus(w, raw->down); break;
    case RAW_RESET: release_keys(); release_buttons(); break;
    case RAW_QUIT:
    {
        event_t quit = {.common = {.type = LINUX_SDL_QUIT}};
        sdl_window_event(w, LINUX_SDL_WINDOWEVENT_CLOSE, 0, 0);
        sdl_push(&quit);
        break;
    }
    case RAW_SIZE: break;
    }
}

static void pump(void)
{
    struct sdl_raw raw;
    for (struct sdl_window *w = sdl_next_window(NULL); w; w = sdl_next_window(w)) if (w->greet) greet(w);
    /* Leave room in the queue: what does not fit waits in the device queue. */
    while (count < QUEUE_SIZE / 2 && sdl_input_next(&raw)) handle(&raw);
    if (repeat_key && con_time_us() >= repeat_at)
    {
        press(repeat_key);
        repeat_at = con_time_us() + REPEAT_INTERVAL_US;    /* a slow client gets fewer, never a burst */
    }
}

void sdl_window_gone(struct sdl_window *w)
{
    if (w != sdl_main_window) return;
    if (mouse_inside) release_buttons();
    set_focus(w, 0);
    if (mouse_inside) sdl_window_event(w, LINUX_SDL_WINDOWEVENT_LEAVE, 0, 0);
    mouse_inside = 0;
    sdl_main_window = NULL;
}

int ps5_SDL_PollEvent(event_t *event)
{
    enter();
    if (sdl_was_init(LINUX_SDL_INIT_VIDEO)) pump();
    int any = count != 0;
    if (any && event)
    {
        *event = queue[first];
        first = (first + 1) % QUEUE_SIZE;
        count--;
    }
    leave();
    return any;
}
