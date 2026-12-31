/* The console calls of the SDL area (sdl_console.h). Devices and record layouts: title/input.c and title/ime.c of the
 * user's RS3 Wine app; the audio, keyboard and pad calls agree with ps5-payload-dev's SDL 2 port (zlib licence).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "sdl_console.h"

int sceKernelDebugOutText(int channel, const char *text);
int sceKernelLoadStartModule(const char *path, size_t args, const void *argp, uint32_t flags, const void *option, int *result);
const char *sceKernelGetFsSandboxRandomWord(void);
void *scePthreadSelf(void);
int scePthreadSetprio(void *thread, int priority);
int sceSysmoduleLoadModule(uint16_t id);
int sceUserServiceInitialize(const void *param);
int sceUserServiceGetInitialUser(int *user);
int sceSystemServiceGetStatus(void *status);
int scePadInit(void);
int scePadOpen(int user, int type, int index, const void *param);
int scePadRead(int handle, void *records, int count);
int sceKeyboardInit(void);
int sceKeyboardOpen(int user, int type, int index, const void *param);
int sceKeyboardClose(int handle);
int sceKeyboardReadState(int handle, void *record);
int sceKeyboardSetProcessPrivilege(int enabled);
int sceMouseInit(void);
int sceMouseOpen(int user, int type, int index, const void *param);
int sceMouseRead(int handle, void *records, int count);
int sceAudioOutInit(void);
int sceAudioOutOpen(int user, int type, int index, uint32_t frames, uint32_t rate, uint32_t format);
int sceAudioOutOutput(int port, const void *samples);
int sceAudioOutClose(int port);

const char *con_data_dir(void) { return "/data/rs3-native"; }

void con_log(const char *format, ...)
{
    char line[400];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(line, sizeof(line) - 1, format, args);
    va_end(args);
    if (n < 0) return;
    if (n > (int)sizeof(line) - 2) n = (int)sizeof(line) - 2;
    line[n] = '\n';
    line[n + 1] = 0;
    sceKernelDebugOutText(0, line);
}

uint64_t con_time_us(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000 + (uint64_t)now.tv_nsec / 1000;
}
void con_sleep_us(unsigned us) { usleep(us); }
void con_audio_priority(void)
{
    int result = scePthreadSetprio(scePthreadSelf(), 400);     /* 256 is the highest, 700 normal */
    if (result) con_log("sdl: audio thread keeps its priority: %#x", (unsigned)result);
}

/* --- pad, keyboard, mouse ------------------------------------------------------------------------------------ */
#define RECORDS 16
#define KEYBOARDS 2
#define MICE 4

struct pad_record
{
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2, reserved[2];
    float orientation[4], acceleration[3], angular_velocity[3];
    uint8_t touch_count, touch_reserved[7];
    struct { uint16_t x, y; uint8_t id, reserved[3]; } touch[2];
    int32_t connected;
    uint64_t timestamp;
    uint8_t extension[16], connected_count, reserved2[2], unique_length, unique[12];
};
struct keyboard_record
{
    uint64_t timestamp;
    uint8_t reserved0[8], connected, reserved1[3];
    int32_t length;
    uint32_t leds, modifiers;
    uint16_t keys[16];
    uint8_t reserved2[32];
};
struct mouse_record
{
    uint64_t timestamp;
    uint8_t connected, reserved0[3];
    uint32_t buttons;
    int32_t x, y, wheel, tilt;
    uint8_t reserved1[8];
};
_Static_assert(sizeof(struct pad_record) == 120 && offsetof(struct pad_record, timestamp) == 0x50, "pad record");
_Static_assert(sizeof(struct keyboard_record) == 96 && offsetof(struct keyboard_record, keys) == 0x20, "keyboard record");
_Static_assert(sizeof(struct mouse_record) == 40, "mouse record");

typedef void (*handler_t)(const struct input_event *, void *);

static int user = -1, pad = -1, mice[MICE];
static uint32_t mouse_buttons[MICE];
static struct { int handle; uint8_t down[256]; } keyboards[KEYBOARDS];
static int keyboard_seen, keyboard_plain, keyboard_rounds;   /* plain: opened without a parameter block */
static uint64_t keyboard_check_at;

static void open_keyboards(void)
{
    static const uint8_t zero[64];     /* the port of SDL passes a block, the Wine app starts without one */
    for (int i = 0; i < KEYBOARDS; i++) keyboards[i].handle = sceKeyboardOpen(user, 0, i, keyboard_plain ? NULL : zero);
}

void con_input_open(void)
{
    if (user >= 0) return;             /* devices stay open for the whole run */
    int result = sceUserServiceInitialize(NULL);
    int got = sceUserServiceGetInitialUser(&user);
    if (got) { con_log("sdl: no user: %#x %#x", (unsigned)result, (unsigned)got); user = -1; }
    scePadInit();
    pad = scePadOpen(user, 0, 0, NULL);
    sceSysmoduleLoadModule(0x0106);
    sceKeyboardInit();
    open_keyboards();
    int module = sceSysmoduleLoadModule(0x00a9);
    sceMouseInit();
    for (int i = 0; i < MICE; i++) mice[i] = sceMouseOpen(user, 0, i, NULL);
    con_log("sdl: pad %#x, keyboards %#x %#x, mouse module %#x, mice %#x %#x", (unsigned)pad, (unsigned)keyboards[0].handle,
            (unsigned)keyboards[1].handle, (unsigned)module, (unsigned)mice[0], (unsigned)mice[1]);
}

static void poll_pad(handler_t handler, void *context)
{
    struct pad_record records[RECORDS];
    int count = scePadRead(pad, records, RECORDS);
    /* Every state, so that a press and release between two rounds both arrive, in time order. */
    for (int i = 1; i < count; i++)
    {
        struct pad_record record = records[i];
        int j = i;
        for (; j > 0 && records[j - 1].timestamp > record.timestamp; j--) records[j] = records[j - 1];
        records[j] = record;
    }
    for (int i = 0; i < count; i++)
    {
        const struct pad_record *r = &records[i];
        struct input_event e = {.kind = INPUT_PAD, .connected = !!r->connected, .lx = 128, .ly = 128, .rx = 128, .ry = 128};
        if (r->connected && (r->buttons & PAD_INTERCEPTED)) e.code = PAD_INTERCEPTED;
        else if (r->connected)
        {
            e.code = r->buttons;
            e.lx = r->lx; e.ly = r->ly; e.rx = r->rx; e.ry = r->ry; e.l2 = r->l2; e.r2 = r->r2;
            e.touches = r->touch_count <= 2 ? r->touch_count : 0;
            if (e.touches) { e.touch_id = r->touch[0].id; e.touch_x = r->touch[0].x; e.touch_y = r->touch[0].y; }
        }
        handler(&e, context);
    }
}

static void poll_keyboard(int k, handler_t handler, void *context)
{
    struct keyboard_record r;
    uint8_t now[256] = {0};
    if (sceKeyboardReadState(keyboards[k].handle, &r)) return;
    if (r.connected)
    {
        keyboard_seen = 1;
        for (int i = 0; i < r.length && i < 16; i++)
        {
            if (r.keys[i] && r.keys[i] < 4) return;    /* too many keys at once: nothing is known about any */
            if (r.keys[i] < 0xe0) now[r.keys[i]] = 1;
        }
        now[0] = 0;
        for (int bit = 0; bit < 8; bit++) now[0xe0 + bit] = r.modifiers >> bit & 1;
    }
    /* Releases before presses; modifiers go up last and down first. */
    for (int press = 0; press < 2; press++)
        for (int part = 0; part < 2; part++)
        {
            int modifiers = part != press;
            for (int usage = modifiers ? 0xe0 : 4; usage < (modifiers ? 0xe8 : 0xe0); usage++)
                if (now[usage] == press && keyboards[k].down[usage] != press)
                {
                    keyboards[k].down[usage] = (uint8_t)press;
                    handler(&(struct input_event){.kind = INPUT_KEY, .code = (uint32_t)usage, .down = press}, context);
                }
        }
}

/* Which way of opening makes a USB keyboard report itself is not known for every firmware: every 10 s without one
 * (later every minute), raise the privilege (first time) or try the other way. */
static void check_keyboards(void)
{
    uint64_t now = con_time_us();
    if (keyboard_seen || now < keyboard_check_at) return;
    if (keyboard_check_at)
    {
        if (!keyboard_rounds++) con_log("sdl: keyboard privilege %#x", (unsigned)sceKeyboardSetProcessPrivilege(1));
        else
        {
            for (int i = 0; i < KEYBOARDS; i++) if (keyboards[i].handle >= 0) sceKeyboardClose(keyboards[i].handle);
            keyboard_plain = !keyboard_plain;
            keyboard_rounds++;
            open_keyboards();
        }
    }
    keyboard_check_at = now + (keyboard_rounds < 4 ? 10000000u : 60000000u);
}

static void poll_mouse(int m, handler_t handler, void *context)
{
    struct mouse_record records[RECORDS];
    int count = sceMouseRead(mice[m], records, RECORDS);
    for (int i = 0; i < count; i++)
    {
        const struct mouse_record *r = &records[i];
        int live = r->connected && !(r->buttons & 0x80000000u);
        uint32_t buttons = live ? r->buttons & 0x1f : 0, changed = buttons ^ mouse_buttons[m];
        if (live && (r->x || r->y)) handler(&(struct input_event){.kind = INPUT_MOUSE_MOVE, .dx = r->x, .dy = r->y}, context);
        for (uint32_t bit = MOUSE_LEFT; bit <= MOUSE_X2; bit <<= 1)
            if (changed & bit) handler(&(struct input_event){.kind = INPUT_MOUSE_BUTTON, .code = bit, .down = !!(buttons & bit)}, context);
        mouse_buttons[m] = buttons;
        if (live && (r->wheel || r->tilt)) handler(&(struct input_event){.kind = INPUT_MOUSE_WHEEL, .dx = r->tilt, .dy = r->wheel}, context);
    }
}

void con_input_poll(handler_t handler, void *context)
{
    if (pad >= 0) poll_pad(handler, context);
    check_keyboards();
    for (int i = 0; i < KEYBOARDS; i++) if (keyboards[i].handle >= 0) poll_keyboard(i, handler, context);
    for (int i = 0; i < MICE; i++) if (mice[i] >= 0) poll_mouse(i, handler, context);
}

/* PS4's SceSystemServiceStatus: a count, then "system UI over the app" and "in the background" as bytes. Not proven on
 * the PS5: sdl_input.c only uses it beside the pad's own sign, and this logs every change. */
int con_system_overlay(void)
{
    static uint32_t status[256];
    static int last = -2;
    int result = sceSystemServiceGetStatus(status);
    const uint8_t *flags = (const uint8_t *)&status[1];
    int now = result ? -1 : flags[0] || flags[1];
    if (now != last) con_log("sdl: system status %#x: overlay %d background %d", (unsigned)result, flags[0], flags[1]);
    last = now;
    return now;
}

/* --- on-screen keyboard (libSceIme) -------------------------------------------------------------------------- */
struct ime_param
{
    int32_t user;
    uint32_t type;
    uint64_t languages;
    uint32_t enter_label, input_method;
    void *filter;
    uint32_t option, max_length;
    uint16_t *text;
    float x, y;
    uint32_t halign, valign;
    void *work, *arg;
    void (*handler)(void *, const void *);
    uint8_t reserved[8];
};
_Static_assert(sizeof(struct ime_param) == 0x60, "ime param");
void sceImeParamInit(struct ime_param *param);
int sceImeOpen(const struct ime_param *param, const void *extended);
int sceImeUpdate(void (*handler)(void *, const void *));
int sceImeClose(void);

static uint16_t ime_text[IME_MAX_TEXT + 1], ime_shown[IME_MAX_TEXT + 1];
static uint8_t ime_work[0x40000] __attribute__((aligned(0x4000)));
static int ime_loaded, ime_open, ime_changed, ime_entered, ime_ended;

/* Event numbers measured by the Wine app: 1 text, 4 done, 5 the panel's button, 6 Enter, 7 aborted. */
static void ime_event(void *arg, const void *event)
{
    uint32_t id = *(const uint32_t *)event;
    (void)arg;
    if (id == 1) ime_changed = 1;
    if (id >= 4 && id <= 6) ime_entered = ime_ended = 1;
    if (id == 7) ime_ended = 1;
}

int con_ime_open(void)
{
    struct ime_param param;
    if (ime_open) return 0;
    if (!ime_loaded)
    {
        char path[128];
        const char *word = sceKernelGetFsSandboxRandomWord();
        int status = 0;
        snprintf(path, sizeof(path), "/%s/common/lib/libSceIme.sprx", word ? word : "system");
        int module = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, &status);
        if (module < 0) return module;
        ime_loaded = 1;
    }
    sceImeParamInit(&param);
    param.user = user;
    param.max_length = IME_MAX_TEXT;
    param.text = ime_text;             /* still has the last text, for corrections */
    param.x = 1480.0f;
    param.y = 540.0f;
    param.halign = param.valign = 1;
    param.work = ime_work;
    param.handler = ime_event;
    int result = sceImeOpen(&param, NULL);
    if (result) return result;
    ime_open = 1;
    ime_changed = ime_entered = ime_ended = 0;
    return 0;
}
int con_ime_is_open(void) { return ime_open; }

int con_ime_poll(struct ime_edit *edit)
{
    unsigned old = 0, now = 0, same = 0;
    if (!ime_open) return 0;
    sceImeUpdate(ime_event);
    edit->erase = edit->length = 0;
    if (ime_changed)
    {
        ime_changed = 0;
        while (old < IME_MAX_TEXT && ime_shown[old]) old++;
        while (now < IME_MAX_TEXT && ime_text[now]) now++;
        while (same < old && same < now && ime_shown[same] == ime_text[same]) same++;
        edit->erase = old - same;
        edit->length = now - same;
        memcpy(edit->text, ime_text + same, edit->length * sizeof(uint16_t));
        memcpy(ime_shown, ime_text, sizeof(ime_shown));
    }
    edit->enter = ime_entered;
    ime_entered = 0;
    if (ime_ended)
    {
        sceImeClose();
        ime_open = ime_ended = 0;
    }
    return edit->erase || edit->length || edit->enter;
}

/* --- audio --------------------------------------------------------------------------------------------------- */
int con_audio_open(void)
{
    int init = sceAudioOutInit();      /* 0x8026000e: already done */
    int port = sceAudioOutOpen(0xff, 0, 0, CON_AUDIO_FRAMES, CON_AUDIO_RATE, 1);   /* system user, main port, S16 stereo */
    con_log("sdl: audio init %#x port %#x", (unsigned)init, (unsigned)port);
    return port;
}
int con_audio_write(int port, const int16_t *frames) { return sceAudioOutOutput(port, frames); }
void con_audio_close(int port)
{
    sceAudioOutOutput(port, NULL);     /* waits for the last block */
    sceAudioOutClose(port);
}
