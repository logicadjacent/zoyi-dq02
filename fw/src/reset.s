/* Strong Reset_Handler overriding the BSP's weak one.
 * Do not assume anything about the state the vendor bootloader leaves us in:
 * reload SP, mask interrupts, point VTOR at our table, then do the usual C runtime init. */
  .syntax unified
  .cpu cortex-m4
  .thumb

  .section .text.Reset_Handler,"ax",%progbits
  .global Reset_Handler
  .type Reset_Handler, %function
Reset_Handler:
  cpsid i
  ldr   r0, =_estack
  mov   sp, r0
  ldr   r0, =0xE000ED08        /* SCB->VTOR */
  ldr   r1, =g_pfnVectors
  str   r1, [r0]
  dsb
  isb

  /* copy .data */
  ldr   r0, =_sdata
  ldr   r1, =_edata
  ldr   r2, =_sidata
1:
  cmp   r0, r1
  bcs   2f
  ldr   r3, [r2], #4
  str   r3, [r0], #4
  b     1b
2:
  /* zero .bss */
  ldr   r0, =_sbss
  ldr   r1, =_ebss
  movs  r3, #0
3:
  cmp   r0, r1
  bcs   4f
  str   r3, [r0], #4
  b     3b
4:
  bl    SystemInit
  bl    __libc_init_array
  bl    main
5:
  b     5b
  .size Reset_Handler, .-Reset_Handler
