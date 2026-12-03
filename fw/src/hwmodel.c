#include "hwmodel.h"

/* PGA113 -3 dB bandwidth (Hz) per gain index, single pole. Fitted to the phase steps of an
 * inductor with forced gains; index 0 is the reference, index 7 is extrapolated. */
static const float k_bw_v[8] = { 0, 33.7e6f, 4.90e6f, 2.97e6f, 1.06e6f, 0.66e6f, 0.303e6f, 0.15e6f };
static const float k_bw_i[8] = { 0, 28.6e6f, 5.6e6f, 2.97e6f, 1.06e6f, 0.66e6f, 0.303e6f, 0.15e6f };
/* The voltage channel is this much later than the current channel. */
#define SKEW_S 120.5e-9f
/* Feedback capacitance of the current amplifier per range resistor. The 100k range also needs a
 * higher-order term: from one part measured on the 10k and the 100k range, 100k/10k is 1.00 at
 * +2.6 deg (10 kHz) and 1.116 at +28.8 deg (100 kHz). */
static const float k_cf[4] = { 0, 0, 2.3e-12f, 7.45e-12f };
static const float k_r[4] = { 100, 1e3f, 1e4f, 1e5f };


static cplx_t lowpass(float f, float bw) { return bw > 0 ? cx_div(cx(1, 0), cx(1, f / bw)) : cx(1, 0); }

cplx_t hw_error(uint32_t freq, uint8_t range, uint8_t g1, uint8_t g2)
{
    const float f = (float)freq, w = 2 * (float)M_PI * f;
    const cplx_t v = cx_mul(lowpass(f, k_bw_v[g1 & 7]), cx_polar(1, -w * SKEW_S));
    cplx_t amp = cx(1, w * k_r[range & 3] * k_cf[range & 3]);
    if (range == 3) {
        const float u = f / 1e5f;
        amp.re -= 0.030f * u * u;
        amp.im += 0.084f * u * u * u;
    }
    const cplx_t i = cx_div(lowpass(f, k_bw_i[g2 & 7]), amp);
    return cx_div(v, i);
}

/* rc6 used a plain 6.8 pF for the 100k range. Open data recorded then (always on that range) is
 * corrected by this factor: y_new = y_old * factor. */
cplx_t hw_open_migration(uint32_t freq)
{
    const float w = 2 * (float)M_PI * (float)freq;
    const cplx_t old = cx(1, w * 1e5f * 6.8e-12f);
    const cplx_t now = cx_div(hw_error(freq, 3, 0, 0), cx_polar(1, -w * SKEW_S));
    return cx_div(now, old);
}
