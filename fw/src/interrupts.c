#include "board.h"
#include "usbd_int.h"
#include "gfx.h"
#include "hal.h"
#include <stdio.h>

extern usbd_core_type usb_core_dev;

/* The tick also watches the watchdog: when nothing fed it for a second (it fires after about
 * two), whatever is running is stuck; panic() shows where instead of letting it reset. */
void systick_c(const uint32_t *frame)
{
    board_tick_1ms();
    if (g_wdt_on && millis() - g_wdt_fed > 1000) panic(5, frame);
}
__attribute__((naked)) void SysTick_Handler(void) { __asm volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n b systick_c\n"); }

void USBFS_L_CAN1_RX0_IRQHandler(void) { usbd_irq_handler(&usb_core_dev); }

/* A fault records where it happened (kept over the reset, DIAG? shows it) and resets. */
__attribute__((section(".noinit"))) diag_noinit_t g_noinit;

void fault_record(uint32_t *sp, uint32_t kind) { panic(kind, sp); }

static bool in_ram(const uint32_t *p, int words) { return (uint32_t)p >= 0x20000000u && (uint32_t)(p + words) <= 0x2002FC30u && !((uint32_t)p & 3); }

void panic(uint32_t kind, const uint32_t *f)
{
    __disable_irq();
    static uint32_t in;
    if (in++) for (;;) wdt_counter_reload();
    wdt_counter_reload();
    tmr_counter_enable(TMR1, FALSE);            /* stop captures and their DMA */
    if (!in_ram(f, 8)) f = 0;
    g_noinit.magic = DIAG_MAGIC;
    g_noinit.kind = kind;
    g_noinit.pc = f ? f[6] : 0;
    g_noinit.lr = f ? f[5] : 0;
    g_noinit.cfsr = SCB->CFSR;
    g_noinit.hfsr = SCB->HFSR;
    g_noinit.bfar = SCB->BFAR;
    g_noinit.faults++;
    static const char *const kn[] = { "?", "hard fault", "memory fault", "bus fault", "usage fault", "stuck (no watchdog feed)" };
    gfx_mirror(false);
    gfx_clear(C_BLACK);
    int y = 0;
    gfx_printf(0, y, &font_8x16, C_RED, "CRASH: %s", kn[kind < 6 ? kind : 0]); y += 16;
    gfx_printf(0, y, &font_8x16, C_WHITE, "pc %08lX  lr %08lX", (unsigned long)g_noinit.pc, (unsigned long)g_noinit.lr); y += 16;
    gfx_printf(0, y, &font_8x16, C_WHITE, "cfsr %08lX hfsr %08lX", (unsigned long)SCB->CFSR, (unsigned long)SCB->HFSR); y += 16;
    gfx_printf(0, y, &font_8x16, C_WHITE, "bfar %08lX mmar %08lX", (unsigned long)SCB->BFAR, (unsigned long)SCB->MMFAR); y += 16;
    gfx_printf(0, y, &font_8x16, C_WHITE, "sp %08lX psr %08lX", (unsigned long)(uint32_t)f, (unsigned long)(f ? f[7] : 0)); y += 16;
    if (f) {
        gfx_printf(0, y, &font_8x16, C_WHITE, "r0 %08lX r1 %08lX", (unsigned long)f[0], (unsigned long)f[1]); y += 16;
        gfx_printf(0, y, &font_8x16, C_WHITE, "r2 %08lX r3 %08lX", (unsigned long)f[2], (unsigned long)f[3]); y += 16;
        gfx_printf(0, y, &font_8x16, C_WHITE, "r12 %08lX", (unsigned long)f[4]); y += 16;
    }
    gfx_printf(0, y, &font_8x16, C_YELLOW, "isr %lu tool %lu up %lu ms", (unsigned long)g_noinit.isr, (unsigned long)g_noinit.screen, (unsigned long)millis()); y += 16;
    /* return addresses further up the stack (odd values inside our code): the call chain */
    if (f) {
        int n = 0, x = 0;
        for (int i = 8; i < 160 && n < 12 && in_ram(f + i, 1); i++) {
            const uint32_t v = f[i];
            if ((v & 1) && v >= 0x08006000u && v < 0x080FD000u) {
                gfx_printf(x, y, &font_8x16, C_CYAN, "%08lX", (unsigned long)v);
                x += 80; n++;
                if (x >= 320) { x = 0; y += 16; }
            }
        }
        if (x) y += 16;
    }
    gfx_printf(0, 224, &font_8x16, C_DIM, "Photo this, then POWER switches off");
    gfx_invalidate();
    gfx_flush();
    backlight_set(70);
    for (;;) {
        wdt_counter_reload();
        if (!(GPIOB->idt & GPIO_PINS_13)) {               /* POWER (PB13, active low; the key scan needs interrupts) */
            while (!(GPIOB->idt & GPIO_PINS_13)) wdt_counter_reload();
            power_off();
            for (;;) wdt_counter_reload();
        }
    }
}

#define FAULT(name, k) \
    __attribute__((naked)) void name(void) { __asm volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n movs r1, #" #k "\n b fault_record\n"); }
FAULT(HardFault_Handler, 1)
FAULT(MemManage_Handler, 2)
FAULT(BusFault_Handler, 3)
FAULT(UsageFault_Handler, 4)
