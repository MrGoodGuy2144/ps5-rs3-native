/* See sdl_resample.h. SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "sdl_resample.h"

#define T RESAMPLE_TAPS
#define KAISER_BETA 9.0

static double bessel(double x)
{
    double sum = 1, term = 1;
    for (int k = 1; k < 40; k++) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; }
    return sum;
}

int resample_open(struct resampler *r, int from, int to, int max_input)
{
    int a = from, b = to;
    memset(r, 0, sizeof(*r));
    if (from < 8000 || from > to || max_input < 1) return -1;
    while (b) { int rest = a % b; a = b; b = rest; }
    r->up = to / a;
    r->down = from / a;
    r->room = max_input + 2 * T;
    if (r->up > 1000) return -1;
    if (r->up == r->down) return 0;
    r->table = malloc(sizeof(float) * T * (size_t)r->up);
    r->input = malloc(sizeof(float) * 2 * (size_t)r->room);
    if (!r->table || !r->input) { resample_close(r); return -1; }
    for (int p = 0; p < r->up; p++)
    {
        double sum = 0, row[T];
        for (int i = 0; i < T; i++)
        {
            /* Distance in input samples from the output point, which lies between points T/2-1 and T/2. */
            double t = i - (T / 2 - 1) - (double)p / r->up, w = t / (T / 2);
            double sinc = t == 0 ? 1 : sin(M_PI * t) / (M_PI * t);
            row[i] = w <= -1 || w >= 1 ? 0 : sinc * bessel(KAISER_BETA * sqrt(1 - w * w));
            sum += row[i];
        }
        for (int i = 0; i < T; i++) r->table[p * T + i] = (float)(row[i] / sum);
    }
    resample_reset(r);
    return 0;
}

void resample_close(struct resampler *r)
{
    free(r->table);
    free(r->input);
    memset(r, 0, sizeof(*r));
}

void resample_reset(struct resampler *r)
{
    r->phase = 0;
    r->held = T / 2 - 1;
    if (r->input) memset(r->input, 0, sizeof(float) * 2 * (size_t)r->held);
}

int resample(struct resampler *r, const float *in, int frames, float *out)
{
    int made = 0, at = 0;
    if (!r->table)
    {
        memcpy(out, in, sizeof(float) * 2 * (size_t)frames);
        return frames;
    }
    memcpy(r->input + 2 * r->held, in, sizeof(float) * 2 * (size_t)frames);
    r->held += frames;
    while (at + T <= r->held)
    {
        const float *h = r->table + r->phase * T, *x = r->input + 2 * at;
        float left = 0, right = 0;
        for (int i = 0; i < T; i++) { left += h[i] * x[2 * i]; right += h[i] * x[2 * i + 1]; }
        out[2 * made] = left;
        out[2 * made++ + 1] = right;
        r->phase += r->down;
        while (r->phase >= r->up) { r->phase -= r->up; at++; }
    }
    r->held -= at;
    memmove(r->input, r->input + 2 * at, sizeof(float) * 2 * (size_t)r->held);
    return made;
}
