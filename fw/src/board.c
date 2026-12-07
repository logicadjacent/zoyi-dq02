#include "board.h"
#include "keys.h"

static volatile uint32_t s_ms;
static volatile uint32_t s_beep_until;
static volatile bool s_tone;
static uint32_t s_beep_level = 100 * 12;   /* stock: volume(%) * 12 */

/* 192 MHz from 8 MHz HEXT: HEXT/2 * 48. AHB 192, APB1/APB2 96 MHz, USB 48 MHz.
 * Identical to the stock firmware (Artery BSP template). */
void system_clock_config(void)
{
    crm_reset();
    crm_clock_source_enable(CRM_CLOCK_SOURCE_HEXT, TRUE);
    while (crm_hext_stable_wait() == ERROR) { }
    crm_pll_config(CRM_PLL_SOURCE_HEXT_DIV, CRM_PLL_MULT_48, CRM_PLL_OUTPUT_RANGE_GT72MHZ);
    crm_hext_clock_div_set(CRM_HEXT_DIV_2);
    crm_clock_source_enable(CRM_CLOCK_SOURCE_PLL, TRUE);
    while (crm_flag_get(CRM_PLL_STABLE_FLAG) != SET) { }
    crm_ahb_div_set(CRM_AHB_DIV_1);
    crm_apb2_div_set(CRM_APB2_DIV_2);
    crm_apb1_div_set(CRM_APB1_DIV_2);
    crm_auto_step_mode_enable(TRUE);
    crm_sysclk_switch(CRM_SCLK_PLL);
    while (crm_sysclk_switch_status_get() != CRM_SCLK_PLL) { }
    crm_auto_step_mode_enable(FALSE);
    system_core_clock_update();
    crm_usb_clock_div_set(CRM_USB_DIV_4);
}

static void gpio_cfg(gpio_type *port, uint32_t pins, gpio_mode_type mode, gpio_pull_type pull)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_pins = pins;
    g.gpio_mode = mode;
    g.gpio_pull = pull;
    g.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    g.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    gpio_init(port, &g);
}

static void pwm_timer_init(tmr_type *tmr, tmr_channel_select_type ch)
{
    tmr_output_config_type oc;
    tmr_base_init(tmr, PWM_PERIOD, PWM_DIV);
    tmr_cnt_dir_set(tmr, TMR_COUNT_UP);
    tmr_clock_source_div_set(tmr, TMR_CLOCK_DIV1);
    tmr_output_default_para_init(&oc);
    oc.oc_mode = TMR_OUTPUT_CONTROL_PWM_MODE_A;
    oc.oc_output_state = TRUE;
    oc.oc_polarity = TMR_OUTPUT_ACTIVE_HIGH;
    tmr_output_channel_config(tmr, ch, &oc);
    tmr_channel_value_set(tmr, ch, 0);
    tmr_output_channel_buffer_enable(tmr, ch, TRUE);
    tmr_period_buffer_enable(tmr, TRUE);
    tmr_counter_enable(tmr, TRUE);
}

static void debug_uart_init(void)
{
    crm_periph_clock_enable(CRM_USART1_PERIPH_CLOCK, TRUE);
    gpio_cfg(DBG_TX_PORT, DBG_TX_PIN, GPIO_MODE_MUX, GPIO_PULL_NONE);
    usart_init(USART1, 115200, USART_DATA_8BITS, USART_STOP_1_BIT);
    usart_transmitter_enable(USART1, TRUE);
    usart_enable(USART1, TRUE);
}

void board_init(void)
{
    nvic_priority_group_config(NVIC_PRIORITY_GROUP_4);
    system_clock_config();

    crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_GPIOB_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_GPIOC_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_GPIOD_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_GPIOE_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_IOMUX_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_TMR2_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_TMR4_PERIPH_CLOCK, TRUE);

    /* Keep the meter powered as early as possible. */
    gpio_cfg(PWR_LATCH_PORT, PWR_LATCH_PIN, GPIO_MODE_OUTPUT, GPIO_PULL_NONE);
    gpio_bits_set(PWR_LATCH_PORT, PWR_LATCH_PIN);

    /* JTAG off, SWD kept (PB3 is used by the buzzer). */
    gpio_pin_remap_config(SWJTAG_GMUX_010, TRUE);

    /* Backlight PWM (TMR4 CH1 -> PD12), starts dark. */
    pwm_timer_init(TMR4, TMR_SELECT_CHANNEL_1);
    gpio_cfg(BL_PORT, BL_PIN, GPIO_MODE_MUX, GPIO_PULL_NONE);
    gpio_pin_remap_config(TMR4_GMUX_0001, TRUE);

    /* Buzzer PWM (TMR2 CH2 -> PB3), silent. */
    pwm_timer_init(TMR2, TMR_SELECT_CHANNEL_2);
    gpio_cfg(BUZ_PORT, BUZ_PIN, GPIO_MODE_MUX, GPIO_PULL_NONE);
    gpio_pin_remap_config(TMR2_GMUX_01, TRUE);

    keys_init();
    debug_uart_init();

    /* cycle counter (the logic analyzer times its interrupt with it) */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    /* 1 ms SysTick */
    SysTick_Config(system_core_clock / 1000);
    /* Highest priority: the USB stack may call delay_ms() from its interrupt. */
    NVIC_SetPriority(SysTick_IRQn, 0);

    /* Reset_Handler masked interrupts; everything is configured now. */
    __enable_irq();
}

static volatile bool s_note;                 /* the period is not the stock one */
static void buz_period_default(void)
{
    if (!s_note) return;
    s_note = false;
    tmr_period_value_set(TMR2, PWM_PERIOD);
}

void board_tick_1ms(void)
{
    s_ms++;
    if (s_beep_until && (int32_t)(s_ms - s_beep_until) >= 0) {
        tmr_channel_value_set(TMR2, TMR_SELECT_CHANNEL_2, 0);
        buz_period_default();
        s_tone = false;
        s_beep_until = 0;
    }
    if (s_ms % 10 == 0)
        keys_scan_10ms();
}

uint32_t millis(void) { return s_ms; }

void delay_ms(uint32_t ms)
{
    uint32_t t0 = s_ms;
    while (s_ms - t0 < ms)
        wdt_feed();
}

void delay_us(uint32_t us)
{
    /* SysTick down-counter based busy wait (~192 cycles per us). */
    uint32_t load = SysTick->LOAD + 1;
    uint32_t ticks = us * (system_core_clock / 1000000);
    uint32_t last = SysTick->VAL, elapsed = 0;
    while (elapsed < ticks) {
        uint32_t now = SysTick->VAL;
        elapsed += (last >= now) ? (last - now) : (last + load - now);
        last = now;
    }
}

/* Watchdog identical to stock: LICK/32, reload 2500 (~2 s). */
void wdt_start(void)
{
    wdt_register_write_enable(TRUE);
    wdt_divider_set(WDT_CLK_DIV_32);
    wdt_reload_value_set(2500);
    wdt_counter_reload();
    wdt_enable();
    g_wdt_fed = s_ms;
    g_wdt_on = 1;
}

volatile uint32_t g_wdt_fed, g_wdt_on;
void wdt_feed(void) { wdt_counter_reload(); g_wdt_fed = s_ms; }

void backlight_set(uint32_t percent)
{
    if (percent > 100) percent = 100;
    tmr_channel_value_set(TMR4, TMR_SELECT_CHANNEL_1, percent * 0x25);   /* stock scaling */
}

void buzzer_set_volume(uint32_t percent)
{
    if (percent > 100) percent = 100;
    s_beep_level = percent * 12;
}

void buzzer_beep(uint32_t ms)
{
    if (!s_beep_level) return;
    buz_period_default();
    tmr_channel_value_set(TMR2, TMR_SELECT_CHANNEL_2, s_beep_level);
    s_beep_until = s_ms + ms;
    if (!s_beep_until) s_beep_until = 1;
}

/* Alarm (timer): like a key beep, but still quietly audible with the key beep volume at 0 */
void buzzer_alarm(uint32_t ms)
{
    buz_period_default();
    tmr_channel_value_set(TMR2, TMR_SELECT_CHANNEL_2, s_beep_level ? s_beep_level : 20 * 12);
    s_beep_until = s_ms + ms;
    if (!s_beep_until) s_beep_until = 1;
}

/* Continuity: called with every block (~100 ms); rides on the key-beep timer. */
void buzzer_tone(bool on)
{
    if (on) {
        const uint32_t lvl = s_beep_level ? s_beep_level : 20 * 12;     /* muted: still a quiet tone */
        buz_period_default();
        tmr_channel_value_set(TMR2, TMR_SELECT_CHANNEL_2, lvl);
        s_beep_until = s_ms + 300;
        if (!s_beep_until) s_beep_until = 1;
        s_tone = true;
    } else if (s_tone) {
        s_tone = false;
        tmr_channel_value_set(TMR2, TMR_SELECT_CHANNEL_2, 0);
    }
}

/* ---- latency: a +-1 pattern on the speaker, one chip per TMR2 period (DMA1 channel 2 on
 * TMR2 overflow writes PB3's set/clear register). TMR2 then has the TMR5 period, so both
 * outputs step together once started in the same instant (analog.c). */
static uint32_t s_spk_tab[1024];
static bool s_spk_on;

/* The PWM counter runs at 192 MHz / 24 = 8 MHz; the stock period gives about 2.16 kHz. The duty
 * keeps the key beep's share of the period, so the volume setting still holds. */
void buzzer_note(uint32_t ms, uint32_t hz)
{
    if (hz < 200) hz = 200;
    if (hz > 8000) hz = 8000;
    const uint32_t per = 8000000u / hz, lvl = s_beep_level ? s_beep_level : 20 * 12;
    s_note = true;
    tmr_period_value_set(TMR2, per - 1);
    tmr_channel_value_set(TMR2, TMR_SELECT_CHANNEL_2, lvl * per / (PWM_PERIOD + 1));
    s_beep_until = s_ms + ms;
    if (!s_beep_until) s_beep_until = 1;
}

bool buzzer_pattern_prepare(const int8_t *pat, uint32_t n, uint32_t div)
{
    if (n > 1024 || n < 2) return false;
    buzzer_pattern_stop();
    for (uint32_t i = 0; i < n; i++) s_spk_tab[i] = pat[i] > 0 ? BUZ_PIN : (uint32_t)BUZ_PIN << 16;
    crm_periph_clock_enable(CRM_DMA1_PERIPH_CLOCK, TRUE);
    tmr_counter_enable(TMR2, FALSE);
    gpio_cfg(BUZ_PORT, BUZ_PIN, GPIO_MODE_OUTPUT, GPIO_PULL_NONE);
    dma_init_type d;
    dma_reset(DMA1_CHANNEL2);
    dma_default_para_init(&d);
    d.peripheral_base_addr = (uint32_t)&BUZ_PORT->scr;
    d.memory_base_addr = (uint32_t)s_spk_tab;
    d.direction = DMA_DIR_MEMORY_TO_PERIPHERAL;
    d.buffer_size = (uint16_t)n;
    d.memory_inc_enable = TRUE;
    d.peripheral_data_width = DMA_PERIPHERAL_DATA_WIDTH_WORD;
    d.memory_data_width = DMA_MEMORY_DATA_WIDTH_WORD;
    d.loop_mode_enable = TRUE;
    d.priority = DMA_PRIORITY_HIGH;
    dma_init(DMA1_CHANNEL2, &d);
    dma_channel_enable(DMA1_CHANNEL2, TRUE);
    const uint32_t pre = (div - 1) >> 16;
    tmr_base_init(TMR2, div / (pre + 1) - 1, pre);
    tmr_cnt_dir_set(TMR2, TMR_COUNT_UP);
    tmr_counter_value_set(TMR2, 0);
    tmr_dma_request_enable(TMR2, TMR_OVERFLOW_DMA_REQUEST, TRUE);
    s_spk_on = true;
    return true;
}

void buzzer_pattern_go(void) { TMR2->ctrl1_bit.tmren = TRUE; }

void buzzer_pattern_stop(void)
{
    if (!s_spk_on) return;
    s_spk_on = false;
    tmr_counter_enable(TMR2, FALSE);
    tmr_dma_request_enable(TMR2, TMR_OVERFLOW_DMA_REQUEST, FALSE);
    dma_channel_enable(DMA1_CHANNEL2, FALSE);
    gpio_bits_reset(BUZ_PORT, BUZ_PIN);
    pwm_timer_init(TMR2, TMR_SELECT_CHANNEL_2);
    gpio_cfg(BUZ_PORT, BUZ_PIN, GPIO_MODE_MUX, GPIO_PULL_NONE);
}

void power_off(void)
{
    backlight_set(0);
    tmr_channel_value_set(TMR2, TMR_SELECT_CHANNEL_2, 0);
    gpio_bits_reset(PWR_LATCH_PORT, PWR_LATCH_PIN);
}

/* CRC32 (IEEE, bit-reversed like the AT32 CRC unit with reverse in/out + final xor)
 * over the 96-bit UID. Not necessarily identical to the stock serial number. */
uint32_t board_uid_hash(void)
{
    const uint8_t *uid = (const uint8_t *)0x1FFFF7E8;
    uint32_t crc = 0xFFFFFFFFu;
    for (int i = 0; i < 12; i++) {
        crc ^= uid[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1));
    }
    return ~crc;
}
