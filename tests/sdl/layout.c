/* Our SDL types against the real 2.0.10 headers. Compiling is the test. */
#define SDL_VIDEO_DRIVER_X11 1
#include <SDL.h>
#include <SDL_syswm.h>
#include "linux_sdl.h"
#define SIZE(ours, theirs) _Static_assert(sizeof(ours) == sizeof(theirs) && _Alignof(ours) == _Alignof(theirs), #theirs)
#define AT(ours, a, theirs, b) _Static_assert(offsetof(ours, a) == offsetof(theirs, b) && \
    sizeof(((ours *)0)->a) == sizeof(((theirs *)0)->b), #theirs "." #b)
#define SAME(ours, theirs) _Static_assert((long long)(ours) == (long long)(theirs), #theirs)
#define E union linux_sdl_event
SIZE(E, SDL_Event); AT(E, common.timestamp, SDL_Event, common.timestamp);
AT(E, window.windowID, SDL_Event, window.windowID); AT(E, window.event, SDL_Event, window.event);
AT(E, window.data1, SDL_Event, window.data1); AT(E, window.data2, SDL_Event, window.data2);
AT(E, key.windowID, SDL_Event, key.windowID); AT(E, key.state, SDL_Event, key.state); AT(E, key.repeat, SDL_Event, key.repeat);
AT(E, key.keysym.scancode, SDL_Event, key.keysym.scancode); AT(E, key.keysym.sym, SDL_Event, key.keysym.sym); AT(E, key.keysym.mod, SDL_Event, key.keysym.mod);
AT(E, text.windowID, SDL_Event, text.windowID); AT(E, text.text, SDL_Event, text.text);
AT(E, motion.windowID, SDL_Event, motion.windowID); AT(E, motion.which, SDL_Event, motion.which); AT(E, motion.state, SDL_Event, motion.state);
AT(E, motion.x, SDL_Event, motion.x); AT(E, motion.y, SDL_Event, motion.y); AT(E, motion.xrel, SDL_Event, motion.xrel); AT(E, motion.yrel, SDL_Event, motion.yrel);
AT(E, button.which, SDL_Event, button.which); AT(E, button.button, SDL_Event, button.button); AT(E, button.state, SDL_Event, button.state);
AT(E, button.clicks, SDL_Event, button.clicks); AT(E, button.x, SDL_Event, button.x); AT(E, button.y, SDL_Event, button.y);
AT(E, wheel.which, SDL_Event, wheel.which); AT(E, wheel.x, SDL_Event, wheel.x); AT(E, wheel.y, SDL_Event, wheel.y); AT(E, wheel.direction, SDL_Event, wheel.direction);
#define R struct linux_sdl_rect
SIZE(R, SDL_Rect); AT(R, x, SDL_Rect, x); AT(R, y, SDL_Rect, y); AT(R, w, SDL_Rect, w); AT(R, h, SDL_Rect, h);
#define M struct linux_sdl_display_mode
SIZE(M, SDL_DisplayMode); AT(M, format, SDL_DisplayMode, format); AT(M, w, SDL_DisplayMode, w); AT(M, h, SDL_DisplayMode, h);
AT(M, refresh_rate, SDL_DisplayMode, refresh_rate); AT(M, driverdata, SDL_DisplayMode, driverdata);
#define W struct linux_sdl_syswm_info
SIZE(W, SDL_SysWMinfo); AT(W, major, SDL_SysWMinfo, version.major); AT(W, patch, SDL_SysWMinfo, version.patch); AT(W, subsystem, SDL_SysWMinfo, subsystem);
AT(W, info.x11.display, SDL_SysWMinfo, info.x11.display); AT(W, info.x11.window, SDL_SysWMinfo, info.x11.window);
#define A struct linux_sdl_audio_spec
SIZE(A, SDL_AudioSpec); AT(A, freq, SDL_AudioSpec, freq); AT(A, format, SDL_AudioSpec, format); AT(A, channels, SDL_AudioSpec, channels);
AT(A, silence, SDL_AudioSpec, silence); AT(A, samples, SDL_AudioSpec, samples); AT(A, size, SDL_AudioSpec, size);
AT(A, callback, SDL_AudioSpec, callback); AT(A, userdata, SDL_AudioSpec, userdata);
#define F struct linux_sdl_pixel_format
SIZE(F, SDL_PixelFormat); AT(F, palette, SDL_PixelFormat, palette); AT(F, BytesPerPixel, SDL_PixelFormat, BytesPerPixel); AT(F, Rmask, SDL_PixelFormat, Rmask);
AT(F, Amask, SDL_PixelFormat, Amask); AT(F, Rloss, SDL_PixelFormat, Rloss); AT(F, Ashift, SDL_PixelFormat, Ashift); AT(F, refcount, SDL_PixelFormat, refcount); AT(F, next, SDL_PixelFormat, next);
#define S struct linux_sdl_surface
SIZE(S, SDL_Surface); AT(S, flags, SDL_Surface, flags); AT(S, format, SDL_Surface, format); AT(S, w, SDL_Surface, w); AT(S, h, SDL_Surface, h); AT(S, pitch, SDL_Surface, pitch);
AT(S, pixels, SDL_Surface, pixels); AT(S, userdata, SDL_Surface, userdata); AT(S, locked, SDL_Surface, locked); AT(S, lock_data, SDL_Surface, lock_data);
AT(S, clip_rect, SDL_Surface, clip_rect); AT(S, map, SDL_Surface, map); AT(S, refcount, SDL_Surface, refcount);
#define N(name) SAME(LINUX_##name, name);
N(SDL_INIT_TIMER) N(SDL_INIT_AUDIO) N(SDL_INIT_VIDEO) N(SDL_INIT_JOYSTICK) N(SDL_INIT_HAPTIC) N(SDL_INIT_GAMECONTROLLER) N(SDL_INIT_EVENTS) N(SDL_INIT_SENSOR)
N(SDL_QUIT) N(SDL_WINDOWEVENT) N(SDL_SYSWMEVENT) N(SDL_KEYDOWN) N(SDL_KEYUP) N(SDL_TEXTEDITING) N(SDL_TEXTINPUT) N(SDL_MOUSEMOTION) N(SDL_MOUSEBUTTONDOWN)
N(SDL_MOUSEBUTTONUP) N(SDL_MOUSEWHEEL) N(SDL_JOYAXISMOTION) N(SDL_JOYDEVICEREMOVED) N(SDL_AUDIODEVICEADDED)
AT(E, adevice.which, SDL_Event, adevice.which); AT(E, adevice.iscapture, SDL_Event, adevice.iscapture);
N(SDL_WINDOWEVENT_SHOWN) N(SDL_WINDOWEVENT_HIDDEN) N(SDL_WINDOWEVENT_EXPOSED) N(SDL_WINDOWEVENT_MOVED) N(SDL_WINDOWEVENT_RESIZED) N(SDL_WINDOWEVENT_SIZE_CHANGED)
N(SDL_WINDOWEVENT_ENTER) N(SDL_WINDOWEVENT_LEAVE) N(SDL_WINDOWEVENT_FOCUS_GAINED) N(SDL_WINDOWEVENT_FOCUS_LOST) N(SDL_WINDOWEVENT_CLOSE)
N(SDL_WINDOW_FULLSCREEN) N(SDL_WINDOW_OPENGL) N(SDL_WINDOW_SHOWN) N(SDL_WINDOW_HIDDEN) N(SDL_WINDOW_FULLSCREEN_DESKTOP)
N(KMOD_LSHIFT) N(KMOD_RSHIFT) N(KMOD_LCTRL) N(KMOD_RCTRL) N(KMOD_LALT) N(KMOD_RALT) N(KMOD_LGUI) N(KMOD_RGUI) N(KMOD_NUM) N(KMOD_CAPS)
N(SDL_BUTTON_LEFT) N(SDL_BUTTON_MIDDLE) N(SDL_BUTTON_RIGHT) N(SDL_BUTTON_X1) N(SDL_BUTTON_X2) N(SDL_SYSWM_X11) N(SDL_NUM_SCANCODES) N(SDL_PREALLOC)
N(SDL_PIXELFORMAT_RGB888) SAME(LINUX_AUDIO_S16, AUDIO_S16LSB); SAME(LINUX_AUDIO_F32, AUDIO_F32LSB); SAME(LINUX_SDL_SYSTEM_CURSORS, SDL_NUM_SYSTEM_CURSORS);
/* USB usages are SDL scancodes. */
SAME(0x28, SDL_SCANCODE_RETURN); SAME(0x31, SDL_SCANCODE_BACKSLASH); SAME(0x32, SDL_SCANCODE_NONUSHASH); SAME(0x39, SDL_SCANCODE_CAPSLOCK); SAME(0x53, SDL_SCANCODE_NUMLOCKCLEAR);
SAME(100, SDL_SCANCODE_NONUSBACKSLASH); SAME(103, SDL_SCANCODE_KP_EQUALS); SAME(84, SDL_SCANCODE_KP_DIVIDE); SAME(99, SDL_SCANCODE_KP_PERIOD);
SAME(0x2a, SDL_SCANCODE_BACKSPACE); SAME(0xe0, SDL_SCANCODE_LCTRL); SAME(0xe7, SDL_SCANCODE_RGUI); SAME(4, SDL_SCANCODE_A); SAME(0x52, SDL_SCANCODE_UP);
