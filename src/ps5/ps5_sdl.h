/* What the SDL area gives to the other areas (EGL layer, start-up). SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PS5_SDL_H
#define PS5_SDL_H
#include <stdint.h>

/* The settings in /data/rs3-native/menu.txt (read once, at the first call). All functions here may be called from any
 * thread, also from guest threads. */
/* The size chosen in the menu. The client's window has it from the next SDL_PollEvent on (ps5_sdl_window_size): the EGL
 * surface should follow the window, so that the client and the surface agree. */
void ps5_sdl_output_size(int *width, int *height);
int ps5_sdl_refresh_rate(void);                    /* 60 or 120; fixed for the whole run */

/* SDL_GetWindowWMInfo gives X11 handles that we made up. Returns the SDL window id (1, 2, ...), 0: not ours. */
int ps5_sdl_window_from_native(uint64_t handle);
int ps5_sdl_is_native_display(const void *display);
int ps5_sdl_window_is_main(int id);
int ps5_sdl_window_size(int id, int *width, int *height); /* 0, or -1 for an unknown window */

/* The pointer. Keep one struct per drawing thread and start with zeros: the image is only copied when `change` differs. */
#define PS5_SDL_CURSOR_SIDE 128
struct ps5_sdl_cursor
{
    uint32_t change;              /* counts new images */
    int visible;                  /* 0: draw nothing */
    int x, y;                     /* the point it shows at, in main window pixels */
    int hot_x, hot_y;             /* draw the image at x - hot_x * scale, y - hot_y * scale */
    int scale;                    /* 1 up to 1080p windows, 2 for 2160p */
    int width, height;
    uint32_t rgba[PS5_SDL_CURSOR_SIDE * PS5_SDL_CURSOR_SIDE]; /* width * height pixels: bytes R, G, B, A; not premultiplied */
};
/* Returns 1 when the image was replaced since the last call with this struct. */
int ps5_sdl_cursor(struct ps5_sdl_cursor *cursor);

/* Menu and frame counter as opaque RGBA pictures. Call for each layer before every swap, from one thread at a time:
 * the menu can only open after a first call, because an invisible menu must not take the controller. */
enum { PS5_SDL_LAYER_MENU, PS5_SDL_LAYER_FPS, PS5_SDL_LAYERS };
struct ps5_sdl_overlay
{
    int x, y, width, height;
    uint32_t change;              /* another number: other pixels or size */
    const uint32_t *rgba;         /* valid until the next call for this layer */
};
/* Returns 1 when the layer must be drawn on a picture of this size, else 0. */
int ps5_sdl_overlay(int layer, int surface_width, int surface_height, struct ps5_sdl_overlay *out);
/* Once per finished frame of the main window, for the frame counter. */
void ps5_sdl_frame(void);

/* Asks the client to end, as the window's close button does. */
void ps5_sdl_request_quit(void);
#endif
