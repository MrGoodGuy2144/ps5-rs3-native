/* Surfaces (only what a cursor or icon needs) and cursors. The EGL layer draws the pointer: ps5_sdl_cursor().
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "sdl_local.h"

struct sdl_cursor
{
    struct sdl_cursor *next;
    int w, h, hot_x, hot_y;
    uint32_t rgba[];
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;     /* the drawing thread reads */
static struct sdl_cursor *cursors, *current;                 /* current NULL: the normal arrow */
static uint32_t change = 1;

/* --- surfaces ------------------------------------------------------------------------------------------------ */
/* SDL's names for the layouts an RGB(A) picture can have. */
static const struct { uint32_t name; int depth; uint32_t r, g, b, a; } formats[] = {
    {0x16362004, 32, 0xff0000, 0xff00, 0xff, 0xff000000}, {0x16762004, 32, 0xff, 0xff00, 0xff0000, 0xff000000},
    {0x16462004, 32, 0xff000000, 0xff0000, 0xff00, 0xff}, {0x16862004, 32, 0xff00, 0xff0000, 0xff000000, 0xff},
    {0x16161804, 32, 0xff0000, 0xff00, 0xff, 0}, {0x16561804, 32, 0xff, 0xff00, 0xff0000, 0},
    {0x17101803, 24, 0xff, 0xff00, 0xff0000, 0}, {0x17401803, 24, 0xff0000, 0xff00, 0xff, 0},
};

static uint8_t shift_of(uint32_t mask) { return mask ? (uint8_t)__builtin_ctz(mask) : 0; }
static uint8_t loss_of(uint32_t mask) { return (uint8_t)(8 - __builtin_popcount(mask)); }

struct linux_sdl_surface *ps5_SDL_CreateRGBSurfaceFrom(void *pixels, int width, int height, int depth, int pitch,
                                                       uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
    unsigned i = 0, n = sizeof(formats) / sizeof(formats[0]);
    while (i < n && (formats[i].depth != depth || formats[i].r != r || formats[i].g != g || formats[i].b != b || formats[i].a != a)) i++;
    if (i == n || width < 0 || height < 0)
    {
        con_log("sdl: surface refused: depth %d masks %#x %#x %#x %#x", depth, r, g, b, a);
        return NULL;
    }
    struct linux_sdl_surface *s = calloc(1, sizeof(*s));
    struct linux_sdl_pixel_format *f = calloc(1, sizeof(*f));
    if (!s || !f) { free(s); free(f); return NULL; }
    *f = (struct linux_sdl_pixel_format){.format = formats[i].name, .BitsPerPixel = (uint8_t)(depth == 32 && !a ? 24 : depth), .BytesPerPixel = (uint8_t)(depth / 8),
        .Rmask = r, .Gmask = g, .Bmask = b, .Amask = a, .Rloss = loss_of(r), .Gloss = loss_of(g), .Bloss = loss_of(b), .Aloss = loss_of(a),
        .Rshift = shift_of(r), .Gshift = shift_of(g), .Bshift = shift_of(b), .Ashift = shift_of(a), .refcount = 1};
    *s = (struct linux_sdl_surface){.flags = LINUX_SDL_PREALLOC, .format = f, .w = width, .h = height, .pitch = pitch,
        .pixels = pixels, .clip_rect = {0, 0, width, height}, .refcount = 1};
    return s;
}

void ps5_SDL_FreeSurface(struct linux_sdl_surface *s)
{
    if (!s || --s->refcount > 0) return;
    free(s->format);       /* the pixels are the client's */
    free(s);
}

/* --- cursors ------------------------------------------------------------------------------------------------- */
static struct sdl_cursor *add(int w, int h, int hot_x, int hot_y)
{
    struct sdl_cursor *c = calloc(1, sizeof(*c) + (size_t)w * h * 4);
    if (!c) { sdl_refuse("cursor: no memory"); return NULL; }
    c->w = w;
    c->h = h;
    c->hot_x = hot_x;
    c->hot_y = hot_y;
    pthread_mutex_lock(&lock);
    c->next = cursors;
    cursors = c;
    pthread_mutex_unlock(&lock);
    return c;
}

struct sdl_cursor *ps5_SDL_CreateColorCursor(struct linux_sdl_surface *s, int hot_x, int hot_y)
{
    if (!s || !s->pixels || hot_x < 0 || hot_y < 0 || hot_x >= s->w || hot_y >= s->h)
    {
        sdl_refuse("SDL_CreateColorCursor: bad surface or hot spot");
        return NULL;
    }
    if (s->w > PS5_SDL_CURSOR_SIDE || s->h > PS5_SDL_CURSOR_SIDE) { sdl_refuse("SDL_CreateColorCursor: larger than 128"); return NULL; }
    struct sdl_cursor *c = add(s->w, s->h, hot_x, hot_y);
    if (!c) return NULL;
    const struct linux_sdl_pixel_format *f = s->format;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++)
        {
            uint32_t p = 0;
            memcpy(&p, (const uint8_t *)s->pixels + (size_t)y * s->pitch + (size_t)x * f->BytesPerPixel, f->BytesPerPixel);
            c->rgba[y * s->w + x] = (p >> f->Rshift & 255) | (p >> f->Gshift & 255) << 8 | (p >> f->Bshift & 255) << 16 |
                                    (f->Amask ? p >> f->Ashift & 255 : 255) << 24;
        }
    return c;
}

/* '#' black, '.' white, space clear. The arrow is the one of the user's Wine app (title/cursor-arrow.h). */
static const char *const arrow[] = {
    "#", "##", "#.#", "#..#", "#...#", "#....#", "#.....#", "#......#", "#.......#", "#........#", "#.........#", "#..........#",
    "#.....######", "#..#..#", "#.# #..#", "##  #..#", "#    #..#", "     #..#", "      ##", NULL};
static const char *const beam[] = {
    "### ###", "#..#..#", "###.###", "  #.#", "  #.#", "  #.#", "  #.#", "  #.#", "  #.#", "  #.#", "  #.#", "  #.#", "  #.#",
    "###.###", "#..#..#", "### ###", NULL};
static const char *const watch[] = {
    "###########", "#.........#", "###########", " #.......#", " #.#.#.#.#", "  #.#.#.#", "   #.#.#", "    #.#", "   #...#",
    "  #..#..#", " #...#...#", " #..#.#..#", " #.#.#.#.#", "###########", "#.........#", "###########", NULL};
static const char *const cross[] = {
    "      ###", "      #.#", "      #.#", "      #.#", "      #.#", "      #.#", "#######.#######", "#.............#", "#######.#######",
    "      #.#", "      #.#", "      #.#", "      #.#", "      #.#", "      ###", NULL};
static const char *const wide[] = {
    "    #       #", "   ##       ##", "  #.#       #.#", " #..#########..#", "#...............#", " #..#########..#", "  #.#       #.#",
    "   ##       ##", "    #       #", NULL};
static const char *const tall[] = {
    "    #", "   #.#", "  #...#", " #.....#", "####.####", "   #.#", "   #.#", "   #.#", "   #.#", "   #.#", "   #.#", "   #.#",
    "####.####", " #.....#", "  #...#", "   #.#", "    #", NULL};
static const char *const all[] = {
    "       #", "      #.#", "     #...#", "    #######", "      #.#", "   #  #.#  #", "  ##  #.#  ##", " #.####.####.#", "#.............#",
    " #.####.####.#", "  ##  #.#  ##", "   #  #.#  #", "      #.#", "    #######", "     #...#", "      #.#", "       #", NULL};
static const char *const no[] = {
    "    #####", "  ##.....##", " #..#####..#", " #.##   #..#", "#.#..# #..#.#", "#.##..#..##.#", "#.# #...# #.#", "#.##..#..##.#",
    "#.#..# #..#.#", " #..#   ##.#", " #..#####..#", "  ##.....##", "    #####", NULL};
static const char *const hand[] = {
    "    ##", "   #..#", "   #..#", "   #..#", "   #..###", "   #..#..###", "   #..#..#..##", " ###..#..#..#.#", "#..#.........#.#",
    "#...#...........#", " #..............#", "  #.............#", "  #............#", "   #...........#", "   #..........#", "    #.........#",
    "    ###########", NULL};
/* In the order of SDL_SystemCursor; diagonal sizes use the four-way arrow, as SDL does on X11. */
static const struct { const char *const *rows; int hot_x, hot_y; } shapes[LINUX_SDL_SYSTEM_CURSORS] = {
    {arrow, 0, 0}, {beam, 3, 8}, {watch, 5, 8}, {cross, 7, 7}, {watch, 5, 8}, {all, 7, 8}, {all, 7, 8}, {wide, 8, 4}, {tall, 4, 8},
    {all, 7, 8}, {no, 6, 6}, {hand, 4, 0}};

static void size_of(const char *const *rows, int *w, int *h)
{
    *w = *h = 0;
    for (; rows[*h]; ++*h) if ((int)strlen(rows[*h]) > *w) *w = (int)strlen(rows[*h]);
}
static void draw(const char *const *rows, int w, uint32_t *rgba)
{
    for (int y = 0; rows[y]; y++)
        for (int x = 0; rows[y][x]; x++)
            rgba[y * w + x] = rows[y][x] == '#' ? 0xff000000u : rows[y][x] == '.' ? 0xffffffffu : 0;
}

struct sdl_cursor *ps5_SDL_CreateSystemCursor(uint32_t id)
{
    int w, h;
    if (id >= LINUX_SDL_SYSTEM_CURSORS) { sdl_refuse("SDL_CreateSystemCursor: unknown"); return NULL; }
    size_of(shapes[id].rows, &w, &h);
    struct sdl_cursor *c = add(w, h, shapes[id].hot_x, shapes[id].hot_y);
    if (c) draw(shapes[id].rows, w, c->rgba);
    return c;
}

void ps5_SDL_SetCursor(struct sdl_cursor *cursor)
{
    if (!cursor) return;             /* "draw again" */
    pthread_mutex_lock(&lock);
    struct sdl_cursor *c = cursors;
    while (c && c != cursor) c = c->next;
    if (c && c != current) { current = c; change++; }
    pthread_mutex_unlock(&lock);
    if (!c) sdl_refuse("SDL_SetCursor: unknown cursor");
}

void ps5_SDL_FreeCursor(struct sdl_cursor *cursor)
{
    if (!cursor) return;
    pthread_mutex_lock(&lock);
    struct sdl_cursor **at = &cursors;
    while (*at && *at != cursor) at = &(*at)->next;
    if (*at)
    {
        *at = cursor->next;
        if (current == cursor) { current = NULL; change++; }
        free(cursor);
    }
    pthread_mutex_unlock(&lock);
}

void sdl_cursor_quit(void)
{
    while (cursors) ps5_SDL_FreeCursor(cursors);
}

int ps5_sdl_cursor(struct ps5_sdl_cursor *out)
{
    int w, h, changed = 0;
    out->visible = sdl_input_pointer(&out->x, &out->y) && sdl_main_window;
    ps5_sdl_output_size(&w, &h);
    out->scale = h >= 2160 ? 2 : 1;
    pthread_mutex_lock(&lock);
    if (out->change != change)
    {
        changed = 1;
        out->change = change;
        if (current)
        {
            out->width = current->w;
            out->height = current->h;
            out->hot_x = current->hot_x;
            out->hot_y = current->hot_y;
            memcpy(out->rgba, current->rgba, (size_t)current->w * current->h * 4);
        }
        else
        {
            size_of(arrow, &out->width, &out->height);
            out->hot_x = out->hot_y = 0;
            memset(out->rgba, 0, (size_t)out->width * out->height * 4);
            draw(arrow, out->width, out->rgba);
        }
    }
    pthread_mutex_unlock(&lock);
    return changed;
}
