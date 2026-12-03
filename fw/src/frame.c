#include "frame.h"

static float s_cos[FRAME_N], s_sin[FRAME_N];
static uint32_t s_bin = 0xFFFFFFFF;

void frame_set_bin(uint32_t bin)
{
    if (bin == s_bin) return;
    s_bin = bin;
    for (int n = 0; n < FRAME_N; n++) {
        float a = 2.0f * (float)M_PI * (float)((bin * n) % FRAME_N) / FRAME_N;
        s_cos[n] = cosf(a);
        s_sin[n] = sinf(a);
    }
}

void frame_dft(const uint16_t *x, chan_t *out)
{
    float sr = 0, si = 0;
    uint16_t mn = 0xFFFF, mx = 0;
    for (int n = 0; n < FRAME_N; n++) {
        uint16_t v = x[n];
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        sr += v * s_cos[n];
        si -= v * s_sin[n];
    }
    out->c = cx(sr, si);
    out->min = mn;
    out->max = mx;
}

static float median(float *a, int n)
{
    for (int i = 1; i < n; i++) {
        float v = a[i];
        int j = i - 1;
        while (j >= 0 && a[j] > v) { a[j + 1] = a[j]; j--; }
        a[j + 1] = v;
    }
    return n & 1 ? a[n / 2] : 0.5f * (a[n / 2 - 1] + a[n / 2]);
}

cplx_t robust_mean(const cplx_t *v, int n, float *spread)
{
    float t[64], d[64];
    cplx_t med;
    *spread = 0;
    if (n > 64) n = 64;
    if (n <= 0) return cx(0, 0);
    for (int i = 0; i < n; i++) t[i] = v[i].re;
    med.re = median(t, n);
    for (int i = 0; i < n; i++) t[i] = v[i].im;
    med.im = median(t, n);
    for (int i = 0; i < n; i++) t[i] = d[i] = cx_abs(cx_sub(v[i], med));
    const float mad = median(t, n);
    *spread = 1.48f * mad;
    cplx_t s = cx(0, 0);
    int k = 0;
    for (int i = 0; i < n; i++)
        if (n < 5 || d[i] <= 6.0f * mad) { s = cx_add(s, v[i]); k++; }
    return k ? cx(s.re / k, s.im / k) : med;
}
