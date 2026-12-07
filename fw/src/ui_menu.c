#include "ui.h"
#include "app.h"
#include "calib.h"
#include "hal.h"
#include "nvstore.h"
#include "gen/icons.h"
#include <stdio.h>
#include <string.h>

/* ---- settings menu (scrolling, with a help box) ---- */
enum { M_START, M_ARROWS, M_OKKEY, M_MODES, M_BRIGHT, M_APO, M_KEYBEEP, M_VOL, M_BEEPOHM, M_SPEED, M_GRAPH, M_ZOOM, M_SCMIN, M_FFTMIN, M_FFTBOT, M_GUARD,
       M_LIM0, M_LIMN = M_LIM0 + 2 * LIM_COUNT - 1, M_USECAL,
       M_CSHORT, M_COPEN, M_CLOAD, M_CBSHORT, M_CBV, M_CBR, M_CCLEAR, M_DEFAULTS, M_ABOUT, M_LIMITS, M_CALMENU, M_COUNT };
#define ROWS 4
#define HELP_Y 158
#define HELP_H 56
/* pages: the main list, the modes, the limits, the calibration */
enum { PG_MAIN, PG_MODES, PG_LIMITS, PG_CAL, PG_COUNT };
static const uint8_t pg_main[] = { M_START, M_ARROWS, M_OKKEY, M_MODES, M_BRIGHT, M_APO, M_KEYBEEP, M_VOL, M_BEEPOHM, M_SPEED,
                                   M_GRAPH, M_ZOOM, M_SCMIN, M_FFTMIN, M_FFTBOT, M_GUARD, M_LIMITS, M_CALMENU, M_DEFAULTS, M_ABOUT };
static const uint8_t pg_lim[] = { M_LIM0, M_LIM0 + 1, M_LIM0 + 2, M_LIM0 + 3, M_LIM0 + 4, M_LIM0 + 5, M_LIM0 + 6, M_LIM0 + 7,
                                  M_LIM0 + 8, M_LIM0 + 9, M_LIM0 + 10, M_LIM0 + 11 };
static const uint8_t pg_cal[] = { M_USECAL, M_CSHORT, M_COPEN, M_CLOAD, M_CBSHORT, M_CBV, M_CBR, M_CCLEAR };
static const struct { const uint8_t *it; int n; const char *title; uint8_t icon; } k_page[PG_COUNT] = {
    [PG_MAIN] = { pg_main, sizeof pg_main, "Settings", IC_GEAR }, [PG_MODES] = { 0, ML_COUNT + 1, "Settings > Modes", IC_EYE },
    [PG_LIMITS] = { pg_lim, sizeof pg_lim, "Settings > Limits", IC_LIMIT }, [PG_CAL] = { pg_cal, sizeof pg_cal, "Settings > Calibration", IC_CAL },
};
static int s_page, s_pos[PG_COUNT], s_ptop[PG_COUNT];
static int s_sel;                   /* item at the selection (M_x) */
#define s_msel s_pos[PG_MODES]
static bool s_confirm;
static int s_load = 4;              /* selected load point: 1 kohm */
static char s_info[48];
static uint32_t s_help_t0;          /* when the help text was last changed */

typedef struct { const char *n; uint8_t icon, color; const char *help; } item_t;
static const item_t k_item[M_COUNT] = {
    [M_START] = { "Startup mode", IC_POWER, C_GREEN, "The mode at power-on: the one used last (Remember), or a fixed one." },
    [M_ARROWS] = { "Arrow keys", IC_NAV, C_CYAN, "How the arrows work on the rows of settings at the bottom of the screens. Stock: LEFT/RIGHT choose a cell, UP/DOWN change it. Swapped: UP/DOWN choose, LEFT/RIGHT change. Lists like this one always scroll with UP/DOWN." },
    [M_OKKEY] = { "FUNC / SETUP", IC_OK, C_CYAN, "Stock: FUNC selects or starts, SETUP cancels and goes back. Swapped: SETUP selects, FUNC goes back. Used in menus, popups, editors and the tools; long presses keep their meaning." },
    [M_MODES] = { "Modes", IC_EYE, C_GREEN, "Which modes the mode list (long FUNC) and FUNC offer. Extras turns all the extra tools on or off at once; each mode can also be hidden on its own." },
    [M_BRIGHT] = { "Brightness", IC_SUN, C_YELLOW, "Backlight, 10 to 100 %." },
    [M_APO] = { "Auto power-off", IC_POWER, C_ORANGE, "Switches off after this long without a key press or a connected part. Never while a tool or a calibration runs. Short beeps warn 10 s before." },
    [M_KEYBEEP] = { "Key beep", IC_BEEP, C_CYAN, "A click on every key press." },
    [M_VOL] = { "Volume", IC_BEEP, C_CYAN, "Loudness of the beeper: keys, continuity and the tolerance check." },
    [M_BEEPOHM] = { "Continuity below", IC_BEEP, C_YELLOW, "Continuity beep (long HOLD) sounds below this resistance, in R, Z and AUTO." },
    [M_SPEED] = { "Startup speed", IC_SPEED, C_CYAN, "Speed at power-on. QUICK shows every 100 ms block; FAST, MED and SLOW average longer for steadier digits." },
    [M_GRAPH] = { "History graph", IC_SCOPE, C_GREEN, "The dim graph of recent readings behind the value, with the lowest and highest value it shows." },
    [M_ZOOM] = { "Graph min. span", IC_SCOPE, C_GREEN, "The graph never zooms in further than this fraction of the value, so noise does not look like a trend." },
    [M_SCMIN] = { "Scope min. scale", IC_SCOPE, C_GREEN, "The oscilloscope's automatic scale never zooms in further than this, so noise alone does not fill the screen." },
    [M_FFTMIN] = { "Spectrum min. top", IC_FFT, C_PINK, "The spectrum's automatic top of scale (also in the ham modes) never goes below this level, so noise alone is not blown up." },
    [M_FFTBOT] = { "Spectrum bottom", IC_FFT, C_PINK, "The bottom of the spectrum's automatic scale: what lies below it (the input's own noise) is not shown. \"120 dB\": always 120 dB below the top." },
    [M_GUARD] = { "Invalid reading", IC_INFO, C_RED, "What an unstable or out-of-limits reading shows: the last good value in grey, OL, or everything as measured." },
    [M_LIM0 + 0] = { "R min", IC_LIMIT, C_ORANGE, "Readings outside the limits count as invalid (see Invalid reading). Range HIGH ignores them." },
    [M_LIM0 + 1] = { "R max", IC_LIMIT, C_ORANGE, "Readings outside the limits count as invalid (see Invalid reading). Range HIGH ignores them." },
    [M_LIM0 + 2] = { "C min", IC_LIMIT, C_YELLOW, "Smallest capacitance shown as a reading; below it the clips are taken as open." },
    [M_LIM0 + 3] = { "C max", IC_LIMIT, C_YELLOW, "Largest capacitance shown as a reading." },
    [M_LIM0 + 4] = { "L min", IC_LIMIT, C_GREEN, "Smallest inductance shown as a reading; below it the clips are taken as shorted." },
    [M_LIM0 + 5] = { "L max", IC_LIMIT, C_GREEN, "Largest inductance shown as a reading." },
    [M_LIM0 + 6] = { "Z min", IC_LIMIT, C_PINK, "Limits for the impedance in Z mode." },
    [M_LIM0 + 7] = { "Z max", IC_LIMIT, C_PINK, "Limits for the impedance in Z mode." },
    [M_LIM0 + 8] = { "Battery V min", IC_LIMIT, C_GREEN, "Below this voltage open battery probes are not shown as a reading." },
    [M_LIM0 + 9] = { "Battery V max", IC_LIMIT, C_GREEN, "Highest battery voltage shown." },
    [M_LIM0 + 10] = { "Battery R min", IC_LIMIT, C_GREEN, "Limits for the battery's internal resistance." },
    [M_LIM0 + 11] = { "Battery R max", IC_LIMIT, C_GREEN, "Above this the battery probes are taken as open." },
    [M_USECAL] = { "Corrections", IC_CAL, C_CYAN, "On: factory tables, the hardware model and your own short/open/load data. Off: raw values (RAW in the status bar)." },
    [M_CSHORT] = { "Cal: short", IC_CAL, C_CYAN, "Clips shorted together: measures all 5 frequencies at all 3 levels and stores the residue. FUNC starts." },
    [M_COPEN] = { "Cal: open", IC_CAL, C_CYAN, "Clips open, apart from each other: stores the stray admittance at every frequency and level. FUNC starts." },
    [M_CLOAD] = { "Cal: load", IC_CAL, C_CYAN, "LEFT/RIGHT choose the reference value, FUNC asks for its exact value and measures it. Optional." },
    [M_CBSHORT] = { "Cal: batt. short", IC_BATT, C_GREEN, "Battery probes shorted, force to sense: zero for the internal resistance in every amplifier state." },
    [M_CBV] = { "Cal: batt. V ref", IC_BATT, C_GREEN, "A known voltage on the battery probes, both polarities: corrects the voltmeter's gain." },
    [M_CBR] = { "Cal: batt. R ref", IC_BATT, C_GREEN, "A known resistance on the battery probes: corrects the resistance gain." },
    [M_CCLEAR] = { "Cal: erase all", IC_CAL, C_RED, "Removes your calibration; the factory tables stay. Press twice." },
    [M_DEFAULTS] = { "Restore defaults", IC_GEAR, C_RED, "Every setting back to its default; calibration is kept. Press twice." },
    [M_ABOUT] = { "About", IC_INFO, C_GREY, "Version, date, authors and the project's home page." },
    [M_LIMITS] = { "Limits", IC_LIMIT, C_ORANGE, "The smallest and largest value each quantity may show; outside them a reading counts as invalid." },
    [M_CALMENU] = { "Calibration", IC_CAL, C_CYAN, "Corrections on/off, short, open and load calibration, the battery input's calibration, and erasing it all." },
};
const char *ui_zoom_name(int i);

static int count_bits(uint16_t m) { int n = 0; for (int i = 0; i < 15; i++) n += m >> i & 1; return n; }

static void value(int i, char *b, size_t n)
{
    char num[16], un[8];
    if (i >= M_LIM0 && i <= M_LIMN) {
        static const unit_t u[LIM_COUNT] = { U_OHM, U_FARAD, U_HENRY, U_OHM, U_VOLT, U_OHM };
        const int l = (i - M_LIM0) / 2, hi = (i - M_LIM0) & 1;
        const float v = limit_value(l, hi, hi ? g_set.lim_hi[l] : g_set.lim_lo[l]);
        fmt_value(v, u[l], v > 0 && v < 1 && u[l] == U_OHM ? 5 : 3, num, sizeof num, un, sizeof un);
        if (!hi && v == 0) snprintf(b, n, "none"); else snprintf(b, n, "%s%s", num, un);
        return;
    }
    switch (i) {
    case M_START: snprintf(b, n, "%s", g_set.startup_mode == STARTUP_REMEMBER ? "Remember" : ml_name(g_set.startup_mode)); break;
    case M_ARROWS: snprintf(b, n, "%s", g_set.nav_arrows ? "UP/DN choose" : "stock"); break;
    case M_OKKEY: snprintf(b, n, "%s", g_set.nav_ok ? "SETUP = OK" : "stock"); break;
    case M_MODES: {
        int k = 0;
        for (int m = 0; m < ML_COUNT; m++) k += ml_visible(m);
        snprintf(b, n, "%d shown  >", k);
        break;
    }
    case M_BRIGHT: snprintf(b, n, "%u%%", g_set.brightness); break;
    case M_APO: if (g_set.apo_min) snprintf(b, n, "%u min", g_set.apo_min); else snprintf(b, n, "never"); break;
    case M_KEYBEEP: snprintf(b, n, "%s", g_set.key_beep ? "on" : "off"); break;
    case M_VOL: snprintf(b, n, "%u%%", g_set.volume); break;
    case M_BEEPOHM: fmt_value(g_set.beep_ohm, U_OHM, 3, num, sizeof num, un, sizeof un); snprintf(b, n, "%s%s", num, un); break;
    case M_GRAPH: snprintf(b, n, "%s", g_set.graph ? "on" : "off"); break;
    case M_SPEED: snprintf(b, n, "%s", k_speed_name[g_set.speed]); break;
    case M_ZOOM: snprintf(b, n, "%s", ui_zoom_name(g_set.zoom)); break;
    case M_SCMIN: if (g_set.sc_min) { fmt_si(b, n, settings_sc_min[g_set.sc_min], "V/div", 1); } else snprintf(b, n, "noise floor"); break;
    case M_FFTMIN: if (g_set.fft_min) snprintf(b, n, "%.0f dBV", (double)settings_fft_min[g_set.fft_min]); else snprintf(b, n, "noise floor"); break;
    case M_FFTBOT: if (g_set.fft_bot) snprintf(b, n, "%.0f dBV", (double)settings_fft_bot[g_set.fft_bot]); else snprintf(b, n, "120 dB"); break;
    case M_GUARD: snprintf(b, n, "%s", g_set.guard == GUARD_GREY ? "last, grey" : g_set.guard == GUARD_OL ? "OL" : "show all"); break;
    case M_USECAL: snprintf(b, n, "%s", g_set.use_cal ? "on" : "off (raw)"); break;
    case M_CSHORT: snprintf(b, n, "%s", calib_all(g_cal.has_short) ? "done" : "-"); break;
    case M_COPEN: snprintf(b, n, "%s", calib_all(g_cal.has_open) ? "done" : "-"); break;
    case M_CLOAD:
        fmt_value(calib_load_nominal[s_load], U_OHM, 3, num, sizeof num, un, sizeof un);
        snprintf(b, n, "%s%s %s", num, un, count_bits(g_cal.has_load[s_load]) == 15 ? "done" : "-");
        break;
    case M_CBSHORT: snprintf(b, n, "%s", g_cal.b_zmask == 15 ? "done" : g_cal.b_short ? "redo" : "-"); break;
    case M_CBV: snprintf(b, n, "+%s -%s", g_cal.b_vpos ? "ok" : "no", g_cal.b_vneg ? "ok" : "no"); break;
    case M_CBR: snprintf(b, n, "%s", g_cal.b_rload ? "done" : "-"); break;
    case M_ABOUT: snprintf(b, n, "v" FW_VERSION "  >"); break;
    case M_LIMITS: case M_CALMENU: snprintf(b, n, ">"); break;
    default: b[0] = 0; break;
    }
}

/* ---- help box: wraps to the box, scrolls up slowly when it does not fit, waits, starts over ---- */
#define HELP_LINE 18
#define HELP_CHARS 37
static int wrap(const char *t, const char **ls, int *ln, int max)
{
    int n = 0;
    while (*t && n < max) {
        while (*t == ' ') t++;
        int len = 0, cut = 0, chars = 0;
        while (t[len] && chars < HELP_CHARS) {
            if (t[len] == ' ') cut = len;
            if (((uint8_t)t[len] & 0xC0) != 0x80) chars++;
            len++;
        }
        if (t[len] && t[len] != ' ' && cut > 0) len = cut;
        ls[n] = t; ln[n] = len; n++;
        t += len;
    }
    return n;
}

void ui_help_box(int y0, int h, const char *text, uint32_t t0)
{
    const char *ls[24];
    int ln[24];
    const int n = wrap(text, ls, ln, 24), vis = (h - 4) / HELP_LINE;
    gfx_rect(0, y0, GFX_W, h, C_PANEL);
    int off = 0;
    if (n > vis) {
        /* 2 s still, scroll at 12 px/s, 2.5 s at the end, jump back */
        const int travel = (n - vis) * HELP_LINE;
        const uint32_t cyc = 2000 + (uint32_t)travel * 1000 / 12 + 2500, t = (millis() - t0) % cyc;
        off = t < 2000 ? 0 : t < cyc - 2500 ? (int)((t - 2000) * 12 / 1000) : travel;
    }
    gfx_clip(4, y0 + 2, GFX_W - 8, h - 4);
    for (int i = 0; i < n; i++) {
        const int y = y0 + 3 + i * HELP_LINE - off;
        if (y < y0 - HELP_LINE || y > y0 + h) continue;
        char b[64];
        snprintf(b, sizeof b, "%.*s", ln[i], ls[i]);
        gfx_text(6, y, b, &font_8x16, C_GREY);
    }
    gfx_clip(0, 0, 0, 0);
}

static const char *ok_name(void) { return g_set.nav_ok ? "SETUP" : "FUNC"; }
static const char *back_name(void) { return g_set.nav_ok ? "FUNC" : "SETUP"; }

static void draw_list(const char *title, int icon, int sel, int top, int count, void (*row)(int i, int y))
{
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 28, C_PANEL);
    gfx_icon(4, 0, icon, C_GREY);
    gfx_text(40, 6, title, &font_8x16, C_CYAN);
    gfx_printf(250, 6, &font_8x16, C_DIM, "%d/%d", sel + 1, count);
    for (int r = 0; r < ROWS && top + r < count; r++) {
        const int i = top + r, y = 30 + r * 31;
        if (i == sel) gfx_rect(0, y, 312, 30, C_SEL);
        row(i, y);
    }
    const int h = 122 * ROWS / count, y = 30 + 122 * top / count;
    gfx_rect(315, 30, 4, 122, C_PANEL);
    gfx_rect(315, y, 4, h < 4 ? 4 : h, C_GREY);
}

static void menu_row(int r, int y)
{
    char b[40];
    const int i = k_page[s_page].it[r];
    gfx_icon(6, y + 1, k_item[i].icon, k_item[i].color);
    gfx_text(42, y + 7, k_item[i].n, &font_8x16, C_WHITE);
    value(i, b, sizeof b);
    gfx_textr(306, y + 7, b, &font_8x16, C_YELLOW);
}

/* the modes page: the main modes, the Extras switch, then the extras */
static int modes_entry(int row) { return row < MODE_CORE ? ml_order[row] : row == MODE_CORE ? -1 : ml_order[row - 1]; }

static void modes_row(int i, int y)
{
    if (modes_entry(i) < 0) {
        gfx_icon(6, y + 1, IC_EYE, C_GREEN);
        gfx_text(42, y + 7, "Extras", &font_8x16, C_WHITE);
        gfx_textr(306, y + 7, g_set.extras ? "shown" : "hidden", &font_8x16, C_YELLOW);
        return;
    }
    const int m = modes_entry(i);
    const bool own = !(g_set.hide >> m & 1), extra = m >= MODE_CORE;
    gfx_icon(6, y + 1, ml_icon(m), ml_color(m));
    gfx_text(42, y + 7, ml_name(m), &font_8x16, extra && !g_set.extras ? C_DIM : C_WHITE);
    gfx_textr(306, y + 7, !own ? "hidden" : extra && !g_set.extras ? "(Extras off)" : "shown", &font_8x16, own ? C_YELLOW : C_DIM);
}

static const char *modes_help(int i)
{
    const int m = modes_entry(i);
    if (m < 0) return "Extras: the thermistor, the signal tools and the decoders below. Off hides them all; their own setting is kept for when Extras is on again.";
    if (m == ML_LOGIC) return "Logic analyzer: two channels, UART, I2C, SPI, 1-Wire, CAN and timing.";
    if (m == ML_HAM) return "Ham radio decoders: CW, RTTY, PSK31, APRS, Hellschreiber and SSTV from the audio input. Off by default.";
    if (m < MODE_CORE) return "Shown in the mode list and on the FUNC key. At least one of the main modes stays.";
    return "An extra: only in the mode list (long FUNC), not on the FUNC key. LEFT/RIGHT or OK toggle.";
}

static void draw_menu(void)
{
    char hint[64];
    if (s_page == PG_MODES) {
        draw_list(k_page[s_page].title, IC_EYE, s_pos[s_page], s_ptop[s_page], k_page[s_page].n, modes_row);
        ui_help_box(HELP_Y, HELP_H, modes_help(s_msel), s_help_t0);
        snprintf(hint, sizeof hint, "L/R or %s toggle   %s back", ok_name(), back_name());
        gfx_text(6, 220, hint, &font_8x16, C_GREY);
        return;
    }
    s_sel = k_page[s_page].it[s_pos[s_page]];
    draw_list(k_page[s_page].title, k_page[s_page].icon, s_pos[s_page], s_ptop[s_page], k_page[s_page].n, menu_row);
    ui_help_box(HELP_Y, HELP_H, k_item[s_sel].help, s_help_t0);
    if (s_confirm) snprintf(hint, sizeof hint, "%s again to confirm", ok_name());
    else if (s_info[0]) snprintf(hint, sizeof hint, "%s", s_info);
    else snprintf(hint, sizeof hint, "L/R change  %s run  %s %s", ok_name(), back_name(), s_page == PG_MAIN ? "exit" : "back");
    gfx_text(6, 220, hint, &font_8x16, s_confirm ? C_RED : s_info[0] ? C_ORANGE : C_GREY);
}

static int step_i(int v, int d, int st, int lo, int hi)
{
    v += d * st;
    return v < lo ? lo : v > hi ? hi : v;
}

static void adjust(int d)
{
    if (s_sel >= M_LIM0 && s_sel <= M_LIMN) {
        const int l = (s_sel - M_LIM0) / 2, hi = (s_sel - M_LIM0) & 1;
        uint8_t *v = hi ? &g_set.lim_hi[l] : &g_set.lim_lo[l];
        *v = (uint8_t)step_i(*v, d, 1, 0, limit_count(l, hi) - 1);
        return;
    }
    static const float ohms[] = { 0.5f, 1, 2, 5, 10, 20, 30, 50, 100, 200, 500 };
    const int no = (int)(sizeof ohms / sizeof *ohms);
    switch (s_sel) {
    case M_START: {
        int k = g_set.startup_mode == STARTUP_REMEMBER ? 0 : g_set.startup_mode + 1;
        k = (k + MODE_COUNT + 1 + d) % (MODE_COUNT + 1);
        g_set.startup_mode = k ? (uint8_t)(k - 1) : STARTUP_REMEMBER;
        break;
    }
    case M_ARROWS: g_set.nav_arrows = !g_set.nav_arrows; break;
    case M_OKKEY: g_set.nav_ok = !g_set.nav_ok; break;
    case M_BRIGHT: g_set.brightness = (uint8_t)step_i(g_set.brightness, d, 10, 10, 100); backlight_set(g_set.brightness); break;
    case M_APO: g_set.apo_min = (uint8_t)step_i(g_set.apo_min, d, 15, 0, 60); break;
    case M_KEYBEEP: g_set.key_beep = !g_set.key_beep; break;
    case M_VOL: g_set.volume = (uint8_t)step_i(g_set.volume, d, 10, 0, 100); buzzer_set_volume(g_set.volume); buzzer_beep(60); break;
    case M_BEEPOHM: {
        int k = 0;
        while (k < no - 1 && ohms[k] < g_set.beep_ohm * 0.999f) k++;
        g_set.beep_ohm = ohms[step_i(k, d, 1, 0, no - 1)];
        break;
    }
    case M_GRAPH: g_set.graph = !g_set.graph; break;
    case M_SPEED: g_set.speed = (uint8_t)((g_set.speed + SPD_COUNT + d) % SPD_COUNT); break;
    case M_ZOOM: g_set.zoom = (uint8_t)((g_set.zoom + 5 + d) % 5); break;
    case M_SCMIN: g_set.sc_min = (uint8_t)step_i(g_set.sc_min, d, 1, 0, SC_MIN_N - 1); break;
    case M_FFTMIN: g_set.fft_min = (uint8_t)step_i(g_set.fft_min, d, 1, 0, FFT_MIN_N - 1); break;
    case M_FFTBOT: g_set.fft_bot = (uint8_t)step_i(g_set.fft_bot, d, 1, 0, FFT_BOT_N - 1); break;
    case M_GUARD: g_set.guard = (uint8_t)((g_set.guard + GUARD_COUNT + d) % GUARD_COUNT); break;
    case M_USECAL: g_set.use_cal = !g_set.use_cal; break;
    case M_CLOAD: s_load = step_i(s_load, d, 1, 0, CAL_LOADS - 1); break;
    default: break;
    }
}

static void modes_toggle(void)
{
    const int m = modes_entry(s_msel);
    if (m < 0) { g_set.extras = !g_set.extras; return; }
    g_set.hide ^= 1u << m;
    /* keep at least one main mode */
    bool any = false;
    for (int k = 0; k < MODE_CORE; k++) any |= !(g_set.hide >> k & 1);
    if (!any) { g_set.hide ^= 1u << m; buzzer_beep(200); }
}

static void go_load(float v) { cal_open(CP_LOAD, s_load, v); }
static void go_bv(float v) { cal_open(CP_BATT_V, 0, v); }
static void go_br(float v) { cal_open(CP_BATT_R, 0, v); }

static void run(void)
{
    switch (s_sel) {
    case M_MODES: s_page = PG_MODES; s_help_t0 = millis(); break;
    case M_LIMITS: s_page = PG_LIMITS; s_help_t0 = millis(); break;
    case M_CALMENU: s_page = PG_CAL; s_help_t0 = millis(); break;
    case M_CSHORT: cal_open(CP_SHORT, 0, 0); break;
    case M_COPEN: cal_open(CP_OPEN, 0, 0); break;
    case M_CLOAD: {
        float n = calib_load_nominal[s_load];
        ui_edit_number("Actual value of the reference", "Ω", n, n * 0.8f, n * 1.25f, false, &scr_menu, go_load);
        break;
    }
    case M_CBSHORT: cal_open(CP_BATT_SHORT, 0, 0); break;
    case M_CBV: ui_edit_number("Actual voltage on the probes", "V", 5, -100, 100, true, &scr_menu, go_bv); break;
    case M_CBR: ui_edit_number("Actual resistance", "Ω", 0.1f, 0.001f, 200, false, &scr_menu, go_br); break;
    case M_CCLEAR: case M_DEFAULTS:
        if (!s_confirm) { s_confirm = true; return; }
        s_confirm = false;
        if (s_sel == M_CCLEAR) {
            nv_status_t st = nv_erase(NV_CAL);
            if (st == NV_OK) memset(&g_cal, 0, sizeof g_cal);
            snprintf(s_info, sizeof s_info, st == NV_OK ? "Erased: stock calibration in use" : "flash: %s", nv_strerror(st));
        } else {
            settings_defaults(&g_set);
            backlight_set(g_set.brightness);
            buzzer_set_volume(g_set.volume);
            snprintf(s_info, sizeof s_info, "Defaults restored");
        }
        break;
    case M_ABOUT: ui_show(&scr_about); break;
    default: adjust(1); break;
    }
}

static int s_ret_tool = -1;                 /* the tool the menu was opened from, -1 = the meter */

static void menu_exit(void)
{
    int st = settings_save();
    if (s_ret_tool >= 0) { const int t = s_ret_tool; s_ret_tool = -1; tool_enter(t); }
    else { ui_show(&scr_main); app_changed(); }
    if (st != NV_OK) { char t[40]; snprintf(t, sizeof t, "Save failed: %s", nv_strerror(st)); ui_toast(t); }
}

static void scroll(int *sel, int *top, int count, int d)
{
    *sel = (*sel + count + d) % count;
    if (*sel < *top) *top = *sel;
    if (*sel >= *top + ROWS) *top = *sel - ROWS + 1;
    s_help_t0 = millis();
}

/* key events arrive here already translated: FUNC = OK, SETUP = back (ui_key) */
static void key_menu(const key_event_t *ev)
{
    if (ev->type != KEV_SHORT) return;
    const int n = k_page[s_page].n;
    if (s_page == PG_MODES) {
        switch (ev->keys) {
        case KEY_UP: scroll(&s_pos[s_page], &s_ptop[s_page], n, -1); break;
        case KEY_DOWN: scroll(&s_pos[s_page], &s_ptop[s_page], n, 1); break;
        case KEY_LEFT: case KEY_RIGHT: case KEY_FUNC: modes_toggle(); break;
        case KEY_SETUP: case KEY_XDQ: s_page = PG_MAIN; s_help_t0 = millis(); break;
        default: break;
        }
        return;
    }
    if (ev->keys != KEY_FUNC) s_confirm = false;
    s_info[0] = 0;
    s_sel = k_page[s_page].it[s_pos[s_page]];
    switch (ev->keys) {
    case KEY_UP: scroll(&s_pos[s_page], &s_ptop[s_page], n, -1); break;
    case KEY_DOWN: scroll(&s_pos[s_page], &s_ptop[s_page], n, 1); break;
    case KEY_LEFT: adjust(-1); break;
    case KEY_RIGHT: if (s_sel == M_MODES || s_sel == M_ABOUT || s_sel == M_LIMITS || s_sel == M_CALMENU) run(); else adjust(1); break;
    case KEY_FUNC: run(); break;
    case KEY_SETUP: case KEY_XDQ:
        if (s_page != PG_MAIN) { s_page = PG_MAIN; s_help_t0 = millis(); return; }
        menu_exit();
        return;
    default: break;
    }
}

const screen_t scr_menu = { draw_menu, key_menu, 60, 0, true };

void menu_open(void)
{
    s_confirm = false;
    s_info[0] = 0;
    s_page = PG_MAIN;
    memset(s_pos, 0, sizeof s_pos);
    memset(s_ptop, 0, sizeof s_ptop);
    s_help_t0 = millis();
    buzzer_tone(false);
    s_ret_tool = -1;
    ui_show(&scr_menu);
}

void menu_open_tool(int tool)
{
    menu_open();
    s_ret_tool = tool;
}

/* ---- calibration run ---- */
static struct { int kind, load; float actual; char last[32]; } c;

static void hook_lcr(const meas_result_t *q)
{
    int fi, li;
    if (g_calp.state != CS_RUN) return;
    snprintf(c.last, sizeof c.last, "|Z| %.5g Ω", (double)cx_abs(q->z));
    if (calib_feed(q->z, q->clip, &fi, &li))
        meas_config(calib_freq[fi], calib_level[li], 0);
    if (g_calp.state == CS_OK) buzzer_beep(120);
    else if (g_calp.state == CS_FAIL) buzzer_beep(500);
}

static void hook_batt(const battir_t *q)
{
    if (g_calp.state != CS_RUN) return;
    snprintf(c.last, sizeof c.last, "%.4f V  %.4f Ω", (double)q->v, (double)q->r);
    if (!q->v_valid) return;
    int st;
    if (calib_feed_batt(q->r, q->v, q->r_valid, calib_bstate(q->range.sense, q->range.x385), &st)) battir_fix(3, st >> 1, !(st & 1));
    if (g_calp.state == CS_OK) buzzer_beep(120);
    else if (g_calp.state == CS_FAIL) buzzer_beep(500);
}

static void cal_stop(void)
{
    calib_abort();
    app_calibrating = false;
    app_raw_hook = 0;
    app_batt_hook = 0;
}

static void cal_begin(void)
{
    calib_start((cal_kind_t)c.kind, c.load, c.actual);
    app_calibrating = true;
    c.last[0] = 0;
    if (c.kind >= CP_BATT_SHORT) {
        app_batt_hook = hook_batt;
        battir_start();
    } else {
        app_raw_hook = hook_lcr;
        meas_set_range(0);
        meas_config(calib_freq[0], calib_level[0], 0);
    }
}

void cal_open(int kind, int load, float actual)
{
    c.kind = kind; c.load = load; c.actual = actual;
    calib_abort();
    ui_show(&scr_cal);
}

static void draw_cal(void)
{
    static const char *const title[] = { "Short calibration", "Open calibration", "Load calibration",
                                         "Battery: short", "Battery: voltage reference", "Battery: resistance reference" };
    static const char *const how[] = {
        "Connect the Kelvin clips to each other.", "Leave the clips open, apart from each other.",
        "Connect the reference resistor.", "Short the battery probes (force to sense).",
        "Connect the known voltage.", "Connect the known resistance.",
    };
    char t[64], num[16], un[8];
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 24, C_PANEL);
    gfx_text(6, 4, title[c.kind], &font_8x16, C_CYAN);
    gfx_text(6, 36, how[c.kind], &font_8x16, C_WHITE);
    if (c.kind == CP_LOAD || c.kind >= CP_BATT_V) {
        fmt_value(c.actual, c.kind == CP_BATT_V ? U_VOLT : U_OHM, 5, num, sizeof num, un, sizeof un);
        snprintf(t, sizeof t, "Reference: %s %s", num, un);
        gfx_text(6, 56, t, &font_8x16, C_YELLOW);
    }
    const cal_proc_t *p = &g_calp;
    if (p->state == CS_RUN) {
        gfx_frame(10, 96, 300, 22, C_GREY);
        gfx_rect(12, 98, 296 * p->step / p->steps, 18, C_GREEN);
        if (p->kind <= CP_LOAD && p->step < p->steps)
            snprintf(t, sizeof t, "%lu Hz  %.1f V   (%d/%d)", (unsigned long)calib_freq[p->step / CAL_NL],
                     (double)calib_level[p->step % CAL_NL], p->step + 1, p->steps);
        else snprintf(t, sizeof t, "measuring...");
        gfx_text(10, 126, t, &font_8x16, C_WHITE);
        gfx_text(10, 146, c.last, &font_8x16, C_GREY);
        gfx_text(6, 218, g_set.nav_ok ? "FUNC = cancel" : "SETUP = cancel", &font_8x16, C_GREY);
    } else if (p->state == CS_OK) {
        gfx_text(10, 96, "OK", &font_16x32, C_GREEN);
        gfx_text(10, 136, p->msg, &font_8x16, C_WHITE);
        gfx_text(6, 218, g_set.nav_ok ? "FUNC = back" : "SETUP = back", &font_8x16, C_GREY);
    } else if (p->state == CS_FAIL) {
        gfx_text(10, 86, "FAILED", &font_16x32, C_RED);
        int cut = (int)strlen(p->msg);
        if (cut > 38) { cut = 38; while (cut > 20 && p->msg[cut] != ' ') cut--; }
        snprintf(t, sizeof t, "%.*s", cut, p->msg);
        gfx_text(6, 126, t, &font_8x16, C_WHITE);
        if (p->msg[cut]) gfx_text(6, 146, p->msg + cut + 1, &font_8x16, C_WHITE);
        gfx_text(6, 176, "Nothing was changed.", &font_8x16, C_GREY);
        gfx_text(6, 218, g_set.nav_ok ? "SETUP = retry   FUNC = back" : "FUNC = retry   SETUP = back", &font_8x16, C_GREY);
    } else gfx_text(6, 218, g_set.nav_ok ? "SETUP = start   FUNC = back" : "FUNC = start   SETUP = back", &font_8x16, C_GREY);
}

static void key_cal(const key_event_t *ev)
{
    if (ev->type != KEV_SHORT) return;
    if (ev->keys == KEY_FUNC && g_calp.state != CS_RUN && g_calp.state != CS_OK) cal_begin();
    else if (ev->keys == KEY_SETUP || (ev->keys == KEY_FUNC && g_calp.state == CS_OK)) {
        cal_stop();
        app_apply();
        ui_show(&scr_menu);
    }
}

const screen_t scr_cal = { draw_cal, key_cal, 150, 0, true };
