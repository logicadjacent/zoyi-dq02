/* Timer and stopwatch. Runs from the main loop, whatever screen is shown: a timer of up to
 * TM_STAGES stages (settings.h, g_set.tm_*), once or repeating, beeps three times at the end
 * of each stage (longer at the end of the cycle). */
#ifndef TIMER_H
#define TIMER_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum { TM_IDLE, TM_RUN, TM_PAUSE, TM_DONE };

void timer_poll(void);                  /* main loop */
void timer_toggle(void);                /* start / pause / continue (after DONE: start over) */
void timer_reset(void);
int timer_state(void);
bool timer_active(void);                /* running or paused: the badge on other screens */
int timer_stage(void);                  /* 0 .. tm_n - 1 */
uint32_t timer_elapsed(void);           /* ms: in this stage (timer), in total (stopwatch) */
uint32_t timer_left(void);              /* ms left of this stage */
uint32_t timer_cycles(void);            /* cycles completed */
void timer_fmt(char *b, size_t n, uint32_t ms);     /* m:ss, h:mm:ss */
void timer_badge_text(char *b, size_t n);           /* what the badge shows */
void timer_set_watch(bool watch);       /* resets */
#endif
