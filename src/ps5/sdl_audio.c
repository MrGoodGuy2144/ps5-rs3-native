/* SDL_OpenAudioDevice and friends: one thread per device calls the client's callback, changes the rate to 48 kHz and
 * writes 256 frames at a time. The port paces the thread. SDL's rules: starts paused, the callback never runs while
 * paused or after closing. Pause and close fade out over one block, so there is no click.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "sdl_local.h"
#include "sdl_resample.h"

#define DEVICES 4
#define FIRST_ID 2                 /* SDL keeps 1 for SDL_OpenAudio */
#define BLOCK CON_AUDIO_FRAMES

struct device
{
    struct linux_sdl_audio_spec spec;
    struct resampler rate;
    pthread_t thread;
    pthread_mutex_t lock;          /* held while the callback runs */
    atomic_int paused, closing;
    uint8_t *stream;               /* what the callback fills */
    float *input, *ready;          /* one callback as stereo floats; output that is not written yet */
    int waiting;                   /* frames in ready */
    float last[2];                 /* the last frame that was played */
};
static struct device *devices[DEVICES];
static pthread_mutex_t devices_lock = PTHREAD_MUTEX_INITIALIZER;

static void to_float(const struct device *d)
{
    int channels = d->spec.channels, samples = d->spec.samples;
    for (int i = 0; i < samples; i++)
        for (int c = 0; c < 2; c++)
        {
            int at = i * channels + (channels == 2 ? c : 0);
            d->input[2 * i + c] = d->spec.format == LINUX_AUDIO_F32 ? ((const float *)(const void *)d->stream)[at]
                                                                   : (float)((const int16_t *)(const void *)d->stream)[at] / 32768.0f;
        }
}

/* Asks the client for one buffer. 0 when paused. */
static int refill(struct device *d)
{
    pthread_mutex_lock(&d->lock);
    int play = !atomic_load(&d->paused) && !atomic_load(&d->closing);
    if (play)
    {
        memset(d->stream, d->spec.silence, d->spec.size);
        d->spec.callback(d->spec.userdata, d->stream, (int)d->spec.size);
    }
    pthread_mutex_unlock(&d->lock);
    if (!play) return 0;
    to_float(d);
    d->waiting += resample(&d->rate, d->input, d->spec.samples, d->ready + 2 * d->waiting);
    return 1;
}

static int16_t sample(float value)
{
    value *= 32768.0f;
    return value >= 32767.0f ? 32767 : value <= -32768.0f ? -32768 : (int16_t)lrintf(value);
}

/* The next block. While `playing`, blocks are whole; the block after that fades to silence. */
static void next_block(struct device *d, int *playing, int16_t *out)
{
    int was = *playing, go = !atomic_load(&d->paused) && !atomic_load(&d->closing);
    if (go && !was) { resample_reset(&d->rate); d->waiting = 0; }
    while (go && d->waiting < BLOCK) go = refill(d);
    *playing = go;
    if (!go && !was) { memset(out, 0, BLOCK * 4); return; }
    for (int i = 0; i < BLOCK; i++)
    {
        float gain = go && was ? 1.0f : go ? (float)(i + 1) / BLOCK : (float)(BLOCK - 1 - i) / BLOCK;
        if (i < d->waiting) memcpy(d->last, d->ready + 2 * i, sizeof(d->last));
        out[2 * i] = sample(d->last[0] * gain);
        out[2 * i + 1] = sample(d->last[1] * gain);
    }
    d->waiting = go ? d->waiting - BLOCK : 0;
    memmove(d->ready, d->ready + 2 * BLOCK, sizeof(float) * 2 * (size_t)d->waiting);
}

static void *audio_thread(void *argument)
{
    struct device *d = argument;
    int16_t block[2 * BLOCK];
    int port = -1, playing = 0;
    uint64_t retry_at = 0;
    guest_thread_enter();              /* the callback is the client's code */
    con_audio_priority();
    while (!atomic_load(&d->closing) || playing)
    {
        if (port < 0 && con_time_us() >= retry_at)
        {
            port = con_audio_open();
            if (port < 0) sdl_refuse("audio: no port, trying again every second");
            retry_at = con_time_us() + 1000000;
        }
        next_block(d, &playing, block);
        if (port >= 0 && con_audio_write(port, block) < 0)
        {
            sdl_refuse("audio: port lost, opening it again");   /* for example after rest mode */
            con_audio_close(port);
            port = -1;
        }
        /* Without a port the client's sound goes on at the normal speed, unheard. */
        if (port < 0) con_sleep_us(BLOCK * 1000000u / CON_AUDIO_RATE);
    }
    if (port >= 0) con_audio_close(port);
    guest_thread_leave();
    return NULL;
}

/* --- the SDL functions --------------------------------------------------------------------------------------- */
static void discard(struct device *d)
{
    resample_close(&d->rate);
    pthread_mutex_destroy(&d->lock);
    free(d->stream);
    free(d->input);
    free(d->ready);
    free(d);
}

uint32_t ps5_SDL_OpenAudioDevice(const char *name, int capture, const struct linux_sdl_audio_spec *want,
                                 struct linux_sdl_audio_spec *got, int changes)
{
    (void)name; (void)changes;         /* one output; nothing the client asks for is ever changed */
    struct linux_sdl_audio_spec spec;
    if (!sdl_was_init(LINUX_SDL_INIT_AUDIO) || !want) { sdl_refuse("SDL_OpenAudioDevice: not initialised"); return 0; }
    if (capture) { sdl_refuse("SDL_OpenAudioDevice: no recording"); return 0; }
    spec = *want;
    if (!spec.freq) spec.freq = 22050;                 /* SDL's defaults */
    if (!spec.format) spec.format = LINUX_AUDIO_S16;
    if (!spec.channels) spec.channels = 2;
    if (!spec.samples) for (spec.samples = 1; spec.samples < spec.freq / 1000 * 46; ) spec.samples = (uint16_t)(spec.samples * 2);
    spec.silence = 0;
    spec.size = (spec.format & 0xffu) / 8 * spec.channels * spec.samples;
    if ((spec.format != LINUX_AUDIO_S16 && spec.format != LINUX_AUDIO_F32) || spec.channels > 2 || !spec.callback)
    {
        con_log("sdl: audio refused: format %#x channels %d callback %s", spec.format, spec.channels, spec.callback ? "yes" : "no");
        return 0;
    }
    struct device *d = calloc(1, sizeof(*d));
    if (!d) return 0;
    d->spec = spec;
    atomic_store(&d->paused, 1);
    pthread_mutex_init(&d->lock, NULL);
    d->stream = malloc(spec.size);
    d->input = malloc(sizeof(float) * 2 * spec.samples);
    d->ready = malloc(sizeof(float) * 2 * (BLOCK + (size_t)spec.samples * CON_AUDIO_RATE / 8000 + 2));
    if (!d->stream || !d->input || !d->ready || resample_open(&d->rate, spec.freq, CON_AUDIO_RATE, spec.samples))
    {
        con_log("sdl: audio refused: %d Hz", spec.freq);
        discard(d);
        return 0;
    }
    pthread_mutex_lock(&devices_lock);
    uint32_t id = 0;
    for (int i = 0; i < DEVICES && !id; i++)
        if (!devices[i] && !pthread_create(&d->thread, NULL, audio_thread, d))
        {
            devices[i] = d;
            id = (uint32_t)(FIRST_ID + i);
        }
    pthread_mutex_unlock(&devices_lock);
    if (!id) { sdl_refuse("SDL_OpenAudioDevice: no room or no thread"); discard(d); return 0; }
    if (got) *got = spec;
    con_log("sdl: audio device %u: %d Hz, %d channels, %d frames", id, spec.freq, spec.channels, spec.samples);
    return id;
}

void ps5_SDL_PauseAudioDevice(uint32_t id, int pause)
{
    pthread_mutex_lock(&devices_lock);
    struct device *d = id >= FIRST_ID && id < FIRST_ID + DEVICES ? devices[id - FIRST_ID] : NULL;
    if (d)
    {
        pthread_mutex_lock(&d->lock);      /* a running callback ends first */
        atomic_store(&d->paused, !!pause);
        pthread_mutex_unlock(&d->lock);
    }
    pthread_mutex_unlock(&devices_lock);
    if (!d) sdl_refuse("SDL_PauseAudioDevice: no such device");
}

void ps5_SDL_CloseAudioDevice(uint32_t id)
{
    pthread_mutex_lock(&devices_lock);
    struct device *d = id >= FIRST_ID && id < FIRST_ID + DEVICES ? devices[id - FIRST_ID] : NULL;
    if (d) devices[id - FIRST_ID] = NULL;
    pthread_mutex_unlock(&devices_lock);
    if (!d) return;
    atomic_store(&d->closing, 1);
    pthread_join(d->thread, NULL);
    discard(d);
}

void sdl_audio_quit(void)
{
    for (uint32_t i = 0; i < DEVICES; i++) ps5_SDL_CloseAudioDevice(FIRST_ID + i);
}
