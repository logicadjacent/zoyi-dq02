/* ZT-DQ02 board support: clocks, power, backlight, buzzer, watchdog, timebase.
 * Pin assignments are taken from the stock firmware analysis (docs/hardware.md). */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>
#include <stdbool.h>
#include "at32f403a_407.h"
#include "hal.h"

/* Power latch: high keeps the meter powered after the power key is released. */
#define PWR_LATCH_PORT   GPIOD
#define PWR_LATCH_PIN    GPIO_PINS_11
/* Backlight: TMR4 CH1 PWM on PD12 (TMR4 remap). */
#define BL_PORT          GPIOD
#define BL_PIN           GPIO_PINS_12
/* Buzzer: TMR2 CH2 PWM on PB3 (TMR2 partial remap 01). */
#define BUZ_PORT         GPIOB
#define BUZ_PIN          GPIO_PINS_3
/* Debug UART: USART1 TX on PA9 (J4 header). */
#define DBG_TX_PORT      GPIOA
#define DBG_TX_PIN       GPIO_PINS_9

/* Same PWM timing as stock: timer clock 192 MHz / 24 / 3701 = ~2.16 kHz. */
#define PWM_DIV          (24 - 1)
#define PWM_PERIOD       0xE74

void board_init(void);
void system_clock_config(void);

void delay_us(uint32_t us);

void wdt_start(void);

uint32_t board_uid_hash(void);

/* kept over a reset (interrupts.c, main.c): the last fault, the reset cause, breadcrumbs */
#define DIAG_MAGIC 0x44494147u
typedef struct {
    uint32_t magic, kind, pc, lr, cfsr, hfsr, bfar, faults;
    volatile uint32_t isr;          /* logic analyzer interrupt running (1) */
    volatile uint32_t ms;           /* millis() at the last main loop pass */
    volatile uint32_t screen;       /* which tool was open (TOOL_x + 1, 0 = none) */
} diag_noinit_t;
extern diag_noinit_t g_noinit;
extern uint32_t g_reset_flags;      /* CRM ctrlsts at boot: bit 26 pin, 27 power-on, 28 software, 29 watchdog */

void board_tick_1ms(void);              /* called from SysTick */
extern volatile uint32_t g_wdt_fed, g_wdt_on;   /* millis() of the last watchdog feed */
/* Show what went wrong on the screen and stay on (a reset would drop the power latch).
 * kind: 1 hard fault, 2 memory, 3 bus, 4 usage, 5 stall (watchdog about to fire). */
void panic(uint32_t kind, const uint32_t *frame) __attribute__((noreturn));

#endif
