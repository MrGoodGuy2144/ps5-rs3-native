/* The menu under OPTIONS (sdl_menu.h). SPDX-License-Identifier: GPL-3.0-or-later */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "sdl_menu.h"
#include "sdl_menu_font.h"

/* Panel geometry in 1080p pixels; larger outputs use whole multiples. */
#define MENU_WIDTH 1100u
#define MENU_HEIGHT 764u
#define MENU_LEFT 48
#define MENU_ROW_TOP 112
#define MENU_ROW_HEIGHT 64
#define CONTROLS_TOP 96
#define CONTROLS_ROW_HEIGHT 33
#define CONTROLS_PER_COLUMN 16u
#define CONTROLS_COLUMN 516
#define FPS_WIDTH 156u
#define FPS_HEIGHT 46u
#define FPS_MARGIN 16u

#define COLOR_PANEL 0x17130eu
#define COLOR_BORDER 0x8a6d2fu
#define COLOR_SELECTED 0x3a2f1cu
#define COLOR_TITLE 0xf2c94cu
#define COLOR_TEXT 0xf2efe8u
#define COLOR_DIM 0xb3a994u
#define COLOR_ON 0x7ed37eu
#define COLOR_OFF 0xd98b7au

static const struct { const char *name, *label; } accounts[GAME_MENU_ACCOUNTS] = {
    {"keep", "STAY SIGNED IN"}, {"choose", "CHOOSE CHARACTER"}, {"sign_out", "SIGN OUT"}};
static const char *const setting_names[] = {"fps", "camera_invert_x", "camera_invert_y"};

static const struct { const char *name, *label; unsigned short width, height; } window_sizes[GAME_MENU_WINDOW_SIZES] = {
    {"720p", "1280 x 720", 1280, 720}, {"900p", "1600 x 900", 1600, 900}, {"1080p", "1920 x 1080", 1920, 1080},
    {"1440p", "2560 x 1440", 2560, 1440}, {"1800p", "3200 x 1800", 3200, 1800}, {"2160p", "3840 x 2160", 3840, 2160},
};

unsigned game_menu_window_size(const struct game_menu_settings *settings)
{
    unsigned i = settings->window < GAME_MENU_WINDOW_SIZES ? settings->window : GAME_MENU_WINDOW_DEFAULT;
    return (unsigned)window_sizes[i].width << 16 | window_sizes[i].height;
}

static unsigned char *setting(struct game_menu_settings *settings, unsigned index)
{
    return index == 0 ? &settings->fps : index == 1 ? &settings->invert_x : &settings->invert_y;
}

void game_menu_settings_parse(struct game_menu_settings *settings, const char *text, size_t size)
{
    while (size)
    {
        const char *end = memchr(text, '\n', size);
        size_t line = end ? (size_t)(end - text) : size, used = line;
        if (used && text[used - 1] == '\r') used--;
        for (unsigned i = 0; i < 3; i++)
        {
            size_t name = strlen(setting_names[i]);
            if (used <= name || memcmp(text, setting_names[i], name) || text[name] != '=') continue;
            if (used - name == 3 && !memcmp(text + name, "=on", 3)) *setting(settings, i) = 1;
            else if (used - name == 4 && !memcmp(text + name, "=off", 4)) *setting(settings, i) = 0;
        }
        for (unsigned i = 0; used > 12 && !memcmp(text, "window_size=", 12) && i < GAME_MENU_WINDOW_SIZES; i++)
            if (used - 12 == strlen(window_sizes[i].name) && !memcmp(text + 12, window_sizes[i].name, used - 12))
                settings->window = i;
        if (used == 15 && !memcmp(text, "refresh_rate=60", 15)) settings->hz60 = 1;
        if (used == 16 && !memcmp(text, "refresh_rate=120", 16)) settings->hz60 = 0;
        for (unsigned i = 0; used > 8 && !memcmp(text, "account=", 8) && i < GAME_MENU_ACCOUNTS; i++)
            if (used - 8 == strlen(accounts[i].name) && !memcmp(text + 8, accounts[i].name, used - 8)) settings->account = i;
        if (!end) return;
        text += line + 1;
        size -= line + 1;
    }
}

int game_menu_settings_load(struct game_menu_settings *settings, const char *path)
{
    char text[1024];
    int fd = open(path, O_RDONLY), error = 0;
    if (fd < 0) return errno;
    ssize_t size = read(fd, text, sizeof(text));
    if (size < 0) error = errno;
    close(fd);
    if (size > 0) game_menu_settings_parse(settings, text, size);
    return error;
}

int game_menu_settings_save(const struct game_menu_settings *settings, const char *path)
{
    struct game_menu_settings copy = *settings;
    char text[256];
    int size = snprintf(text, sizeof(text), "# Written by the in-game menu (hold OPTIONS for 3 seconds).\n");
    for (unsigned i = 0; i < 3; i++)
        size += snprintf(text + size, sizeof(text) - size, "%s=%s\n", setting_names[i],
                         *setting(&copy, i) ? "on" : "off");
    size += snprintf(text + size, sizeof(text) - size, "window_size=%s\n",
                     window_sizes[copy.window < GAME_MENU_WINDOW_SIZES ? copy.window : GAME_MENU_WINDOW_DEFAULT].name);
    size += snprintf(text + size, sizeof(text) - size, "refresh_rate=%s\n", copy.hz60 ? "60" : "120");
    if (copy.account && copy.account < GAME_MENU_ACCOUNTS)
        size += snprintf(text + size, sizeof(text) - size, "account=%s\n", accounts[copy.account].name);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666), error = 0;
    if (fd < 0) return errno;
    ssize_t written = write(fd, text, size);
    if (written != size) error = written < 0 ? errno : EIO;
    if (close(fd) && !error) error = errno;
    return error;
}

void game_menu_close(struct game_menu *menu)
{
    menu->open = menu->page = menu->row = menu->stick = menu->draining = 0;
    menu->held_since = 0;
}

static unsigned activate(struct game_menu *menu, uint32_t pressed)
{
    int cross = !!(pressed & PAD_CROSS);
    if (menu->row == GAME_MENU_ROW_WINDOW)
    {
        menu->settings.window = (menu->settings.window + (pressed & PAD_LEFT ? GAME_MENU_WINDOW_SIZES - 1 : 1)) %
                                GAME_MENU_WINDOW_SIZES;
        return GAME_MENU_REDRAW | GAME_MENU_SETTINGS;
    }
    if (menu->row == GAME_MENU_ROW_REFRESH)
    {
        menu->settings.hz60 ^= 1;
        return GAME_MENU_REDRAW | GAME_MENU_SETTINGS;
    }
    if (menu->row == GAME_MENU_ROW_ACCOUNT)
    {
        menu->settings.account = (menu->settings.account + (pressed & PAD_LEFT ? GAME_MENU_ACCOUNTS - 1 : 1)) % GAME_MENU_ACCOUNTS;
        return GAME_MENU_REDRAW | GAME_MENU_SETTINGS;
    }
    if (menu->row <= GAME_MENU_ROW_INVERT_Y)
    {
        *setting(&menu->settings, menu->row) ^= 1;
        return GAME_MENU_REDRAW | GAME_MENU_SETTINGS;
    }
    if (!cross) return 0;
    if (menu->row == GAME_MENU_ROW_CONTROLS)
    {
        menu->page = GAME_MENU_CONTROLS;
        return GAME_MENU_REDRAW;
    }
    game_menu_close(menu);
    return GAME_MENU_CLOSED;
}

unsigned game_menu_input(struct game_menu *menu, const struct input_event *event, uint64_t now)
{
    uint32_t buttons = event->connected && !(event->code & PAD_INTERCEPTED) ? event->code : 0;
    if (!menu->open)
    {
        /* Alone: any other button, trigger or a lost pad starts over. */
        if (buttons != PAD_OPTIONS || event->l2 >= 32 || event->r2 >= 32)
        {
            menu->held_since = 0;
            return 0;
        }
        if (!menu->held_since) menu->held_since = now ? now : 1;
        if (now < menu->held_since || now - menu->held_since < GAME_MENU_HOLD_US) return 0;
        game_menu_close(menu);
        menu->open = menu->draining = 1;
        return GAME_MENU_CONSUMED | GAME_MENU_OPENED | GAME_MENU_REDRAW;
    }
    if (!event->connected || (event->code & PAD_INTERCEPTED))
    {
        /* Whatever is held when the pad comes back is not a new press. */
        menu->draining = 1;
        return GAME_MENU_CONSUMED;
    }
    unsigned stick = event->ly < 56 ? 1 : event->ly > 200 ? 2 :
                     event->ly > 88 && event->ly < 168 ? 0 : menu->stick;
    if (menu->draining)
    {
        if (!buttons && !stick) menu->draining = 0;
        menu->previous = buttons;
        menu->stick = stick;
        return GAME_MENU_CONSUMED;
    }
    uint32_t pressed = buttons & ~menu->previous;
    if (stick != menu->stick) pressed |= stick == 1 ? PAD_UP : stick == 2 ? PAD_DOWN : 0;
    menu->previous = buttons;
    menu->stick = stick;
    unsigned result = GAME_MENU_CONSUMED;
    if (pressed & PAD_OPTIONS)
    {
        game_menu_close(menu);
        return result | GAME_MENU_CLOSED;
    }
    if (menu->page == GAME_MENU_CONTROLS)
    {
        if (pressed & (PAD_CIRCLE | PAD_CROSS))
        {
            menu->page = GAME_MENU_MAIN;
            result |= GAME_MENU_REDRAW;
        }
        return result;
    }
    if (pressed & PAD_CIRCLE)
    {
        game_menu_close(menu);
        return result | GAME_MENU_CLOSED;
    }
    if (pressed & (PAD_UP | PAD_DOWN))
    {
        menu->row = (menu->row + ((pressed & PAD_UP) ? GAME_MENU_ROWS - 1 : 1)) % GAME_MENU_ROWS;
        return result | GAME_MENU_REDRAW;
    }
    if (pressed & (PAD_CROSS | PAD_LEFT | PAD_RIGHT)) result |= activate(menu, pressed);
    return result;
}

void game_menu_layout(unsigned layer, unsigned surface_w, unsigned surface_h,
                      unsigned *x, unsigned *y, unsigned *w, unsigned *h)
{
    unsigned scale = surface_h / 1080;
    if (scale < 1) scale = 1;
    if (scale > 4) scale = 4;
    *x = *y = *w = *h = 0;
    if (layer >= GAME_MENU_LAYERS ||
        surface_w < MENU_WIDTH * scale || surface_h < MENU_HEIGHT * scale) return;
    if (layer == GAME_MENU_LAYER_MENU)
    {
        *w = MENU_WIDTH * scale;
        *h = MENU_HEIGHT * scale;
        *x = (surface_w - *w) / 2;
        *y = (surface_h - *h) / 2;
    }
    else
    {
        *w = FPS_WIDTH * scale;
        *h = FPS_HEIGHT * scale;
        *x = *y = FPS_MARGIN * scale;
    }
}

struct canvas { uint32_t *pixels; int width, height, scale; };

static void fill(const struct canvas *c, int x, int y, int w, int h, uint32_t color)
{
    int right = (x + w) * c->scale, bottom = (y + h) * c->scale;
    if (right > c->width) right = c->width;
    if (bottom > c->height) bottom = c->height;
    for (int py = y * c->scale; py < bottom; py++)
        for (int px = x * c->scale; px < right; px++) c->pixels[(size_t)py * c->width + px] = color;
}

static const struct forever_raster_glyph *glyph_for(unsigned char character, int bold)
{
    const struct forever_raster_glyph *glyphs = bold ? forever_font_bold_glyphs : forever_font_regular_glyphs;
    size_t count = bold ? sizeof(forever_font_bold_glyphs) / sizeof(*glyphs) :
                          sizeof(forever_font_regular_glyphs) / sizeof(*glyphs);
    for (size_t i = 0; i < count; i++) if (glyphs[i].codepoint == character) return &glyphs[i];
    return NULL;
}

static int text_width(const char *text, int bold)
{
    int width = 0;
    for (; *text; text++)
    {
        const struct forever_raster_glyph *glyph = glyph_for(*text, bold);
        if (glyph) width += glyph->advance;
    }
    return width;
}

/* Coverage at a source position in 1/16 pixels; outside the glyph is empty. */
static unsigned sample(const struct forever_raster_glyph *glyph, const uint8_t *coverage, int x, int y)
{
    unsigned total = 0;
    int left = x >> 4, top = y >> 4, fx = x & 15, fy = y & 15;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++)
        {
            int px = left + i, py = top + j;
            if (px < 0 || py < 0 || px >= glyph->width || py >= glyph->height) continue;
            total += coverage[glyph->offset + (size_t)py * glyph->width + px] *
                     (unsigned)((i ? fx : 16 - fx) * (j ? fy : 16 - fy));
        }
    return total / 256;
}

static void draw_text(const struct canvas *c, int x, int baseline, const char *text, int bold, uint32_t color)
{
    const uint8_t *coverage = bold ? forever_font_bold_coverage : forever_font_regular_coverage;
    int s = c->scale;
    for (; *text; text++)
    {
        const struct forever_raster_glyph *glyph = glyph_for(*text, bold);
        if (!glyph) continue;
        int left = (x + glyph->left) * s, top = (baseline + glyph->top) * s;
        /* One extra source pixel on every side holds the enlarged soft edge. */
        for (int py = -s; py < (glyph->height + 1) * s; py++)
            for (int px = -s; px < (glyph->width + 1) * s; px++)
            {
                int cx = left + px, cy = top + py;
                if (cx < 0 || cy < 0 || cx >= c->width || cy >= c->height) continue;
                unsigned alpha = sample(glyph, coverage, ((2 * px + 1) * 8) / s - 8 - (px < 0 && ((2 * px + 1) * 8) % s != 0),
                                        ((2 * py + 1) * 8) / s - 8 - (py < 0 && ((2 * py + 1) * 8) % s != 0));
                if (!alpha) continue;
                uint32_t *pixel = &c->pixels[(size_t)cy * c->width + cx], mixed = 0;
                for (unsigned shift = 0; shift < 24; shift += 8)
                {
                    unsigned from = (*pixel >> shift) & 255, to = (color >> shift) & 255;
                    mixed |= ((from * (255 - alpha) + to * alpha + 127) / 255) << shift;
                }
                *pixel = mixed;
            }
        x += glyph->advance;
    }
}

static void draw_frame(const struct canvas *c, int width, int height)
{
    fill(c, 0, 0, width, height, COLOR_PANEL);
    fill(c, 0, 0, width, 2, COLOR_BORDER);
    fill(c, 0, height - 2, width, 2, COLOR_BORDER);
    fill(c, 0, 0, 2, height, COLOR_BORDER);
    fill(c, width - 2, 0, 2, height, COLOR_BORDER);
}

static void draw_main(const struct canvas *c, const struct game_menu *menu)
{
    static const struct { const char *label, *help; } rows[GAME_MENU_ROWS] = {
        {"Show FPS counter", "Frames per second, in the top left corner."},
        {"Invert camera left / right", "Swaps the left and right camera directions on the stick."},
        {"Invert camera up / down", "Swaps the up and down camera directions on the stick."},
        {"Window size", "Smaller: faster and larger text, but less sharp."},
        {"Refresh rate", "Applies at the next start of the app."},
        {"Account", "Happens at the next start of the app."},
        {"Controls", "Shows what every button does."},
        {"Close menu", "Back to the game."},
    };
    struct game_menu_settings settings = menu->settings;
    unsigned line = 0;
    for (unsigned i = 0; i < GAME_MENU_ROWS; i++)
    {
        int top = MENU_ROW_TOP + (int)line++ * MENU_ROW_HEIGHT, selected = i == menu->row;
        if (selected)
        {
            fill(c, MENU_LEFT - 20, top, MENU_WIDTH - 2 * (MENU_LEFT - 20), MENU_ROW_HEIGHT - 6, COLOR_SELECTED);
            fill(c, MENU_LEFT - 20, top, 6, MENU_ROW_HEIGHT - 6, COLOR_TITLE);
        }
        draw_text(c, MENU_LEFT, top + 40, rows[i].label, 0, COLOR_TEXT);
        if (i <= GAME_MENU_ROW_INVERT_Y)
        {
            int on = *setting(&settings, i);
            const char *value = on ? "ON" : "OFF";
            draw_text(c, MENU_WIDTH - MENU_LEFT - text_width(value, 1), top + 40, value, 1, on ? COLOR_ON : COLOR_OFF);
        }
        if (i == GAME_MENU_ROW_WINDOW)
        {
            const char *value = window_sizes[settings.window % GAME_MENU_WINDOW_SIZES].label;
            draw_text(c, MENU_WIDTH - MENU_LEFT - text_width(value, 1), top + 40, value, 1, COLOR_ON);
        }
        if (i == GAME_MENU_ROW_REFRESH)
        {
            const char *value = settings.hz60 ? "60 Hz" : "120 Hz";
            draw_text(c, MENU_WIDTH - MENU_LEFT - text_width(value, 1), top + 40, value, 1, COLOR_ON);
        }
        if (i == GAME_MENU_ROW_ACCOUNT)
        {
            const char *value = accounts[settings.account % GAME_MENU_ACCOUNTS].label;
            draw_text(c, MENU_WIDTH - MENU_LEFT - text_width(value, 1), top + 40, value, 1, settings.account ? COLOR_OFF : COLOR_ON);
        }
    }
    draw_text(c, MENU_LEFT, MENU_ROW_TOP + GAME_MENU_ROWS * MENU_ROW_HEIGHT + 60, rows[menu->row].help, 0, COLOR_DIM);
}

static void draw_controls(const struct canvas *c, const struct padmap_profile *profile)
{
    struct padmap_row row;
    unsigned total = 0;
    while (padmap_describe(profile, total, &row)) total++;
    unsigned shown = total + 1 > 2 * CONTROLS_PER_COLUMN ? 2 * CONTROLS_PER_COLUMN - 1 : total;
    unsigned column_rows = (shown + 2) / 2;
    for (unsigned i = 0; i <= shown; i++)
    {
        if (i == shown)
        {
            snprintf(row.button, sizeof(row.button), "Hold Options 3 s");
            snprintf(row.action, sizeof(row.action), "This menu");
        }
        else padmap_describe(profile, i, &row);
        int x = MENU_LEFT + (i >= column_rows ? CONTROLS_COLUMN : 0);
        int baseline = CONTROLS_TOP + 26 + (int)(i % column_rows) * CONTROLS_ROW_HEIGHT;
        draw_text(c, x, baseline, row.button, 0, COLOR_DIM);
        draw_text(c, x + CONTROLS_COLUMN - 28 - text_width(row.action, 0), baseline, row.action, 0, COLOR_TEXT);
    }
}

static void to_rgba(uint32_t *out, size_t count)
{
    for (size_t i = 0; i < count; i++) out[i] = 0xff000000u | (out[i] & 255) << 16 | (out[i] & 0xff00) | (out[i] >> 16 & 255);
}

int game_menu_render(unsigned layer, const struct game_menu *menu, const struct padmap_profile *profile, unsigned fps,
                     unsigned w, unsigned h, uint32_t *out)
{
    unsigned width = layer == GAME_MENU_LAYER_MENU ? MENU_WIDTH : FPS_WIDTH;
    unsigned height = layer == GAME_MENU_LAYER_MENU ? MENU_HEIGHT : FPS_HEIGHT;
    unsigned scale = w / width;
    if (layer >= GAME_MENU_LAYERS || !out || !scale || scale > 4 ||
        w != width * scale || h != height * scale) return -1;
    struct canvas canvas = {out, (int)w, (int)h, (int)scale};
    draw_frame(&canvas, width, height);
    if (layer == GAME_MENU_LAYER_FPS)
    {
        char text[16];
        snprintf(text, sizeof(text), "%u FPS", fps > 999 ? 999 : fps);
        draw_text(&canvas, ((int)width - text_width(text, 1)) / 2, 34, text, 1, COLOR_TITLE);
    }
    else
    {
        int controls = menu->page == GAME_MENU_CONTROLS;
        const char *footer = controls ? "Circle: back     Options: close" :
            "D-pad: choose     Cross: change     Circle: close";
        draw_text(&canvas, MENU_LEFT, 58, controls ? "Controls" : "Game menu", 1, COLOR_TITLE);
        fill(&canvas, MENU_LEFT, 80, MENU_WIDTH - 2 * MENU_LEFT, 2, COLOR_BORDER);
        if (controls) draw_controls(&canvas, profile);
        else draw_main(&canvas, menu);
        draw_text(&canvas, MENU_LEFT, MENU_HEIGHT - 24, footer, 0, COLOR_DIM);
    }
    to_rgba(out, (size_t)w * h);
    return 0;
}

void game_menu_page_size(unsigned *w, unsigned *h) { *w = MENU_WIDTH; *h = MENU_HEIGHT; }

void game_menu_render_page(const char *title, const char *const *line, int lines, int choice, const char *footer,
                           unsigned w, unsigned h, uint32_t *out)
{
    struct canvas canvas = {out, (int)w, (int)h, 1};
    int step = choice >= 0 ? 48 : 44;
    draw_frame(&canvas, MENU_WIDTH, MENU_HEIGHT);
    draw_text(&canvas, MENU_LEFT, 58, title, 1, COLOR_TITLE);
    fill(&canvas, MENU_LEFT, 80, MENU_WIDTH - 2 * MENU_LEFT, 2, COLOR_BORDER);
    for (int i = 0; i < lines; i++)
    {
        int top = MENU_ROW_TOP + i * step;
        if (i == choice)
        {
            fill(&canvas, MENU_LEFT - 20, top, MENU_WIDTH - 2 * (MENU_LEFT - 20), step - 4, COLOR_SELECTED);
            fill(&canvas, MENU_LEFT - 20, top, 6, step - 4, COLOR_TITLE);
        }
        draw_text(&canvas, MENU_LEFT, top + 32, line[i], 0, COLOR_TEXT);
    }
    draw_text(&canvas, MENU_LEFT, MENU_HEIGHT - 24, footer, 0, COLOR_DIM);
    to_rgba(out, (size_t)w * h);
}
