/* The device thread: pad, USB mouse and keyboard, on-screen keyboard, game menu and PS menu become one queue that
 * SDL_PollEvent empties on the client's thread. Behaviour of the user's RS3 Wine app (runtime-input.c, pointer.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "sdl_local.h"
#include "sdl_menu.h"
#include "sdl_padmap.h"

#define QUEUE_SIZE 1024u
#define TICK_US 4000u
#define POINTER_IDLE_US 3000000u   /* a resting pointer is hidden: OLED */
#define AWAY_AFTER_US 250000u      /* the system must hold the pad this long before the focus is lost */
#define IME_SETTLE_US 500000u
#define SLEEP_GAP_US 3000000u      /* a pause between two rounds this long was rest mode */

static pthread_once_t setup_once = PTHREAD_ONCE_INIT;
static pthread_t thread;
static atomic_int running;

static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static struct sdl_raw queue[QUEUE_SIZE];
static unsigned first, count;

/* Only the device thread changes these. */
static struct padmap mapping;
static struct input_event pad = {.kind = INPUT_PAD, .lx = 128, .ly = 128, .rx = 128, .ry = 128};
static float pointer_x, pointer_y;
static int pad_taken, overlay_known, overlay;
static uint64_t away_since, ime_until, last_tick, overlay_at, moved_at;
static atomic_int away;

/* Shared with the drawing thread. */
static pthread_mutex_t menu_lock = PTHREAD_MUTEX_INITIALIZER;
static struct game_menu menu = {.settings = {.invert_x = 1, .window = GAME_MENU_WINDOW_DEFAULT}};
static struct padmap_profile profile;          /* as loaded; constant after setup */
static unsigned menu_change = 1, fps_change = 1, fps;
static char menu_path[256];
static atomic_int menu_can_show;
static atomic_uint output_size, pointer_at;    /* width or x << 16 | height or y */
static atomic_int pointer_awake;
static int refresh_rate;

static void push(const struct sdl_raw *raw)
{
    pthread_mutex_lock(&queue_lock);
    struct sdl_raw *last = count ? &queue[(first + count - 1) % QUEUE_SIZE] : NULL;
    if (last && last->kind == raw->kind && (raw->kind == RAW_MOVE || raw->kind == RAW_SIZE)) *last = *raw;
    else
    {
        if (count == QUEUE_SIZE)
        {
            /* The client has not looked for a long time. Forget everything, but keep no key or button down. */
            unsigned size = atomic_load(&output_size);
            queue[0] = (struct sdl_raw){.kind = RAW_RESET};
            queue[1] = (struct sdl_raw){.kind = RAW_FOCUS, .down = !atomic_load(&away)};
            queue[2] = (struct sdl_raw){.kind = RAW_SIZE, .x = (int)(size >> 16), .y = (int)(size & 0xffff)};
            first = 0;
            count = 3;
        }
        queue[(first + count++) % QUEUE_SIZE] = *raw;
    }
    pthread_mutex_unlock(&queue_lock);
}

int sdl_input_next(struct sdl_raw *out)
{
    pthread_mutex_lock(&queue_lock);
    int any = count != 0;
    if (any)
    {
        *out = queue[first];
        memset(&queue[first], 0, sizeof(queue[first]));    /* typed text does not stay in memory */
        first = (first + 1) % QUEUE_SIZE;
        count--;
    }
    pthread_mutex_unlock(&queue_lock);
    return any;
}

/* --- pointer ------------------------------------------------------------------------------------------------- */
static int window_width(void) { return (int)(atomic_load(&output_size) >> 16); }
static int window_height(void) { return (int)(atomic_load(&output_size) & 0xffff); }
float pointer_scale(void) { return (float)window_height() / 1080.0f; }

static void pointer_move_to(float x, float y)
{
    float right = (float)(window_width() - 1), bottom = (float)(window_height() - 1);
    pointer_x = x < 0 ? 0 : x > right ? right : x;
    pointer_y = y < 0 ? 0 : y > bottom ? bottom : y;
    unsigned at = (unsigned)pointer_x << 16 | (unsigned)pointer_y;
    if (atomic_exchange(&pointer_at, at) != at) moved_at = last_tick;
}
void pointer_position(int *x, int *y) { *x = (int)pointer_x; *y = (int)pointer_y; }
void pointer_set_position(int x, int y) { pointer_move_to((float)x, (float)y); }

int sdl_input_pointer(int *x, int *y)
{
    unsigned at = atomic_load(&pointer_at);
    *x = (int)(at >> 16);
    *y = (int)(at & 0xffff);
    return atomic_load(&pointer_awake);
}

/* --- on-screen keyboard -------------------------------------------------------------------------------------- */
static void push_key(unsigned usage, int down) { push(&(struct sdl_raw){.kind = RAW_KEY, .code = usage, .down = down}); }
static void tap_key(unsigned usage) { push_key(usage, 1); push_key(usage, 0); }

static unsigned utf8(uint32_t c, char *out)
{
    unsigned more = c < 0x80 ? 0 : c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    static const uint8_t lead[] = {0, 0xc0, 0xe0, 0xf0};
    out[0] = (char)(lead[more] | c >> (6 * more));
    for (unsigned i = 1; i <= more; i++) out[i] = (char)(0x80 | (c >> (6 * (more - i)) & 63));
    return more + 1;
}

static void type_edit(const struct ime_edit *edit)
{
    struct sdl_raw raw = {.kind = RAW_TEXT};
    unsigned used = 0;
    for (unsigned i = 0; i < edit->erase; i++) tap_key(0x2a);
    for (unsigned i = 0; i < edit->length; i++)
    {
        uint32_t c = edit->text[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < edit->length && edit->text[i + 1] >= 0xdc00 && edit->text[i + 1] < 0xe000)
            c = 0x10000 + ((c - 0xd800) << 10) + (edit->text[++i] - 0xdc00u);
        else if (c >= 0xd800 && c < 0xe000) c = '?';
        if (c < 32 || c == 127) continue;
        if (used + 4 >= sizeof(raw.text))
        {
            push(&raw);
            memset(raw.text, 0, sizeof(raw.text));
            used = 0;
        }
        used += utf8(c, raw.text + used);
    }
    if (used) push(&raw);
    if (edit->enter) tap_key(0x28);
}

/* --- pad, mouse, keyboard ------------------------------------------------------------------------------------ */
static void on_pointer(const struct pointer_event *e, void *context)
{
    (void)context;
    switch (e->kind)
    {
    case POINTER_MOVE: push(&(struct sdl_raw){.kind = RAW_MOVE, .x = e->x, .y = e->y}); break;
    case POINTER_BUTTON: push(&(struct sdl_raw){.kind = RAW_BUTTON, .code = e->code, .down = e->down}); break;
    case POINTER_WHEEL: push(&(struct sdl_raw){.kind = RAW_WHEEL, .x = e->dx, .y = e->dy}); break;
    case POINTER_KEY: push_key(e->code, e->down); break;
    case POINTER_TEXT:
    {
        padmap_reset(&mapping, on_pointer, NULL);
        int result = con_ime_open();
        if (result) con_log("sdl: on-screen keyboard refused: %#x", (unsigned)result);
        break;
    }
    case POINTER_MENU: break;
    }
}

static void release_pad(void) { padmap_reset(&mapping, on_pointer, NULL); }

static void apply_camera(void)
{
    for (unsigned stick = 0; stick < 2; stick++)
        if (profile.stick[stick] == PADMAP_ARROWS)
            mapping.profile.invert[stick] = (unsigned char)(profile.invert[stick] ^
                (menu.settings.invert_x | menu.settings.invert_y << 1));
}

static void set_output_size(unsigned size)
{
    unsigned old = atomic_exchange(&output_size, size);
    if (old == size) return;
    pointer_move_to(pointer_x * (float)(size >> 16) / (float)(old >> 16),
                    pointer_y * (float)(size & 0xffff) / (float)(old & 0xffff));
    push(&(struct sdl_raw){.kind = RAW_SIZE, .x = (int)(size >> 16), .y = (int)(size & 0xffff)});
}

/* Nonzero when the menu took this sample from the game. */
static int menu_takes(const struct input_event *event, uint64_t now)
{
    unsigned result = 0;
    pthread_mutex_lock(&menu_lock);
    if (menu.open && !atomic_load(&menu_can_show))
    {
        game_menu_close(&menu);
        result = GAME_MENU_CLOSED;
    }
    else if (!menu.open && (!atomic_load(&menu_can_show) || con_ime_is_open() || atomic_load(&away))) menu.held_since = 0;
    else result = game_menu_input(&menu, event, now);
    if (result & (GAME_MENU_OPENED | GAME_MENU_REDRAW)) menu_change++;
    if (result & GAME_MENU_SETTINGS) apply_camera();
    struct game_menu_settings settings = menu.settings;
    pthread_mutex_unlock(&menu_lock);
    /* Let go of everything the game holds, then ignore the pad until the button that did it is up. */
    if (result & (GAME_MENU_OPENED | GAME_MENU_CLOSED)) release_pad();
    if (result & GAME_MENU_CLOSED && settings.account == GAME_MENU_ACCOUNT_SIGN_OUT)
    {
        char path[300];
        snprintf(path, sizeof(path), "%s/signin.txt", con_data_dir());   /* at once; the game goes on until it ends */
        con_log("sdl: signed out, result %d", unlink(path));
    }
    if (result & GAME_MENU_SETTINGS)
    {
        int error = game_menu_settings_save(&settings, menu_path);
        if (error) con_log("sdl: menu settings not saved, error %d", error);
        set_output_size(game_menu_window_size(&settings));
    }
    return !!(result & GAME_MENU_CONSUMED);
}

static void route_pad(const struct input_event *event, uint64_t now)
{
    if (menu_takes(event, now)) return;
    if (con_ime_is_open()) release_pad();
    else padmap_input(&mapping, event, now, on_pointer, NULL);
}

static void on_input(const struct input_event *e, void *context)
{
    (void)context;
    switch (e->kind)
    {
    case INPUT_PAD:
        pad = *e;
        pad_taken = e->connected && (e->code & PAD_INTERCEPTED);
        route_pad(e, last_tick);
        break;
    case INPUT_KEY:
        if (e->code != 0x68) push_key(e->code, e->down);   /* F13 was the Wine app's own menu key */
        break;
    case INPUT_MOUSE_MOVE:
    {
        int x, y;
        pointer_move_to(pointer_x + (float)e->dx * pointer_scale(), pointer_y + (float)e->dy * pointer_scale());
        pointer_position(&x, &y);
        push(&(struct sdl_raw){.kind = RAW_MOVE, .x = x, .y = y});
        break;
    }
    case INPUT_MOUSE_BUTTON: push(&(struct sdl_raw){.kind = RAW_BUTTON, .code = e->code, .down = e->down}); break;
    case INPUT_MOUSE_WHEEL: push(&(struct sdl_raw){.kind = RAW_WHEEL, .x = -120 * e->dx, .y = 120 * e->dy}); break;
    }
}

/* --- focus --------------------------------------------------------------------------------------------------- */
static void set_away(int now_away)
{
    if (atomic_exchange(&away, now_away) == now_away) return;
    if (now_away) release_pad();
    push(&(struct sdl_raw){.kind = RAW_FOCUS, .down = !now_away});
}

static void check_focus(uint64_t now)
{
    if (now >= overlay_at)
    {
        overlay_at = now + 100000;
        overlay = con_system_overlay();
        /* The status call is not proven on this firmware: believe it only after it said "no" once, and not while
         * the pad's buttons still reach us. */
        if (overlay == 0) overlay_known = 1;
        if (overlay == 1 && !pad_taken && pad.code) overlay_known = 0;
    }
    if (con_ime_is_open()) ime_until = now + IME_SETTLE_US;   /* the keyboard panel takes the pad as well */
    int taken = (pad_taken || (overlay == 1 && overlay_known)) && now >= ime_until;
    if (!taken) away_since = 0;
    else if (!away_since) away_since = now;
    set_away(taken && now - away_since >= AWAY_AFTER_US);
}

void sdl_input_tick(uint64_t now)
{
    static struct ime_edit edit;
    if (last_tick && now - last_tick > SLEEP_GAP_US)
    {
        con_log("sdl: back after a pause of %u s", (unsigned)((now - last_tick) / 1000000));
        set_away(1);
    }
    last_tick = now;
    con_input_poll(on_input, NULL);
    route_pad(&pad, now);            /* time passes for chords and long presses without new records */
    if (!con_ime_is_open() && !menu.open) padmap_frame(&mapping, now, on_pointer, NULL);
    if (con_ime_poll(&edit)) type_edit(&edit);
    memset(edit.text, 0, sizeof(edit.text));
    check_focus(now);
    atomic_store(&pointer_awake, now - moved_at < POINTER_IDLE_US && !atomic_load(&away));
}

static void *device_thread(void *unused)
{
    (void)unused;
    while (atomic_load(&running))
    {
        sdl_input_tick(con_time_us());
        con_sleep_us(TICK_US);
    }
    return NULL;
}

/* --- settings, start and stop -------------------------------------------------------------------------------- */
static void setup(void)
{
    static struct padmap_config config;
    struct padmap_error error;
    char path[256];
    snprintf(menu_path, sizeof(menu_path), "%s/menu.txt", con_data_dir());
    snprintf(path, sizeof(path), "%s/pad-mapping.properties", con_data_dir());
    menu.settings.hz60 = 1; /* until somebody chooses: the console refused 120 Hz to this app (2026-12-31) */
    int result = game_menu_settings_load(&menu.settings, menu_path);
    atomic_store(&output_size, game_menu_window_size(&menu.settings));
    refresh_rate = menu.settings.hz60 ? 60 : 120;
    if (padmap_load(&config, path, &error))
    {
        /* A mistake in the file must not leave the user without a controller. */
        con_log("sdl: controller mapping not used, defaults instead: %s", error.text);
        if (padmap_parse(&config, padmap_defaults, strlen(padmap_defaults), "defaults", &error)) abort();
    }
    padmap_init(&mapping, &config, PADMAP_RS3);
    profile = mapping.profile;
    apply_camera();
    pointer_move_to((float)window_width() / 2, (float)window_height() / 2);
    con_log("sdl: window %dx%d, %d Hz, menu settings result %d", window_width(), window_height(), refresh_rate, result);
}
void sdl_input_setup(void) { pthread_once(&setup_once, setup); }

void sdl_input_start(void)
{
    sdl_input_setup();
    if (atomic_exchange(&running, 1)) return;
    con_input_open();
    int error = sdl_thread(&thread, device_thread, NULL);
    if (error)
    {
        atomic_store(&running, 0);
        con_log("sdl: no device thread, error %d: no input", error);
    }
}
void sdl_input_stop(void)
{
    if (atomic_exchange(&running, 0)) pthread_join(thread, NULL);
}

/* --- for the other areas ------------------------------------------------------------------------------------- */
void ps5_sdl_output_size(int *width, int *height)
{
    sdl_input_setup();
    *width = window_width();
    *height = window_height();
}
int ps5_sdl_refresh_rate(void)
{
    sdl_input_setup();
    return refresh_rate;
}
void ps5_sdl_request_quit(void) { push(&(struct sdl_raw){.kind = RAW_QUIT}); }

void ps5_sdl_frame(void)
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static uint64_t since;
    static unsigned frames;
    uint64_t now = con_time_us();
    pthread_mutex_lock(&lock);
    if (!since) since = now;
    else if (++frames && now - since >= 500000)
    {
        unsigned value = (unsigned)((frames * 1000000ull + (now - since) / 2) / (now - since));
        pthread_mutex_lock(&menu_lock);
        if (value != fps) fps_change++;
        fps = value;
        pthread_mutex_unlock(&menu_lock);
        since = now;
        frames = 0;
    }
    pthread_mutex_unlock(&lock);
}

int ps5_sdl_overlay(int layer, int surface_width, int surface_height, struct ps5_sdl_overlay *out)
{
    static struct { uint32_t *pixels; unsigned w, h, drawn, change; } layers[PS5_SDL_LAYERS];
    unsigned x, y, w, h;
    memset(out, 0, sizeof(*out));
    if (layer < 0 || layer >= PS5_SDL_LAYERS || surface_width <= 0 || surface_height <= 0) return 0;
    sdl_input_setup();
    game_menu_layout((unsigned)layer, (unsigned)surface_width, (unsigned)surface_height, &x, &y, &w, &h);
    if (layer == PS5_SDL_LAYER_MENU) atomic_store(&menu_can_show, w != 0);
    if (!w) return 0;
    pthread_mutex_lock(&menu_lock);
    struct game_menu now = menu;
    unsigned rate = fps, change = layer == PS5_SDL_LAYER_MENU ? menu_change : fps_change;
    pthread_mutex_unlock(&menu_lock);
    if (layer == PS5_SDL_LAYER_MENU ? !now.open : !now.settings.fps) return 0;
    if (!layers[layer].pixels || layers[layer].w != w || layers[layer].h != h)
    {
        free(layers[layer].pixels);
        layers[layer].drawn = 0;
        layers[layer].w = w;
        layers[layer].h = h;
        layers[layer].pixels = malloc((size_t)w * h * 4);
        if (!layers[layer].pixels)
        {
            if (layer == PS5_SDL_LAYER_MENU) atomic_store(&menu_can_show, 0);
            return 0;
        }
    }
    if (layers[layer].drawn != change)
    {
        if (game_menu_render((unsigned)layer, &now, &profile, rate, w, h, layers[layer].pixels)) return 0;
        layers[layer].drawn = change;
        layers[layer].change++;
    }
    *out = (struct ps5_sdl_overlay){(int)x, (int)y, (int)w, (int)h, layers[layer].change, layers[layer].pixels};
    return 1;
}
