#include "battir.h"
#include "analog.h"
#include "cs1237.h"
#include "frame.h"
#include "hal.h"
#include <string.h>

#define BLOCK_FRAMES 100
#define SETTLE_FRAMES 6
#define MAX_CHANGES 24

const float bir_amp_v[4] = { 0.1f, 0.3f, 0.7f, 1.4f };
const uint16_t bir_sense_ohm[3] = { 20, 200, 2000 };

bir_change_t bir_update(bir_range_t *r, uint16_t vmin, uint16_t vmax)
{
    const int p2p = vmax - vmin;
    if (p2p < 3401 && vmax < 4001 && vmin > 99) {
        if (p2p >= 300) return BIR_STABLE;
        if (r->sense == 2) {
            if (r->amp < 3) { r->amp++; return BIR_AMP; }
            r->sense = 1;
            return BIR_SENSE;
        }
        if (r->sense == 1) { r->sense = 0; return BIR_SENSE; }
        if (!r->x385) { r->x385 = true; return BIR_GAIN; }
        return BIR_STABLE;
    }
    if (r->x385) { r->x385 = false; return BIR_GAIN; }
    if (r->sense < 2) { r->sense++; return BIR_SENSE; }
    if (r->amp > 0) { r->amp--; return BIR_AMP; }
    return BIR_STABLE;
}

static bir_range_t s_rng;
static int s_settle, s_changes;
static cplx_t s_vs, s_is;
static uint32_t s_n;
static battir_t s_q;
static bool s_new_q, s_have_v, s_fixed;
static float s_volt;
static uint32_t s_volt_t;

static void restart(void)
{
    s_settle = SETTLE_FRAMES;
    s_vs = s_is = cx(0, 0);
    s_n = 0;
    an_capture_restart();
}

void battir_start(void)
{
    s_rng.amp = 3;
    s_rng.sense = 0;
    s_rng.x385 = true;
    s_changes = 0;
    s_fixed = false;
    s_have_v = false;
    s_new_q = false;
    an_battery_start(bir_amp_v[s_rng.amp]);
    frame_set_bin(an_bin());
    restart();
}

void battir_poll(void)
{
    float v;
    if (cs1237_poll(&v)) {
        s_volt = v;
        s_have_v = true;
        s_volt_t = millis();
    } else if (s_have_v && millis() - s_volt_t > 3000) s_have_v = false;

    const uint16_t *bv, *bi;
    if (!an_frame_take(&bv, &bi)) return;
    chan_t cv, ci;
    frame_dft(bv, &cv);
    frame_dft(bi, &ci);
    an_frame_release();
    if (s_settle > 0) { s_settle--; return; }
    if (!s_fixed && s_changes < MAX_CHANGES) {
        bir_change_t c = bir_update(&s_rng, cv.min, cv.max);
        if (c != BIR_STABLE) {
            s_changes++;
            if (c == BIR_AMP) an_battery_amp(bir_amp_v[s_rng.amp]);
            else if (c == BIR_SENSE) an_battery_sense(bir_sense_ohm[s_rng.sense]);
            else an_battery_gain(s_rng.x385);
            restart();
            return;
        }
    }
    s_vs = cx_add(s_vs, cv.c);
    s_is = cx_add(s_is, ci.c);
    if (++s_n < BLOCK_FRAMES) return;
    s_changes = 0;

    const float d = s_is.re * s_is.re + s_is.im * s_is.im;
    battir_t *q = &s_q;
    memset(q, 0, sizeof *q);
    /* Re(V * conj(I)) / |I|^2, scaled by sense / gain (stock) */
    if (d > 0)
        q->r = (s_vs.re * s_is.re + s_vs.im * s_is.im) / d * (float)bir_sense_ohm[s_rng.sense] / (s_rng.x385 ? 385.0f : 35.0f);
    q->p2p_v = cv.max - cv.min;
    q->p2p_i = ci.max - ci.min;
    q->r_valid = d > 0 && cx_abs(s_is) / (float)s_n / (FRAME_N / 2) > 4.0f && cv.max < 4090 && cv.min > 5;
    q->v = s_volt;
    q->v_valid = s_have_v;
    q->range = s_rng;
    s_vs = s_is = cx(0, 0);
    s_n = 0;
    s_new_q = true;
}

bool battir_get(battir_t *out)
{
    if (!s_new_q) return false;
    *out = s_q;
    s_new_q = false;
    return true;
}

void battir_fix(int amp, int sense, bool x385)
{
    battir_start();
    if (amp < 0) return;
    s_rng.amp = (uint8_t)(amp > 3 ? 3 : amp);
    s_rng.sense = (uint8_t)(sense > 2 ? 2 : sense < 0 ? 0 : sense);
    s_rng.x385 = x385;
    s_fixed = true;
    an_battery_sense(bir_sense_ohm[s_rng.sense]);
    an_battery_gain(x385);
    an_battery_amp(bir_amp_v[s_rng.amp]);
    restart();
}

const battir_t *battir_last(void) { return &s_q; }
