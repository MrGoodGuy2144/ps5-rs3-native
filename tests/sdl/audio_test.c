/* The rate change (quality in dB) and the audio devices on a simulated port. SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "fake_console.h"
#include "sdl_resample.h"

extern __thread int fake_guest;
static int failures;
#define CHECK(good, ...) do { if (!(good)) { failures++; printf("FAIL " __VA_ARGS__); putchar('\n'); } } while (0)

/* Takes the sine of this frequency out of x (least squares). *level: its amplitude; returns the rest's RMS. */
static double without_sine(const float *x, int n, double step, double *level)
{
    double cc = 0, ss = 0, cs = 0, xc = 0, xs = 0, rest = 0;
    for (int i = 0; i < n; i++)
    {
        double c = cos(step * i), s = sin(step * i);
        cc += c * c; ss += s * s; cs += c * s; xc += x[2 * i] * c; xs += x[2 * i] * s;
    }
    double det = cc * ss - cs * cs, a = (xc * ss - xs * cs) / det, b = (xs * cc - xc * cs) / det;
    for (int i = 0; i < n; i++) { double r = x[2 * i] - a * cos(step * i) - b * sin(step * i); rest += r * r; }
    *level = sqrt(a * a + b * b);
    return sqrt(rest / n);
}
static double db(double ratio) { return 20 * log10(ratio + 1e-12); }

/* Steady tones through 1024-frame blocks. Everything that is not the tone counts as noise, images included. */
static void quality(int from)
{
    enum { IN = 1 << 15 };
    static float in[2 * IN], out[2 * (IN * 6 + 1024)];
    double worst = 200, worst_at = 0, low = 0, high = -100;
    for (double f = 50; f < from * 0.4536; f = f < 1000 ? f * 1.7 : f + from / 60.0)   /* to 20 kHz at 44.1 kHz */
    {
        struct resampler r;
        CHECK(!resample_open(&r, from, 48000, 1024), "open %d", from);
        int made = 0;
        for (int i = 0; i < IN; i++) { in[2 * i] = (float)(0.5 * sin(2 * M_PI * f / from * i)); in[2 * i + 1] = -in[2 * i]; }
        for (int i = 0; i < IN; i += 1024) made += resample(&r, in + 2 * i, 1024, out + 2 * made);
        double expected = (double)IN * 48000 / from, level;
        CHECK(fabs(made - expected) < 64.0 * 48000 / from + 2, "%d Hz: %d frames, not %.0f", from, made, expected);
        double noise = without_sine(out + 2 * 2000, made - 4000, 2 * M_PI * f / 48000, &level), snr = db(level / sqrt(2) / noise), gain = db(level / 0.5);
        if (snr < worst) { worst = snr; worst_at = f; }
        if (f < from * 0.4) { low = fmin(low, gain); high = fmax(high, gain); }
        for (int i = 0; i < made; i += 997) CHECK(out[2 * i] == -out[2 * i + 1], "channels mixed");
        resample_close(&r);
    }
    printf("  %5d -> 48000 Hz: SNR at least %.1f dB (worst at %.0f Hz), level %+.4f to %+.4f dB up to %.0f Hz\n", from, worst, worst_at, low, high, from * 0.4);
    CHECK(worst > 80 && low > -0.05 && high < 0.05, "%d Hz: quality", from);
}

/* A sweep over the whole band: no jumps, and the same result whatever the block size. */
static void sweep(void)
{
    enum { IN = 44100 * 2 };
    static float in[2 * IN], whole[2 * IN * 2], parts[2 * IN * 2];
    struct resampler a, b;
    int n = 0, m = 0;
    for (int i = 0; i < IN; i++) { double t = i / 44100.0; in[2 * i] = in[2 * i + 1] = (float)(0.5 * sin(2 * M_PI * (20 * t + 4990 * t * t))); }
    resample_open(&a, 44100, 48000, IN); resample_open(&b, 44100, 48000, 1024);
    n = resample(&a, in, IN, whole);
    for (int at = 0, step = 1; at < IN; at += step, step = step * 7 % 1021 + 1) { if (step > IN - at) step = IN - at; m += resample(&b, in + 2 * at, step, parts + 2 * m); }
    CHECK(n == m && !memcmp(whole, parts, sizeof(float) * 2 * (size_t)n), "result depends on the block size");
    double worst = 0;
    for (int i = 200; i < n - 200; i++)
    {   /* output frame i is input time i / 48000 */
        double t = i / 48000.0;
        worst = fmax(worst, fabs(whole[2 * i] - 0.5 * sin(2 * M_PI * (20 * t + 4990 * t * t))));
    }
    printf("  sweep 20 Hz to 20 kHz: largest error %.1f dB\n", db(worst / 0.5));
    CHECK(worst < 0.5 * 0.001, "sweep");
    resample_close(&a); resample_close(&b);
}

/* --- devices --- */
static struct { int calls, wrong_thread, wrong_size, sample, sleep_us, closed; double last, longest; } client;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static void callback(void *data, uint8_t *stream, int bytes)
{
    double t = now();
    if (client.calls && t - client.last > client.longest) client.longest = t - client.last;
    client.last = t;
    client.calls++;
    if (!fake_guest || data != &client) client.wrong_thread++;
    if (bytes != 4096) client.wrong_size++;
    if (client.closed) abort();
    int16_t *out = (int16_t *)(void *)stream;
    for (int i = 0; i < 1024; i++, client.sample++)
        out[2 * i] = out[2 * i + 1] = (int16_t)lrint(16000 * cos(2 * M_PI * 440 / 44100 * client.sample));    /* starts at its peak */
    if (client.sleep_us) usleep((useconds_t)client.sleep_us);
}
/* A 440 Hz tone at this level moves at most this much from one frame to the next, a fade adds 16000 / 256. */
#define STEP (int)(16000 * 2 * M_PI * 440 / 48000 + 63 + 4)
static int largest_step(int from, int to)
{
    int most = 0;
    for (int i = from + 1; i < to; i++) { int d = abs(fake_sound[2 * i] - fake_sound[2 * i - 2]); if (d > most) most = d; }
    return most;
}
static uint32_t open_device(void)
{
    struct linux_sdl_audio_spec want = {.freq = 44100, .format = LINUX_AUDIO_S16, .channels = 2, .samples = 1024, .callback = callback, .userdata = &client}, got;
    memset(&got, 0xff, sizeof(got));
    uint32_t id = ps5_SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
    CHECK(id >= 2 && got.freq == 44100 && got.size == 4096 && got.samples == 1024 && got.silence == 0 && got.callback == callback, "open: id %u size %u", id, got.size);
    return id;
}

static void device(void)
{
    fake_sound_room = 48000 * 20;
    fake_sound = calloc((size_t)fake_sound_room, 4);
    uint32_t id = open_device();
    usleep(100000);
    CHECK(!client.calls && fake_sound_frames > 256, "does not start paused");
    ps5_SDL_PauseAudioDevice(id, 0);
    double begin = now();
    int before = fake_sound_frames;
    client.sleep_us = 3000;            /* the client's mixing takes a while */
    usleep(2500000);
    int frames = fake_sound_frames - before;
    double seconds = now() - begin;
    printf("  playing %.2f s: %d frames (%.0f per second), %d callbacks, longest wait %.1f ms, %d underruns\n", seconds, frames, frames / seconds, client.calls, client.longest * 1e3, fake_underruns);
    CHECK(fabs(frames / seconds - 48000) < 1000, "speed");
    CHECK(abs(client.calls - (int)(seconds * 44100 / 1024)) <= 3, "callback rate");
    CHECK(!client.wrong_thread && !client.wrong_size, "callback thread or size");
    ps5_SDL_PauseAudioDevice(id, 1);
    int calls = client.calls;
    usleep(100000);
    CHECK(calls == client.calls, "callback while paused");
    int quiet = fake_sound_frames;
    CHECK(!fake_sound[2 * quiet - 2] && !fake_sound[2 * quiet - 400], "not silent while paused");
    for (int i = 0; i < 5; i++) { ps5_SDL_PauseAudioDevice(id, 0); usleep(60000); ps5_SDL_PauseAudioDevice(id, 1); usleep(30000); }
    ps5_SDL_PauseAudioDevice(id, 0); usleep(100000);
    ps5_SDL_CloseAudioDevice(id);
    client.closed = 1;
    int step = largest_step(0, fake_sound_frames);
    printf("  largest step over 7 starts, 6 pauses and a close: %d (tone and fade alone: %d)\n", step, STEP);
    CHECK(step <= STEP, "a click");
    CHECK(!fake_sound[2 * fake_sound_frames - 2] && !fake_ports_open, "close: last sample %d, ports %d", fake_sound[2 * fake_sound_frames - 2], fake_ports_open);
    usleep(50000);
    client.closed = 0;
}

static void lost_port(void)
{
    memset(&client, 0, sizeof(client));
    uint32_t id = open_device();
    ps5_SDL_PauseAudioDevice(id, 0); usleep(200000);
    fake_fail_write = 1; usleep(200000);
    int calls = client.calls, frames = fake_sound_frames;
    usleep(1200000);
    CHECK(client.calls > calls + 30, "client stands still without a port: %d calls", client.calls - calls);
    CHECK(fake_sound_frames > frames + 5000 && fake_ports_open == 1, "port not opened again");
    ps5_SDL_QuitSubSystem(LINUX_SDL_INIT_AUDIO);
    CHECK(!fake_ports_open, "quit leaves the port open");
    CHECK(!ps5_SDL_OpenAudioDevice(NULL, 0, &(struct linux_sdl_audio_spec){.freq = 44100, .format = LINUX_AUDIO_S16, .channels = 2, .samples = 1024, .callback = callback}, NULL, 0), "opens without SDL_Init");
}

static void refusals(void)
{
    struct linux_sdl_audio_spec s = {.freq = 44100, .format = LINUX_AUDIO_S16, .channels = 2, .samples = 1024, .callback = callback};
    struct linux_sdl_audio_spec bad;
    CHECK(!ps5_SDL_OpenAudioDevice(NULL, 1, &s, NULL, 0), "records");
    bad = s; bad.channels = 6; CHECK(!ps5_SDL_OpenAudioDevice(NULL, 0, &bad, NULL, 0), "six channels");
    bad = s; bad.format = 0x8020; CHECK(!ps5_SDL_OpenAudioDevice(NULL, 0, &bad, NULL, 0), "S32");
    bad = s; bad.freq = 96000; CHECK(!ps5_SDL_OpenAudioDevice(NULL, 0, &bad, NULL, 0), "96 kHz");
    bad = s; bad.callback = NULL; CHECK(!ps5_SDL_OpenAudioDevice(NULL, 0, &bad, NULL, 0), "no callback");
    ps5_SDL_PauseAudioDevice(77, 0); ps5_SDL_CloseAudioDevice(77);
}

int main(void)
{
    fake_start();
    static const int rates[] = {8000, 22050, 32000, 44100, 48000};
    for (unsigned i = 0; i < 5; i++) quality(rates[i]);
    sweep();
    CHECK(!ps5_SDL_InitSubSystem(LINUX_SDL_INIT_AUDIO), "init");
    refusals(); device(); lost_port();
    ps5_SDL_Quit();
    char path[300];
    snprintf(path, sizeof(path), "rm -r '%s'", fake_dir);
    if (system(path)) failures++;
    if (!failures) puts("ok   sdl audio");
    return failures != 0;
}
