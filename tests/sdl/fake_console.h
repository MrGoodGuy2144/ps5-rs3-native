/* A console for the PC tests: scripted devices and a clock that only moves when the test says so. */
#ifndef FAKE_CONSOLE_H
#define FAKE_CONSOLE_H
#include "sdl_local.h"
extern char fake_dir[256];
extern int fake_overlay, fake_ime_open_result, fake_verbose;
void fake_start(void);                        /* makes the data folder */
void fake_input(const struct input_event *e); /* for the next round of the device thread */
void fake_ime(const struct ime_edit *e);      /* what the panel reports next; closes it with enter */
int fake_ime_is_open(void);
void fake_run(unsigned ms);                   /* lets the device thread make ms / 4 rounds */
void fake_jump(unsigned ms);                  /* rest mode: time without rounds */
/* Audio: a port that plays 256 frames every 5.33 ms of real time and holds one more block. */
extern int16_t *fake_sound;
extern int fake_sound_frames, fake_sound_room, fake_underruns, fake_ports_open, fake_fail_write, fake_fast;
/* the 42 functions */
int ps5_SDL_Init(uint32_t); int ps5_SDL_InitSubSystem(uint32_t); void ps5_SDL_Quit(void); void ps5_SDL_QuitSubSystem(uint32_t);
struct sdl_window *ps5_SDL_CreateWindow(const char *, int, int, int, int, uint32_t); void ps5_SDL_DestroyWindow(struct sdl_window *);
void ps5_SDL_ShowWindow(struct sdl_window *); void ps5_SDL_RaiseWindow(struct sdl_window *);
void ps5_SDL_GetWindowSize(struct sdl_window *, int *, int *); void ps5_SDL_GetWindowPosition(struct sdl_window *, int *, int *);
void ps5_SDL_SetWindowMinimumSize(struct sdl_window *, int, int); int ps5_SDL_SetWindowFullscreen(struct sdl_window *, uint32_t);
int ps5_SDL_GetWindowWMInfo(struct sdl_window *, struct linux_sdl_syswm_info *); struct sdl_window *ps5_SDL_GetKeyboardFocus(void);
int ps5_SDL_PollEvent(union linux_sdl_event *); uint8_t ps5_SDL_EventState(uint32_t, int);
void ps5_SDL_AddEventWatch(linux_sdl_event_filter, void *); void ps5_SDL_SetEventFilter(linux_sdl_event_filter, void *);
void ps5_SDL_StartTextInput(void); void ps5_SDL_StopTextInput(void); uint32_t ps5_SDL_GetMouseState(int *, int *);
int ps5_SDL_GetNumVideoDisplays(void); int ps5_SDL_GetDisplayBounds(int, struct linux_sdl_rect *);
int ps5_SDL_GetCurrentDisplayMode(int, struct linux_sdl_display_mode *); int ps5_SDL_GetWindowDisplayIndex(struct sdl_window *);
int ps5_SDL_GL_SetAttribute(int, int); void *ps5_SDL_GL_CreateContext(struct sdl_window *); void ps5_SDL_GL_DeleteContext(void *);
int ps5_SDL_NumJoysticks(void); void *ps5_SDL_JoystickOpen(int); int ps5_SDL_JoystickEventState(int);
int ps5_SDL_SetClipboardText(const char *); char *ps5_SDL_GetClipboardText(void); void ps5_SDL_free(void *);
int ps5_SDL_HasIntersection(const struct linux_sdl_rect *, const struct linux_sdl_rect *);
struct linux_sdl_surface *ps5_SDL_CreateRGBSurfaceFrom(void *, int, int, int, int, uint32_t, uint32_t, uint32_t, uint32_t);
void ps5_SDL_FreeSurface(struct linux_sdl_surface *); void ps5_SDL_SetWindowIcon(struct sdl_window *, struct linux_sdl_surface *);
struct sdl_cursor; struct sdl_cursor *ps5_SDL_CreateColorCursor(struct linux_sdl_surface *, int, int);
struct sdl_cursor *ps5_SDL_CreateSystemCursor(uint32_t); void ps5_SDL_SetCursor(struct sdl_cursor *); void ps5_SDL_FreeCursor(struct sdl_cursor *);
uint32_t ps5_SDL_OpenAudioDevice(const char *, int, const struct linux_sdl_audio_spec *, struct linux_sdl_audio_spec *, int);
void ps5_SDL_PauseAudioDevice(uint32_t, int); void ps5_SDL_CloseAudioDevice(uint32_t);
#endif
