/* Scripted pad, mouse, keyboard, on-screen keyboard and PS menu against the SDL events the client must see. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "fake_console.h"

static int failures;
static struct sdl_window *window;
static struct input_event pad = {.kind = INPUT_PAD, .connected = 1, .lx = 128, .ly = 128, .rx = 128, .ry = 128};

static void name(const union linux_sdl_event *e, char *out, size_t size)
{
    static const char *const kinds[] = {"none", "shown", "hidden", "exposed", "moved", "resized", "size", "min", "max", "restored", "enter", "leave", "focus", "blur", "close"};
    switch (e->type)
    {
    case LINUX_SDL_QUIT: snprintf(out, size, "quit"); break;
    case LINUX_SDL_WINDOWEVENT:
        if (e->window.event == 5 || e->window.event == 6) snprintf(out, size, "%s:%dx%d", kinds[e->window.event], e->window.data1, e->window.data2);
        else snprintf(out, size, "%s", kinds[e->window.event]);
        if (e->window.windowID != 1) snprintf(out + strlen(out), size - strlen(out), "@%u", e->window.windowID);
        break;
    case LINUX_SDL_KEYDOWN: case LINUX_SDL_KEYUP:
        snprintf(out, size, "%c%d/%x%s%s", e->type == LINUX_SDL_KEYDOWN ? '+' : '-', e->key.keysym.scancode, e->key.keysym.sym,
                 e->key.repeat ? "r" : "", e->key.keysym.mod & ~LINUX_KMOD_NUM ? "m" : "");
        if ((e->type == LINUX_SDL_KEYDOWN) != e->key.state) snprintf(out, size, "bad state");
        break;
    case LINUX_SDL_TEXTINPUT: snprintf(out, size, "'%s'", e->text.text); break;
    case LINUX_SDL_MOUSEMOTION: snprintf(out, size, "m%d,%d(%d,%d)%x", e->motion.x, e->motion.y, e->motion.xrel, e->motion.yrel, e->motion.state); break;
    case LINUX_SDL_MOUSEBUTTONDOWN: snprintf(out, size, "B%dx%d", e->button.button, e->button.clicks); break;
    case LINUX_SDL_MOUSEBUTTONUP: snprintf(out, size, "b%dx%d", e->button.button, e->button.clicks); break;
    case LINUX_SDL_MOUSEWHEEL: snprintf(out, size, "w%d,%d", e->wheel.x, e->wheel.y); break;
    default: snprintf(out, size, "type%#x", e->type);
    }
}

static void take(char *out, size_t size)
{
    union linux_sdl_event e;
    *out = 0;
    while (ps5_SDL_PollEvent(&e))
    {
        char text[80];
        name(&e, text, sizeof(text));
        snprintf(out + strlen(out), size - strlen(out), "%s%s", *out ? " " : "", text);
    }
}

static void expect(const char *what, const char *wanted)
{
    char got[8000];
    take(got, sizeof(got));
    if (strcmp(got, wanted)) { failures++; printf("FAIL %s\n  want: %s\n  got:  %s\n", what, wanted, got); }
}
static void check(const char *what, int good) { if (!good) { failures++; printf("FAIL %s\n", what); } }

static void hold(uint32_t buttons, unsigned ms) { pad.code = buttons; fake_input(&pad); fake_run(ms); }
static void tap(uint32_t buttons) { hold(buttons, 100); hold(0, 20); }
static void usb_key(unsigned usage, int down) { fake_input(&(struct input_event){.kind = INPUT_KEY, .code = usage, .down = down}); fake_run(4); }
static void usb_tap(unsigned usage) { usb_key(usage, 1); usb_key(usage, 0); }

static int watched, filtered, refuse_type;
static int watch(void *data, union linux_sdl_event *e) { check("watch data", data == &watched); watched++; (void)e; return 0; }
static int filter(void *data, union linux_sdl_event *e) { (void)data; filtered++; return e->type != (uint32_t)refuse_type; }

static void start(void)
{
    struct linux_sdl_syswm_info info = {.major = 2, .minor = 0, .patch = 10};
    int w, h;
    check("init", !ps5_SDL_Init(0) && !ps5_SDL_Init(LINUX_SDL_INIT_VIDEO));
    window = ps5_SDL_CreateWindow("RuneScape", 0x2fff0000, 0x2fff0000, 1280, 720, 0x2a);
    void *gl = ps5_SDL_GL_CreateContext(window);
    check("gl", gl != NULL);
    ps5_SDL_GL_DeleteContext(gl);
    check("wm info", ps5_SDL_GetWindowWMInfo(window, &info) && info.subsystem == 2 && info.info.x11.window && info.info.x11.display);
    check("native", ps5_sdl_window_from_native(info.info.x11.window) == 1 && ps5_sdl_is_native_display(info.info.x11.display) &&
          !ps5_sdl_window_from_native(info.info.x11.window + 1) && !ps5_sdl_window_from_native(1) && ps5_sdl_window_is_main(1));
    info.major = 3;
    check("wm info of another version", !ps5_SDL_GetWindowWMInfo(window, &info));
    ps5_SDL_GetWindowSize(window, &w, &h);
    check("size", w == 1920 && h == 1080);
    check("no focus yet", !ps5_SDL_GetKeyboardFocus());
    expect("hidden window", "");
    ps5_SDL_ShowWindow(window);
    expect("start-up events", "shown exposed size:1920x1080 resized:1920x1080 focus enter m960,540(0,0)0");
    check("focus", ps5_SDL_GetKeyboardFocus() == window);
    ps5_SDL_ShowWindow(window);
    expect("shown twice", "");
}

static void pad_buttons(void)
{
    static const struct { uint32_t button; const char *events; } table[] = {
        {PAD_CROSS, "+30/31 '1' -30/31"}, {PAD_CIRCLE, "+31/32 '2' -31/32"}, {PAD_SQUARE, "+32/33 '3' -32/33"}, {PAD_TRIANGLE, "+33/34 '4' -33/34"},
        {PAD_UP, "+34/35 '5' -34/35"}, {PAD_RIGHT, "+35/36 '6' -35/36"}, {PAD_DOWN, "+36/37 '7' -36/37"}, {PAD_LEFT, "+37/38 '8' -37/38"},
        {PAD_R1, "B1x1 b1x1"}, {PAD_R3, "B2x1 b2x1"}, {PAD_OPTIONS, "+41/1b -41/1b"}, {PAD_CREATE, "+16/6d 'm' -16/6d"}};
    ps5_SDL_StartTextInput();
    hold(0, 20);
    for (unsigned i = 0; i < sizeof(table) / sizeof(table[0]); i++)
    {
        tap(table[i].button);
        expect("pad button", table[i].events);
        fake_run(1000);
    }
    tap(PAD_L1); expect("L1", "w0,1 w0,1");         /* repeats every 80 ms while held */
    tap(PAD_L2); expect("L2", "w0,-1 w0,-1");
    pad.r2 = 255; tap(PAD_R2); hold(PAD_R2, 40); pad.r2 = 0; tap(0); expect("full R2", "B3x1 b3x1");
    pad.r2 = 120; hold(PAD_R2, 40); hold(PAD_R2 | PAD_CROSS, 100); hold(PAD_R2, 20); expect("half R2 and Cross", "+38/39 '9' -38/39"); pad.r2 = 0; tap(0);
    pad.touches = 1; pad.touch_x = 100; tap(PAD_TOUCHPAD); expect("touchpad left", "+40/d -40/d");
    pad.touch_x = 1800; tap(PAD_TOUCHPAD); expect("touchpad right", "+44/20 ' ' -44/20"); pad.touches = 0;
    hold(PAD_CROSS, 620); hold(0, 20); check("held button", 1);
    char got[2000]; take(got, sizeof(got));
    check("held button is one press", !strncmp(got, "+30/31 '1' ", 11));
}

static void sticks(void)
{
    char got[8000];
    int x, y;
    tap(0); take(got, sizeof(got));
    pad.rx = 255; hold(0, 100); pad.rx = 128; hold(0, 8);
    take(got, sizeof(got));
    ps5_SDL_GetMouseState(&x, &y);
    printf("  right stick 100 ms: pointer at %d,%d\n", x, y);
    check("right stick right", x > 960 + 110 && x < 960 + 160 && y == 540);
    /* Mapping file "invert_x" and menu default "on" cancel out, as in the Wine app. */
    pad.lx = 0; hold(0, 40); expect("left stick left", "+80/40000050"); pad.lx = 128; hold(0, 8); expect("left stick back", "-80/40000050");
    pad.ly = 0; hold(0, 40); expect("left stick up", "+82/40000052"); pad.ly = 128; hold(0, 8); expect("left stick back", "-82/40000052");
}

static void usb(void)
{
    char got[2000];
    int x, y;
    take(got, sizeof(got));
    ps5_SDL_GetMouseState(&x, &y);
    fake_input(&(struct input_event){.kind = INPUT_MOUSE_MOVE, .dx = 5, .dy = -3}); fake_run(4);
    char want[100]; snprintf(want, sizeof(want), "m%d,%d(5,-3)0", x + 5, y - 3);
    expect("mouse move", want);
    fake_run(1000);
    for (int i = 0; i < 2; i++)
        for (int down = 1; down >= 0; down--) fake_input(&(struct input_event){.kind = INPUT_MOUSE_BUTTON, .code = MOUSE_LEFT, .down = down});
    fake_input(&(struct input_event){.kind = INPUT_MOUSE_BUTTON, .code = MOUSE_X2, .down = 1});
    fake_input(&(struct input_event){.kind = INPUT_MOUSE_BUTTON, .code = MOUSE_X2, .down = 0});
    fake_input(&(struct input_event){.kind = INPUT_MOUSE_WHEEL, .dy = 2});
    fake_run(4);
    expect("double click, X2, wheel", "B1x1 b1x1 B1x2 b1x2 B5x1 b5x1 w0,2");
    usb_key(0xe1, 1); usb_tap(4); usb_tap(30); usb_tap(0x34); usb_key(0xe1, 0);
    expect("shift", "+225/400000e1m +4/61m 'A' -4/61m +30/31m '!' -30/31m +52/27m '\"' -52/27m -225/400000e1");
    usb_key(0xe0, 1); usb_tap(6); usb_tap(30); usb_key(0xe0, 0);
    expect("ctrl", "+224/400000e0m +6/63m -6/63m +30/31m '1' -30/31m -224/400000e0");
    usb_tap(0x39); usb_tap(4); usb_tap(0x39);
    expect("caps lock", "+57/40000039m -57/40000039m +4/61m 'A' -4/61m +57/40000039 -57/40000039");
    usb_tap(89); usb_tap(0x53); usb_tap(89); usb_tap(0x53); usb_tap(0x32); usb_tap(0x68);
    expect("keypad, ISO key, F13", "+89/40000059 '1' -89/40000059 +83/40000053 -83/40000053 +89/40000059 -89/40000059 +83/40000053 -83/40000053 +49/5c '\\' -49/5c");
    usb_key(4, 1); take(got, sizeof(got));
    fake_run(480); expect("before the repeat", "");
    fake_run(40); expect("repeat", "+4/61r 'a'");
    fake_run(200); expect("slow client gets one", "+4/61r 'a'");
    usb_key(4, 0); expect("release", "-4/61"); fake_run(600); expect("no more repeats", "");
}

static void keyboard_panel(void)
{
    struct ime_edit edit = {.erase = 1, .length = 3, .text = {'h', 0xe9, 0x20ac}, .enter = 1};
    tap(0);
    hold(PAD_L3 | PAD_R3, 60); hold(0, 20);
    check("panel open", fake_ime_is_open());
    /* The panel takes the pad: no loss of focus. */
    pad.code = PAD_INTERCEPTED; fake_input(&pad); fake_run(1000);
    expect("panel open", "");
    fake_ime(&edit); fake_run(8);
    expect("typed text", "+42/8 -42/8 'h\u00e9\u20ac' +40/d -40/d");
    hold(0, 20);
    struct ime_edit longer = {.length = 70, .enter = 1};
    for (int i = 0; i < 70; i++) longer.text[i] = (uint16_t)('a' + i % 26);
    hold(PAD_L3 | PAD_R3, 60); hold(0, 20); fake_ime(&longer); fake_run(8);
    expect("long text", "'abcdefghijklmnopqrstuvwxyzab' 'cdefghijklmnopqrstuvwxyzabcd' 'efghijklmnopqr' +40/d -40/d");
    fake_run(600);
}

static void menu(void)
{
    static struct ps5_sdl_overlay layer;
    char got[2000], path[300], text[400] = {0};
    int w, h;
    tap(0);
    hold(PAD_OPTIONS, 3200); hold(0, 20);
    take(got, sizeof(got));
    check("menu stays closed without a drawer", !ps5_sdl_overlay(PS5_SDL_LAYER_MENU, 1920, 1080, &layer));
    hold(PAD_OPTIONS, 2900); check("not yet", !ps5_sdl_overlay(PS5_SDL_LAYER_MENU, 1920, 1080, &layer));
    hold(PAD_OPTIONS, 200);
    check("menu open", ps5_sdl_overlay(PS5_SDL_LAYER_MENU, 1920, 1080, &layer) && layer.width == 1100 && layer.x == 410 && layer.rgba);
    uint32_t change = layer.change;
    hold(0, 20);
    if (getenv("MENU_PPM"))
    {
        FILE *f = fopen(getenv("MENU_PPM"), "wb");
        fprintf(f, "P6 %d %d 255\n", layer.width, layer.height);
        for (int i = 0; i < layer.width * layer.height; i++) fwrite(&layer.rgba[i], 3, 1, f);
        fclose(f);
    }
    tap(PAD_CROSS);                           /* frame counter on */
    check("counter shown", ps5_sdl_overlay(PS5_SDL_LAYER_FPS, 1920, 1080, &layer) && layer.width == 156);
    tap(PAD_DOWN); tap(PAD_CROSS);            /* camera left/right */
    tap(PAD_DOWN); tap(PAD_DOWN); tap(PAD_RIGHT);   /* window size: 1440p */
    check("redrawn", ps5_sdl_overlay(PS5_SDL_LAYER_MENU, 1920, 1080, &layer) && layer.change != change);
    take(got, sizeof(got));
    static const char wanted[] = "size:2560x1440 resized:2560x1440 exposed m";
    check("only the size reaches the game", !strncmp(got, wanted, sizeof(wanted) - 1) && !strchr(got + sizeof(wanted), ' '));
    ps5_SDL_GetWindowSize(window, &w, &h); check("new size", w == 2560 && h == 1440);
    tap(PAD_CIRCLE);
    check("closed", !ps5_sdl_overlay(PS5_SDL_LAYER_MENU, 1920, 1080, &layer));
    expect("circle closes only", "");
    pad.lx = 0; hold(0, 40); expect("camera turned round", "+79/4000004f"); pad.lx = 128; hold(0, 8); expect("", "-79/4000004f");
    snprintf(path, sizeof(path), "%s/menu.txt", fake_dir);
    FILE *f = fopen(path, "r");
    check("file", f && fread(text, 1, sizeof(text) - 1, f) > 10);
    if (f) fclose(f);
    check("saved", strstr(text, "fps=on") && strstr(text, "camera_invert_x=off") && strstr(text, "window_size=1440p") && strstr(text, "refresh_rate=120"));
    /* Back for the next tests. */
    hold(PAD_OPTIONS, 3100); hold(0, 20); tap(PAD_CROSS); tap(PAD_DOWN); tap(PAD_CROSS); tap(PAD_DOWN); tap(PAD_DOWN); tap(PAD_LEFT); tap(PAD_OPTIONS);
    take(got, sizeof(got));
    ps5_SDL_GetWindowSize(window, &w, &h); check("old size", w == 1920 && h == 1080);
}

static void focus(void)
{
    hold(0, 40); hold(PAD_CROSS, 100);
    expect("button down", "+30/31 '1'");
    pad.code = PAD_INTERCEPTED; fake_input(&pad); fake_run(200); expect("key goes up at once", "-30/31");
    fake_run(100); expect("PS menu", "blur"); check("no focus", !ps5_SDL_GetKeyboardFocus());
    hold(0, 20); expect("back", "focus"); check("focus", ps5_SDL_GetKeyboardFocus() == window);
    fake_overlay = 1; fake_run(400); expect("overlay by status", "blur"); fake_overlay = 0; fake_run(120); expect("back", "focus");
    fake_overlay = 1; hold(PAD_SQUARE, 500); fake_overlay = 0; hold(0, 100);
    char got[500]; take(got, sizeof(got)); check("a wrong status does not take the focus", !strstr(got, "blur"));
    usb_key(26, 1); expect("w", "+26/77 'w'");
    fake_jump(60000); fake_run(4); expect("rest mode", "-26/77 blur focus");
    pad.connected = 0; hold(0, 400); pad.connected = 1; hold(0, 20); expect("lost pad", "");
    /* A client that does not look: no key may stay down and nothing may grow. */
    usb_key(0xe1, 1); expect("shift", "+225/400000e1m");
    for (int i = 0; i < 700; i++) usb_tap(5);
    char *all = malloc(200000); take(all, 200000);
    int up = 0, down = 0;
    for (char *p = all; (p = strstr(p, "/62")); p += 3) { while (p > all && p[-1] != ' ') p--; if (*p == '+') down++; else up++; p = strstr(p, "/62"); }
    check("overflow", up == down && up > 0 && strstr(all, "-225/")); free(all);
    usb_key(0xe1, 0); take(got, sizeof(got));
}

static void filters(void)
{
    ps5_SDL_AddEventWatch(watch, &watched);
    usb_tap(5); ps5_SDL_PollEvent(NULL);
    check("PollEvent(NULL) keeps the event", ps5_SDL_PollEvent(NULL) == 1);
    ps5_SDL_SetEventFilter(filter, NULL);
    expect("a new filter empties the queue", "");
    check("watch called", watched == 3);
    refuse_type = LINUX_SDL_TEXTINPUT;
    usb_tap(5); expect("filter", "+5/62 -5/62");
    check("calls", filtered == 3 && watched == 5);
    ps5_SDL_SetEventFilter(NULL, NULL);
    check("state", ps5_SDL_EventState(LINUX_SDL_KEYUP, 0) == 1 && ps5_SDL_EventState(LINUX_SDL_KEYUP, -1) == 0);
    usb_tap(5); expect("disabled type", "+5/62 'b'");
    check("state", ps5_SDL_EventState(LINUX_SDL_KEYUP, 1) == 0);
    ps5_SDL_StopTextInput(); usb_tap(5); expect("text off", "+5/62 -5/62"); ps5_SDL_StartTextInput();
}

static void windows(void)
{
    struct linux_sdl_syswm_info info = {.major = 2};
    int w, h;
    struct sdl_window *second = ps5_SDL_CreateWindow("x", 0, 0, 300, 200, LINUX_SDL_WINDOW_OPENGL);
    expect("second window", "shown@2 exposed@2");
    ps5_SDL_GetWindowSize(second, &w, &h);
    check("second size", w == 300 && h == 200);
    ps5_SDL_GetWindowWMInfo(second, &info);
    check("second native", ps5_sdl_window_from_native(info.info.x11.window) == 2 && !ps5_sdl_window_is_main(2) && !ps5_sdl_window_size(2, &w, &h) && w == 300);
    check("focus stays", ps5_SDL_GetKeyboardFocus() == window);
    ps5_SDL_DestroyWindow(second);
    expect("second gone", "hidden@2");
    check("handle dead", !ps5_sdl_window_from_native(info.info.x11.window));
    ps5_SDL_GetWindowSize(second, &w, &h);     /* a stale pointer is refused, not followed */
    check("fullscreen", !ps5_SDL_SetWindowFullscreen(window, 0)); expect("no change", "");
    check("fullscreen", !ps5_SDL_SetWindowFullscreen(window, LINUX_SDL_WINDOW_FULLSCREEN_DESKTOP)); expect("on", "size:1920x1080");
    ps5_SDL_SetWindowMinimumSize(window, 800, 600); expect("minimum", "size:1920x1080");
    ps5_sdl_request_quit(); expect("quit", "close quit");
    struct linux_sdl_display_mode mode; struct linux_sdl_rect r;
    check("display", ps5_SDL_GetNumVideoDisplays() == 1 && !ps5_SDL_GetCurrentDisplayMode(0, &mode) && mode.refresh_rate == 120 && mode.w == 1920 &&
          !ps5_SDL_GetDisplayBounds(0, &r) && r.h == 1080 && ps5_SDL_GetDisplayBounds(1, &r) == -1);
    check("joysticks", ps5_SDL_NumJoysticks() == 0 && ps5_SDL_JoystickEventState(1) == 1);
    ps5_SDL_SetClipboardText("gr\u00fcn"); char *text = ps5_SDL_GetClipboardText(); check("clipboard", !strcmp(text, "gr\u00fcn")); ps5_SDL_free(text);
}

static void cursors(void)
{
    static struct ps5_sdl_cursor c;
    uint32_t argb[4] = {0x80112233, 0, 0, 0xffffffff};
    check("arrow", ps5_sdl_cursor(&c) == 1 && c.width == 12 && c.height == 19 && c.rgba[0] == 0xff000000u && !ps5_sdl_cursor(&c));
    struct linux_sdl_surface *s = ps5_SDL_CreateRGBSurfaceFrom(argb, 2, 2, 32, 8, 0xff0000, 0xff00, 0xff, 0xff000000);
    struct sdl_cursor *mine = ps5_SDL_CreateColorCursor(s, 1, 0);
    ps5_SDL_FreeSurface(s);
    check("bad hot spot", !ps5_SDL_CreateColorCursor(NULL, 0, 0));
    ps5_SDL_SetCursor(mine);
    check("colour cursor", ps5_sdl_cursor(&c) == 1 && c.width == 2 && c.hot_x == 1 && c.rgba[0] == 0x80332211u && c.rgba[3] == 0xffffffffu);
    fake_input(&(struct input_event){.kind = INPUT_MOUSE_MOVE, .dx = 1}); fake_run(8);
    ps5_sdl_cursor(&c); check("visible", c.visible); fake_run(3100); ps5_sdl_cursor(&c); check("resting pointer hides", !c.visible);
    for (uint32_t i = 0; i < 12; i++) check("system cursor", ps5_SDL_CreateSystemCursor(i) != NULL);
    check("unknown system cursor", !ps5_SDL_CreateSystemCursor(12));
    ps5_SDL_FreeCursor(mine); check("back to the arrow", ps5_sdl_cursor(&c) == 1 && c.width == 12);
    ps5_SDL_SetCursor(mine); check("stale cursor", !ps5_sdl_cursor(&c));
}

int main(void)
{
    fake_start();
    start(); pad_buttons(); sticks(); usb(); keyboard_panel(); menu(); focus(); filters(); windows(); cursors();
    ps5_SDL_Quit();
    check("window gone", !sdl_main_window && !ps5_SDL_PollEvent(NULL));
    char path[300];
    struct stat st;
    snprintf(path, sizeof(path), "%s/pad-mapping.properties", fake_dir); check("mapping installed", !stat(path, &st) && st.st_size > 500); unlink(path);
    snprintf(path, sizeof(path), "%s/menu.txt", fake_dir); unlink(path); rmdir(fake_dir);
    printf(failures ? "%d failures\n" : "events: all as expected\n", failures);
    return failures != 0;
}
