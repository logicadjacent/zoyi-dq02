#include "app.h"
#include "calib.h"
#include "hal.h"
#include "frame.h"
#include "therm.h"
#include <math.h>
#include <string.h>

app_t g_app;
float g_hist[HIST_N];
int g_hist_len, g_hist_head;
void (*app_raw_hook)(const meas_result_t *q);
void (*app_batt_hook)(const battir_t *q);
bool app_calibrating;
static bool s_update;
static int app_slot(void);
static uint32_t s_activity;

const char *const k_mode_name[MODE_COUNT] = { "AUTO", "R", "C", "L", "Z", "ECAP", "BATT", "THERM" };
const char *const k_speed_name[SPD_COUNT] = { "QUICK", "FAST", "MED", "SLOW" };
const char *const k_eq_name[EQ_COUNT] = { "AUTO", "SER", "PAR" };

#define EQ_AUTO_PAR_OHMS 10000.0f
#define STABLE_REL   0.05f      /* spread above 5 % of |Z| is not a reading ... */
#define STABLE_ABS   0.010f     /* ... unless it is below 10 mohm */
#define RING 4                  /* blocks the stability guard looks at */
#define WIN_MAX 32

/* Readout period. Same times as v0.2.1, where a frame took two signal periods. */
uint32_t app_window_ms(int spd, uint32_t f, bool batt)
{
    static const uint16_t low[] = { 450, 900, 1900 }, k1[] = { 240, 480, 1000 }, hi[] = { 330, 660, 1000 }, bt[] = { 200, 450, 920 };
    if (spd == SPD_QUICK) return 0;             /* every block */
    const uint16_t *t = batt ? bt : f < 1000 ? low : f == 1000 ? k1 : hi;
    return t[spd - SPD_FAST];
}

/* Secondary choices; the first one is the default for the mode. */
const uint8_t *app_secondaries(int prim, int mode, int *n)
{
    static const uint8_t r[] = { P_TH, P_X, P_Z, P_Q }, c[] = { P_ESR, P_D, P_TH, P_X, P_Z, P_Q },
                         l[] = { P_R, P_Q, P_TH, P_X, P_Z, P_D }, z[] = { P_TH, P_R, P_X, P_D, P_Q },
                         b[] = { P_RB }, th[] = { P_R };
    const uint8_t *t;
    int k;
    if (mode == MODE_BATT) { t = b; k = sizeof b; }
    else if (mode == MODE_THERM) { t = th; k = sizeof th; }
    else if (prim == P_C) { t = c; k = sizeof c; }
    else if (prim == P_L) { t = l; k = sizeof l; }
    else if (prim == P_R) { t = r; k = sizeof r; }
    else { t = z; k = sizeof z; }
    *n = k;
    return t;
}

static int mode_prim(int mode)
{
    switch (mode) {
    case MODE_R: return P_R;
    case MODE_C: case MODE_ECAP: return P_C;
    case MODE_L: return P_L;
    case MODE_BATT: return P_V;
    case MODE_THERM: return P_T;
    default: return P_Z;
    }
}

unit_t app_unit(int p)
{
    switch (p) {
    case P_C: return U_FARAD;
    case P_L: return U_HENRY;
    case P_TH: return U_DEG;
    case P_D: case P_Q: return U_NONE;
    case P_V: return U_VOLT;
    case P_T: return U_CELSIUS;
    default: return U_OHM;
    }
}

const char *app_label(const reading_t *r, int p)
{
    switch (p) {
    case P_R: return r->par ? "Rp" : "Rs";
    case P_C: return r->par ? "Cp" : "Cs";
    case P_L: return r->par ? "Lp" : "Ls";
    case P_X: return r->par ? "Xp" : "Xs";
    case P_Z: return "Z";
    case P_TH: return "θ";
    case P_D: return "D";
    case P_Q: return "Q";
    case P_ESR: return "ESR";
    case P_V: return "V";
    case P_T: return "T";
    default: return "R";
    }
}

/* All parameters from the corrected impedance. */
void app_compute(reading_t *r)
{
    const float w = 2.0f * (float)M_PI * (float)calib_freq[g_app.fi];
    const float rs = r->z.re, xs = r->z.im, zm = cx_abs(r->z);
    const cplx_t y = cx_div(cx(1, 0), r->z);
    const int mode = g_app.mode;
    uint8_t eq = mode == MODE_ECAP || mode == MODE_THERM ? EQ_SER : g_app.eq;
    r->par = eq == EQ_PAR || (eq == EQ_AUTO && zm >= EQ_AUTO_PAR_OHMS);
    const float d = xs != 0 ? fabsf(rs / xs) : INFINITY;

    r->prim = (uint8_t)(mode == MODE_AUTO ? g_app.auto_prim : mode_prim(mode));

    r->p[P_R] = r->par ? 1.0f / y.re : rs;
    r->p[P_C] = r->par ? y.im / w : -1.0f / (w * xs);
    r->p[P_L] = r->par ? -1.0f / (w * y.im) : xs / w;
    r->p[P_X] = r->par ? -1.0f / y.im : xs;
    r->p[P_Z] = zm;
    r->p[P_TH] = cx_arg(r->z) * 180.0f / (float)M_PI;
    r->p[P_D] = d;
    r->p[P_Q] = rs != 0 ? fabsf(xs / rs) : INFINITY;
    r->p[P_ESR] = rs;
    r->p[P_V] = r->p[P_RB] = NAN;
    r->p[P_T] = mode == MODE_THERM ? therm_temp(g_set.th_type, rs) : NAN;
}


static cplx_t s_ring[RING], s_win[WIN_MAX];
static int s_rn, s_rh, s_wn;

/* ---- validity guard ---- */
const char *app_inv_text(inv_t i)
{
    static const char *const t[] = { "", "measuring", "unstable", "negative", "out of limits", "clipping", "no signal" };
    return t[i];
}

static int lim_of(int p) { return p == P_R || p == P_T ? LIM_R : p == P_C ? LIM_C : p == P_L ? LIM_L : p == P_V ? LIM_BV : p == P_RB ? LIM_BR : LIM_Z; }

static bool high_range(void);
static bool in_limits(int p, float v)
{
    const int l = lim_of(p);
    const float a = fabsf(v), lo = limit_value(l, 0, g_set.lim_lo[l]), hi = limit_value(l, 1, g_set.lim_hi[l]);
    return a >= lo && a <= hi;
}

/* RANGE "High": anything that measures is shown, as in v0.2.1. */
static bool high_range(void) { return g_app.range == RANGE_HIGH; }

/* High impedances are noisier by nature: the current is tiny and the leads pick up hum. */
static float stable_rel(float zm)
{
    if (high_range()) return 0.40f;
    return zm < 2e4f ? STABLE_REL : zm < 2e5f ? 0.10f : zm < 1e6f ? 0.15f : 0.20f;
}

/* spread: robust sd in ohm of the blocks behind r->z */
static inv_t judge(reading_t *r, float spread)
{
    if (!isfinite(r->z.re) || !isfinite(r->z.im)) return INV_SIGNAL;
    if (r->m.clip) return INV_CLIP;          /* also without the guard: the value is simply wrong */
    if (g_set.guard == GUARD_OFF) return INV_NONE;
    const float zm = cx_abs(r->z);
    if (r->m.amp_i < (high_range() ? 0.2f : 1.0f)) return INV_SIGNAL;
    if (spread > STABLE_ABS && spread > stable_rel(zm) * zm) return INV_UNSTABLE;
    float v = r->p[r->prim];
    if (r->prim == P_T) {                       /* the resistance must be sane, the temperature in the model */
        if (!in_limits(P_R, r->p[P_R]) || r->p[P_R] <= 0) return INV_LIMIT;
        return isfinite(v) ? INV_NONE : INV_LIMIT;
    }
    if (r->prim == P_R && v < 0) {
        if (v < -(0.005f + 3.0f * spread)) return INV_NEGATIVE;
        r->p[P_R] = v = 0;                      /* a short, within the noise */
    } else if (v < 0 && r->prim != P_Z) return INV_NEGATIVE;
    if (r->p[P_ESR] < 0 && r->p[P_ESR] > -(0.005f + 3.0f * spread)) r->p[P_ESR] = 0;
    if (!isfinite(v)) return INV_SIGNAL;
    if (high_range() ? !(fabsf(v) < 1e9f) : !in_limits(r->prim, v)) return INV_LIMIT;
    return INV_NONE;
}

/* The blocks in the ring must agree with their median, one exception out of four allowed.
 * (The median spread alone is satisfied by any two similar blocks out of three.) */
static bool ring_agrees(cplx_t mid)
{
    float lim = 2 * stable_rel(cx_abs(mid)) * cx_abs(mid);
    if (lim < 2 * STABLE_ABS) lim = 2 * STABLE_ABS;
    int k = 0;
    for (int i = 0; i < s_rn; i++) if (cx_abs(cx_sub(s_ring[i], mid)) <= lim) k++;
    return k >= 3;
}

static cplx_t correct(const meas_result_t *m, bool *ok)
{
    *ok = false;
    return g_set.use_cal ? calib_correct(g_app.fi, g_app.li, m->z, ok) : m->raw;
}

/* AUTO: the type follows the averaged impedance and must win three blocks in a row. */
static uint8_t classify(cplx_t z, float spread, uint8_t cur)
{
    const float x = fabsf(z.im), r = fabsf(z.re), zm = cx_abs(z);
    const float lim = cur == P_R ? 0.14f : 0.10f;           /* |X|/R with hysteresis */
    if (x < lim * r) return P_R;
    if (zm < 0.02f && z.im > 0) return P_R;                 /* shorted clips, not an inductor */
    if (x < 4.0f * spread || zm < 0.005f) return P_R;       /* sign of X is only noise */
    return z.im > 0 ? P_L : P_C;
}

static void auto_update(cplx_t z, float spread)
{
    static uint8_t cand, n;
    const uint8_t t = classify(z, spread, g_app.auto_prim);
    if (t == g_app.auto_prim) { n = 0; return; }
    if (t != cand) { cand = t; n = 0; }
    if (++n < 3) return;
    n = 0;
    g_app.auto_prim = t;
    g_app.rd.valid = false;             /* the old value belongs to another quantity */
    g_app.rel = g_app.tol = false;
    app_hist_clear();
}

static void hist_add(float v)
{
    if (isnan(v) && (!g_hist_len || isnan(g_hist[(g_hist_head + HIST_N - 1) % HIST_N]))) return;    /* one gap is enough */
    g_hist[g_hist_head] = v;
    g_hist_head = (g_hist_head + 1) % HIST_N;
    if (g_hist_len < HIST_N) g_hist_len++;
}

/* ---- blocks: guard ring + readout window ---- */
static uint32_t s_wt, s_last_block;
static int s_badq;                      /* invalid blocks in a row */
#define BLOCK_TIMEOUT_MS 500

void app_window_reset(void)
{
    s_wn = 0;
    s_wt = millis();
}

static void show(const reading_t *r, inv_t inv)
{
    if (g_app.hold) return;
    if (inv == INV_NONE) g_app.rd = *r;
    g_app.inv = inv;
    s_update = true;
}

static bool window_due(void)
{
    uint32_t w = g_app.ms_override ? g_app.ms_override : app_window_ms(g_app.speed, calib_freq[g_app.fi], app_is_batt());
    if (high_range() && !app_is_batt() && w < 500) w = 500;
    if (s_wn < WIN_MAX && millis() - s_wt + 20 < w) return false;
    s_wt = millis();
    return true;
}

static void ring_add(cplx_t z)
{
    s_ring[s_rh] = z;
    s_rh = (s_rh + 1) % RING;
    if (s_rn < RING) s_rn++;
}

static void on_block(const meas_result_t *m)
{
    static reading_t q;
    bool ok;
    memset(&q, 0, sizeof q);
    q.m = *m;
    q.z = correct(m, &ok);
    q.corrected = ok;
    ring_add(q.z);
    float sp = 0;
    const cplx_t mid = robust_mean(s_ring, s_rn, &sp);
    if (g_app.mode == MODE_AUTO && s_rn >= 3) auto_update(mid, sp);

    app_compute(&q);
    q.valid = true;
    q.blocks = 1;
    const float zq = cx_abs(q.z);
    /* continuity must be quick: single blocks, no stability requirement */
    const bool lcr = g_app.mode == MODE_AUTO || g_app.mode == MODE_R || g_app.mode == MODE_Z;
    buzzer_tone(g_app.beep && lcr && !m->clip && m->amp_i > 4.0f && zq < g_set.beep_ohm);

    inv_t inv = s_rn < 3 ? INV_WAIT : judge(&q, sp);
    /* one block far from the others is not a point either */
    const float off = cx_abs(cx_sub(q.z, mid));
    if (inv == INV_NONE && g_set.guard != GUARD_OFF && !ring_agrees(mid)) inv = INV_UNSTABLE;
    if (inv == INV_NONE && g_set.guard != GUARD_OFF && off > STABLE_ABS && off > 2 * stable_rel(cx_abs(mid)) * cx_abs(mid)) inv = INV_UNSTABLE;
    if (inv == INV_NONE) s_activity = millis();
    if (!g_app.hold) hist_add(inv == INV_NONE ? app_shown(&q, q.prim) : NAN);
    /* grey out at once, without waiting for a slow readout window */
    s_badq = inv == INV_NONE ? 0 : inv == INV_WAIT ? s_badq : s_badq + 1;
    if (s_badq >= 2 && !g_app.hold && g_app.inv != inv) { g_app.inv = inv; s_update = true; }

    /* readout window; start over if the part was swapped in the middle */
    if (s_wn >= 2) {
        float ws;
        const cplx_t wm = robust_mean(s_win, s_wn, &ws);
        float lim = 0.10f * cx_abs(wm);
        if (lim < STABLE_ABS) lim = STABLE_ABS;
        if (6 * ws > lim) lim = 6 * ws;
        if (cx_abs(cx_sub(q.z, wm)) > lim && cx_abs(cx_sub(s_ring[(s_rh + RING - 2) % RING], wm)) > lim) {
            app_window_reset();
            s_win[s_wn++] = s_ring[(s_rh + RING - 2) % RING];
        }
    }
    if (s_wn < WIN_MAX) s_win[s_wn++] = q.z;
    if (!window_due()) return;
    float ws;
    q.z = robust_mean(s_win, s_wn, &ws);
    q.blocks = (uint16_t)s_wn;
    const int used = s_wn;
    if (s_wn < 3) ws = sp;                  /* too few to tell: use the ring */
    q.spread = ws;
    s_wn = 0;
    app_compute(&q);
    inv_t wi = s_rn < 3 ? INV_WAIT : judge(&q, ws);
    if (wi == INV_NONE && (s_badq >= 2 || (s_badq && used < 3))) wi = inv;
    show(&q, wi);
}

static void on_batt(const battir_t *b)
{
    static reading_t q;
    static float s_lastv[RING];
    memset(&q, 0, sizeof q);
    for (int i = 0; i < P_COUNT; i++) q.p[i] = NAN;
    q.b = *b;
    q.prim = P_V;
    q.corrected = g_set.use_cal;
    q.valid = true;
    const float v = b->v_valid ? (g_set.use_cal ? calib_batt_v(b->v) : b->v) : NAN;
    float r = b->r_valid ? (g_set.use_cal ? calib_batt_r(b->r, calib_bstate(b->range.sense, b->range.x385)) : b->r) : NAN;
    if (s_wn < WIN_MAX) s_win[s_wn++] = cx(isfinite(r) ? r : -1e9f, isfinite(v) ? v : 0);
    s_lastv[s_rh] = v;
    s_rh = (s_rh + 1) % RING;
    if (s_rn < RING) s_rn++;

    const bool open = !(r < limit_value(LIM_BR, 1, g_set.lim_hi[LIM_BR]));
    const bool jump = s_rn >= 2 && fabsf(v - s_lastv[(s_rh + RING - 2) % RING]) > 0.05f + 0.05f * fabsf(v);
    inv_t inv = !b->v_valid ? INV_WAIT : g_set.guard == GUARD_OFF ? INV_NONE : jump ? INV_UNSTABLE
              : open && fabsf(v) < 1.3f ? INV_SIGNAL
              : fabsf(v) > limit_value(LIM_BV, 1, g_set.lim_hi[LIM_BV]) ? INV_LIMIT
              /* the low limit is there for floating probes; a resistance shows they are connected */
              : open && !in_limits(P_V, v) ? INV_LIMIT : INV_NONE;
    if (inv == INV_NONE) s_activity = millis();
    q.p[P_V] = v;
    if (!g_app.hold) hist_add(inv == INV_NONE ? app_shown(&q, P_V) : NAN);
    if (!window_due()) return;
    float sv = 0, sr = 0;
    int nr = 0;
    cplx_t rr[WIN_MAX], vv[WIN_MAX];
    for (int i = 0; i < s_wn; i++) {
        vv[i] = cx(s_win[i].im, 0);
        if (s_win[i].re > -1e8f) rr[nr++] = cx(s_win[i].re, 0);
    }
    q.p[P_V] = robust_mean(vv, s_wn, &sv).re;
    q.spread = sv;
    float rm = nr ? robust_mean(rr, nr, &sr).re : NAN;
    if (g_set.guard != GUARD_OFF && (!in_limits(P_RB, rm) || rm < -0.0005f)) rm = NAN;
    if (rm < 0) rm = 0;
    q.p[P_RB] = rm;
    q.blocks = (uint16_t)s_wn;
    s_wn = 0;
    show(&q, inv);
}

void app_hist_clear(void) { g_hist_len = g_hist_head = 0; }

float app_shown(const reading_t *r, int p)
{
    float v = r->p[p];
    if (g_app.rel && g_app.rel_ok[p]) v -= g_app.rel_ref[p];
    return v;
}

void app_rel_toggle(void)
{
    if (g_app.rel) g_app.rel = false;
    else if (g_app.rd.valid && g_app.inv == INV_NONE) {
        for (int i = 0; i < P_COUNT; i++) {
            g_app.rel_ref[i] = g_app.rd.p[i];
            g_app.rel_ok[i] = isfinite(g_app.rd.p[i]);
        }
        g_app.rel = true;
    }
    app_hist_clear();
}

const char *app_tol_result(void)
{
    const reading_t *r = &g_app.rd;
    if (!g_app.tol || !r->valid || g_app.inv != INV_NONE || !(fabsf(g_app.tol_nom) > 0)) return 0;
    float dev = (r->p[r->prim] - g_app.tol_nom) / g_app.tol_nom * 100.0f;
    return fabsf(dev) <= g_app.tol_pct ? "PASS" : "FAIL";
}

int app_bias_fix(void)
{
    if (g_app.bias && g_app.li == 0) { g_app.li = 1; return 1; }
    return 0;
}

void app_apply(void)
{
    app_hist_clear();
    s_rn = s_rh = s_badq = 0;
    s_last_block = millis();
    app_window_reset();
    g_app.rd.valid = false;
    g_app.inv = INV_WAIT;
    buzzer_tone(false);
    s_update = true;
    if (app_is_batt()) { battir_start(); return; }
    if (g_app.mode != MODE_ECAP) app_bias_fix();
    float bias = g_app.bias || g_app.mode == MODE_ECAP ? 0.5f : 0.0f;
    meas_config(calib_freq[g_app.fi], calib_level[g_app.li], bias);
    meas_set_range(g_app.range);
}

void app_changed(void)
{
    g_app.rel = g_app.hold = false;         /* both belong to the old settings */
    app_apply();
}

void app_stop(void)
{
    buzzer_tone(false);
    g_app.rd.valid = false;
    g_app.inv = INV_WAIT;
}

void app_set_mode(int mode)
{
    static uint8_t saved_li = 0xFF;
    const int old = g_app.mode;
    if (mode == MODE_ECAP && old != MODE_ECAP) { saved_li = g_app.li; if (g_app.li == 0) g_app.li = 1; }
    else if (old == MODE_ECAP && mode != MODE_ECAP && saved_li != 0xFF) { g_app.li = saved_li; saved_li = 0xFF; }
    g_app.mode = (uint8_t)mode;
    g_app.rel = g_app.tol = g_app.hold = false;
    g_app.auto_prim = P_R;
    g_set.last_mode = (uint8_t)mode;
    app_apply();
}

/* AUTO shares the memory of the mode it resolved to. */
static int app_slot(void)
{
    if (g_app.mode != MODE_AUTO) return g_app.mode;
    return g_app.auto_prim == P_C ? MODE_C : g_app.auto_prim == P_L ? MODE_L : MODE_R;
}

const uint8_t *app_secondary_list(int *n)
{
    const int slot = app_slot();
    return app_secondaries(mode_prim(slot), slot, n);
}

int app_secondary(void) { return g_app.sec[app_slot()]; }

void app_next_secondary(void)
{
    int n;
    const int slot = app_slot();
    const uint8_t *t = app_secondaries(mode_prim(slot), slot, &n);
    int k = 0;
    for (int i = 0; i < n; i++) if (t[i] == g_app.sec[slot]) k = i + 1;
    g_app.sec[slot] = t[k % n];
    s_update = true;
}

void app_init(void)
{
    memset(&g_app, 0, sizeof g_app);
    for (int m = 0; m < MODE_COUNT; m++) {
        int n;
        g_app.sec[m] = app_secondaries(mode_prim(m), m, &n)[0];
    }
    g_app.speed = g_set.speed;
    g_app.fi = g_set.fi;
    g_app.li = g_set.li;
    g_app.eq = g_set.eq;
    g_app.tol_pct = 5;
    app_set_mode(g_set.startup_mode == STARTUP_REMEMBER ? g_set.last_mode : g_set.startup_mode);
}

void app_poll(void)
{
    const bool batt = app_calibrating ? g_calp.kind >= CP_BATT_SHORT : app_is_batt();
    if (batt) {
        battir_t b;
        battir_poll();
        if (!battir_get(&b)) return;
        if (app_batt_hook) app_batt_hook(&b);
        if (!app_calibrating) on_batt(&b);
        return;
    }
    meas_result_t m;
    meas_poll();
    if (!meas_get(&m)) {
        /* ranging all the time (bad contact): the shown value is no longer current */
        if (!app_calibrating && !g_app.hold && g_app.inv == INV_NONE && millis() - s_last_block > BLOCK_TIMEOUT_MS) {
            g_app.inv = INV_UNSTABLE;
            s_update = true;
        }
        return;
    }
    if (millis() - s_last_block > BLOCK_TIMEOUT_MS) { s_rn = s_rh = 0; s_wn = 0; }   /* older blocks belong to another contact */
    s_last_block = millis();
    if (app_raw_hook) app_raw_hook(&m);
    if (!app_calibrating) on_block(&m);
}

bool app_take_update(void)
{
    bool u = s_update;
    s_update = false;
    return u;
}

uint32_t app_activity(void) { return s_activity; }
