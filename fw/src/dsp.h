/* Small signal-processing helpers for the tools (portable). */
#ifndef DSP_H
#define DSP_H
#include <stdint.h>
#include <stdbool.h>
void dsp_fft(float *re, float *im, int n);                       /* radix-2, in place */
/* Amplitude (peak, counts) of a sine at f in x[0..n), Hann-windowed. */
float dsp_tone(const uint16_t *x, int n, float fs, float f);
/* Frequency from interpolated rising mid-crossings with hysteresis; 0 if none. */
float dsp_freq(const uint16_t *x, int n, float fs);
void dsp_stats(const uint16_t *x, int n, float *mean, float *rms_ac, uint16_t *mn, uint16_t *mx);
/* Maximum-length sequence of 2^bits - 1 chips (+-1). */
int dsp_mls(int8_t *out, int bits);
/* Circular correlation of x (mean removed) with the sequence; returns the best lag (chips,
 * interpolated) and the peak-to-rms ratio of the correlation as a confidence measure. */
float dsp_mls_lag(const uint16_t *x, const int8_t *seq, int n, float *quality, bool *inverted, void (*yield)(void));
#endif
