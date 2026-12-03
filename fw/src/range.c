#include "range.h"

#define V_UP_PP      1400.0f
#define V_DOWN_PP    3600.0f
#define I_UP_PP      1100.0f
#define I_DOWN_PP    2900.0f
#define V_PRED_PP    3300.0f
#define I_PRED_PP    2750.0f
/* The current (transimpedance) amplifier in front of the PGA is linear only to about 1800
 * counts p2p at gain 1; stock lets it go to 2900 and reads up to 15 % wrong there (measured:
 * 535 ohm as 617). Both limits are referred to its output, i.e. divided by the PGA gain. */
#define I_AMP_MAX    1850.0f
#define I_AMP_PRED   1700.0f
#define PRED_MAX     3930       /* a raise must be predicted to keep the envelope inside these */
#define PRED_MIN     165
#define ADC_MID      2048
#define Z_DOWN       25.0f      /* leave a range if |Z| < R / 25 ... */
#define Z_UP         12.0f      /* ... enter it only if |Z| > R / 12 */

const uint8_t range_pga_gain[8] = { 1, 2, 5, 10, 20, 50, 100, 200 };
static const float k_ohms[4] = { 100, 1e3f, 1e4f, 1e5f };
static const uint8_t k_steps[RANGE_STEPS][2] = {
    {0,0},{0,1},{0,2}, {1,0},{1,1},{1,2}, {2,0},{2,1},{2,2}, {3,0},{3,1},{3,2},{3,3},{3,4},
};

void range_decode(uint8_t step, uint8_t *range, uint8_t *gain2)
{
    if (step >= RANGE_STEPS) step = RANGE_STEPS - 1;
    *range = k_steps[step][0];
    *gain2 = k_steps[step][1];
}

static void limits(const range_t *r, uint8_t *lo, uint8_t *hi)
{
    static const uint8_t first[4] = { 0, 3, 6, 9 }, last[4] = { 2, 5, 8, RANGE_AUTO_MAX };
    if (r->manual == 0) { *lo = 0; *hi = RANGE_AUTO_MAX; }
    else if (r->manual <= 4) { *lo = first[r->manual - 1]; *hi = last[r->manual - 1]; }
    else if (r->manual == RANGE_HIGH) { *lo = 9; *hi = RANGE_STEPS - 1; }
    else *lo = *hi = r->manual - RANGE_STEP0 < RANGE_STEPS ? r->manual - RANGE_STEP0 : RANGE_STEPS - 1;
}

static void env_reset(range_t *r)
{
    r->env_n = r->env_clip = 0;
    r->isum = 0;
    r->vmin = r->imin = 0xFFFF;
    r->vmax = r->imax = 0;
}

void range_reset(range_t *r)
{
    r->changes = 0;
    r->bv = r->bi = (range_block_t){ 0, 0, 0, 0 };
    r->forced = false;
    env_reset(r);
}

void range_set_manual(range_t *r, uint8_t manual)
{
    uint8_t lo, hi;
    r->manual = manual;
    limits(r, &lo, &hi);
    if (r->step < lo) r->step = lo;
    if (r->step > hi) r->step = hi;
    range_reset(r);
}

/* The amplifiers saturate before the ADC does. */
bool range_clipped(const range_frame_t *f)
{
    return f->vmax - f->vmin > 3700 || f->imax - f->imin > 3500 || f->vmax >= 4030 || f->imax >= 4030 || f->vmin <= 60 || f->imin <= 60;
}

bool range_amp_over(float ipp, uint8_t step)
{
    uint8_t r, g;
    range_decode(step, &r, &g);
    return ipp / (float)range_pga_gain[g] > 2000.0f;
}

static uint16_t frames_per(uint32_t freq, uint32_t ms)
{
    /* one frame: 1 period below 10 kHz, 4 from 10 kHz, 16 from 100 kHz */
    const uint32_t fps = freq >= 100000 ? freq / 16 : freq >= 10000 ? freq / 4 : freq;
    const uint32_t n = (fps * ms + 999) / 1000;
    return (uint16_t)(n < 2 ? 2 : n > 60000 ? 60000 : n);
}

static int scale(int x, int num, int den) { return ADC_MID + (x - ADC_MID) * num / den; }

/* A raise had to be taken back: do not repeat it for a while unless the signal changes. */
static void block(range_block_t *b, uint8_t lim, float ref, uint32_t freq)
{
    if (b->lim != lim || !b->wait) b->fails = b->lim == lim ? b->fails : 0;
    if (b->fails < 4) b->fails++;
    b->lim = lim;
    b->ref = ref;
    b->wait = frames_per(freq, 1500u << b->fails);      /* 3, 6, 12, 24 s */
}

static bool blocked(const range_block_t *b, uint8_t at, float now)
{
    if (!b->wait || at < b->lim) return false;
    return now > 0.7f * b->ref && now < 1.4f * b->ref;
}

static bool changed(range_t *r)
{
    r->changes++;
    env_reset(r);
    return true;
}

bool range_update(range_t *r, const range_frame_t *f, uint32_t freq)
{
    const uint8_t gmax = freq >= 100000 ? 5 : 6;    /* stock: x10 at 100 kHz; we know the PGA's phase, so x50 */
    uint8_t lo, hi, cr, cg;
    limits(r, &lo, &hi);
    range_decode(r->step, &cr, &cg);
    if (r->bv.wait) r->bv.wait--;
    if (r->bi.wait) r->bi.wait--;

    /* envelope of the last mains period or more */
    const uint16_t want = frames_per(freq, 21);
    if (r->env_n >= 4 * want) env_reset(r);
    r->env_n++;
    if (f->vmin < r->vmin) r->vmin = f->vmin;
    if (f->vmax > r->vmax) r->vmax = f->vmax;
    if (f->imin < r->imin) r->imin = f->imin;
    if (f->imax > r->imax) r->imax = f->imax;
    const bool v_rail = f->vmax >= 4030 || f->vmin <= 60, i_rail = f->imax >= 4030 || f->imin <= 60;
    if (v_rail || i_rail) r->env_clip++;

    if (r->force_g1) {                              /* diagnostics */
        const uint8_t want_g = r->force_g1 - 1;
        if (r->g1 != want_g) { r->g1 = want_g; return changed(r); }
        r->forced = v_rail || i_rail || range_amp_over(f->ipp, r->step);
        return false;
    }
    if (r->g1 > gmax) { r->g1 = gmax; return changed(r); }

    /* signal itself too big: at once. Rails touched (hum, offset): when it happens in more
     * than a tenth of the frames of a mains period. */
    const bool often = r->env_clip > 1 && r->env_clip * 10 > want;
    const bool v_bad = f->vpp >= V_DOWN_PP || f->vmax - f->vmin > 3700 || (v_rail && often);
    /* near the limit use the mean over a mains period: hum leaks into single short frames */
    r->isum += f->ipp;
    const float imean = r->isum / (float)r->env_n;
    const float g = (float)range_pga_gain[cg], amp = imean / g;
    const bool amp_bad = f->ipp / g > 1.3f * I_AMP_MAX || (amp > I_AMP_MAX && r->env_n >= want);
    const bool i_bad = amp_bad || f->ipp > I_DOWN_PP || f->imax - f->imin > 3500 || (i_rail && often);
    if (r->changes < RANGE_MAX_CHANGES || r->forced) {
        if (v_bad && r->g1 > 0) {
            r->g1--;
            block(&r->bv, r->g1, f->vpp * (float)range_pga_gain[r->g1] / (float)range_pga_gain[r->g1 + 1], freq);
            return changed(r);
        }
        if (i_bad && r->step > lo) {
            r->step--;
            uint8_t nr, ng;
            range_decode(r->step, &nr, &ng);
            const float ref = imean * k_ohms[nr] / k_ohms[cr] * (float)range_pga_gain[ng] / g;
            block(&r->bi, r->step, ref, freq);
            return changed(r);
        }
        /* too high a range for this impedance: with R >> Z the current stays full scale while
         * the DUT voltage drowns, and the level limits alone never leave that range */
        if (cr > 0 && f->z * Z_DOWN < k_ohms[cr]) {
            const uint8_t t = (uint8_t)((cr - 1) * 3);
            if (t >= lo) { r->step = t; return changed(r); }
        }
    }
    r->forced = v_bad || i_bad;

    /* more gain: far too small at once, otherwise after a full mains period of envelope */
    const bool env_ok = r->env_n >= want;
    if (r->changes < RANGE_MAX_CHANGES) {
        if (f->vpp < V_UP_PP && r->g1 < gmax && (env_ok || f->vpp < V_UP_PP / 4) && !blocked(&r->bv, r->g1, f->vpp)) {
            const int num = range_pga_gain[r->g1 + 1], den = range_pga_gain[r->g1];
            if (f->vpp * (float)num / (float)den <= V_PRED_PP && scale(r->vmax, num, den) <= PRED_MAX && scale(r->vmin, num, den) >= PRED_MIN) {
                r->g1++;
                return changed(r);
            }
        }
        if (imean < I_UP_PP && r->step < hi && (env_ok || f->ipp < I_UP_PP / 4) && !blocked(&r->bi, r->step, imean)) {
            uint8_t nr, ng;
            range_decode(r->step + 1, &nr, &ng);
            const int num = range_pga_gain[ng], den = range_pga_gain[cg];
            /* Inside one range the result is predictable; across ranges only if Z is worth it. */
            if (nr != cr ? f->z * Z_UP > k_ohms[nr] && amp * k_ohms[nr] / k_ohms[cr] <= I_AMP_PRED
                         : (imean * (float)num / (float)den <= I_PRED_PP && scale(r->imax, num, den) <= PRED_MAX && scale(r->imin, num, den) >= PRED_MIN)) {
                r->step++;
                return changed(r);
            }
        }
    }
    /* Settled for a while, or given up for now: start counting again. Giving up lasts until
     * the envelope has been quiet for 5 mains periods. */
    if (r->env_n >= 4 * want && r->changes < RANGE_MAX_CHANGES) r->changes = 0;
    if (r->changes >= RANGE_MAX_CHANGES && r->env_n >= 4 * want && !r->env_clip) r->changes = 12;
    return false;
}
