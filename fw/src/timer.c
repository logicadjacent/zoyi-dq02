#include "timer.h"
#include "settings.h"
#include "hal.h"
#include "ui.h"
#include <stdio.h>

static int s_state = TM_IDLE, s_stage;
static uint32_t s_t0;                   /* millis() when the stage (stopwatch: the run) started, less pauses */
static uint32_t s_paused_at, s_cycles, s_last_sec;
static uint32_t s_beep_t[3];            /* pending beeps: start times; 0 = none */
static uint16_t s_beep_ms;

static uint32_t stage_ms(int k) { return (uint32_t)g_set.tm_s[k] * 1000u; }
static uint32_t now_ms(void) { return s_state == TM_PAUSE ? s_paused_at : millis(); }

int timer_state(void) { return s_state; }
bool timer_active(void) { return s_state == TM_RUN || s_state == TM_PAUSE; }
int timer_stage(void) { return s_stage; }
uint32_t timer_cycles(void) { return s_cycles; }
uint32_t timer_elapsed(void) { return s_state == TM_IDLE ? 0 : s_state == TM_DONE ? (g_set.tm_watch ? s_paused_at - s_t0 : stage_ms(s_stage)) : now_ms() - s_t0; }
uint32_t timer_left(void)
{
    if (g_set.tm_watch) return 0;
    if (s_state == TM_IDLE) return stage_ms(s_stage);
    const uint32_t e = timer_elapsed(), d = stage_ms(s_stage);
    return e >= d ? 0 : d - e;
}

void timer_reset(void) { s_state = TM_IDLE; s_stage = 0; s_cycles = 0; ui_redraw(); }
void timer_set_watch(bool watch) { g_set.tm_watch = watch; timer_reset(); }

void timer_toggle(void)
{
    const uint32_t now = millis();
    switch (s_state) {
    case TM_IDLE: case TM_DONE: s_state = TM_RUN; s_stage = 0; s_cycles = 0; s_t0 = now; break;
    case TM_RUN: s_state = TM_PAUSE; s_paused_at = now; break;
    case TM_PAUSE: s_state = TM_RUN; s_t0 += now - s_paused_at; break;
    }
    ui_redraw();
}

static void alarm(bool end_of_cycle)
{
    const uint32_t now = millis(), gap = end_of_cycle ? 450 : 250;
    s_beep_ms = end_of_cycle ? 300 : 120;
    for (int i = 0; i < 3; i++) s_beep_t[i] = (now + (uint32_t)i * gap) | 1;
}

void timer_poll(void)
{
    const uint32_t now = millis();
    for (int i = 0; i < 3; i++) if (s_beep_t[i] && (int32_t)(now - s_beep_t[i]) >= 0) { s_beep_t[i] = 0; buzzer_alarm(s_beep_ms); }
    if (s_state != TM_RUN) return;
    if (!g_set.tm_watch) {
        if (s_stage >= g_set.tm_n) s_stage = g_set.tm_n - 1;      /* fewer stages now */
        if (now - s_t0 >= stage_ms(s_stage)) {
            const bool last = s_stage == g_set.tm_n - 1;
            alarm(last);
            char m[32];
            if (last) s_cycles++;
            if (g_set.tm_n > 1 && !last) snprintf(m, sizeof m, "Timer: stage %d done", s_stage + 1);
            else snprintf(m, sizeof m, g_set.tm_n > 1 ? "Timer: cycle done" : "Timer done");
            if (ui_current() != &scr_timer) ui_toast(m);
            s_t0 += stage_ms(s_stage);                  /* no drift over many cycles */
            if (!last) s_stage++;
            else if (g_set.tm_rep) s_stage = 0;
            else { s_state = TM_DONE; s_paused_at = now; }
            ui_redraw();
        }
    }
    if (now / 1000 != s_last_sec) { s_last_sec = now / 1000; ui_redraw(); }      /* the badge */
}

void timer_fmt(char *b, size_t n, uint32_t ms)
{
    const uint32_t s = ms / 1000;
    if (s >= 3600) snprintf(b, n, "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    else snprintf(b, n, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}

void timer_badge_text(char *b, size_t n)
{
    char t[16];
    if (g_set.tm_watch) timer_fmt(t, sizeof t, timer_elapsed());
    else timer_fmt(t, sizeof t, timer_left() + 999);        /* counts down to 0:00 at the end */
    if (!g_set.tm_watch && g_set.tm_n > 1) snprintf(b, n, "S%d %s", s_stage + 1, t);
    else snprintf(b, n, "%s", t);
}
