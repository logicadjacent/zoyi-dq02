/* Hardware services used by the portable code (UI, measurement logic, stores).
 * Implemented by board.c on the meter and by test/hal_host.c on the host. */
#ifndef HAL_H
#define HAL_H
#include <stdint.h>
#include <stdbool.h>

uint32_t millis(void);
void delay_ms(uint32_t ms);             /* feeds the watchdog while waiting */
void wdt_feed(void);
void backlight_set(uint32_t percent);
void buzzer_beep(uint32_t ms);          /* non-blocking */
void buzzer_alarm(uint32_t ms);         /* the same, audible also with the key beep muted */
void buzzer_tone(bool on);              /* continuous tone (continuity) */
void buzzer_note(uint32_t ms, uint32_t hz);     /* a beep at another pitch (logic probe); quiet when muted */
void buzzer_set_volume(uint32_t percent);
void power_off(void);                   /* releases the power latch */
/* latency tool: the speaker follows a +-1 pattern at the given timer divider (board.c) */
bool buzzer_pattern_prepare(const int8_t *pat, uint32_t n, uint32_t div);
void buzzer_pattern_go(void);
void buzzer_pattern_stop(void);
#endif
