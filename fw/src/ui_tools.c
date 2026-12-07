/* Tools: signal generator, oscilloscope, spectrum, frequency sweep, latency.
 * Output: DAC1 through the LCR drive path (Hcur).  Input: Hpot-Lpot, or the AC-coupled
 * battery input (x35). */
#include "ui.h"
#include "app.h"
#include "analog.h"
#include "dsp.h"
#include "hal.h"
#include "range.h"
#include "tools.h"
#include "tools_int.h"
#include "timer.h"
#include "settings.h"
#include "fmt.h"
#include "gen/icons.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* INA826 gain in front of the PGA: 1 (no gain resistor). Measured 2026-12-07 against a PicoScope
 * 2206B on the same node: 1 kHz sine, 100-300 mV, PGA x2 to x100, ratio 1.99-2.01 to the old
 * value 2 (docs/measurement.md). */
#define INA_GAIN 1.0f
#define ADC_LSB (3.3f / 4096.0f)

/* ---- shared state ---- */
static float s_freq = 1000, s_real;         /* generator */
static int s_lvl = 7, s_wave, s_duty = 50;
static bool s_gen_on;
int tl_input = AN_IN_KELVIN;
#define s_input tl_input
bool tl_hold, tl_clip, tl_restart;
#define s_hold tl_hold
#define s_clip tl_clip
#define s_restart tl_restart
static int s_tool;
/* small levels for loops into the battery input (about 30 mV rms full scale) */
static const float k_lvl[] = { 0.001f, 0.002f, 0.005f, 0.01f, 0.02f, 0.05f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f };
#define N_LVL ((int)(sizeof k_lvl / sizeof *k_lvl))
static const char *const k_wave[] = { "SINE", "SQUARE", "TRI", "SAW", "NOISE" };
#define N_WAVE 5
static const char *const k_in[AN_IN_COUNT] = { "KELVIN", "BATTERY" };
static const float k_third[] = { 10, 12.5f, 16, 20, 25, 31.5f, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800,
    1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 1e4f, 12500, 16000, 2e4f, 25000, 31500, 4e4f, 5e4f, 63000, 8e4f, 1e5f };
#define N_THIRD ((int)(sizeof k_third / sizeof *k_third))
static const screen_t *const k_scr[TOOL_COUNT] = { &scr_gen, &scr_scope, &scr_fft, &scr_sweep, &scr_lat, &scr_dtmf, &scr_ir, &scr_ham, &scr_logic, &scr_timer };

static float third_step(float f, int d)
{
    int k = 0;
    if (d > 0) { while (k < N_THIRD - 1 && k_third[k] <= f * 1.001f) k++; return k_third[k]; }
    k = N_THIRD - 1;
    while (k > 0 && k_third[k] >= f * 0.999f) k--;
    return k_third[k];
}

void tl_hz(char *b, size_t n, float f)
{
    if (f >= 1e6f) snprintf(b, n, "%.4gMHz", (double)f / 1e6);
    else if (f >= 1e3f) snprintf(b, n, "%.4gkHz", (double)f / 1e3);
    else snprintf(b, n, "%.4gHz", (double)f);
}

static void hz_exact(char *b, size_t n, float f)
{
    if (f >= 1e4f) snprintf(b, n, "%.3f kHz", (double)f / 1e3);
    else snprintf(b, n, f >= 1000 ? "%.2f Hz" : "%.3f Hz", (double)f);
}

static void volts(char *b, size_t n, float v)
{
    const float a = fabsf(v);
    if (a >= 1) snprintf(b, n, "%.3fV", (double)v);
    else if (a >= 1e-3f) snprintf(b, n, "%.3gmV", (double)v * 1e3);
    else snprintf(b, n, "%.3guV", (double)v * 1e6);
}

#define hz tl_hz
static void gen_apply(void)
{
    if (s_gen_on) s_real = an_gen_start(s_freq, k_lvl[s_lvl], s_wave, (float)s_duty / 100.0f);
    else an_gen_stop();
}

static bool tool_live(void);                /* latency or sweep running */
static uint8_t s_gain;                      /* PGA index, KELVIN input */
float tl_lsb(void)
{
    if (s_input == AN_IN_BATT) return ADC_LSB / 35.0f;   /* measured 2026-12-07: within 0.5 % */
    return ADC_LSB / (INA_GAIN * range_pga_gain[s_gain]);
}

/* Auto gain on the KELVIN input: more when small, less when close to clipping. */
bool tl_gain_low(uint16_t mn, uint16_t mx)
{
    if (s_input != AN_IN_KELVIN || s_gain >= 6) return false;
    const int num = range_pga_gain[s_gain + 1], den = range_pga_gain[s_gain];
    const int dev = mx - 2048 > 2048 - mn ? mx - 2048 : 2048 - mn;
    return dev * num / den < 1500;
}
bool tl_auto_gain2(uint16_t mn, uint16_t mx, bool may_rise)
{
    s_clip = mx >= 4000 || mn <= 95;
    if (s_input != AN_IN_KELVIN) return false;
    if (s_clip && s_gain > 0) { s_gain--; an_tools_input(s_input, s_gain); return true; }
    if (may_rise && tl_gain_low(mn, mx)) { s_gain++; an_tools_input(s_input, s_gain); return true; }
    return false;
}
bool tl_auto_gain(uint16_t mn, uint16_t mx) { return tl_auto_gain2(mn, mx, true); }

/* ---- field bar: rows of three; with more than two rows the selected row and its
 * neighbour are shown (row 0 alone at the top, otherwise the selected row at the bottom) ---- */
static int s_sel[TOOL_COUNT];

void tl_bar(const field_t *f, int n)
{
    const int rows = (n + 2) / 3, sr = s_sel[s_tool] / 3;
    int top = rows <= 2 ? 0 : sr == 0 ? 0 : sr - 1;
    if (top > rows - 2) top = rows - 2 < 0 ? 0 : rows - 2;
    for (int i = top * 3; i < n && i < (top + 2) * 3; i++) {
        char v[16];
        const int x = (i % 3) * 107, y = 188 + (i / 3 - top) * 27;
        gfx_rect(x, y, rows > 2 ? 104 : 106, 25, i == s_sel[s_tool] ? C_SEL : C_PANEL);
        gfx_text(x + 3, y + 5, f[i].name, &font_8x16, C_GREY);
        f[i].get(v, sizeof v);
        gfx_textr(x + (rows > 2 ? 102 : 104), y + 5, v, &font_8x16, C_WHITE);
    }
    if (rows > 2) {                         /* which rows are shown */
        gfx_rect(317, 188, 3, 52, C_PANEL);
        gfx_rect(317, 188 + 52 * top / rows, 3, 52 * 2 / rows, C_GREY);
    }
}
#define draw_bar(f, n, a) tl_bar(f, n)

void tl_head(const char *title, int icon, uint8_t color, const char *right)
{
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 28, C_PANEL);
    gfx_icon(4, 0, icon, color);
    gfx_text(40, 6, title, &font_8x16, C_CYAN);
    if (s_hold) gfx_text(40 + gfx_width(title, &font_8x16) + 10, 6, "HOLD", &font_8x16, C_ORANGE);
    const int xr = timer_badge(316, 4);
    if (right) gfx_textr(xr < 316 ? xr - 6 : 316, 6, right, &font_8x16, C_GREY);
}

static void c_freq(int d);
static void c_lvl(int d);
static void c_td(int d);
static void c_av(int d);
static void freq_popup(void);
static void level_popup(void);
static void speed_popup(void);

/* Step the cell that fn belongs to (with wrap-around) and select it. */
static bool quick(const field_t *f, int n, void (*fn)(int))
{
    char a[16], b[16];
    for (int i = 0; i < n; i++) {
        if (f[i].chg != fn) continue;
        s_sel[s_tool] = i;
        f[i].get(a, sizeof a);
        fn(1);
        f[i].get(b, sizeof b);
        if (!strcmp(a, b)) for (int k = 0; k < N_THIRD; k++) fn(-1);    /* was the last one: wrap */
        return true;
    }
    return true;
}

static void help_done(int i) { (void)i; ui_help_open(); }
static void rel_tool_done(int i) { if (i == 0) ml_enter(ML_TIMER); else ui_help_open(); }

/* keys common to all tools; returns true when handled */
bool tl_keys(const key_event_t *ev, const field_t *f, int n)
{
    if (ev->type == KEV_LONG) {
        if (ev->keys == KEY_FUNC) ui_mode_popup();
        else if (ev->keys == KEY_FREQ) freq_popup();
        else if (ev->keys == KEY_LEVEL) level_popup();
        else if (ev->keys == KEY_SPEED) speed_popup();
        else if (ev->keys == KEY_SETUP) {
            /* the settings, as from the meter: the tool gives the hardware back (calibration needs
             * the LCR engine) and starts again when the menu is left */
            const int t = s_tool;
            tool_leave();
            app_apply();
            menu_open_tool(t);
        }
        else if (ev->keys == KEY_REL) {
            static const pop_item_t h[] = { { "Timer", IC_TIMER, C_GREEN }, { "Help", IC_HELP, C_CYAN } };
            if (s_tool == TOOL_TIMER) ui_popup("REL", h + 1, 1, 0, help_done);
            else ui_popup("REL", h, 2, 0, rel_tool_done);
        }
        return true;
    }
    switch (ui_nav(ev->keys)) {
    case NAV_PREV: s_sel[s_tool] = (s_sel[s_tool] + n - 1) % n; return true;
    case NAV_NEXT: s_sel[s_tool] = (s_sel[s_tool] + 1) % n; return true;
    case NAV_INC: f[s_sel[s_tool]].chg(1); return true;
    case NAV_DEC: f[s_sel[s_tool]].chg(-1); return true;
    default: break;
    }
    switch (ev->keys) {
    /* the labelled keys step their own cell and select it, so the arrows continue there */
    case KEY_FREQ: return quick(f, n, c_freq);
    case KEY_LEVEL: return quick(f, n, c_lvl);
    case KEY_SPEED: return s_tool == TOOL_SCOPE ? quick(f, n, c_td) : s_tool == TOOL_FFT ? quick(f, n, c_av) : true;
    case KEY_SETUP: tool_leave(); ui_show(&scr_main); app_apply(); ui_mode_box(); return true;
    case KEY_HOLD: s_hold = !s_hold; return true;
    default: return false;
    }
}

static void g_freq(char *b, size_t n) { hz(b, n, s_freq); }
static void c_freq(int d) { if (d) s_freq = third_step(s_freq, d); if (s_gen_on) gen_apply(); }
static void lvl_text(char *b, size_t n, float v, const char *sp)
{
    if (v < 0.1f) snprintf(b, n, "%g%smV", (double)roundf(v * 1000), sp); else snprintf(b, n, "%.2g%sV", (double)v, sp);
}
static void g_lvl(char *b, size_t n) { lvl_text(b, n, k_lvl[s_lvl], ""); }
static void lat_start(void);
static bool s_lrun;
static void c_lvl(int d)
{
    s_lvl += d;
    if (s_lvl < 0) s_lvl = 0;
    if (s_lvl > N_LVL - 1) s_lvl = N_LVL - 1;
    if (s_gen_on) gen_apply();
    else if (s_lrun) lat_start();
}
static void g_wave(char *b, size_t n) { snprintf(b, n, "%s", k_wave[s_wave]); }
static void c_wave(int d) { s_wave = (s_wave + N_WAVE + d) % N_WAVE; if (s_gen_on) gen_apply(); }
static void g_duty(char *b, size_t n) { if (s_wave == 1 || s_wave == 2) snprintf(b, n, "%d%%", s_duty); else snprintf(b, n, "-"); }
static void c_duty(int d) { s_duty += 5 * d; s_duty = s_duty < 5 ? 5 : s_duty > 95 ? 95 : s_duty; if (s_gen_on) gen_apply(); }
static void g_on(char *b, size_t n) { snprintf(b, n, "%s", s_gen_on ? "ON" : "off"); }
static void c_on(int d) { (void)d; s_gen_on = !s_gen_on; gen_apply(); }
void tl_g_in(char *b, size_t n) { snprintf(b, n, "%s", k_in[s_input]); }
#define g_in tl_g_in
#define c_in tl_c_in
static pop_item_t s_pi[N_THIRD];
static char s_pn[N_THIRD][16];
static void select_field(void (*fn)(int));
static void fp_done(int i) { s_freq = k_third[i]; if (s_gen_on) gen_apply(); select_field(c_freq); }
static bool tool_has(void (*fn)(int));
static void freq_popup(void)
{
    int sel = 0;
    if (!tool_has(c_freq)) return;
    for (int i = 0; i < N_THIRD; i++) {
        hz(s_pn[i], sizeof s_pn[i], k_third[i]);
        s_pi[i] = (pop_item_t){ s_pn[i], IC_GEN, C_CYAN };
        if (k_third[i] <= s_freq * 1.001f) sel = i;
    }
    ui_popup("Frequency", s_pi, N_THIRD, sel, fp_done);
}
static void lp_done(int i) { s_lvl = i; if (s_gen_on || tool_live()) c_lvl(0); select_field(c_lvl); }
static void level_popup(void)
{
    if (!tool_has(c_lvl)) return;
    for (int i = 0; i < N_LVL; i++) { lvl_text(s_pn[i], sizeof s_pn[i], k_lvl[i], " "); s_pi[i] = (pop_item_t){ s_pn[i], IC_LIMIT, C_YELLOW }; }
    ui_popup("Level", s_pi, N_LVL, s_lvl, lp_done);
}
void tl_c_in(int d) { s_input = (s_input + AN_IN_COUNT + d) % AN_IN_COUNT; an_tools_input(s_input, s_gain); s_restart = true; }
static void edit_done(float f) { s_freq = f; if (s_gen_on) gen_apply(); }
static void edit_freq(void) { ui_edit_number("Generator frequency", "Hz", s_freq, 10, 100000, false, k_scr[s_tool], edit_done); }

/* ---- generator ---- */
static const field_t f_gen[] = { { "FREQ", g_freq, c_freq }, { "LEVEL", g_lvl, c_lvl }, { "WAVE", g_wave, c_wave }, { "OUT", g_on, c_on }, { "DUTY", g_duty, c_duty } };
static void draw_gen(void)
{
    char b[32];
    tl_head("Signal generator", IC_GEN, C_CYAN, "OUT: Hcur");
    hz_exact(b, sizeof b, s_gen_on ? s_real : s_freq);
    gfx_textc(160, 44, b, &font_16x32, s_gen_on ? C_WHITE : C_STALE);
    char lv[16];
    lvl_text(lv, sizeof lv, k_lvl[s_lvl], " ");
    snprintf(b, sizeof b, "%s  %s", k_wave[s_wave], lv);
    gfx_textc(160, 80, b, &font_8x16, C_GREY);
    uint8_t ys[240];
    for (int x = 40; x < 280; x++) {
        const float t = fmodf((float)(x - 40) / 80.0f, 1.0f), du = (float)s_duty / 100;
        const float v = s_wave == 0 ? sinf(6.2831853f * t) : s_wave == 1 ? (t < du ? 1 : -1)
                      : s_wave == 2 ? (t < du ? 2 * t / du - 1 : 1 - 2 * (t - du) / (1 - du)) : s_wave == 3 ? 2 * t - 1
                      : (float)((x * 7919 + 13) % 97) / 48.5f - 1;
        ys[x - 40] = (uint8_t)(138 - (int)(v * 30));
    }
    gfx_trace(40, ys, 240, s_gen_on ? C_CYAN : C_DIM, false);
    gfx_text(6, 162, g_set.nav_ok ? "SETUP on/off   X/D/Q exact frequency" : "FUNC on/off   X/D/Q exact frequency", &font_8x16, C_DIM);
    draw_bar(f_gen, 5, 0);
    if (!s_gen_on) return;
}
static void key_gen(const key_event_t *ev)
{
    if (tl_keys(ev, f_gen, 5)) return;
    if (ev->keys == KEY_FUNC) c_on(1);
    else if (ev->keys == KEY_XDQ) edit_freq();
}
static void poll_none(void) { }

/* ---- scope ---- */
static const float k_tdiv[] = { 50e-6f, 100e-6f, 200e-6f, 500e-6f, 1e-3f, 2e-3f, 5e-3f, 10e-3f, 20e-3f, 50e-3f };
static int s_tdiv = 4, s_trig, s_t0;        /* trigger: 0 rising 1 falling 2 free; t0: trigger sample */
static bool s_single;                       /* stop (HOLD) after the first triggered capture */
static uint16_t s_disp[640];
static float s_fs;
static bool s_run, s_have;
static float s_vpp, s_vrms, s_fm, s_mean, s_dlsb;  /* s_dlsb: volts per count of the capture in s_disp */
static uint16_t s_mn, s_mx;
/* the readouts: means over 500 ms of captures (rms as power), so the digits can be read */
static struct { int n, nf; float vpp, ms, f; uint32_t t0; bool fresh; } s_acc;
static void acc_reset(void) { memset(&s_acc, 0, sizeof s_acc); s_acc.fresh = true; }
static const char *const k_trig[] = { "RISE", "FALL", "FREE" };
static void g_td(char *b, size_t n)
{
    const float t = k_tdiv[s_tdiv];
    if (t < 1e-3f) snprintf(b, n, "%gus", (double)roundf(t * 1e6f)); else snprintf(b, n, "%gms", (double)roundf(t * 1e3f));
}
static void c_td(int d) { s_tdiv = s_tdiv + d < 0 ? 0 : s_tdiv + d > 9 ? 9 : s_tdiv + d; s_restart = true; acc_reset(); }
static void g_tr(char *b, size_t n) { snprintf(b, n, "%s", k_trig[s_trig]); }
static void c_tr(int d) { s_trig = (s_trig + 3 + d) % 3; }
static void g_run(char *b, size_t n) { snprintf(b, n, "%s", s_single ? "SINGLE" : "AUTO"); }
static void c_run(int d) { (void)d; s_single = !s_single; if (!s_single) s_hold = false; else { s_hold = false; s_restart = true; } }
static const field_t f_scope[] = { { "IN", g_in, c_in }, { "T/DIV", g_td, c_td }, { "TRIG", g_tr, c_tr }, { "GEN", g_on, c_on }, { "FREQ", g_freq, c_freq },
                                   { "LEVEL", g_lvl, c_lvl }, { "WAVE", g_wave, c_wave }, { "DUTY", g_duty, c_duty }, { "RUN", g_run, c_run } };
#define N_SCOPE 9

/* Vertical scale, by the history graph's rules: the range of the median-of-5 filtered
 * capture (one or two odd samples do not count), 10 % margin, volts/div rounded up to 1-2-5,
 * and the shown scale glides there. */
static float s_vdiv, s_vdiv_t;                  /* shown and target volts per division */
static float nice125_up(float v)
{
    if (!(v > 0)) return 0;
    const float p = powf(10.0f, floorf(log10f(v)));
    const float m = v / p;
    return (m <= 1.0001f ? 1 : m <= 2.0001f ? 2 : m <= 5.0001f ? 5 : 10) * p;
}
static void scope_scale(const uint16_t *x, int n, float mean, float lsb)
{
    float dev = 0;
    for (int i = 2; i < n - 2; i++) {
        uint16_t w[5] = { x[i - 2], x[i - 1], x[i], x[i + 1], x[i + 2] };
        for (int a = 1; a < 5; a++) for (int b = a; b > 0 && w[b - 1] > w[b]; b--) { uint16_t t = w[b]; w[b] = w[b - 1]; w[b - 1] = t; }
        const float d = fabsf((float)w[2] - mean);
        if (d > dev) dev = d;
    }
    float t = nice125_up(dev * 1.1f * lsb / 4);         /* 4 divisions above the middle */
    if (t < 2 * lsb) t = nice125_up(2 * lsb);           /* noise floor: a couple of counts per division */
    if (t < settings_sc_min[g_set.sc_min]) t = settings_sc_min[g_set.sc_min];  /* Settings > Scope min. scale */
    s_vdiv_t = t;
    if (!(s_vdiv > 0)) s_vdiv = t;
}

static void cap_begin(void)
{
    if (s_restart) acc_reset();
    s_fs = an_cap_start(32.0f / k_tdiv[s_tdiv], 640, false);
    s_run = true;
    s_restart = false;
}

static void poll_scope(void)
{
    if (s_restart || !s_run) { if (!s_hold) cap_begin(); return; }
    if (!an_cap_done()) return;
    s_run = false;
    const uint16_t *x = an_cap_data();
    uint16_t mn, mx;
    float mean, rms;
    dsp_stats(x, 640, &mean, &rms, &mn, &mx);
    const float lsb = tl_lsb();
    if (tl_auto_gain(mn, mx)) { acc_reset(); return; }     /* this capture used the old gain */
    /* The Kelvin channel comes out inverted (as the logic analyzer's CH1, ui_logic.c): turn it
     * over, so that up is positive and RISE is a rising edge. The battery input's polarity is
     * not known and stays as it is. */
    if (s_input == AN_IN_KELVIN) for (int i = 0; i < 640; i++) s_disp[i] = (uint16_t)(4095 - x[i]);
    else memcpy(s_disp, x, sizeof s_disp);
    if (s_input == AN_IN_KELVIN) { const uint16_t t = mn; mn = (uint16_t)(4095 - mx); mx = (uint16_t)(4095 - t); mean = 4095 - mean; }
    s_mn = mn; s_mx = mx; s_mean = mean; s_dlsb = lsb;
    scope_scale(s_disp, 640, mean, lsb);
    const float f = dsp_freq(s_disp, 640, s_fs);
    s_have = true;
    /* trigger point in the first half */
    s_t0 = -1;
    if (s_trig != 2) {
        const float hy = 0.1f * (float)(s_mx - s_mn) + 2;
        bool arm = false;
        for (int i = 1; i < 320; i++) {
            const float v = s_trig == 0 ? s_disp[i] - s_mean : s_mean - s_disp[i];
            const float p = s_trig == 0 ? s_disp[i - 1] - s_mean : s_mean - s_disp[i - 1];
            if (v < -hy) arm = true;
            if (arm && p < 0 && v >= 0) { s_t0 = i; break; }
        }
    }
    const bool single = s_single && (s_trig == 2 || s_t0 >= 0);
    if (single) { s_hold = true; acc_reset(); }        /* a single capture shows its own values */
    if (s_t0 < 0) s_t0 = 0;
    /* readouts: published every 500 ms (the first capture and a single one at once) */
    const uint32_t now = millis();
    if (!s_acc.n) s_acc.t0 = now;
    s_acc.n++;
    s_acc.vpp += (float)(mx - mn) * lsb;
    s_acc.ms += rms * lsb * rms * lsb;
    if (f > 0) { s_acc.f += f; s_acc.nf++; }
    if (s_acc.fresh || now - s_acc.t0 >= 500) {
        s_vpp = s_acc.vpp / (float)s_acc.n;
        s_vrms = sqrtf(s_acc.ms / (float)s_acc.n);
        s_fm = s_acc.nf * 2 >= s_acc.n ? s_acc.f / (float)s_acc.nf : 0;     /* most captures saw it */
        memset(&s_acc, 0, sizeof s_acc);
    }
    ui_redraw();
}

static void draw_scope(void)
{
    char a[24], b[24], l[64];
    tl_head("Oscilloscope", IC_SCOPE, C_GREEN, s_clip ? "CLIP" : s_single ? (s_hold ? "STOPPED" : "ARMED") : "");
    const int top = 30, h = 128;
    for (int i = 0; i <= 10; i++) gfx_vline(i * 32 > 319 ? 319 : i * 32, top, top + h, C_PANEL);
    for (int i = 0; i <= 8; i++) gfx_rect(0, top + i * 16, GFX_W, 1, i == 4 ? C_DIM : C_PANEL);
    if (s_have) {
        const int t0 = s_t0;
        s_vdiv += (s_vdiv_t - s_vdiv) * 0.18f;              /* glide, as the history graph */
        if (fabsf(s_vdiv - s_vdiv_t) < 0.002f * s_vdiv_t) s_vdiv = s_vdiv_t;
        const float half = 4 * s_vdiv / s_dlsb;
        static uint8_t ys[320];
        for (int px = 0; px < 320; px++) {
            const float v = ((float)s_disp[t0 + px] - s_mean) / half;
            const int y = top + h / 2 - (int)(v * (float)(h / 2));
            ys[px] = (uint8_t)(y < top ? top : y > top + h ? top + h : y);
        }
        gfx_trace(0, ys, 320, C_GREEN, false);
        /* fixed columns, right-aligned, always 4 digits: the decimal point stays put */
        gfx_text(2, 162, "pp", &font_8x16, C_GREY);
        fmt_si(a, sizeof a, s_vpp, "V", 4);
        gfx_textr(106, 162, a, &font_8x16, C_WHITE);
        gfx_text(116, 162, "rms", &font_8x16, C_GREY);
        fmt_si(b, sizeof b, s_vrms, "V", 4);
        gfx_textr(212, 162, b, &font_8x16, C_WHITE);
        if (s_fm > 0) { fmt_si(a, sizeof a, s_fm, "Hz", 4); gfx_textr(318, 162, a, &font_8x16, C_YELLOW); }
        volts(a, sizeof a, s_vdiv);
        snprintf(l, sizeof l, "%s/div", a);
        gfx_textr(316, 32, l, &font_8x16, C_DIM);
    }
    draw_bar(f_scope, N_SCOPE, 0);
}

static void key_scope(const key_event_t *ev)
{
    if (ev->type == KEV_SHORT && ev->keys == KEY_HOLD && s_single && s_hold) { s_hold = false; s_restart = true; return; }   /* re-arm */
    if (tl_keys(ev, f_scope, N_SCOPE)) return;
    if (ev->keys == KEY_XDQ) edit_freq();
    else if (ev->keys == KEY_FUNC) c_on(1);
}

/* ---- spectrum ---- */
#define FN 2048
static const float k_span[] = { 1000, 5000, 20000, 50000, 100000, 400000 };
static int s_span = 2, s_favg = 1, s_flog = 1;
static float s_wk[FN * 2 + FN / 2];        /* the spectrum's buffers; the decoders borrow them */
#define s_re s_wk
#define s_im (s_wk + FN)
#define s_pw (s_wk + 2 * FN)
void *tl_work(size_t *n) { *n = sizeof s_wk; return s_wk; }
static int s_pcnt;
static bool s_fhave;
static float s_peak_f, s_peak_v, s_thd, s_floor;
/* vertical scale: AUTO follows the peak (never below Settings > Spectrum min. top), 120 dB deep;
 * MAN between MIN and MAX */
static bool s_fman;
static int s_fmin = -120, s_fmax = 0;      /* dBV, MAN */
/* waterfall: WF_C x WF_R cells, the newest row on top, one row every 500 ms; a cell holds
 * dBV + 200 (1 dB steps), so it is drawn with the scale of the moment */
#define WF_C 160
#define WF_R 16
static uint8_t *s_wf;                       /* WF_C * WF_R, in the LCR frame buffers (an_tools_scratch) */
static int s_wfn;                           /* rows filled */
static uint32_t s_wft;
static void g_sp(char *b, size_t n) { hz(b, n, k_span[s_span]); }
static void c_sp(int d) { s_span = s_span + d < 0 ? 0 : s_span + d > 5 ? 5 : s_span + d; s_restart = true; s_wfn = 0; }
static const int k_avg[] = { 1, 4, 16 };
static void g_av(char *b, size_t n) { snprintf(b, n, "%d", k_avg[s_favg]); }
static void c_av(int d) { s_favg = (s_favg + 3 + d) % 3; s_restart = true; }
static void g_lg(char *b, size_t n) { snprintf(b, n, "%s", s_flog ? "LOG" : "LIN"); }
static void c_lg(int d) { (void)d; s_flog = !s_flog; s_wfn = 0; }

static void fft_scale(int *top, int *bot)
{
    if (s_fman) { *top = s_fmax; *bot = s_fmin; return; }
    const float lim = settings_fft_min[g_set.fft_min];
    float ref = s_fhave ? ceilf(20 * log10f(s_peak_v + 1e-9f) / 10) * 10 : lim > -900 ? lim : -20;
    if (ref < lim) ref = lim;
    *top = (int)ref;
    *bot = *top - 120;
    /* Settings > Spectrum bottom: the input's own noise stays below the picture */
    const float b = settings_fft_bot[g_set.fft_bot];
    if (b > *bot) *bot = (int)b;
    if (*bot > *top - 20) *bot = *top - 20;
}
static void to_manual(void) { if (!s_fman) { fft_scale(&s_fmax, &s_fmin); s_fman = true; } }
static void g_fs(char *b, size_t n) { snprintf(b, n, "%s", s_fman ? "MAN" : "AUTO"); }
static void c_fs(int d) { (void)d; if (s_fman) s_fman = false; else to_manual(); }
static void g_fmn(char *b, size_t n) { int t, l; fft_scale(&t, &l); snprintf(b, n, "%d", l); }
static void c_fmn(int d) { to_manual(); s_fmin += 10 * d; s_fmin = s_fmin < -180 ? -180 : s_fmin > s_fmax - 10 ? s_fmax - 10 : s_fmin; }
static void g_fmx(char *b, size_t n) { int t, l; fft_scale(&t, &l); snprintf(b, n, "%d", t); }
static void c_fmx(int d) { to_manual(); s_fmax += 10 * d; s_fmax = s_fmax > 20 ? 20 : s_fmax < s_fmin + 10 ? s_fmin + 10 : s_fmax; }
static const field_t f_fft[] = { { "IN", g_in, c_in }, { "SPAN", g_sp, c_sp }, { "AVG", g_av, c_av }, { "AXIS", g_lg, c_lg }, { "GEN", g_on, c_on }, { "FREQ", g_freq, c_freq },
                                 { "SCALE", g_fs, c_fs }, { "MIN", g_fmn, c_fmn }, { "MAX", g_fmx, c_fmx } };
#define N_FFT 9

static float bin_tone(float f)              /* power around f (Hann main lobe) */
{
    const int k = (int)(f / s_fs * FN + 0.5f);
    float s = 0;
    for (int i = k - 3; i <= k + 3; i++) if (i > 1 && i < FN / 2) s += s_pw[i];
    return s;
}

/* the strongest bin in screen columns [x0, x1) of 320, in dBV */
static float col_db(float x0, float x1)
{
    const int nb = (int)((float)(FN / 2) / 1.28f);
    float f0, f1;
    if (s_flog) {
        const float lmin = 3.0f, r = logf((float)nb / lmin);
        f0 = lmin * expf(r * x0 / 320); f1 = lmin * expf(r * x1 / 320);
    } else { f0 = (float)nb * x0 / 320; f1 = (float)nb * x1 / 320; }
    int i0 = (int)f0, i1 = (int)f1;
    if (i1 <= i0) i1 = i0 + 1;
    float p = 1e-20f;
    for (int i = i0; i < i1 && i < FN / 2; i++) if (s_pw[i] > p) p = s_pw[i];
    return 10 * log10f(p);
}

static void wf_row(void)
{
    size_t n;
    s_wf = an_tools_scratch(&n);
    if (n < 2 * WF_C * WF_R) return;
    memmove(s_wf + WF_C, s_wf, WF_C * (WF_R - 1));
    for (int c = 0; c < WF_C; c++) {
        const float v = col_db((float)c * 320 / WF_C, (float)(c + 1) * 320 / WF_C) + 200;
        s_wf[c] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
    if (s_wfn < WF_R) s_wfn++;
}

static void poll_fft(void)
{
    if (s_restart || !s_run) {
        if (s_hold) return;
        if (s_restart) s_pcnt = 0;
        s_fs = an_cap_start(k_span[s_span] * 2.56f, FN, false);
        s_run = true;
        s_restart = false;
        return;
    }
    if (!an_cap_done()) return;
    s_run = false;
    const uint16_t *x = an_cap_data();
    uint16_t mn, mx;
    float mean, rms;
    dsp_stats(x, FN, &mean, &rms, &mn, &mx);
    const float lsb = tl_lsb();
    if (tl_auto_gain(mn, mx)) { s_pcnt = 0; return; }
    for (int i = 0; i < FN; i++) {
        s_re[i] = ((float)x[i] - mean) * lsb * (0.5f - 0.5f * cosf(6.2831853f * (float)i / FN));
        s_im[i] = 0;
    }
    dsp_fft(s_re, s_im, FN);
    wdt_feed();
    const int n = k_avg[s_favg];
    if (s_pcnt < n) s_pcnt++;
    const float w = 1.0f / (float)s_pcnt;
    for (int i = 0; i < FN / 2; i++) {
        /* power scaled so that a sine's main lobe sums to V_rms^2 */
        const float p = (s_re[i] * s_re[i] + s_im[i] * s_im[i]) * (16.0f / 3.0f) / ((float)FN * (float)FN);
        s_pw[i] = s_pcnt == 1 ? p : s_pw[i] + (p - s_pw[i]) * w;
    }
    int pk = 3;
    for (int i = 3; i < FN / 2 - 1; i++) if (s_pw[i] > s_pw[pk]) pk = i;
    const float a = sqrtf(s_pw[pk - 1]), b = sqrtf(s_pw[pk]), c = sqrtf(s_pw[pk + 1]);
    const float del = a > c ? -(2 * a - b) / (a + b) : (2 * c - b) / (c + b);       /* Hann interpolation */
    s_peak_f = ((float)pk + del) * s_fs / FN;
    const float p1 = bin_tone(s_peak_f);
    s_peak_v = sqrtf(p1);
    float ph = 0, tot = 0;
    for (int k = 2; k <= 6; k++) if (s_peak_f * (float)k < s_fs * 0.48f) ph += bin_tone(s_peak_f * (float)k);
    for (int i = 3; i < FN / 2; i++) tot += s_pw[i];
    s_thd = p1 > 0 ? sqrtf(ph / p1) * 100 : 0;
    s_floor = p1 > 0 && tot > p1 ? 10 * log10f(p1 / (tot - p1)) : 0;
    s_fhave = true;
    const uint32_t now = millis();
    if (!s_wfn || now - s_wft >= 500) { s_wft = now; wf_row(); }
    ui_redraw();
}

static void draw_fft(void)
{
    char a[24], b[24], l[64];
    tl_head("Spectrum", IC_FFT, C_PINK, s_clip ? "CLIP" : s_fman ? "MAN" : "");
    const int top = 30, h = 88, wy = 120;
    int dtop, dbot;
    fft_scale(&dtop, &dbot);
    const float span = (float)(dtop - dbot);
    const int step = span > 60 ? 20 : 10;
    for (int d = dtop; d >= dbot; d -= step) gfx_rect(0, top + (int)((float)(dtop - d) / span * (float)h), GFX_W, 1, C_PANEL);
    if (s_fhave) {
        static uint8_t ys[320];
        for (int px = 0; px < 320; px++) {
            const float db = col_db((float)px, (float)(px + 1));
            int y = top + (int)(((float)dtop - db) / span * (float)h);
            ys[px] = (uint8_t)(y < top ? top : y > top + h ? top + h : y);
        }
        gfx_bars(0, ys, 320, top + h, C_VIOLET, C_PINK);
        snprintf(l, sizeof l, "%ddBV", dtop);
        gfx_text(2, top + 1, l, &font_8x16, C_DIM);
        hz(b, sizeof b, k_span[s_span]);
        gfx_textr(318, top + 1, b, &font_8x16, C_DIM);
        /* fixed columns, right-aligned, constant digits */
        gfx_text(2, 154, "peak", &font_8x16, C_GREY);
        fmt_si(a, sizeof a, s_peak_f, "Hz", 5);
        gfx_textr(150, 154, a, &font_8x16, C_YELLOW);
        fmt_si(b, sizeof b, s_peak_v, "V", 4);
        gfx_textr(240, 154, b, &font_8x16, C_YELLOW);
        gfx_text(2, 171, "THD", &font_8x16, C_GREY);
        const float t = s_thd;
        snprintf(l, sizeof l, t < 1 ? "%.3f%%" : t < 10 ? "%.2f%%" : t < 100 ? "%.1f%%" : "%.0f%%", (double)t);
        gfx_textr(110, 171, l, &font_8x16, C_GREY);
        gfx_text(128, 171, "SINAD", &font_8x16, C_GREY);
        snprintf(l, sizeof l, "%.1fdB", (double)s_floor);
        gfx_textr(240, 171, l, &font_8x16, C_GREY);
    }
    /* waterfall, coloured by the scale above */
    if (s_wfn) {
        static const uint8_t ramp[16] = { C_BLACK, C_PANEL, C_BLUE, C_VIOLET, C_PINK, C_RED, C_ORANGE, C_YELLOW, C_WHITE,
                                          C_WHITE, C_WHITE, C_WHITE, C_WHITE, C_WHITE, C_WHITE, C_WHITE };
        uint8_t *const idx = s_wf + WF_C * WF_R;    /* scratch too: RAM is short */
        for (int i = 0; i < WF_C * WF_R; i++) {
            if (i / WF_C >= s_wfn) { idx[i] = 0; continue; }
            const float v = ((float)s_wf[i] - 200 - (float)dbot) / span * 9;
            idx[i] = (uint8_t)(v < 0 ? 0 : v > 8 ? 8 : v);
        }
        gfx_cells(0, wy, 320 / WF_C, 2, WF_C, WF_R, idx, ramp);
    } else gfx_rect(0, wy, GFX_W, 2 * WF_R, C_BLACK);
    draw_bar(f_fft, N_FFT, 0);
}

static void key_fft(const key_event_t *ev)
{
    if (tl_keys(ev, f_fft, N_FFT)) return;
    if (ev->keys == KEY_XDQ) edit_freq();
    else if (ev->keys == KEY_FUNC) c_on(1);
}

/* ---- sweep ---- */
#define SW_MAX 96
static float s_f0 = 20, s_f1 = 20000;
static int s_ppo = 1;                       /* points per octave: 3, 6, 12 */
static const int k_ppo[] = { 3, 6, 12 };
static struct { float f, v; } s_sw[SW_MAX];
static float s_ref[SW_MAX];
static int s_swn, s_swi, s_refn;
static bool s_swrun, s_swref;
static int s_cur;                           /* cursor point while HOLD is on */
static uint32_t s_swt;
static enum { SW_SETTLE, SW_CAP } s_swst;
static void g_f0(char *b, size_t n) { hz(b, n, s_f0); }
static void c_f0(int d) { const float f = third_step(s_f0, d); if (f < s_f1) { s_f0 = f; s_swn = s_refn = 0; } }
static void g_f1(char *b, size_t n) { hz(b, n, s_f1); }
static void c_f1(int d) { const float f = third_step(s_f1, d); if (f > s_f0) { s_f1 = f; s_swn = s_refn = 0; } }
static void g_pp(char *b, size_t n) { snprintf(b, n, "%d/oct", k_ppo[s_ppo]); }
static void c_pp(int d) { s_ppo = (s_ppo + 3 + d) % 3; s_swn = s_refn = 0; }
static void g_rf(char *b, size_t n) { snprintf(b, n, "%s", !s_refn ? "none" : s_swref ? "ON" : "off"); }
static void c_rf(int d) { (void)d; if (s_refn) s_swref = !s_swref; }
static const field_t f_sweep[] = { { "FROM", g_f0, c_f0 }, { "TO", g_f1, c_f1 }, { "PTS", g_pp, c_pp }, { "LEVEL", g_lvl, c_lvl }, { "IN", g_in, c_in }, { "REF", g_rf, c_rf } };

static int sw_total(void)
{
    int n = (int)(log2f(s_f1 / s_f0) * (float)k_ppo[s_ppo] + 1.5f);
    return n > SW_MAX ? SW_MAX : n;
}

static void sw_point(void)
{
    const int tot = sw_total();
    float f = s_f0 * powf(s_f1 / s_f0, (float)s_swi / (float)(tot - 1));
    s_real = an_gen_start(f, k_lvl[s_lvl], 0, 0.5f);
    s_swt = millis() + 15 + (uint32_t)(4000.0f / f);
    s_swst = SW_SETTLE;
}

static void sw_stop(void) { s_swrun = false; an_gen_stop(); s_gen_on = false; }

static void poll_sweep(void)
{
    if (!s_swrun) return;
    if (s_swst == SW_SETTLE) {
        if ((int32_t)(millis() - s_swt) < 0) return;
        /* 16 periods in 1024 samples where the ADC can, more periods above 12 kHz */
        s_fs = an_cap_start(s_real * 64 < 800000 ? s_real * 64 : 800000, 1024, false);
        s_swst = SW_CAP;
        return;
    }
    if (!an_cap_done()) return;
    const uint16_t *x = an_cap_data();
    uint16_t mn, mx;
    float mean, rms;
    dsp_stats(x, 1024, &mean, &rms, &mn, &mx);
    if (tl_auto_gain(mn, mx)) { s_swt = millis() + 15; s_swst = SW_SETTLE; return; }
    s_sw[s_swi].f = s_real;
    s_sw[s_swi].v = dsp_tone(x, 1024, s_fs, s_real) * tl_lsb() / 1.41421356f;
    s_swn = ++s_swi;
    ui_redraw();
    if (s_swi >= sw_total()) sw_stop();
    else sw_point();
}

static float sw_db(int i)
{
    float db = 20 * log10f(s_sw[i].v + 1e-9f);
    if (s_swref && i < s_refn) db -= 20 * log10f(s_ref[i] + 1e-9f);
    return db;
}

static void draw_sweep(void)
{
    char l[64];
    tl_head("Sweep", IC_SWEEP, C_ORANGE, s_swrun ? "running" : s_clip ? "CLIP" : "");
    const int top = 30, h = 126;
    if (s_swn) {
        float lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < s_swn; i++) { const float d = sw_db(i); if (d < lo) lo = d; if (d > hi) hi = d; }
        hi = ceilf((hi + 1) / 10) * 10;
        lo = floorf((lo - 1) / 10) * 10;
        if (hi - lo < 20) lo = hi - 20;
        for (float d = lo; d <= hi; d += 10) gfx_rect(0, top + (int)((hi - d) / (hi - lo) * (float)h), GFX_W, 1, C_PANEL);
        const float lr = logf(s_f1 / s_f0);
        for (float dec = 10; dec <= 1e5f; dec *= 10)
            if (dec >= s_f0 && dec <= s_f1) gfx_vline((int)(logf(dec / s_f0) / lr * 319), top, top + h, C_PANEL);
        int px = 0, py = 0;
        for (int i = 0; i < s_swn; i++) {
            const int x = (int)(logf(s_sw[i].f / s_f0) / lr * 319);
            const int y = top + (int)((hi - sw_db(i)) / (hi - lo) * (float)h);
            if (i) gfx_line(px, py, x, y, C_ORANGE);
            gfx_rect(x - 1, y - 1, 3, 3, C_YELLOW);
            px = x; py = y;
        }
        snprintf(l, sizeof l, "%.0f%s", (double)hi, s_swref ? "dB" : "dBV");
        gfx_text(2, top, l, &font_8x16, C_DIM);
        snprintf(l, sizeof l, "%.0f", (double)lo);
        gfx_text(2, top + h - 16, l, &font_8x16, C_DIM);
        const bool cur = s_hold;
        if (s_cur >= s_swn) s_cur = s_swn - 1;
        const int k = cur ? s_cur : s_swn - 1;
        char a[16];
        if (cur) {
            const int x = (int)(logf(s_sw[k].f / s_f0) / lr * 319), y = top + (int)((hi - sw_db(k)) / (hi - lo) * (float)h);
            gfx_vline(x, top, top + h, C_WHITE);
            gfx_rect(x - 3, y - 3, 7, 7, C_WHITE);
        }
        hz(a, sizeof a, s_sw[k].f);
        snprintf(l, sizeof l, "%s%s  %.2f %s", cur ? "@ " : "", a, (double)sw_db(k), s_swref ? "dB" : "dBV");
        gfx_text(2, 160, l, &font_8x16, cur ? C_WHITE : C_YELLOW);
        if (cur) snprintf(l, sizeof l, "cursor %d/%d", k + 1, s_swn); else snprintf(l, sizeof l, "%d/%d", s_swn, sw_total());
        gfx_textr(316, 160, l, &font_8x16, C_GREY);
    } else {
        gfx_textc(160, 60, g_set.nav_ok ? "SETUP start / stop" : "FUNC  start / stop", &font_8x16, C_GREY);
        gfx_textc(160, 82, "REL   keep as 0 dB reference", &font_8x16, C_GREY);
        gfx_textc(160, 104, "HOLD  cursor (arrows move it)", &font_8x16, C_GREY);
        gfx_textc(160, 134, "Hcur -> device -> Hpot/Lpot", &font_8x16, C_DIM);
    }
    draw_bar(f_sweep, 6, 0);
}

static void key_sweep(const key_event_t *ev)
{
    if (s_hold && s_swn && ev->type == KEV_SHORT) {     /* the cursor takes the arrows */
        const int st = ev->keys == KEY_LEFT ? -1 : ev->keys == KEY_RIGHT ? 1 : ev->keys == KEY_DOWN ? -6 : ev->keys == KEY_UP ? 6 : 0;
        if (st) {
            s_cur += st;
            s_cur = s_cur < 0 ? 0 : s_cur > s_swn - 1 ? s_swn - 1 : s_cur;
            return;
        }
    }
    if (ev->type == KEV_SHORT && ev->keys == KEY_HOLD) { s_hold = !s_hold; if (s_hold) s_cur = s_swn ? s_swn / 2 : 0; return; }
    if (tl_keys(ev, f_sweep, 6)) { if (ev->type == KEV_SHORT && s_swrun && (ev->keys == KEY_LEFT || ev->keys == KEY_RIGHT || ev->keys == KEY_LEVEL)) sw_stop(); return; }
    if (ev->keys == KEY_FUNC) {
        if (s_swrun) { sw_stop(); return; }
        s_swi = s_swn = 0;
        s_swrun = true;
        sw_point();
    } else if (ev->keys == KEY_REL && s_swn == sw_total()) {
        for (int i = 0; i < s_swn; i++) s_ref[i] = s_sw[i].v;
        s_refn = s_swn;
        s_swref = true;
    }
}

/* ---- latency ---- */
static const float k_lrate[] = { 48000, 24000, 12000, 6000, 3000 };
static int s_lrate = 2, s_ln;
static int8_t s_mls[1024];
static float s_lat_ms, s_lat_zero, s_lq;
static bool s_lhave, s_linv;
static uint32_t s_lt;
static void g_lr(char *b, size_t n) { snprintf(b, n, "%.0fms", (double)(1023.0f / k_lrate[s_lrate] * 1000)); }
static void c_lr(int d) { s_lrate = s_lrate + d < 0 ? 0 : s_lrate + d > 4 ? 4 : s_lrate + d; if (s_lrun) lat_start(); }
static void g_zero(char *b, size_t n) { snprintf(b, n, "%.3fms", (double)s_lat_zero); }
static void c_zero(int d) { (void)d; s_lat_zero = 0; }
static void g_spk(char *b, size_t n) { snprintf(b, n, "%s", g_set.lat_spk ? "DAC+SPK" : "DAC"); }
static void c_spk(int d) { (void)d; g_set.lat_spk = !g_set.lat_spk; settings_save(); if (s_lrun) lat_start(); }
static const field_t f_lat[] = { { "MAX", g_lr, c_lr }, { "LEVEL", g_lvl, c_lvl }, { "IN", g_in, c_in }, { "ZERO", g_zero, c_zero }, { "OUT", g_spk, c_spk } };

static void lat_start(void)
{
    s_ln = dsp_mls(s_mls, 10);
    an_gen_pattern(s_mls, (uint32_t)s_ln, k_lrate[s_lrate], k_lvl[s_lvl], g_set.lat_spk);
    s_lt = millis() + 150 + (uint32_t)(2000.0f * 1023.0f / k_lrate[s_lrate]);       /* fill the device under test */
    s_lrun = true;
    s_run = false;
}

static void lat_yield(void) { wdt_feed(); }

static void poll_lat(void)
{
    if (!s_lrun || s_hold || (int32_t)(millis() - s_lt) < 0) return;
    if (!s_run) {
        /* same rate and start on the pattern boundary: sample k belongs to chip k */
        s_fs = an_cap_start(k_lrate[s_lrate], (uint32_t)s_ln, true);
        s_run = true;
        return;
    }
    if (!an_cap_done()) return;
    s_run = false;
    const uint16_t *x = an_cap_data();
    uint16_t mn, mx;
    float mean, rms;
    dsp_stats(x, s_ln, &mean, &rms, &mn, &mx);
    if (tl_auto_gain(mn, mx)) return;
    float q;
    const float lag = dsp_mls_lag(x, s_mls, s_ln, &q, &s_linv, lat_yield);
    s_lq = q;
    s_lat_ms = lag / k_lrate[s_lrate] * 1000;
    s_lhave = q > 8;                        /* noise alone peaks at about 4 */
    ui_redraw();
}

static void draw_lat(void)
{
    char l[64];
    tl_head("Latency", IC_LAT, C_YELLOW, s_lrun ? (s_clip ? "CLIP" : "running") : "");
    if (s_lrun && s_lhave) {
        snprintf(l, sizeof l, "%.3f ms", (double)(s_lat_ms - s_lat_zero));
        gfx_textc(160, 56, l, &font_16x32, C_WHITE);
        snprintf(l, sizeof l, "raw %.3f ms   SNR %.0f%s", (double)s_lat_ms, (double)s_lq, s_linv ? "   inverted" : "");
        gfx_textc(160, 96, l, &font_8x16, C_GREY);
    } else if (s_lrun) gfx_textc(160, 60, "no signal found", &font_16x32, C_STALE);
    else {
        gfx_textc(160, 60, g_set.nav_ok ? "SETUP start / stop" : "FUNC  start / stop", &font_8x16, C_GREY);
        gfx_textc(160, 82, "REL   set zero (direct connection)", &font_8x16, C_GREY);
    }
    gfx_textc(160, 124, g_set.lat_spk ? "Hcur and speaker -> device -> input" : "Hcur -> device -> Hpot/Lpot", &font_8x16, C_DIM);
    snprintf(l, sizeof l, "resolution about %.1f us", (double)(1e6f / k_lrate[s_lrate] / 4));
    gfx_textc(160, 144, l, &font_8x16, C_DIM);
    draw_bar(f_lat, 5, 0);
}

static void key_lat(const key_event_t *ev)
{
    if (tl_keys(ev, f_lat, 5)) return;
    if (ev->keys == KEY_FUNC) {
        if (s_lrun) { s_lrun = false; an_gen_stop(); } else lat_start();
    } else if (ev->keys == KEY_REL && s_lhave) s_lat_zero = s_lat_ms;
}

static void td_done(int i) { s_tdiv = i; s_restart = true; select_field(c_td); }
static void av_done(int i) { s_favg = i; s_restart = true; select_field(c_av); }
static void speed_popup(void)
{
    if (s_tool == TOOL_SCOPE) {
        const int keep = s_tdiv;
        for (int i = 0; i < 10; i++) { s_tdiv = i; g_td(s_pn[i], sizeof s_pn[i]); s_pi[i] = (pop_item_t){ s_pn[i], IC_SPEED, C_GREEN }; }
        s_tdiv = keep;
        ui_popup("Time / division", s_pi, 10, s_tdiv, td_done);
    } else if (s_tool == TOOL_FFT) {
        for (int i = 0; i < 3; i++) { snprintf(s_pn[i], sizeof s_pn[i], "%d", k_avg[i]); s_pi[i] = (pop_item_t){ s_pn[i], IC_SPEED, C_PINK }; }
        ui_popup("Average", s_pi, 3, s_favg, av_done);
    }
}

static const field_t *tool_fields(int *n)
{
    static const struct { const field_t *f; int n; } t[TOOL_COUNT] = { { f_gen, 5 }, { f_scope, N_SCOPE }, { f_fft, N_FFT }, { f_sweep, 6 }, { f_lat, 5 } };
    if (s_tool >= TOOL_DTMF) { *n = 0; return 0; }
    *n = t[s_tool].n;
    return t[s_tool].f;
}

static bool tool_has(void (*fn)(int))
{
    int n;
    const field_t *f = tool_fields(&n);
    for (int i = 0; i < n; i++) if (f[i].chg == fn) return true;
    return false;
}

static void select_field(void (*fn)(int))
{
    int n;
    const field_t *f = tool_fields(&n);
    for (int i = 0; i < n; i++) if (f[i].chg == fn) s_sel[s_tool] = i;
}

static bool tool_live(void) { return s_lrun || s_swrun; }

const screen_t scr_gen = { draw_gen, key_gen, 0, poll_none, true };
const screen_t scr_scope = { draw_scope, key_scope, 200, poll_scope, true };
const screen_t scr_fft = { draw_fft, key_fft, 300, poll_fft, true };
const screen_t scr_sweep = { draw_sweep, key_sweep, 300, poll_sweep, true };
const screen_t scr_lat = { draw_lat, key_lat, 300, poll_lat, true };

/* The output always starts silent. */
void tool_enter(int t)
{
    if (ui_tool_active()) tool_leave();     /* from one tool to another */
    app_stop();
    s_tool = t;
    s_gen_on = s_swrun = s_lrun = s_run = s_have = s_fhave = s_lhave = s_hold = s_clip = s_single = false;
    s_vdiv = 0;
    acc_reset();
    s_restart = true;
    s_gain = 0;
    s_pcnt = 0;
    s_wfn = 0;
    an_gen_stop();
    an_tools_input(s_input, s_gain);
    ui_show(k_scr[t]);
    if (t == TOOL_LOGIC) logic_enter();
    else if (t >= TOOL_DTMF && t <= TOOL_HAM) dec_enter(t);
}

void tool_leave(void)
{
    if (s_tool == TOOL_LOGIC) logic_leave();
    else if (s_tool >= TOOL_DTMF && s_tool <= TOOL_HAM) dec_leave();
    s_gen_on = s_swrun = s_lrun = false;
    an_gen_stop();
}

/* ---- serial access ---- */
void tools_gen(bool on, float f, float level)
{
    if (f >= 10 && f <= 100000) s_freq = f;
    for (int i = 0; i < N_LVL; i++) if (fabsf(k_lvl[i] - level) < 0.1f * k_lvl[i]) s_lvl = i;
    s_gen_on = on;
    gen_apply();
}
void tools_input(int in) { if (in >= 0 && in < AN_IN_COUNT) { s_input = in; an_tools_input(in, s_gain); s_restart = true; } }
float tools_lsb(void) { return tl_lsb(); }
float tools_fs(void) { return s_fs; }
float tools_gen_freq(void) { return s_real; }
int tools_sweep(int i, float *f, float *db) { if (i < s_swn) { *f = s_sw[i].f; *db = sw_db(i); } return s_swn; }
void tools_status(char *b, size_t n)
{
    snprintf(b, n, "fs %.1f gain %u clip %d scope[pp %.5g rms %.5g f %.4f] fft[f %.3f v %.5g thd %.4g sinad %.2f] lat[%.4f q %.1f have %d]",
             (double)s_fs, range_pga_gain[s_gain], s_clip, (double)s_vpp, (double)s_vrms, (double)s_fm, (double)s_peak_f,
             (double)s_peak_v, (double)s_thd, (double)s_floor, (double)s_lat_ms, (double)s_lq, s_lhave);
}
