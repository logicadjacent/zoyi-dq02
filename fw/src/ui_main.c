#include "ui.h"
#include "app.h"
#include "calib.h"
#include "hal.h"
#include "nvstore.h"
#include "gen/icons.h"
#include "tools.h"
#include "therm.h"
#include "timer.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

float g_ui_supply;
static const screen_t *s_cur;
static bool s_dirty = true;
static char s_toast[40];
static uint32_t s_toast_until, s_box_until;

/* setting row: which field LEFT/RIGHT selected */
enum { F_FREQ, F_LEVEL, F_SPEED, F_RANGE, F_BIAS, F_EQ, F_COUNT };
static int s_field = F_FREQ;
static const float k_tol[] = { 0.1f, 0.5f, 1, 2, 5, 10, 20 };

void ui_show(const screen_t *s) { s_cur = s; s_dirty = true; gfx_invalidate(); }
const screen_t *ui_current(void) { return s_cur; }
void ui_redraw(void) { s_dirty = true; }
void ui_toast(const char *m)
{
    snprintf(s_toast, sizeof s_toast, "%s", m);
    s_toast_until = millis() + 1500;
    s_dirty = true;
}

void ui_mode_box(void) { s_box_until = millis() + 1200; s_dirty = true; }


/* ---- history graph ---- */
#define G_TOP 24
#define G_BOT 124
static float s_lo, s_hi;                /* displayed scale; glides towards the target */
static bool s_scale_ok;

/* Smallest span, as a fraction of the mean (then rounded up to 1-2-5). */
static const float k_zoom[] = { 0.5f, 0.2f, 0.05f, 0.01f, 0 };
static const char *const k_zoom_name[] = { "50%", "20%", "5%", "1%", "no limit" };
const char *ui_zoom_name(int i) { return k_zoom_name[i]; }

static float nice125(float v)
{
    if (!(v > 0)) return 0;
    const float p = powf(10.0f, floorf(log10f(v)));
    const float m = v / p;
    return (m <= 1.0001f ? 1 : m <= 2.0001f ? 2 : m <= 5.0001f ? 5 : 10) * p;
}

static float hist_at(int i) { return g_hist[(g_hist_head - g_hist_len + i + 2 * HIST_N) % HIST_N]; }

static bool graph_range(float *mn, float *mx)
{
    bool any = false;
    for (int i = 0; i < g_hist_len; i++) {
        const float v = hist_at(i);
        if (!isfinite(v)) continue;
        if (!any || v < *mn) *mn = v;
        if (!any || v > *mx) *mx = v;
        any = true;
    }
    return any;
}

/* Target scale: range of the median-of-5 filtered history, so a spike of one or two points
 * does not count; the shown scale then glides there. */
static void scale_update(int p)
{
    float w[5];
    int n = 0, wn = 0;
    float lo = 0, hi = 0, sum = 0;
    int fin = 0;
    for (int i = 0; i < g_hist_len; i++) {
        const float v = hist_at(i);
        if (!isfinite(v)) continue;
        fin++;
        if (wn == 5) { memmove(w, w + 1, 4 * sizeof *w); wn = 4; }
        w[wn++] = v;
        float t[5];
        for (int a = 0; a < wn; a++) {
            int b = a;
            while (b > 0 && t[b - 1] > w[a]) { t[b] = t[b - 1]; b--; }
            t[b] = w[a];
        }
        if (wn < 3 && g_hist_len > 5) continue;
        const float m = t[wn / 2];
        if (!n || m < lo) lo = m;
        if (!n || m > hi) hi = m;
        sum += m;
        n++;
    }
    if (!n) { s_scale_ok = false; return; }
    const float mean = sum / (float)n;
    static const float floor_abs[] = { [U_OHM] = 0.01f, [U_FARAD] = 1e-12f, [U_HENRY] = 1e-7f, [U_VOLT] = 0.01f, [U_DEG] = 1, [U_NONE] = 0.01f, [U_PERCENT] = 1, [U_CELSIUS] = 0.1f };
    float span = nice125(fabsf(mean) * k_zoom[g_set.zoom]);
    const float fl = g_set.zoom == 4 ? fabsf(mean) * 2e-5f : floor_abs[app_unit(p)];
    if (span < fl) span = fl;
    if (hi - lo < span) { const float c = 0.5f * (lo + hi); lo = c - span / 2; hi = c + span / 2; }
    else { const float m = 0.05f * (hi - lo); lo -= m; hi += m; }
    if (!s_scale_ok || fin < 4) { s_lo = lo; s_hi = hi; s_scale_ok = true; return; }
    s_lo += (lo - s_lo) * 0.18f;
    s_hi += (hi - s_hi) * 0.18f;
}

static void draw_graph(void)
{
    static uint8_t ys[HIST_N];
    const float span = s_hi - s_lo;
    if (!s_scale_ok || !(span > 0)) return;
    for (int i = 0; i < g_hist_len; i++) {
        const float v = hist_at(i);
        if (!isfinite(v)) { ys[i] = GFX_GAP; continue; }
        float fy = (v - s_lo) / span;
        fy = fy < 0 ? 0 : fy > 1 ? 1 : fy;
        ys[i] = (uint8_t)(G_BOT - (int)(fy * (float)(G_BOT - G_TOP) + 0.5f));
    }
    gfx_trace(GFX_W - g_hist_len, ys, g_hist_len, C_GRAPH, true);
}

/* ---- main screen ---- */
static void value_text(const reading_t *r, int p, int digits, char *num, size_t nn, char *unit, size_t nu)
{
    fmt_value(app_shown(r, p), app_unit(p), p == P_RB ? digits + 1 : digits, num, nn, unit, nu);   /* battery: 10 uohm steps */
}

static void draw_status(void)
{
    const app_t *a = &g_app;
    gfx_rect(0, 0, GFX_W, 20, C_PANEL);
    char t[16];
    if (a->mode == MODE_AUTO) snprintf(t, sizeof t, "AUTO %c", "RCL"[a->auto_prim <= P_L ? a->auto_prim : 0]);
    else snprintf(t, sizeof t, "%s", k_mode_name[a->mode]);
    int x = gfx_text(4, 2, t, &font_8x16, C_CYAN) + 8;
    if (a->hold) x = gfx_text(x, 2, "HOLD", &font_8x16, C_ORANGE) + 8;
    if (a->rel) x = gfx_text(x, 2, "ΔREL", &font_8x16, C_GREEN) + 8;
    if (a->tol) x = gfx_text(x, 2, "TOL", &font_8x16, C_YELLOW) + 8;
    if (a->beep) x = gfx_text(x, 2, "BEEP", &font_8x16, C_YELLOW) + 8;
    if (!g_set.use_cal) x = gfx_text(x, 2, "RAW", &font_8x16, C_RED) + 8;
    if (a->inv > INV_WAIT && !a->hold) gfx_text(x, 2, app_inv_text(a->inv), &font_8x16, C_RED);
    timer_badge(282, 1);
    /* meter battery */
    int pct = (int)((g_ui_supply - 3.3f) / (4.15f - 3.3f) * 100.0f);
    if (pct > 100) pct = 100;
    if (pct < 0) pct = 0;
    gfx_frame(288, 5, 26, 11, C_GREY);
    gfx_rect(314, 8, 2, 5, C_GREY);
    gfx_rect(290, 7, pct * 22 / 100, 7, pct > 20 ? C_GREEN : C_RED);
}

static void draw_fields(void)
{
    const app_t *a = &g_app;
    const bool batt = app_is_batt();
    static const char *const rng[] = { "AUTO", "100Ω", "1kΩ", "10kΩ", "100kΩ", "HIGH" };
    static const char *const fr[] = { "100Hz", "120Hz", "1kHz", "10kHz", "100kHz" };
    char v[F_COUNT][12];
    static const char *const nm[F_COUNT] = { "FREQ", "LEVEL", "SPEED", "RANGE", "BIAS", "EQ" };
    static const char *const nm_th[F_COUNT] = { "FREQ", "LEVEL", "SPEED", "RANGE", "TYPE", "CAL" };
    static const char *const th_short[TH_TYPES] = { "10k/3950", "10k/3435", "10k/3380", "5k/3950", "1k/3950", "50k/3950",
                                                    "100k/3950", "100k/4267", "PT100", "PT1000", "KTY-110", "KTY-210" };
    const bool th = a->mode == MODE_THERM;
    snprintf(v[F_FREQ], 12, "%s", batt ? "1kHz" : fr[a->fi]);
    snprintf(v[F_LEVEL], 12, "%.1fV", (double)calib_level[a->li]);
    snprintf(v[F_SPEED], 12, "%s", a->ms_override ? "AVG" : k_speed_name[a->speed]);
    if (a->range <= RANGE_HIGH) snprintf(v[F_RANGE], 12, "%s", rng[a->range]);
    else snprintf(v[F_RANGE], 12, "step%d", a->range - RANGE_STEP0);
    snprintf(v[F_BIAS], 12, "%s", a->bias || a->mode == MODE_ECAP ? "0.5V" : "0V");
    snprintf(v[F_EQ], 12, "%s", a->mode == MODE_ECAP ? "SER" : k_eq_name[a->eq]);
    if (th) {
        snprintf(v[F_BIAS], 12, "%s", th_short[g_set.th_type]);
        if (g_set.th_n && g_set.th_cal_type == g_set.th_type) snprintf(v[F_EQ], 12, "%d pt", g_set.th_n);
        else snprintf(v[F_EQ], 12, "none");
    }
    for (int i = 0; i < F_COUNT; i++) {
        const int x = (i % 3) * 107, y = 188 + (i / 3) * 27;
        const bool dead = batt && i != F_SPEED;
        /* settings that change readings in a surprising way stand out */
        const bool warn = (i == F_RANGE && a->range) || (i == F_BIAS && a->bias && !th);
        gfx_rect(x, y, 106, 25, i == s_field && !dead ? C_SEL : C_PANEL);
        gfx_text(x + 4, y + 5, (th ? nm_th : nm)[i], &font_8x16, dead ? C_DIM : C_GREY);
        gfx_textr(x + 102, y + 5, dead && i != F_FREQ ? "-" : v[i], &font_8x16, dead ? C_DIM : warn ? C_ORANGE : C_WHITE);
    }
}

static void draw_tiny(const reading_t *r, bool stale)
{
    /* fixed cells: every quantity always in the same place */
    static const uint8_t cell[9] = { P_R, P_X, P_Z, P_TH, P_D, P_Q, P_ESR, P_C, P_L };
    char num[24], unit[8], t[48];
    if (app_is_batt()) {
        snprintf(t, sizeof t, "exc %.1fV  sense %uΩ  ×%d", (double)bir_amp_v[r->b.range.amp], bir_sense_ohm[r->b.range.sense], r->b.range.x385 ? 385 : 35);
        gfx_text(4, 157, t, &font_8x16, C_DIM);
        return;
    }
    for (int i = 0; i < 9; i++) {
        const int p = cell[i], x = 4 + (i % 3) * 107, y = 140 + (i / 3) * 15;
        const bool pure_r = r->p[P_Q] < 0.01f;         /* C and L of a resistor mean nothing */
        const bool none = ((p == P_C || p == P_L) && pure_r) || (p == P_C && !(r->z.im < 0)) || (p == P_L && !(r->z.im > 0)) || !isfinite(r->p[p]);
        gfx_text(x, y, app_label(r, p), &font_8x16, C_DIM);
        if (none) { gfx_text(x + 30, y, "-", &font_8x16, C_DIM); continue; }
        value_text(r, p, 4, num, sizeof num, unit, sizeof unit);
        snprintf(t, sizeof t, "%s%s", num, unit);
        if (gfx_width(t, &font_8x16) > 78) { value_text(r, p, 3, num, sizeof num, unit, sizeof unit); snprintf(t, sizeof t, "%s%s", num, unit); }
        gfx_text(x + 30, y, t, &font_8x16, stale ? C_DIM : C_GREY);
    }
}

static void draw_box(int icon, uint8_t color, const char *text)
{
    const int w = 60 + gfx_width(text, &font_12x24), x = 160 - w / 2;
    gfx_rect(x, 86, w, 48, C_POP);
    gfx_frame(x, 86, w, 48, C_CYAN);
    gfx_icon(x + 12, 96, icon, color);
    gfx_text(x + 48, 98, text, &font_12x24, C_WHITE);
}

static void draw_main(void)
{
    const app_t *a = &g_app;
    const reading_t *r = &a->rd;
    char num[24], unit[8], line[96];
    gfx_clear(C_BLACK);
    float mn = 0, mx = 0;
    const int gp = app_is_batt() ? P_V : a->mode == MODE_AUTO ? a->auto_prim : r->valid ? r->prim : P_Z;
    const bool hist = g_set.graph && graph_range(&mn, &mx);
    if (hist) { scale_update(gp); draw_graph(); } else s_scale_ok = false;
    draw_status();

    const bool stale = a->inv != INV_NONE && !a->hold;
    const bool ol = stale && (g_set.guard == GUARD_OL || a->inv == INV_CLIP);
    const uint8_t cp = stale ? C_STALE : C_WHITE, cs = stale ? C_STALE : C_YELLOW;
    if ((!r->valid || ol) && a->inv <= INV_WAIT) gfx_textc(GFX_W / 2, 46, "measuring...", &font_16x32, C_DIM);
    else if (!r->valid || ol) gfx_textr(250, 28, "OL", &font_big, C_RED);
    else {
        const int prim = r->prim, sec = app_secondary();
        gfx_text(4, 40, app_label(r, prim), &font_16x32, C_GREY);
        if (a->rel) gfx_text(4, 24, "Δ", &font_8x16, C_GREEN);
        value_text(r, prim, 5, num, sizeof num, unit, sizeof unit);
        const int uw = gfx_width(unit, &font_16x32);
        gfx_text(GFX_W - 4 - uw, 42, unit, &font_16x32, cp);
        gfx_textr(GFX_W - 8 - (uw > 48 ? uw : 48), 28, num, &font_big, cp);
        if (a->tol) {
            const char *tr = app_tol_result();
            fmt_value(a->tol_nom, app_unit(prim), 5, num, sizeof num, unit, sizeof unit);
            const float dev = a->tol_nom != 0 ? (r->p[prim] - a->tol_nom) / a->tol_nom * 100.0f : NAN;
            gfx_text(4, 88, tr ? tr : "----", &font_16x32, tr ? (tr[0] == 'P' ? C_GREEN : C_RED) : C_DIM);
            snprintf(line, sizeof line, "%s%s ±%g%%", num, unit, (double)a->tol_pct);
            gfx_textr(316, 86, line, &font_8x16, C_YELLOW);
            if (isfinite(dev) && fabsf(dev) < 1000) {
                snprintf(line, sizeof line, "%+.2f%%", (double)dev);
                gfx_textr(316, 103, line, &font_8x16, cp);
            }
        } else {
            value_text(r, sec, 5, num, sizeof num, unit, sizeof unit);
            gfx_text(4, 88, app_label(r, sec), &font_16x32, C_GREY);
            snprintf(line, sizeof line, "%s%s%s", num, app_unit(sec) == U_DEG ? "" : " ", unit);
            gfx_textr(312, 88, line, &font_16x32, cs);
        }
        draw_tiny(r, stale);
    }
    if (hist) {
        char n2[24], u2[8];
        fmt_value(mn, app_unit(gp), 5, num, sizeof num, unit, sizeof unit);
        fmt_value(mx, app_unit(gp), 5, n2, sizeof n2, u2, sizeof u2);
        snprintf(line, sizeof line, "▼%s%s", num, unit);
        gfx_text(4, 124, line, &font_8x16, C_DIM);
        snprintf(line, sizeof line, "▲%s%s", n2, u2);
        gfx_textr(316, 124, line, &font_8x16, C_DIM);
    }
    draw_fields();
    if (s_toast_until) {
        if ((int32_t)(millis() - s_toast_until) >= 0) s_toast_until = 0;
        else {
            const int w = gfx_width(s_toast, &font_8x16) + 24;
            gfx_rect(160 - w / 2, 138, w, 30, C_POP);
            gfx_frame(160 - w / 2, 138, w, 30, C_CYAN);
            gfx_textc(160, 145, s_toast, &font_8x16, C_WHITE);
        }
    }
    if (s_box_until) {
        if ((int32_t)(millis() - s_box_until) >= 0) s_box_until = 0;
        else draw_box(ml_icon(a->mode), ml_color(a->mode), ml_name(a->mode));
    }
}

/* ---- popups ---- */
#define POP_ROWS 6
static struct {
    const char *title;
    const pop_item_t *it;
    int n, sel, top;
    void (*done)(int);
    const screen_t *under;
} pop;

void ui_popup(const char *title, const pop_item_t *items, int n, int sel, void (*done)(int))
{
    pop.title = title; pop.it = items; pop.n = n; pop.sel = sel; pop.done = done;
    pop.under = s_cur;
    pop.top = sel >= POP_ROWS ? sel - POP_ROWS + 1 : 0;
    s_cur = &scr_popup;
    s_dirty = true;
}

static void draw_popup(void)
{
    const int rows = pop.n < POP_ROWS ? pop.n : POP_ROWS, h = 26 + rows * 32 + 4, y0 = (GFX_H - h) / 2, x0 = 50, w = 220;
    pop.under->draw();
    gfx_rect(x0, y0, w, h, C_POP);
    gfx_frame(x0, y0, w, h, C_CYAN);
    gfx_rect(x0, y0, w, 24, C_SEL);
    gfx_text(x0 + 10, y0 + 4, pop.title, &font_8x16, C_WHITE);
    for (int i = 0; i < rows; i++) {
        const int k = pop.top + i, y = y0 + 26 + i * 32;
        if (k == pop.sel) gfx_rect(x0 + 3, y, w - 10, 31, C_SEL);
        gfx_icon(x0 + 12, y + 2, pop.it[k].icon, pop.it[k].color);
        gfx_text(x0 + 52, y + 4, pop.it[k].name, &font_12x24, C_WHITE);
    }
    if (pop.n > rows) {
        const int bh = rows * 32;
        gfx_rect(x0 + w - 5, y0 + 26, 3, bh, C_PANEL);
        gfx_rect(x0 + w - 5, y0 + 26 + bh * pop.top / pop.n, 3, bh * rows / pop.n, C_GREY);
    }
}

static void key_popup(const key_event_t *ev)
{
    if (ev->type != KEV_SHORT) return;
    switch (ev->keys) {
    case KEY_UP: pop.sel = (pop.sel + pop.n - 1) % pop.n; break;
    case KEY_DOWN: pop.sel = (pop.sel + 1) % pop.n; break;
    case KEY_FUNC: case KEY_RIGHT: {
        void (*d)(int) = pop.done;
        const int s = pop.sel;
        s_cur = pop.under;
        d(s);
        return;
    }
    case KEY_LEFT: case KEY_SETUP: s_cur = pop.under; return;
    default: break;
    }
    if (pop.sel < pop.top) pop.top = pop.sel;
    if (pop.sel >= pop.top + POP_ROWS) pop.top = pop.sel - POP_ROWS + 1;
}

static void poll_popup(void) { if (pop.under->poll) pop.under->poll(); else app_poll(); }
const screen_t scr_popup = { draw_popup, key_popup, 150, poll_popup, true };

const screen_t *ui_under(void) { return s_cur == &scr_popup ? pop.under : s_cur; }

bool ui_tool_active(void) { return ml_current() >= MODE_COUNT; }

static pop_item_t s_modes[ML_COUNT];
static uint8_t s_mode_ids[ML_COUNT];
static void mode_done(int i) { ml_enter(s_mode_ids[i]); }

void ui_mode_popup(void)
{
    const int cur = ml_current();
    int n = 0, sel = 0;
    for (int k = 0; k < ML_COUNT; k++) {
        const int i = ml_order[k];
        if (!ml_visible(i) && i != cur) continue;
        if (i == cur) sel = n;
        s_mode_ids[n] = (uint8_t)i;
        s_modes[n++] = (pop_item_t){ ml_name(i), ml_icon(i), ml_color(i) };
    }
    ui_popup("Mode", s_modes, n, sel, mode_done);
}

static void rel_toggle(void)
{
    app_rel_toggle();
    ui_toast(g_app.rel ? "Relative on" : "Relative off");
}

static void tol_toggle(void)
{
    if (g_app.tol) g_app.tol = false;
    else if (g_app.rd.valid) { g_app.tol_nom = g_app.rd.p[g_app.rd.prim]; g_app.tol = true; }
}

static void rel_done(int i)
{
    if (i == 0) rel_toggle();
    else if (i == 1) tol_toggle();
    else if (i == 2) ml_enter(ML_TIMER);
    else ui_help_open();
}

static void qr_reading(void)
{
    const app_t *a = &g_app;
    const reading_t *r = &a->rd;
    if (!r->valid) { ui_toast("No reading yet"); return; }
    char num[24], unit[8], t[48];
    value_text(r, r->prim, 5, num, sizeof num, unit, sizeof unit);
    snprintf(t, sizeof t, "%s%s%s%s", a->rel ? "Δ" : "", num, app_unit(r->prim) == U_DEG ? "" : " ", unit);
    ui_show_qr("Reading", t);
}

static void hold_done(int i)
{
    switch (i) {
    case 0: qr_reading(); break;
    case 1: app_record(); ui_toast("Recorded"); break;
    case 2:
        g_app.beep = !g_app.beep;
        if (!g_app.beep) buzzer_tone(false);
        ui_toast(g_app.beep ? "Continuity beep on" : "Continuity beep off");
        break;
    case 3: ui_show(&scr_guide_r); break;
    default: ui_show(&scr_guide_b); break;
    }
}

static void freq_done(int i) { g_app.fi = (uint8_t)i; s_field = F_FREQ; app_changed(); }
static void level_done(int i)
{
    g_app.li = (uint8_t)(g_app.mode == MODE_ECAP ? i + 1 : i);
    s_field = F_LEVEL;
    app_changed();
}

static uint8_t s_sec_ids[8];
static void sec_done(int i) { for (int k = 0; k < 8 && app_secondary() != s_sec_ids[i]; k++) app_next_secondary(); }

static void sec_popup(void)
{
    static pop_item_t it[8];
    static const struct { const char *n; uint8_t icon, color; } nm[P_COUNT] = {
        [P_R] = { "Resistance", IC_R, C_ORANGE }, [P_Z] = { "Impedance Z", IC_Z, C_PINK }, [P_TH] = { "Phase θ", IC_LAT, C_CYAN },
        [P_D] = { "Dissipation D", IC_TOL, C_YELLOW }, [P_Q] = { "Quality Q", IC_TOL, C_GREEN }, [P_ESR] = { "ESR", IC_R, C_YELLOW },
        [P_X] = { "Reactance X", IC_L, C_VIOLET }, [P_RB] = { "ESR", IC_BATT, C_GREEN }, [P_T] = { "Temperature", IC_THERM, C_RED },
    };
    int n, sel = 0;
    const uint8_t *t = app_secondary_list(&n);
    for (int i = 0; i < n; i++) {
        s_sec_ids[i] = t[i];
        it[i] = (pop_item_t){ nm[t[i]].n, nm[t[i]].icon, nm[t[i]].color };
        if (t[i] == app_secondary()) sel = i;
    }
    ui_popup("Second value", it, n, sel, sec_done);
}

static void speed_done(int i) { g_app.speed = (uint8_t)i; g_app.ms_override = 0; app_window_reset(); }

static void th_point(float t)
{
    if (!g_app.rd.valid || g_app.inv != INV_NONE || !(g_app.rd.p[P_R] > 0)) { ui_toast("No reading"); return; }
    char m[40];
    snprintf(m, sizeof m, "Point %d saved", therm_add_point(g_app.rd.p[P_R], t));
    settings_save();
    ui_toast(m);
}

static void change_field(int d)
{
    app_t *a = &g_app;
    if (app_is_batt() && s_field != F_SPEED) return;
    if (a->mode == MODE_THERM && s_field == F_BIAS) {
        g_set.th_type = (uint8_t)((g_set.th_type + TH_TYPES + d) % TH_TYPES);
        settings_save();                        /* kept at once, like the calibration points */
        app_changed();
        return;
    }
    if (a->mode == MODE_THERM && s_field == F_EQ) {
        if (d < 0) { therm_clear(); settings_save(); ui_toast("Calibration cleared"); return; }
        const float t = g_app.rd.valid && isfinite(g_app.rd.p[P_T]) ? g_app.rd.p[P_T] : 25;
        ui_edit_number("Actual temperature now", "°C", t, -100, 400, true, &scr_main, th_point);
        return;
    }
    switch (s_field) {
    case F_FREQ: a->fi = (uint8_t)((a->fi + 5 + d) % 5); break;
    case F_LEVEL:
        a->li = (uint8_t)((a->li + 3 - d) % 3);         /* UP = more volts */
        if (a->li == 0 && (a->bias || a->mode == MODE_ECAP)) a->li = d > 0 ? 2 : 1;
        break;
    case F_SPEED: a->speed = (uint8_t)((a->speed + SPD_COUNT + d) % SPD_COUNT); a->ms_override = 0; break;
    case F_RANGE: a->range = (uint8_t)(((a->range > RANGE_HIGH ? 0 : a->range) + 6 + d) % 6); break;
    case F_BIAS: if (a->mode != MODE_ECAP) a->bias = !a->bias; break;
    default: if (a->mode != MODE_ECAP) a->eq = (uint8_t)((a->eq + EQ_COUNT + d) % EQ_COUNT); break;
    }
    if (s_field == F_SPEED) app_window_reset();
    else app_changed();
}

static void remember(void)
{
    g_set.fi = g_app.fi;
    if (g_app.mode != MODE_ECAP) g_set.li = g_app.li;
    g_set.eq = g_app.eq;
}

void ui_power_off(void)
{
    remember();
    settings_save();
    if (ui_tool_active()) tool_leave();
    buzzer_tone(false);
    buzzer_beep(80);
    while (keys_raw() & KEY_POWER) wdt_feed();
    delay_ms(100);
    power_off();
}

static void tol_done(float v) { g_app.tol_nom = v; g_app.tol = true; }

static void key_main(const key_event_t *ev)
{
    app_t *a = &g_app;
    if (ev->type == KEV_LONG) {
        static const pop_item_t rel[] = { { "Relative", IC_REL, C_GREEN }, { "Tolerance", IC_TOL, C_YELLOW }, { "Timer", IC_TIMER, C_GREEN }, { "Help", IC_HELP, C_CYAN } };
        static const pop_item_t hold[] = { { "QR code", IC_QR, C_WHITE }, { "Record", IC_REC, C_RED }, { "Continuity", IC_BEEP, C_YELLOW },
                                           { "Colour codes", IC_BANDS, C_ORANGE }, { "Battery ESR", IC_TABLE, C_GREEN } };
        static const pop_item_t spd[] = { { "Quick", IC_SPEED, C_CYAN }, { "Fast", IC_SPEED, C_GREEN }, { "Medium", IC_SPEED, C_YELLOW }, { "Slow", IC_SPEED, C_ORANGE } };
        static const pop_item_t frq[] = { { "100 Hz", IC_GEN, C_CYAN }, { "120 Hz", IC_GEN, C_CYAN }, { "1 kHz", IC_GEN, C_GREEN }, { "10 kHz", IC_GEN, C_YELLOW }, { "100 kHz", IC_GEN, C_ORANGE } };
        static const pop_item_t lvl[] = { { "0.6 V", IC_LIMIT, C_ORANGE }, { "0.3 V", IC_LIMIT, C_YELLOW }, { "0.1 V", IC_LIMIT, C_GREEN } };
        switch (ev->keys) {
        case KEY_FREQ: if (!app_is_batt()) ui_popup("Frequency", frq, 5, a->fi, freq_done); break;
        case KEY_LEVEL:
            if (!app_is_batt()) ui_popup("Level", lvl + (a->mode == MODE_ECAP), a->mode == MODE_ECAP ? 2 : 3, a->mode == MODE_ECAP ? a->li - 1 : a->li, level_done);
            break;
        case KEY_XDQ: sec_popup(); break;
        case KEY_FUNC: ui_mode_popup(); break;
        case KEY_SPEED: ui_popup("Speed", spd, SPD_COUNT, a->speed, speed_done); break;
        case KEY_SETUP: menu_open(); break;
        case KEY_REL: ui_popup("Relative / Tolerance", rel, 4, 0, rel_done); break;
        case KEY_HOLD: ui_popup("Hold / Record", hold, 5, 0, hold_done); break;
        default: break;
        }
        return;
    }
    if (ev->type != KEV_SHORT) return;
    const int nav = ui_nav(ev->keys);
    if (a->tol) {                                       /* tolerance mode takes the arrows */
        int k = 0;
        for (unsigned i = 0; i < sizeof k_tol / sizeof *k_tol; i++) if (k_tol[i] == a->tol_pct) k = (int)i;
        switch (nav) {
        case NAV_DEC: if (k > 0) a->tol_pct = k_tol[k - 1]; return;
        case NAV_INC: if (k < (int)(sizeof k_tol / sizeof *k_tol) - 1) a->tol_pct = k_tol[k + 1]; return;
        case NAV_PREV: case NAV_NEXT: {
            static const char *const un[] = { "Ω", "F", "H", "V" };
            unit_t u = app_unit(a->rd.prim);
            ui_edit_number("Nominal value", u <= U_VOLT ? un[u] : "", a->tol_nom, 0, 1e9f, false, &scr_main, tol_done);
            return;
        }
        default: break;
        }
    }
    switch (ev->keys) {
    case KEY_FUNC: app_set_mode(ml_next_mode(a->mode, 1)); ui_mode_box(); break;
    case KEY_XDQ: app_next_secondary(); break;
    case KEY_FREQ: s_field = F_FREQ; change_field(1); break;
    case KEY_LEVEL: s_field = F_LEVEL; change_field(-1); break;
    case KEY_SPEED:
        s_field = F_SPEED;
        a->speed = a->speed == SPD_QUICK ? SPD_SLOW : SPD_QUICK;
        a->ms_override = 0;
        app_window_reset();
        break;
    case KEY_SETUP: s_field = a->mode == MODE_THERM ? F_BIAS : F_EQ; change_field(1); break;
    case KEY_HOLD: a->hold = !a->hold; break;
    case KEY_REL: if (a->tol) a->tol = false; else rel_toggle(); break;
    default:
        switch (nav) {
        case NAV_PREV: s_field = (s_field + F_COUNT - 1) % F_COUNT; break;
        case NAV_NEXT: s_field = (s_field + 1) % F_COUNT; break;
        case NAV_INC: change_field(1); break;
        case NAV_DEC: change_field(-1); break;
        default: break;
        }
        break;
    }
}

const screen_t scr_main = { draw_main, key_main, 0, 0, false };

/* ---- number editor ---- */
static struct {
    const char *title, *unit;
    float min, max;
    bool sgn, neg;
    char digits[7];                     /* d.dddd + exponent */
    int cur, expo;
    const screen_t *back;
    void (*done)(float);
} ed;

#define ED_DIG 5
static float ed_value(void)
{
    float v = 0, w = 1;
    for (int i = 0; i < ED_DIG; i++, w *= 0.1f) v += (float)ed.digits[i] * w;
    v *= powf(10.0f, (float)ed.expo);
    return ed.neg ? -v : v;
}

static void draw_edit(void)
{
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 24, C_PANEL);
    gfx_text(6, 4, ed.title, &font_8x16, C_CYAN);
    int x = 30;
    if (ed.sgn) { if (ed.cur == 0) gfx_rect(x, 70, 16, 34, C_SEL); gfx_text(x, 70, ed.neg ? "-" : "+", &font_16x32, C_WHITE); }
    x += 18;
    for (int i = 0; i < ED_DIG; i++) {
        char c[2] = { (char)('0' + ed.digits[i]), 0 };
        if (ed.cur == i + 1) gfx_rect(x, 70, 16, 34, C_SEL);
        gfx_text(x, 70, c, &font_16x32, C_WHITE);
        x += 16;
        if (i == 0) { gfx_text(x, 70, ".", &font_16x32, C_WHITE); x += 16; }
    }
    char t[24];
    snprintf(t, sizeof t, "x10^%d", ed.expo);
    x += 10;
    if (ed.cur == ED_DIG + 1) gfx_rect(x, 70, gfx_width(t, &font_16x32), 34, C_SEL);
    gfx_text(x, 70, t, &font_16x32, C_YELLOW);
    float v = ed_value();
    snprintf(t, sizeof t, "= %.5g %s", (double)v, ed.unit);
    gfx_text(48, 122, t, &font_12x24, v >= ed.min && v <= ed.max ? C_GREEN : C_RED);
    gfx_text(6, 198, "LEFT/RIGHT digit   UP/DOWN change", &font_8x16, C_GREY);
    gfx_text(6, 218, g_set.nav_ok ? "SETUP accept   FUNC cancel" : "FUNC accept   SETUP cancel", &font_8x16, C_GREY);
}

static void key_edit(const key_event_t *ev)
{
    if (ev->type != KEV_SHORT) return;
    int d = 0;
    switch (ev->keys) {
    case KEY_LEFT: if (ed.cur > (ed.sgn ? 0 : 1)) ed.cur--; break;
    case KEY_RIGHT: if (ed.cur < ED_DIG + 1) ed.cur++; break;
    case KEY_UP: d = 1; break;
    case KEY_DOWN: d = -1; break;
    case KEY_SETUP: ui_show(ed.back); return;
    case KEY_FUNC: {
        float v = ed_value();
        if (v < ed.min || v > ed.max) { buzzer_beep(200); return; }
        ui_show(ed.back);
        ed.done(v);
        return;
    }
    default: break;
    }
    if (!d) return;
    if (ed.cur == 0) ed.neg = !ed.neg;
    else if (ed.cur <= ED_DIG) ed.digits[ed.cur - 1] = (char)((ed.digits[ed.cur - 1] + 10 + d) % 10);
    else { ed.expo += d; if (ed.expo > 9) ed.expo = 9; if (ed.expo < -13) ed.expo = -13; }
}

static const screen_t scr_edit = { draw_edit, key_edit, 0, 0, true };

void ui_edit_number(const char *title, const char *unit, float v, float min, float max, bool sgn,
                    const screen_t *back, void (*done)(float))
{
    ed.title = title; ed.unit = unit; ed.min = min; ed.max = max; ed.sgn = sgn; ed.back = back; ed.done = done;
    ed.neg = v < 0;
    float a = fabsf(v);
    ed.expo = a > 0 ? (int)floorf(log10f(a) + 1e-6f) : 0;
    long m = a > 0 ? lroundf(a / powf(10.0f, (float)ed.expo) * 10000.0f) : 0;
    if (m > 99999) { m = 10000; ed.expo++; }
    for (int i = ED_DIG - 1; i >= 0; i--, m /= 10) ed.digits[i] = (char)(m % 10);
    ed.cur = 1;
    ui_show(&scr_edit);
}

/* ---- dispatcher ---- */
void ui_key(const key_event_t *ev)
{
    if (ev->keys == KEY_POWER) {
        if (ev->type == KEV_SHORT || ev->type == KEV_LONG) ui_power_off();
        return;
    }
    if (g_set.key_beep && (ev->type == KEV_SHORT || ev->type == KEV_LONG)) buzzer_beep(25);
    key_event_t e = *ev;
    if (g_set.nav_ok && s_cur->dialog && e.type == KEV_SHORT && (e.keys == KEY_FUNC || e.keys == KEY_SETUP))
        e.keys = e.keys == KEY_FUNC ? KEY_SETUP : KEY_FUNC;
    s_cur->key(&e);
    s_dirty = true;
}

void ui_poll(void)
{
    gfx_mirror_poll();
    static uint32_t last;
    const uint32_t now = millis();
    if (s_cur->poll) s_cur->poll(); else app_poll();
    bool due = s_dirty;
    if (s_cur == &scr_main) {
        if (app_take_update() || s_toast_until || s_box_until) due = true;
    } else if (s_cur->period_ms && now - last >= s_cur->period_ms) due = true;
    if (!due || now - last < 40) return;                /* at most 25 fps */
    last = now;
    s_dirty = false;
    s_cur->draw();
    gfx_flush();
}
