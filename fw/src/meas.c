#include "meas.h"
#include "analog.h"
#include "frame.h"
#include "hal.h"
#include "hwmodel.h"
#include <string.h>

#define SETTLE_FRAMES 3
#define SETTLE_MS 8                     /* 3 frames are only 0.5 ms at 100 kHz */

static uint32_t s_freq = 1000;
static range_t s_rng;
static int s_settle;
static uint32_t s_settle_until;
static cplx_t s_v, s_i;                  /* coherent sums: frames start at a fixed DAC phase */
static uint32_t s_n, s_clips, s_gap0;
static meas_result_t s_res;
static bool s_new;

/* 100 ms per block at every frequency (one frame: 1 period below 10 kHz, then 4, 16): whole
 * periods of 50 and 60 Hz, so hum cancels in the coherent sum as long as no frame is lost. */
uint32_t meas_block_frames(uint32_t f)
{
    return f <= 100 ? 10 : f <= 120 ? 12 : f <= 1000 ? 100 : f <= 10000 ? 250 : 625;
}

static void restart(void)
{
    s_settle = SETTLE_FRAMES;
    s_settle_until = millis() + SETTLE_MS;
    s_v = s_i = cx(0, 0);
    s_n = s_clips = 0;
    an_capture_restart();
}

static void apply_range(void)
{
    an_set_pga(1, s_rng.g1);
    an_set_step(s_rng.step);
}

void meas_init(void)
{
    an_init();
    apply_range();
}

void meas_config(uint32_t f, float level, float bias)
{
    s_freq = f;
    an_set_stimulus(f, level, bias);
    frame_set_bin(an_bin());
    range_reset(&s_rng);
    apply_range();
    s_new = false;
    restart();
}

void meas_force_gain(uint8_t g) { s_rng.force_g1 = g; restart(); }

void meas_set_range(uint8_t manual)
{
    range_set_manual(&s_rng, manual);
    apply_range();
    restart();
}

void meas_poll(void)
{
    const uint16_t *bv, *bi;
    if (!an_frame_take(&bv, &bi)) return;
    chan_t v, i;
    frame_dft(bv, &v);
    frame_dft(bi, &i);
    an_frame_release();
    if (s_settle > 0 || (int32_t)(millis() - s_settle_until) < 0) { if (s_settle > 0) s_settle--; return; }

    uint8_t cr, cg;
    range_decode(s_rng.step, &cr, &cg);
    const float zf = cx_abs(v.c) / (cx_abs(i.c) + 1e-6f) * an_range_ohms[cr] * (float)range_pga_gain[cg] / (float)range_pga_gain[s_rng.g1];
    const range_frame_t rf = { v.min, v.max, i.min, i.max, cx_abs(v.c) / (FRAME_N / 4), cx_abs(i.c) / (FRAME_N / 4), zf };
    if (range_update(&s_rng, &rf, s_freq)) {
        apply_range();
        restart();
        return;
    }

    if (range_clipped(&rf)) s_clips++;          /* not a reading, e.g. a manual range far above the part */
    if (!s_n) s_gap0 = an_dropped;
    s_v = cx_add(s_v, v.c);
    s_i = cx_add(s_i, i.c);
    if (++s_n < meas_block_frames(s_freq)) return;
    const float nrm = 1.0f / (float)s_n;
    const cplx_t av = cx(s_v.re * nrm, s_v.im * nrm), ai = cx(s_i.re * nrm, s_i.im * nrm);
    s_v = s_i = cx(0, 0);
    s_n = 0;
    if (ai.re == 0 && ai.im == 0) return;

    uint8_t range, g2;
    range_decode(s_rng.step, &range, &g2);
    const float k = an_range_ohms[range] * (float)range_pga_gain[g2] / (float)range_pga_gain[s_rng.g1];
    const cplx_t z = cx_div(av, ai);
    const cplx_t hw = hw_error(s_freq, range, s_rng.g1, g2);

    meas_result_t *q = &s_res;
    memset(q, 0, sizeof *q);
    q->raw = cx(z.re * k, z.im * k);
    q->z = cx_div(q->raw, hw);
    q->amp_v = cx_abs(av) / (FRAME_N / 2);
    q->amp_i = cx_abs(ai) / (FRAME_N / 2);
    q->step = s_rng.step; q->range = range; q->g1 = s_rng.g1; q->g2 = g2;
    q->p2p_v = v.max - v.min; q->p2p_i = i.max - i.min;
    q->mid_v = (v.max + v.min) / 2; q->mid_i = (i.max + i.min) / 2;
    q->clip = s_clips * 10 > meas_block_frames(s_freq) || range_amp_over(2 * q->amp_i, s_rng.step);
    s_clips = 0;
    q->forced = s_rng.forced;
    q->gaps = (uint16_t)(an_dropped - s_gap0);
    s_new = true;
}

bool meas_get(meas_result_t *out)
{
    if (!s_new) return false;
    *out = s_res;
    s_new = false;
    return true;
}
