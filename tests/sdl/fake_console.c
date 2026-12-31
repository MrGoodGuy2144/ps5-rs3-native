#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "fake_console.h"

char fake_dir[256];
int fake_overlay, fake_ime_open_result, fake_verbose, fake_fast;
int16_t *fake_sound;
int fake_sound_frames, fake_sound_room, fake_underruns, fake_ports_open, fake_fail_write;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static uint64_t now_us = 1000000;
static int rounds, resting;           /* rounds the device thread may still make; it waits in con_sleep_us */
static struct input_event script[256];
static int script_first, script_count, ime_open, ime_ready;
static struct ime_edit ime_next;

void fake_start(void)
{
    snprintf(fake_dir, sizeof(fake_dir), "%s/ps5sdl-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(fake_dir)) abort();
    fake_verbose = getenv("VERBOSE") != NULL;
}
const char *con_data_dir(void) { return fake_dir; }
void con_log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    if (fake_verbose) { vfprintf(stderr, format, args); fputc('\n', stderr); }
    va_end(args);
}
uint64_t con_time_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return fake_sound_room ? (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000 : __atomic_load_n(&now_us, __ATOMIC_RELAXED);
}
void con_sleep_us(unsigned us)
{
    if (us != 4000) { usleep(us); return; }
    pthread_mutex_lock(&lock);
    resting = 1;
    pthread_cond_broadcast(&wake);
    struct timespec end;
    clock_gettime(CLOCK_REALTIME, &end);
    end.tv_sec += 1;                  /* the thread must be able to end when nobody drives it */
    while (!rounds) if (pthread_cond_timedwait(&wake, &lock, &end)) break;
    if (rounds) { rounds--; now_us += us; resting = 0; }
    pthread_mutex_unlock(&lock);
}
void fake_run(unsigned ms)
{
    for (unsigned i = 0; i < ms / 4; i++)
    {
        pthread_mutex_lock(&lock);
        while (!resting) pthread_cond_wait(&wake, &lock);
        rounds = 1;
        resting = 0;
        pthread_cond_broadcast(&wake);
        while (rounds || !resting) pthread_cond_wait(&wake, &lock);
        pthread_mutex_unlock(&lock);
    }
}
void fake_jump(unsigned ms) { pthread_mutex_lock(&lock); now_us += ms * 1000ull; pthread_mutex_unlock(&lock); }
void con_audio_priority(void) {}

void con_input_open(void) {}
void fake_input(const struct input_event *e)
{
    if (script_count == 256) abort();
    script[(script_first + script_count++) % 256] = *e;
}
void con_input_poll(void (*handler)(const struct input_event *, void *), void *context)
{
    for (; script_count; script_count--, script_first = (script_first + 1) % 256) handler(&script[script_first], context);
}
int con_system_overlay(void) { return fake_overlay; }

int con_ime_open(void) { if (!fake_ime_open_result) ime_open = 1; return fake_ime_open_result; }
int con_ime_is_open(void) { return ime_open; }
int fake_ime_is_open(void) { return ime_open; }
void fake_ime(const struct ime_edit *e) { ime_next = *e; ime_ready = 1; }
int con_ime_poll(struct ime_edit *edit)
{
    if (!ime_open || !ime_ready) return 0;
    *edit = ime_next;
    ime_ready = 0;
    if (edit->enter) ime_open = 0;
    return 1;
}

/* The port plays without pause from the first write on. A write waits until at most one block is queued behind the one
 * that plays; when it comes after everything has been played, that is an underrun. */
static double play_until;             /* seconds */
static double seconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
int con_audio_open(void) { play_until = 0; __atomic_add_fetch(&fake_ports_open, 1, __ATOMIC_SEQ_CST); return 7; }
int con_audio_write(int port, const int16_t *frames)
{
    const double block = (double)CON_AUDIO_FRAMES / CON_AUDIO_RATE;
    if (port != 7) abort();
    if (__atomic_exchange_n(&fake_fail_write, 0, __ATOMIC_SEQ_CST)) return -1;
    if (!fake_fast)
    {
        double now = seconds();
        if (play_until && now > play_until) { fake_underruns++; play_until = now; }
        if (!play_until) play_until = now;
        if (play_until - now > block) usleep((useconds_t)((play_until - now - block) * 1e6));
        play_until += block;
    }
    if (frames && fake_sound_frames + CON_AUDIO_FRAMES <= fake_sound_room)
    {
        memcpy(fake_sound + 2 * fake_sound_frames, frames, CON_AUDIO_FRAMES * 4);
        __atomic_add_fetch(&fake_sound_frames, CON_AUDIO_FRAMES, __ATOMIC_SEQ_CST);
    }
    return 0;
}
void con_audio_close(int port) { if (port != 7) abort(); __atomic_sub_fetch(&fake_ports_open, 1, __ATOMIC_SEQ_CST); }

/* Stand-ins for the core area; the audio test checks that the callback thread uses them. */
__thread int fake_guest;
int guest_thread_enter_slow(int system_thread) { (void)system_thread; fake_guest = 1; return 0; }
void guest_thread_leave(void) { if (!fake_guest) abort(); fake_guest = 0; }
