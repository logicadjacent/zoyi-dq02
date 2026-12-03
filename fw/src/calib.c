#include "calib.h"
#include "calstore.h"
#include "nvstore.h"
#include "hwmodel.h"
#include <stddef.h>
#include <string.h>
#include <stdio.h>

calib_t g_cal;
cal_proc_t g_calp;
const float calib_load_nominal[CAL_LOADS] = { 0.1f, 1, 10, 100, 1e3f, 1e4f, 1e5f, 1e6f, 1e7f };
const uint32_t calib_freq[CAL_NF] = { 100, 120, 1000, 10000, 100000 };
const float calib_level[CAL_NL] = { 0.6f, 0.3f, 0.1f };

#define BIT(fi, li) (1u << ((fi) * CAL_NL + (li)))
#define ALL_MASK 0x7FFFu
_Static_assert(sizeof(calib_t) <= NV_MAX_PAYLOAD, "calibration record too big for a page");

bool calib_all(uint16_t m) { return (m & ALL_MASK) == ALL_MASK; }

void calib_migrate_v2(calib_t *c)
{
    for (int f = 0; f < CAL_NF; f++) {
        const cplx_t k = hw_open_migration(calib_freq[f]);
        for (int l = 0; l < CAL_NL; l++) c->yopen[f][l] = cx_mul(c->yopen[f][l], k);
    }
}

void calib_load_flash(void)
{
    memset(&g_cal, 0, sizeof g_cal);
    if (nv_load(NV_CAL, CAL_VERSION, &g_cal, sizeof g_cal) == sizeof g_cal) return;
    /* older records end before the per-state battery zeros; they stay in RAM in the new form
     * and are written with the next calibration */
    const uint32_t old = offsetof(calib_t, b_z);
    for (int v = 3; v >= 2; v--) {
        memset(&g_cal, 0, sizeof g_cal);
        if (nv_load(NV_CAL, (uint16_t)v, &g_cal, sizeof g_cal) != old) continue;
        if (v == 2) calib_migrate_v2(&g_cal);
        if (g_cal.b_short) {            /* was taken in the state a short uses */
            g_cal.b_z[0] = cal_batt_raw_small(g_cal.b_r0);
            g_cal.b_zmask = 1;
        }
        return;
    }
    memset(&g_cal, 0, sizeof g_cal);
}

int calib_save_flash(void) { return nv_save(NV_CAL, CAL_VERSION, &g_cal, sizeof g_cal); }

/* ---- corrections ---- */

cplx_t calib_base(int fi, int li, cplx_t raw, bool *ok)
{
    float gain = 1;
    (void)fi;
    *ok = cal_gain(calib_level[li], cx_abs(raw), &gain);
    return cx(raw.re * gain, raw.im * gain);
}

static cplx_t load_factor(int fi, int li, cplx_t z)
{
    const uint16_t b = BIT(fi, li);
    int lo = -1, hi = -1;
    const float m = cx_abs(z);
    for (int k = 0; k < CAL_LOADS; k++) {
        if (!(g_cal.has_load[k] & b)) continue;
        if (g_cal.load_ohm[k] <= m) lo = k;
        else if (hi < 0) hi = k;
    }
    if (lo < 0 && hi < 0) return cx(1, 0);
    if (lo < 0) return g_cal.load[hi][fi][li];
    if (hi < 0) return g_cal.load[lo][fi][li];
    float t = logf(m / g_cal.load_ohm[lo]) / logf(g_cal.load_ohm[hi] / g_cal.load_ohm[lo]);
    cplx_t a = g_cal.load[lo][fi][li], c = g_cal.load[hi][fi][li];
    return cx(a.re + t * (c.re - a.re), a.im + t * (c.im - a.im));
}

/* Short and open removal. With Z measured through a series Zs and a shunt Yo:
 * Z = (Zm - Zs) / (1 - (Zm - Zs) * Yo). */
static cplx_t short_open(int fi, int li, cplx_t zb)
{
    const uint16_t b = BIT(fi, li);
    cplx_t d = zb;
    if (g_cal.has_short & b) d = cx_sub(d, g_cal.zshort[fi][li]);
    if (g_cal.has_open & b) {
        cplx_t t = cx_mul(d, g_cal.yopen[fi][li]);
        d = cx_div(d, cx(1 - t.re, -t.im));
    }
    return d;
}

cplx_t calib_correct(int fi, int li, cplx_t raw, bool *ok)
{
    const uint16_t b = BIT(fi, li);
    if (!((g_cal.has_short | g_cal.has_open) & b)) {
        /* nothing of ours: stock magnitude map */
        float z = cx_abs(raw);
        *ok = cal_apply(calib_level[li], &z);
        cplx_t c = *ok ? cx_polar(z, cx_arg(raw)) : raw;
        return cx_mul(c, load_factor(fi, li, c));
    }
    bool base_ok;
    cplx_t c = short_open(fi, li, calib_base(fi, li, raw, &base_ok));
    *ok = true;
    return cx_mul(c, load_factor(fi, li, c));
}

int calib_bstate(int sense, bool x385) { return sense == 0 ? (x385 ? 0 : 1) : sense == 1 ? (x385 ? 2 : 3) : -1; }

/* Gain and zero belong to the amplifier state. Below 5 ohm: (raw - zero of the state) / gain of
 * the state, the gain taken from the factory point that was measured in it; above, the factory
 * map (the zeros do not matter there). */
float calib_batt_r(float raw, int st)
{
    float r, g;
    const float z = st >= 0 && (g_cal.b_zmask >> st & 1) ? g_cal.b_z[st] : 0;
    if (st >= 0 && fabsf(raw) < 5.0f && cal_batt_gain(st, &g)) {
        r = (raw - z) / g;
        if (!(g_cal.b_zmask & 1) && st == 0) r = cal_batt_r(raw);   /* no short taken: factory zero */
    } else r = cal_batt_r(raw - z);
    if (g_cal.b_rload) r *= g_cal.b_kr;
    return r;
}

float calib_batt_v(float raw)
{
    float v = cal_batt_v(raw);
    if (g_cal.b_vzero) v -= g_cal.b_v0;
    if (v >= 0 && g_cal.b_vpos) v *= g_cal.b_kpos;
    if (v < 0 && g_cal.b_vneg) v *= g_cal.b_kneg;
    return v;
}

/* ---- procedure ---- */
#define SKIP_BLOCKS 3           /* let the new stimulus and range settle */
#define USE_BLOCKS  10
#define MAX_TRIES   6           /* windows tried before giving up on stability */
#define BATT_N      24

static calib_t s_new;           /* working copy: g_cal is untouched until the run passes */
static cplx_t s_sum;
static float s_sum2;
static int s_cnt, s_skip, s_try, s_clips;

static void fail(const char *fmt, float a, float b)
{
    char t[48];
    const int c = g_calp.step < g_calp.steps ? g_calp.step : g_calp.steps - 1;
    snprintf(t, sizeof t, fmt, (double)a, (double)b);
    if (g_calp.kind <= CP_LOAD)
        snprintf(g_calp.msg, sizeof g_calp.msg, "%luHz %.1fV: %s", (unsigned long)calib_freq[c / CAL_NL],
                 (double)calib_level[c % CAL_NL], t);
    else snprintf(g_calp.msg, sizeof g_calp.msg, "%s", t);
    g_calp.state = CS_FAIL;
}

static void window_reset(bool skip)
{
    s_sum = cx(0, 0);
    s_sum2 = 0;
    s_cnt = 0;
    s_clips = 0;
    s_skip = skip ? SKIP_BLOCKS : 0;
}

void calib_start(cal_kind_t kind, int load, float actual)
{
    memset(&g_calp, 0, sizeof g_calp);
    g_calp.kind = kind;
    g_calp.load = load;
    g_calp.actual = actual;
    g_calp.steps = kind <= CP_LOAD ? CAL_NF * CAL_NL : kind == CP_BATT_SHORT ? CAL_BSTATES : 1;
    g_calp.state = CS_RUN;
    s_new = g_cal;
    s_try = 0;
    window_reset(true);
}

void calib_abort(void) { g_calp.state = CS_IDLE; }

static void finish(void)
{
    calib_t old = g_cal;
    g_cal = s_new;
    int st = calib_save_flash();
    if (st != NV_OK) {
        g_cal = old;
        snprintf(g_calp.msg, sizeof g_calp.msg, "flash: %s", nv_strerror(st));
        g_calp.state = CS_FAIL;
        return;
    }
    snprintf(g_calp.msg, sizeof g_calp.msg, "saved (record %lu)", (unsigned long)nv_seq(NV_CAL));
    g_calp.state = CS_OK;
}

/* Judge the mean of one window on absolute limits, never against older calibration data. */
static bool accept(int fi, int li, cplx_t mean, float sd)
{
    bool ok;
    const uint16_t b = BIT(fi, li);
    const float m = cx_abs(mean);
    switch (g_calp.kind) {
    case CP_SHORT: {
        cplx_t z = calib_base(fi, li, mean, &ok);
        if (cx_abs(z) > 1.0f) { fail("short reads %.3f ohm (max %.0f)", cx_abs(z), 1); return false; }
        if (sd > 0.01f) { fail("unstable: +-%.4f ohm (max %.3f)", sd, 0.01f); return false; }
        s_new.zshort[fi][li] = z;
        s_new.has_short |= b;
        return true;
    }
    case CP_OPEN: {
        cplx_t z = calib_base(fi, li, mean, &ok);
        if (cx_abs(z) < 5e4f) { fail("open reads %.0f ohm (min %.0f)", cx_abs(z), 5e4f); return false; }
        if (sd > 0.5f * m && m < 2e6f) { fail("unstable: +-%.0f of %.0f ohm", sd, m); return false; }
        cplx_t y = cx_div(cx(1, 0), z);
        s_new.yopen[fi][li] = y;
        s_new.has_open |= b;
        return true;
    }
    default: {
        cplx_t z;
        uint16_t had[CAL_LOADS];                        /* measure without any load factor */
        memcpy(had, g_cal.has_load, sizeof had);
        memset(g_cal.has_load, 0, sizeof g_cal.has_load);
        z = calib_correct(fi, li, mean, &ok);
        memcpy(g_cal.has_load, had, sizeof had);
        const float r = cx_abs(z) / g_calp.actual;
        if (!(r > 0.8f && r < 1.25f)) { fail("reads %.4g ohm, expected %.4g", cx_abs(z), g_calp.actual); return false; }
        if (sd > 0.02f * m) { fail("unstable: +-%.4g of %.4g ohm", sd, m); return false; }
        s_new.load[g_calp.load][fi][li] = cx_div(cx(g_calp.actual, 0), z);
        s_new.load_ohm[g_calp.load] = g_calp.actual;
        s_new.has_load[g_calp.load] |= b;
        return true;
    }
    }
}

bool calib_feed(cplx_t raw, bool clip, int *fi, int *li)
{
    if (g_calp.state != CS_RUN || g_calp.kind > CP_LOAD) return false;
    if (s_skip > 0) { s_skip--; return false; }
    if (clip) s_clips++;
    s_sum = cx_add(s_sum, raw);
    s_sum2 += raw.re * raw.re + raw.im * raw.im;
    if (++s_cnt < USE_BLOCKS) return false;

    const int c = g_calp.step, f = c / CAL_NL, l = c % CAL_NL;
    cplx_t mean = cx(s_sum.re / s_cnt, s_sum.im / s_cnt);
    float var = s_sum2 / s_cnt - (mean.re * mean.re + mean.im * mean.im);
    float sd = var > 0 ? sqrtf(var) : 0;
    const int clips = s_clips;
    window_reset(false);
    g_calp.state = CS_RUN;
    if (clips > USE_BLOCKS / 2) fail("signal clips", 0, 0);
    else accept(f, l, mean, sd);
    if (g_calp.state == CS_FAIL) {
        if (++s_try < MAX_TRIES) { g_calp.state = CS_RUN; g_calp.msg[0] = 0; }
        return false;
    }
    s_try = 0;
    if (++g_calp.step >= g_calp.steps) { finish(); return false; }
    *fi = g_calp.step / CAL_NL;
    *li = g_calp.step % CAL_NL;
    window_reset(true);
    return true;
}

bool calib_feed_batt(float raw_r, float raw_v, bool r_valid, int now, int *bstate)
{
    if (g_calp.state != CS_RUN || g_calp.kind < CP_BATT_SHORT) return false;
    const bool zero = g_calp.kind == CP_BATT_SHORT;
    if (zero && now != g_calp.step) { *bstate = g_calp.step; return true; }     /* not in the wanted state yet */
    if (s_skip > 0) { s_skip--; return false; }
    if (g_calp.kind != CP_BATT_V && !r_valid) {
        if (++s_try > 60) fail("no stable resistance signal", 0, 0);
        return false;
    }
    const float r = zero ? raw_r : calib_batt_r(raw_r, now) / (g_cal.b_rload ? g_cal.b_kr : 1), v = cal_batt_v(raw_v);
    s_sum = cx_add(s_sum, cx(r, v));
    s_sum2 += g_calp.kind == CP_BATT_V ? v * v : r * r;
    if (++s_cnt < BATT_N) return false;
    const float mr = s_sum.re / s_cnt, mv = s_sum.im / s_cnt;
    const float m = g_calp.kind == CP_BATT_V ? mv : mr;
    float var = s_sum2 / s_cnt - m * m;
    float sd = var > 0 ? sqrtf(var) : 0;
    switch (g_calp.kind) {
    case CP_BATT_SHORT:                 /* zeroes V and the resistance of every state */
        if (fabsf(mr) > 0.1f) { fail("short reads %.4f ohm (max %.1f)", mr, 0.1f); return false; }
        if (fabsf(mv) > 0.5f) { fail("%.3f V present on the probes (max %.1f)", mv, 0.5f); return false; }
        if (sd > 0.005f) { fail("unstable: +-%.4f ohm (max %.3f)", sd, 0.005f); return false; }
        s_new.b_z[g_calp.step] = mr;
        s_new.b_zmask |= 1u << g_calp.step;
        if (!g_calp.step) { s_new.b_short = 1; s_new.b_v0 = mv; s_new.b_vzero = 1; }
        if (++g_calp.step < g_calp.steps) { window_reset(true); *bstate = g_calp.step; return true; }
        finish();
        return false;
    case CP_BATT_V: {
        float z = mv - (s_new.b_vzero ? s_new.b_v0 : 0);
        if (fabsf(g_calp.actual) < 0.5f) { fail("reference must be at least 0.5 V", 0, 0); return false; }
        float k = g_calp.actual / z;
        if (!(k > 0.8f && k < 1.25f)) { fail("reads %.4f V, expected %.4f", z, g_calp.actual); return false; }
        if (sd > 0.01f + 0.005f * fabsf(mv)) { fail("unstable: +-%.4f V", sd, 0); return false; }
        if (g_calp.actual > 0) { s_new.b_kpos = k; s_new.b_vpos = 1; }
        else { s_new.b_kneg = k; s_new.b_vneg = 1; }
        break;
    }
    default: {
        float k = g_calp.actual / mr;
        if (!(k > 0.7f && k < 1.4f)) { fail("reads %.4f ohm, expected %.4f", mr, g_calp.actual); return false; }
        if (sd > 0.02f * fabsf(mr)) { fail("unstable: +-%.4f ohm", sd, 0); return false; }
        s_new.b_kr = k; s_new.b_rload = 1;
        break;
    }
    }
    g_calp.step = 1;
    finish();
    return false;
}
