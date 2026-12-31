/* Sample rate change for whole ratios (44100 -> 48000 is 160/147): a polyphase windowed-sinc filter with 64 points.
 * Mono or stereo float in, stereo float out. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SDL_RESAMPLE_H
#define SDL_RESAMPLE_H
#define RESAMPLE_TAPS 64
struct resampler
{
    int up, down, phase, held, room;
    float *table;          /* up rows of RESAMPLE_TAPS; NULL: rates are equal */
    float *input;          /* waiting input frames, stereo */
};
/* 0, or -1: rate not possible or no memory. Raises only: from 8000 up to `to`. */
int resample_open(struct resampler *r, int from, int to, int max_input);
void resample_close(struct resampler *r);
void resample_reset(struct resampler *r);     /* silence before the next input */
/* Takes all `frames` stereo frames, returns the number of frames written (at most frames * to / from + 1). */
int resample(struct resampler *r, const float *in, int frames, float *out);
#endif
