#include "dsp.h"
#include <math.h>

#define PI_F 3.14159265f

void dsp_fft(float *re, float *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const float a = -2 * PI_F / (float)len;
        for (int k = 0; k < len / 2; k++) {
            const float wr = cosf(a * (float)k), wi = sinf(a * (float)k);
            for (int i = k; i < n; i += len) {
                const int q = i + len / 2;
                const float xr = re[q] * wr - im[q] * wi, xi = re[q] * wi + im[q] * wr;
                re[q] = re[i] - xr; im[q] = im[i] - xi;
                re[i] += xr; im[i] += xi;
            }
        }
    }
}

void dsp_stats(const uint16_t *x, int n, float *mean, float *rms, uint16_t *mn, uint16_t *mx)
{
    float s = 0, s2 = 0;
    *mn = 0xFFFF; *mx = 0;
    for (int i = 0; i < n; i++) {
        s += x[i];
        if (x[i] < *mn) *mn = x[i];
        if (x[i] > *mx) *mx = x[i];
    }
    *mean = s / (float)n;
    for (int i = 0; i < n; i++) { const float d = x[i] - *mean; s2 += d * d; }
    *rms = sqrtf(s2 / (float)n);
}

float dsp_tone(const uint16_t *x, int n, float fs, float f)
{
    float mean, rms, sr = 0, si = 0, sw = 0;
    uint16_t a, b;
    dsp_stats(x, n, &mean, &rms, &a, &b);
    /* recurrences would drift over 4096 points in float, so count the phase in turns */
    const float st = f / fs;
    float ph = 0;
    for (int i = 0; i < n; i++) {
        const float w = 0.5f - 0.5f * cosf(2 * PI_F * (float)i / (float)n);
        const float v = (x[i] - mean) * w;
        sr += v * cosf(2 * PI_F * ph);
        si += v * sinf(2 * PI_F * ph);
        sw += w;
        ph += st;
        if (ph >= 1) ph -= floorf(ph);
    }
    return 2 * sqrtf(sr * sr + si * si) / sw;
}

float dsp_freq(const uint16_t *x, int n, float fs)
{
    float mean, rms;
    uint16_t mn, mx;
    dsp_stats(x, n, &mean, &rms, &mn, &mx);
    if (mx - mn < 12) return 0;
    const float hy = 0.2f * (float)(mx - mn);
    bool low = x[0] < mean - hy;
    float first = 0, last = 0;
    int cnt = 0, il = -1;
    for (int i = 1; i < n; i++) {
        if (x[i] < mean - hy) { low = true; il = -1; }
        if (low && il < 0 && x[i - 1] < mean && x[i] >= mean) il = i;       /* candidate crossing */
        if (low && x[i] > mean + hy) {
            if (il < 0) il = i;
            const float d = (float)x[il] - (float)x[il - 1];
            const float t = (float)(il - 1) + (d > 0 ? (mean - x[il - 1]) / d : 0);
            if (!cnt) first = t;
            last = t;
            cnt++;
            low = false;
            il = -1;
        }
    }
    return cnt >= 2 && last > first ? (float)(cnt - 1) * fs / (last - first) : 0;
}

int dsp_mls(int8_t *out, int bits)
{
    /* feedback taps for 8, 9, 10 bits */
    const unsigned taps = bits == 10 ? 0x240 : bits == 9 ? 0x110 : 0xB8;
    const int n = (1 << bits) - 1;
    unsigned s = 1;
    for (int i = 0; i < n; i++) {
        out[i] = s & 1 ? 1 : -1;
        s = s & 1 ? s >> 1 ^ taps : s >> 1;
    }
    return n;
}

float dsp_mls_lag(const uint16_t *x, const int8_t *seq, int n, float *quality, bool *inverted, void (*yield)(void))
{
    static float c[1024];
    int32_t mean = 0;
    for (int i = 0; i < n; i++) mean += x[i];
    const float m = (float)mean / (float)n;
    float best = 0, s2 = 0;
    int bi = 0;
    for (int lag = 0; lag < n; lag++) {
        int32_t s = 0;
        for (int i = 0, j = lag; i < n; i++) {
            s += seq[i] > 0 ? x[j] : -(int32_t)x[j];
            if (++j == n) j = 0;
        }
        c[lag] = (float)s - m;                  /* the sequence sums to +1 */
        s2 += c[lag] * c[lag];
        if (fabsf(c[lag]) > fabsf(best)) { best = c[lag]; bi = lag; }
        if (yield && !(lag & 31)) yield();
    }
    *inverted = best < 0;
    const float rms = sqrtf(s2 / (float)n);
    *quality = rms > 0 ? fabsf(best) / rms : 0;
    const float a = fabsf(c[(bi + n - 1) % n]), b = fabsf(best), d = fabsf(c[(bi + 1) % n]);
    const float den = a - 2 * b + d;
    return (float)bi + (den != 0 ? 0.5f * (a - d) / den : 0);
}
