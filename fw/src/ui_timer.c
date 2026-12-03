/* Timer / stopwatch screen. The timer itself (timer.c) runs whatever is on the screen; other
 * screens show it as a badge in their top bar. */
#include "tools_int.h"
#include "timer.h"
#include "settings.h"
#include "hal.h"
#include "gen/icons.h"
#include <stdio.h>

static int s_sel_stage;                 /* the stage TIME changes */

/* steps that suit the size: 1 s up to 20 s, then 5 s, 15 s, 1 min, 5 min */
static uint16_t step_time(uint16_t s, int d)
{
    const int v = s, st = d > 0 ? (v < 20 ? 1 : v < 60 ? 5 : v < 600 ? 15 : v < 3600 ? 60 : 300)
                                : (v <= 20 ? 1 : v <= 60 ? 5 : v <= 600 ? 15 : v <= 3600 ? 60 : 300);
    int n = v + d * st;
    if (d > 0) n -= n % st;
    else if (n % st) n += st - n % st;
    return (uint16_t)(n < 1 ? 1 : n > 35999 ? 35999 : n);    /* up to 9:59:59 */
}

static void changed(void) { settings_save(); }

static void g_mode(char *b, size_t n) { snprintf(b, n, "%s", g_set.tm_watch ? "WATCH" : "TIMER"); }
static void c_mode(int d) { (void)d; timer_set_watch(!g_set.tm_watch); changed(); }
static void g_stages(char *b, size_t n) { snprintf(b, n, "%d", g_set.tm_n); }
static void c_stages(int d)
{
    const int k = g_set.tm_n + d;
    g_set.tm_n = (uint8_t)(k < 1 ? 1 : k > TM_STAGES ? TM_STAGES : k);
    if (s_sel_stage >= g_set.tm_n) s_sel_stage = g_set.tm_n - 1;
    changed();
}
static void g_rep(char *b, size_t n) { snprintf(b, n, "%s", g_set.tm_rep ? "on" : "off"); }
static void c_rep(int d) { (void)d; g_set.tm_rep = !g_set.tm_rep; changed(); }
static void g_stage(char *b, size_t n) { snprintf(b, n, "%d", s_sel_stage + 1); }
static void c_stage(int d) { s_sel_stage = (s_sel_stage + g_set.tm_n + d) % g_set.tm_n; }
static void g_time(char *b, size_t n) { timer_fmt(b, n, (uint32_t)g_set.tm_s[s_sel_stage] * 1000u); }
static void c_time(int d) { g_set.tm_s[s_sel_stage] = step_time(g_set.tm_s[s_sel_stage], d); changed(); }
static void g_run(char *b, size_t n) { static const char *const t[] = { "START", "PAUSE", "GO ON", "AGAIN" }; snprintf(b, n, "%s", t[timer_state()]); }
static void c_run(int d) { (void)d; timer_toggle(); }
static void g_none(char *b, size_t n) { snprintf(b, n, "-"); }
static void c_none(int d) { (void)d; }

static int fields(const field_t **out)
{
    static const field_t ft[] = { { "MODE", g_mode, c_mode }, { "STAGES", g_stages, c_stages }, { "REPEAT", g_rep, c_rep },
                                  { "STAGE", g_stage, c_stage }, { "TIME", g_time, c_time }, { "RUN", g_run, c_run } };
    static const field_t fw[] = { { "MODE", g_mode, c_mode }, { "", g_none, c_none }, { "RUN", g_run, c_run } };
    *out = g_set.tm_watch ? fw : ft;
    return g_set.tm_watch ? 3 : 6;
}

static void big_time(int y, const char *t, uint8_t c) { gfx_textc(GFX_W / 2, y, t, &font_big, c); }

static void edit_done(float v) { g_set.tm_s[s_sel_stage] = (uint16_t)(v < 1 ? 1 : v > 35999 ? 35999 : v + 0.5f); changed(); }

static void draw_timer(void)
{
    char t[48], r[32];
    const int st = timer_state();
    if (g_set.tm_watch) snprintf(r, sizeof r, "%s", st == TM_PAUSE ? "paused" : "");
    else if (timer_cycles()) snprintf(r, sizeof r, "%s%lu cycle%s", st == TM_PAUSE ? "paused  " : "", (unsigned long)timer_cycles(), timer_cycles() > 1 ? "s" : "");
    else snprintf(r, sizeof r, "%s", st == TM_PAUSE ? "paused" : st == TM_DONE ? "done" : "");
    tl_head(g_set.tm_watch ? "Stopwatch" : "Timer", IC_TIMER, C_GREEN, r);
    const uint8_t col = st == TM_RUN ? C_WHITE : st == TM_PAUSE ? C_YELLOW : st == TM_DONE ? C_GREEN : C_GREY;
    if (g_set.tm_watch) {
        const uint32_t e = timer_elapsed();
        timer_fmt(t, sizeof t, e);
        big_time(40, t, col);
        snprintf(t, sizeof t, ".%lu", (unsigned long)(e / 100 % 10));
        { char m[16]; timer_fmt(m, sizeof m, e); gfx_text(GFX_W / 2 + gfx_width(m, &font_big) / 2 + 2, 58, t, &font_16x32, col); }
    } else {
        const int k = timer_stage(), n = g_set.tm_n;
        timer_fmt(t, sizeof t, timer_left() + (st == TM_RUN || st == TM_PAUSE ? 999 : 0));
        big_time(34, t, col);
        /* this stage's progress */
        const uint32_t d = (uint32_t)g_set.tm_s[k] * 1000u, e = timer_elapsed();
        gfx_rect(10, 94, 300, 8, C_PANEL);
        if (d) gfx_rect(10, 94, (int)((uint64_t)(e > d ? d : e) * 300 / d), 8, st == TM_DONE ? C_GREEN : C_CYAN);
        /* the stages: done ones green, the current one framed, the one TIME changes highlighted */
        const int w = 300 / n;
        for (int i = 0; i < n; i++) {
            const int x = 10 + i * w;
            const bool done = st == TM_DONE || (st != TM_IDLE && i < k), cur = st != TM_IDLE && st != TM_DONE && i == k;
            gfx_rect(x + 1, 110, w - 2, 40, i == s_sel_stage ? C_SEL : C_PANEL);
            if (cur) gfx_frame(x + 1, 110, w - 2, 40, C_CYAN);
            snprintf(t, sizeof t, "%d", i + 1);
            gfx_textc(x + w / 2, 111, t, &font_8x16, done ? C_GREEN : cur ? C_CYAN : C_DIM);
            timer_fmt(t, sizeof t, (uint32_t)g_set.tm_s[i] * 1000u);
            gfx_textc(x + w / 2, 130, t, &font_8x16, done ? C_GREEN : C_WHITE);
        }
    }
    snprintf(t, sizeof t, "%s: start/pause  REL: reset%s", g_set.nav_ok ? "SETUP" : "FUNC", g_set.tm_watch ? "" : "  X/D/Q: time");
    gfx_textc(GFX_W / 2, 160, t, &font_8x16, C_DIM);
    const field_t *f;
    const int nf = fields(&f);
    tl_bar(f, nf);
}

static void key_timer(const key_event_t *ev)
{
    const field_t *f;
    const int n = fields(&f);
    if (ev->type == KEV_SHORT) {
        if (ev->keys == KEY_FUNC || ev->keys == KEY_HOLD) { timer_toggle(); return; }
        if (ev->keys == KEY_REL) { timer_reset(); return; }
        if (ev->keys == KEY_XDQ && !g_set.tm_watch) {
            static char title[32];
            snprintf(title, sizeof title, "Stage %d, seconds", s_sel_stage + 1);
            ui_edit_number(title, "s", g_set.tm_s[s_sel_stage], 1, 35999, false, &scr_timer, edit_done);
            return;
        }
    }
    tl_keys(ev, f, n);
}

static void poll_timer(void) { }
const screen_t scr_timer = { draw_timer, key_timer, 100, poll_timer, true };

/* the badge on other screens */
int timer_badge(int xr, int y)
{
    if (!timer_active() || ml_current() == ML_TIMER) return xr;
    char t[16];
    timer_badge_text(t, sizeof t);
    const int w = gfx_width(t, &font_8x16) + 8, x = xr - w;
    gfx_rect(x, y, w, 18, timer_state() == TM_PAUSE ? C_ORANGE : C_GREEN);
    gfx_text(x + 4, y + 1, t, &font_8x16, C_BLACK);
    return x;
}
