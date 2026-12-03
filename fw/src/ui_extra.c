/* Mode list, key conventions, QR code and About screens. */
#include "ui.h"
#include "app.h"
#include "hal.h"
#include "qr.h"
#include "gen/icons.h"
#include "gen/images.h"
#include <stdio.h>
#include <string.h>

#ifndef FW_DATE
#define FW_DATE ""
#endif
#define HOME_URL "https://github.com/logicadjacent/zoyi-dq02"

/* ---- the mode list ---- */
static const struct { const char *name; uint8_t icon, color; } k_ml[ML_COUNT] = {
    [MODE_AUTO] = { "Auto", IC_AUTO, C_CYAN }, [MODE_R] = { "Resistance", IC_R, C_ORANGE },
    [MODE_C] = { "Capacitance", IC_C, C_YELLOW }, [MODE_L] = { "Inductance", IC_L, C_GREEN },
    [MODE_Z] = { "Impedance", IC_Z, C_PINK }, [MODE_ECAP] = { "Electrolytic", IC_ECAP, C_YELLOW },
    [MODE_BATT] = { "Battery", IC_BATT, C_GREEN }, [MODE_THERM] = { "Thermistor", IC_THERM, C_RED },
    [ML_GEN] = { "Generator", IC_GEN, C_CYAN }, [ML_SCOPE] = { "Oscilloscope", IC_SCOPE, C_GREEN },
    [ML_FFT] = { "Spectrum", IC_FFT, C_PINK }, [ML_SWEEP] = { "Sweep", IC_SWEEP, C_ORANGE },
    [ML_LAT] = { "Latency", IC_LAT, C_YELLOW }, [ML_DTMF] = { "DTMF decoder", IC_DTMF, C_CYAN },
    [ML_IR] = { "IR remote", IC_IR, C_RED }, [ML_HAM] = { "Ham radio", IC_HAM, C_ORANGE },
    [ML_LOGIC] = { "Logic analyzer", IC_LOGIC, C_CYAN }, [ML_TIMER] = { "Timer", IC_TIMER, C_GREEN },
};
const uint8_t ml_order[ML_COUNT] = { MODE_AUTO, MODE_R, MODE_C, MODE_L, MODE_Z, MODE_ECAP, MODE_BATT, MODE_THERM, ML_GEN, ML_SCOPE,
                                     ML_LOGIC, ML_FFT, ML_SWEEP, ML_LAT, ML_DTMF, ML_IR, ML_HAM, ML_TIMER };

const char *ml_name(int i) { return i >= 0 && i < ML_COUNT ? k_ml[i].name : "?"; }
uint8_t ml_icon(int i) { return i >= 0 && i < ML_COUNT ? k_ml[i].icon : IC_INFO; }
uint8_t ml_color(int i) { return i >= 0 && i < ML_COUNT ? k_ml[i].color : C_GREY; }

bool ml_visible(int i)
{
    if (i < 0 || i >= ML_COUNT || (g_set.hide >> i & 1)) return false;
    return i < MODE_CORE || g_set.extras;
}

int ml_next_mode(int cur, int d)
{
    if (cur >= MODE_CORE) cur = d > 0 ? MODE_CORE - 1 : 0;
    for (int k = 1; k <= MODE_CORE; k++) {
        const int m = ((cur + d * k) % MODE_CORE + MODE_CORE) % MODE_CORE;
        if (ml_visible(m)) return m;
    }
    return cur;
}

int ml_current(void)
{
    static const screen_t *const ts[TOOL_COUNT] = { &scr_gen, &scr_scope, &scr_fft, &scr_sweep, &scr_lat, &scr_dtmf, &scr_ir, &scr_ham, &scr_logic, &scr_timer };
    const screen_t *s = ui_current();
    if (s == &scr_popup) s = ui_under();
    if (s == &scr_help) s = help_under();
    for (int i = 0; i < TOOL_COUNT; i++) if (s == ts[i]) return MODE_COUNT + i;
    return g_app.mode;
}

void ml_enter(int i)
{
    if (i < MODE_COUNT) {
        if (ui_tool_active()) tool_leave();
        ui_show(&scr_main);
        app_set_mode(i);
        ui_mode_box();
    } else tool_enter(i - MODE_COUNT);
}

/* ---- arrows on rows of settings ---- */
int ui_nav(uint16_t key)
{
    if (g_set.nav_arrows) {
        switch (key) {
        case KEY_UP: return NAV_PREV;
        case KEY_DOWN: return NAV_NEXT;
        case KEY_RIGHT: return NAV_INC;
        case KEY_LEFT: return NAV_DEC;
        default: return NAV_NONE;
        }
    }
    switch (key) {
    case KEY_LEFT: return NAV_PREV;
    case KEY_RIGHT: return NAV_NEXT;
    case KEY_UP: return NAV_INC;
    case KEY_DOWN: return NAV_DEC;
    default: return NAV_NONE;
    }
}

/* ---- QR code of a text ---- */
static qr_t s_qr;
static char s_qtext[96], s_qtitle[32];
static const screen_t *s_qback;

static void draw_qr_code(int cx, int top, int maxpx)
{
    if (!s_qr.size) return;
    const int quiet = 3;
    int sc = maxpx / (s_qr.size + 2 * quiet);
    if (sc < 1) sc = 1;
    const int full = (s_qr.size + 2 * quiet) * sc, x0 = cx - full / 2;
    gfx_rect(x0, top, full, full, C_WHITE);
    gfx_bitmap(x0 + quiet * sc, top + quiet * sc, s_qr.size, s_qr.size, sc, s_qr.bits, C_BLACK);
}

static void draw_qr(void)
{
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 24, C_PANEL);
    gfx_icon(4, -2, IC_QR, C_WHITE);
    gfx_text(40, 4, s_qtitle, &font_8x16, C_CYAN);
    draw_qr_code(GFX_W / 2, 28, 180);
    gfx_textc(GFX_W / 2, 212, s_qtext, gfx_width(s_qtext, &font_12x24) <= GFX_W ? &font_12x24 : &font_8x16, C_WHITE);
}

static void key_qr(const key_event_t *ev) { if (ev->type == KEV_SHORT) ui_show(s_qback); }
const screen_t scr_qr = { draw_qr, key_qr, 0, 0, true };

void ui_show_qr(const char *title, const char *text)
{
    snprintf(s_qtitle, sizeof s_qtitle, "%s", title);
    snprintf(s_qtext, sizeof s_qtext, "%s", text);
    s_qback = ui_current() == &scr_popup ? ui_under() : ui_current();
    qr_encode(&s_qr, s_qtext);
    ui_show(&scr_qr);
}

/* ---- About ---- */
static void draw_about(void)
{
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 28, C_PANEL);
    gfx_icon(4, 0, IC_INFO, C_GREY);
    gfx_text(40, 6, "About: ZT-DQ02 open firmware", &font_8x16, C_CYAN);
    gfx_text(8, 34, "v" FW_VERSION, &font_12x24, C_YELLOW);
    gfx_text(8, 62, FW_DATE, &font_8x16, C_GREY);
    gfx_text(8, 84, "Authors", &font_8x16, C_DIM);
    gfx_image(8, 102, IMG_LOGICADJACENT);
    gfx_text(70, 122, "LogicAdjacent", &font_8x16, C_WHITE);
    gfx_image(8, 162, IMG_CLAUDE);
    gfx_text(70, 182, "Claude", &font_8x16, C_WHITE);
    static qr_t q;
    if (!q.size) qr_encode(&q, HOME_URL);
    const int sc = 3, quiet = 2, full = (q.size + 2 * quiet) * sc, x0 = GFX_W - 6 - full, y0 = 40;
    gfx_rect(x0, y0, full, full, C_WHITE);
    gfx_bitmap(x0 + quiet * sc, y0 + quiet * sc, q.size, q.size, sc, q.bits, C_BLACK);
    gfx_textc(x0 + full / 2, y0 + full + 4, "project home", &font_8x16, C_GREY);
    gfx_textc(GFX_W / 2, 222, "github.com/logicadjacent/zoyi-dq02", &font_8x16, C_CYAN);
}

static void key_about(const key_event_t *ev)
{
    if (ev->type != KEV_SHORT) return;
    if (ev->keys == KEY_LEVEL) { game_start(); ui_show(&scr_game); return; }     /* not on the screen */
    ui_show(&scr_menu);
}
const screen_t scr_about = { draw_about, key_about, 0, 0, true };

/* ---- a page of text ---- */
static const char *s_ttitle, *s_ttext;
static const screen_t *s_tback;
static uint32_t s_tt0;
static void draw_text(void)
{
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 24, C_PANEL);
    gfx_icon(4, -2, IC_HELP, C_CYAN);
    gfx_text(40, 4, s_ttitle, &font_8x16, C_CYAN);
    ui_help_box(26, 214, s_ttext, s_tt0);
}
static void key_text(const key_event_t *ev) { if (ev->type == KEV_SHORT) ui_show(s_tback); }
const screen_t scr_text = { draw_text, key_text, 60, 0, true };
void ui_show_text(const char *title, const char *text)
{
    s_ttitle = title; s_ttext = text; s_tt0 = millis();
    s_tback = ui_current() == &scr_popup ? ui_under() : ui_current();
    ui_show(&scr_text);
}
