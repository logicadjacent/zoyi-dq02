/* Early system init: wraps the BSP SystemInit (renamed to bsp_SystemInit at build time)
 * so the vector table points at our image (0x08006000), not at the bootloader, and
 * clears whatever interrupt state the bootloader may have left behind. */
#include "at32f403a_407.h"

#define APP_VECTOR_BASE 0x08006000u

void bsp_SystemInit(void);

void SystemInit(void)
{
    /* Interrupts are masked by Reset_Handler; silence everything the bootloader set up. */
    SysTick->CTRL = 0;
    for (unsigned i = 0; i < 8; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFu;
        NVIC->ICPR[i] = 0xFFFFFFFFu;
    }
    SCB->VTOR = APP_VECTOR_BASE;
    bsp_SystemInit();          /* FPU enable, clock reset to HICK; sets VTOR = 0x08000000 */
    SCB->VTOR = APP_VECTOR_BASE;
    __DSB();
    __ISB();
}
