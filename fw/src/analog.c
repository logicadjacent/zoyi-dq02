#include "analog.h"
#include "board.h"
#include "range.h"
#include <math.h>
#include <string.h>

const float an_range_ohms[AN_RANGES] = { 100.0f, 1000.0f, 10000.0f, 100000.0f };

#define SINE_MAX 960
static uint16_t s_sine[SINE_MAX];
#define NBUF 32                                 /* rides out a screen update at 1 kHz */
static uint16_t s_buf[NBUF][2][AN_FRAME];       /* [buffer][0 = V, 1 = I] */
static volatile uint8_t s_full[NBUF];             /* buffer holds a complete frame */
static volatile uint8_t s_fill;                 /* buffer the DMAs write to */
static volatile uint8_t s_armed;                /* DMAs running into s_fill */
static uint8_t s_take;                          /* next buffer for the consumer */
static bool s_battery;
static bool s_tools;                            /* generator/scope own the hardware */
volatile uint32_t an_frames, an_dropped;
static uint32_t s_bin = 1;

static void out_pins(gpio_type *port, uint32_t pins)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_pins = pins;
    g.gpio_mode = GPIO_MODE_OUTPUT;
    g.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    g.gpio_pull = GPIO_PULL_NONE;
    g.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    gpio_init(port, &g);
}

static void analog_pins(gpio_type *port, uint32_t pins)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_pins = pins;
    g.gpio_mode = GPIO_MODE_ANALOG;
    gpio_init(port, &g);
}

/* ---- PGA113 (as stock) ---- */
static void pga_write(uint16_t word, uint16_t cs_pin)
{
    gpio_bits_reset(GPIOE, cs_pin);
    for (int i = 0; i < 16; i++) {
        if (word & (0x8000u >> i)) gpio_bits_set(GPIOE, GPIO_PINS_4);
        else gpio_bits_reset(GPIOE, GPIO_PINS_4);
        delay_us(1);                    /* PGA113: 10 MHz max; stay far below */
        gpio_bits_set(GPIOE, GPIO_PINS_5);
        delay_us(1);
        gpio_bits_reset(GPIOE, GPIO_PINS_5);
    }
    delay_us(1);
    gpio_bits_set(GPIOE, cs_pin);
    delay_us(1);
}

void an_set_pga(int which, uint8_t gain_idx)
{
    if (gain_idx > 7) gain_idx = 7;
    /* PGA113 write command 0x2A, gain in bits 7:4, channel 1 in bits 3:0 */
    pga_write((uint16_t)(0x2A01 | (gain_idx << 4)), which == 1 ? GPIO_PINS_6 : GPIO_PINS_3);
}

/* ---- range resistor select, as stock: (PC9,PC8) = 11,10,01,00 ---- */
static void set_range(uint8_t r)
{
    gpio_bits_write(GPIOC, GPIO_PINS_9, (r == 0 || r == 1) ? TRUE : FALSE);
    gpio_bits_write(GPIOC, GPIO_PINS_8, (r == 0 || r == 2) ? TRUE : FALSE);
}

void an_set_step(uint8_t step)
{
    uint8_t r, g;
    range_decode(step, &r, &g);
    an_set_pga(2, g);
    set_range(r);
}

/* ---- capture ---- */
static void adc_dma_setup(dma_channel_type *ch, uint32_t periph)
{
    dma_init_type d;
    dma_reset(ch);
    dma_default_para_init(&d);
    d.peripheral_base_addr = periph;
    d.memory_base_addr = (uint32_t)s_buf[0][0];
    d.direction = DMA_DIR_PERIPHERAL_TO_MEMORY;
    d.buffer_size = AN_FRAME;
    d.peripheral_inc_enable = FALSE;
    d.memory_inc_enable = TRUE;
    d.peripheral_data_width = DMA_PERIPHERAL_DATA_WIDTH_HALFWORD;
    d.memory_data_width = DMA_MEMORY_DATA_WIDTH_HALFWORD;
    d.loop_mode_enable = FALSE;
    d.priority = DMA_PRIORITY_HIGH;
    dma_init(ch, &d);
}

static void adc_setup(adc_type *adc, adc_channel_select_type ch)
{
    adc_base_config_type b;
    adc_base_default_para_init(&b);
    b.sequence_mode = FALSE;
    b.repeat_mode = FALSE;
    b.data_align = ADC_RIGHT_ALIGNMENT;
    b.ordinary_channel_length = 1;
    adc_base_config(adc, &b);
    adc_ordinary_channel_set(adc, ch, 1, ADC_SAMPLETIME_1_5);
    adc_ordinary_conversion_trigger_set(adc, ADC12_ORDINARY_TRIG_TMR1TRGOUT, TRUE); /* == ADC3 0x0D */
    adc_dma_mode_enable(adc, TRUE);
    adc_enable(adc, TRUE);
    adc_calibration_init(adc);
    while (adc_calibration_init_status_get(adc)) { }
    adc_calibration_start(adc);
    while (adc_calibration_status_get(adc)) { }
}

uint32_t an_bin(void) { return s_bin; }

void an_capture_restart(void)
{
    nvic_irq_disable(DMA2_Channel3_IRQn);
    DMA1_CHANNEL1->ctrl_bit.chen = FALSE;
    DMA2_CHANNEL5->ctrl_bit.chen = FALSE;
    memset((void *)s_full, 0, sizeof s_full);
    s_fill = s_take = 0;
    s_armed = 0;
    nvic_irq_enable(DMA2_Channel3_IRQn, 1, 0);
}

bool an_frame_take(const uint16_t **v, const uint16_t **i)
{
    if (!s_full[s_take]) return false;
    *v = s_buf[s_take][0];
    *i = s_buf[s_take][1];
    return true;
}

void an_frame_release(void)
{
    s_full[s_take] = 0;
    s_take = (uint8_t)((s_take + 1) % NBUF);
}

/* DAC table wrapped around: start of a sine period. Both ADC DMAs are armed together here,
 * as stock does. TMR1 is offset by half a sample period (an_start_clocks) so that arming
 * cannot race the sample trigger and split the V and I frames by one sample. */
void DMA2_Channel3_IRQHandler(void)
{
    DMA2->clr = DMA2_GL3_FLAG & 0x0FFFFFFFu;
    if (s_armed) {
        if (DMA1_CHANNEL1->dtcnt || DMA2_CHANNEL5->dtcnt) return;   /* frame still running */
        s_full[s_fill] = 1;
        an_frames++;
        s_fill = (uint8_t)((s_fill + 1) % NBUF);
        s_armed = 0;
    }
    if (s_full[s_fill]) { an_dropped++; return; }   /* consumer is behind */
    DMA1_CHANNEL1->ctrl_bit.chen = FALSE;
    DMA2_CHANNEL5->ctrl_bit.chen = FALSE;
    DMA1_CHANNEL1->maddr = (uint32_t)s_buf[s_fill][0];
    DMA2_CHANNEL5->maddr = (uint32_t)s_buf[s_fill][1];
    DMA1_CHANNEL1->dtcnt = AN_FRAME;
    DMA2_CHANNEL5->dtcnt = AN_FRAME;
    /* Drop any stale DMA request. If only one ADC had one, its frame would start a sample
     * early and stay that way: V and I shifted against each other (45 deg at 100 kHz). */
    ADC1->ctrl2_bit.ocdmaen = 0;
    ADC3->ctrl2_bit.ocdmaen = 0;
    (void)ADC1->odt;
    (void)ADC3->odt;
    ADC1->ctrl2_bit.ocdmaen = 1;
    ADC3->ctrl2_bit.ocdmaen = 1;
    uint32_t c1 = DMA1_CHANNEL1->ctrl | 1u, c5 = DMA2_CHANNEL5->ctrl | 1u;
    DMA1_CHANNEL1->ctrl = c1;                   /* back-to-back enables */
    DMA2_CHANNEL5->ctrl = c5;
    s_armed = 1;
}

/* ---- stimulus (as stock) ---- */
static void stop_clocks(void)
{
    tmr_counter_enable(TMR5, FALSE);
    tmr_counter_enable(TMR1, FALSE);
    dma_channel_enable(DMA2_CHANNEL3, FALSE);
}

/* The tools use their own DMA/ADC set-up; put back what the LCR and battery engines expect. */
static void capture_dma_restore(void)
{
    adc_dma_setup(DMA1_CHANNEL1, (uint32_t)&ADC1->odt);
    adc_dma_setup(DMA2_CHANNEL5, (uint32_t)&ADC3->odt);
    ADC1->ctrl2_bit.ocdmaen = 1;
    ADC3->ctrl2_bit.ocdmaen = 1;
}

static void fill_sine(uint32_t n, float amp, float bias)
{
    const float k = 2047.5f * amp / 3.3f, off = 2047.5f + bias / 1.65f * 2047.5f;
    for (uint32_t i = 0; i < n; i++) {
        float v = (float)sin(2.0 * M_PI * (double)i / (double)n) * k + off;
        s_sine[i] = (uint16_t)(v < 0 ? 0 : v > 4095 ? 4095 : v);
    }
}

/* DMA2 ch3 is DAC1's request; like stock it also feeds DAC2 in battery mode, so DAC1's DMA
 * stays enabled in both modes. The DAC that is not played sits at mid-scale (stock
 * writes 0x800; leaving it at 0 would put DC on the other excitation path). */
static void start_clocks(uint32_t f, uint32_t n, bool dac2)
{
    volatile uint32_t *dac_reg = dac2 ? &DAC->d2dth12r : &DAC->d1dth12r;
    if (dac2) DAC->d1dth12r = 0x800; else DAC->d2dth12r = 0x800;
    dma_init_type d;
    dma_reset(DMA2_CHANNEL3);
    dma_default_para_init(&d);
    d.peripheral_base_addr = (uint32_t)dac_reg;
    d.memory_base_addr = (uint32_t)s_sine;
    d.direction = DMA_DIR_MEMORY_TO_PERIPHERAL;
    d.buffer_size = (uint16_t)n;
    d.peripheral_inc_enable = FALSE;
    d.memory_inc_enable = TRUE;
    d.peripheral_data_width = DMA_PERIPHERAL_DATA_WIDTH_HALFWORD;
    d.memory_data_width = DMA_MEMORY_DATA_WIDTH_HALFWORD;
    d.loop_mode_enable = TRUE;
    d.priority = DMA_PRIORITY_HIGH;
    dma_init(DMA2_CHANNEL3, &d);
    dma_interrupt_enable(DMA2_CHANNEL3, DMA_FDT_INT, TRUE);
    dma_channel_enable(DMA2_CHANNEL3, TRUE);

    /* DAC update clock: TMR5 overflow at f*n (timer clock = system_core_clock) */
    tmr_base_init(TMR5, system_core_clock / (f * n) - 1, 0);
    tmr_cnt_dir_set(TMR5, TMR_COUNT_UP);
    tmr_primary_mode_select(TMR5, TMR_PRIMARY_SEL_OVERFLOW);

    /* ADC sample clock: TMR1 overflow at 128f / 32f / 8f -> 1 / 4 / 16 periods per frame */
    uint32_t rate = f * 128;
    s_bin = 1;
    if (f >= 10000) { rate = f * 32; s_bin = 4; }
    if (f >= 100000) { rate = f * 8; s_bin = 16; }
    uint32_t per = system_core_clock / rate;
    tmr_base_init(TMR1, per - 1, 0);
    tmr_cnt_dir_set(TMR1, TMR_COUNT_UP);
    tmr_primary_mode_select(TMR1, TMR_PRIMARY_SEL_OVERFLOW);
    tmr_counter_value_set(TMR5, 0);
    tmr_counter_value_set(TMR1, per / 2);

    tmr_counter_enable(TMR5, TRUE);
    tmr_counter_enable(TMR1, TRUE);
}

void an_set_stimulus(uint32_t f, float level, float bias)
{
    uint32_t n;
    float band;
    if (f < 110)        { n = 960; band = 4.61f; }
    else if (f < 130)   { n = 960; band = 5.33f; }
    else if (f < 1100)  { n = 960; band = 4.58f; }
    else if (f < 11000) { n = 480; band = 4.16f; }
    else                { n = 48;  band = 4.22f; }
    gpio_bits_write(GPIOB, GPIO_PINS_1, f >= 1100 ? TRUE : FALSE);
    gpio_bits_write(GPIOB, GPIO_PINS_2, ((f >= 130 && f < 1100) || f >= 11000) ? TRUE : FALSE);

    stop_clocks();
    if (s_battery || s_tools) {
        s_battery = s_tools = false;
        capture_dma_restore();
        gpio_bits_reset(GPIOC, GPIO_PINS_2 | GPIO_PINS_3);
        adc_ordinary_channel_set(ADC1, ADC_CHANNEL_2, 1, ADC_SAMPLETIME_1_5);
        adc_ordinary_channel_set(ADC3, ADC_CHANNEL_1, 1, ADC_SAMPLETIME_1_5);
    }
    fill_sine(n, level * band, bias);
    start_clocks(f, n, false);
    an_capture_restart();
}

/* ---- battery internal resistance (as stock) ---- */
void an_battery_gain(bool x385)
{
    adc_ordinary_channel_set(ADC1, x385 ? ADC_CHANNEL_11 : ADC_CHANNEL_10, 1, ADC_SAMPLETIME_1_5);
}

void an_battery_sense(int sense)
{
    gpio_bits_write(GPIOC, GPIO_PINS_2, sense <= 200 ? TRUE : FALSE);
    gpio_bits_write(GPIOC, GPIO_PINS_3, sense <= 20 ? TRUE : FALSE);
}

void an_battery_amp(float amp)
{
    stop_clocks();
    fill_sine(960, amp, 0);             /* no band factor in this mode (stock) */
    start_clocks(1000, 960, true);
    an_capture_restart();
}

void an_battery_start(float amp)
{
    stop_clocks();
    if (s_tools) { s_tools = false; capture_dma_restore(); }
    s_battery = true;
    gpio_bits_write(GPIOB, GPIO_PINS_1, FALSE);
    gpio_bits_write(GPIOB, GPIO_PINS_2, TRUE);
    adc_ordinary_channel_set(ADC3, ADC_CHANNEL_0, 1, ADC_SAMPLETIME_1_5);
    an_battery_gain(true);
    an_battery_sense(20);
    an_battery_amp(amp);
}

/* ---- tools: signal generator and scope capture ---- */
#define DAC_TOOL_MAX SINE_MAX
static uint16_t s_cap[AN_CAP_MAX];
static bool s_spk;

static void tools_enter(void)
{
    if (s_tools) return;
    stop_clocks();
    nvic_irq_disable(DMA2_Channel3_IRQn);
    DMA1_CHANNEL1->ctrl_bit.chen = FALSE;
    DMA2_CHANNEL5->ctrl_bit.chen = FALSE;
    s_armed = 0;
    memset((void *)s_full, 0, sizeof s_full);
    s_tools = true;
    s_battery = false;
    ADC3->ctrl2_bit.ocdmaen = 0;
    an_set_step(0);                         /* lowest range resistor on the return side */
}

/* Output filter band as used by the LCR mode for that frequency. */
static void set_band(float f)
{
    gpio_bits_write(GPIOB, GPIO_PINS_1, f >= 1100 ? TRUE : FALSE);
    gpio_bits_write(GPIOB, GPIO_PINS_2, ((f >= 130 && f < 1100) || f >= 11000) ? TRUE : FALSE);
}

static void dac_play(uint32_t n, uint32_t div)
{
    dma_init_type d;
    tmr_counter_enable(TMR5, FALSE);
    dma_channel_enable(DMA2_CHANNEL3, FALSE);
    dma_reset(DMA2_CHANNEL3);
    dma_default_para_init(&d);
    d.peripheral_base_addr = (uint32_t)&DAC->d1dth12r;
    d.memory_base_addr = (uint32_t)s_sine;
    d.direction = DMA_DIR_MEMORY_TO_PERIPHERAL;
    d.buffer_size = (uint16_t)n;
    d.memory_inc_enable = TRUE;
    d.peripheral_data_width = DMA_PERIPHERAL_DATA_WIDTH_HALFWORD;
    d.memory_data_width = DMA_MEMORY_DATA_WIDTH_HALFWORD;
    d.loop_mode_enable = TRUE;
    d.priority = DMA_PRIORITY_HIGH;
    dma_init(DMA2_CHANNEL3, &d);
    DAC->d2dth12r = 0x800;
    dma_channel_enable(DMA2_CHANNEL3, TRUE);
    uint32_t pre = (div - 1) >> 16;         /* 16-bit counter */
    tmr_base_init(TMR5, div / (pre + 1) - 1, pre);
    tmr_cnt_dir_set(TMR5, TMR_COUNT_UP);
    tmr_primary_mode_select(TMR5, TMR_PRIMARY_SEL_OVERFLOW);
    tmr_counter_value_set(TMR5, 0);
    if (s_spk) {                            /* the speaker pattern starts on the same clock edge */
        __disable_irq();
        tmr_counter_enable(TMR5, TRUE);
        buzzer_pattern_go();
        __enable_irq();
    } else tmr_counter_enable(TMR5, TRUE);
}

/* Error feedback (first order) when writing the table: at a few counts of amplitude the
 * quantisation error goes to high frequencies, where the output filter removes most of it. */
static void table_put(const float *v, uint32_t n)
{
    float e = 0;
    for (int pass = 0; pass < 2; pass++)            /* the second pass starts with a settled error */
        for (uint32_t i = 0; i < n; i++) {
            const float x = v[i] + e;
            float q = floorf(x + 0.5f);
            q = q < 0 ? 0 : q > 4095 ? 4095 : q;
            e = x - q;
            if (pass) s_sine[i] = (uint16_t)q;
        }
}

float an_gen_start(float f, float level, int wave, float duty)
{
    tools_enter();
    /* points per period and timer divider with the smallest frequency error */
    const double clk = system_core_clock;
    uint32_t bn = 48, bd = 40;
    double be = 1e9;
    for (uint32_t n = f >= 11000 ? 24 : 48; n <= DAC_TOOL_MAX; n++) {
        uint32_t div = (uint32_t)(clk / ((double)f * n) + 0.5);
        if (div < 40) break;                /* 4.8 MS/s, as stock */
        double e = fabs(clk / ((double)div * n) - f);
        if (e < be - 1e-9 || (e <= be && n > bn && div >= 100)) { be = e; bn = n; bd = div; }
    }
    set_band(f);
    if (duty < 0.02f) duty = 0.02f;
    if (duty > 0.98f) duty = 0.98f;
    const float k = 2047.5f * level * 4.4f / 3.3f;
    static float tab[DAC_TOOL_MAX];
    uint32_t rnd = 12345;
    for (uint32_t i = 0; i < bn; i++) {
        const float t = (float)i / (float)bn;
        float v;
        switch (wave) {
        case 1: v = t < duty ? 1 : -1; break;
        case 2: v = t < duty ? 2 * t / duty - 1 : 1 - 2 * (t - duty) / (1 - duty); break;
        case 3: v = 2 * t - 1; break;
        case 4: rnd = rnd * 1664525u + 1013904223u; v = (float)(int32_t)rnd / 2147483648.0f; break;
        default: v = sinf(2.0f * (float)M_PI * t); break;
        }
        tab[i] = 2047.5f + v * k;
    }
    table_put(tab, bn);
    dac_play(bn, bd);
    return (float)(clk / ((double)bd * bn));
}

void an_gen_pattern(const int8_t *pat, uint32_t n, float rate, float level, bool spk)
{
    tools_enter();
    set_band(20000);                        /* widest filter */
    const float k = 2047.5f * level * 4.4f / 3.3f;
    if (n > DAC_TOOL_MAX) n = DAC_TOOL_MAX;
    static float tab[DAC_TOOL_MAX];
    for (uint32_t i = 0; i < n; i++) tab[i] = 2047.5f + k * pat[i];
    table_put(tab, n);
    const uint32_t div = (uint32_t)((float)system_core_clock / rate + 0.5f);
    s_spk = spk && buzzer_pattern_prepare(pat, n, div);
    dac_play(n, div);
    s_spk = false;
}

void an_gen_stop(void)
{
    tools_enter();
    buzzer_pattern_stop();
    tmr_counter_enable(TMR5, FALSE);
    dma_channel_enable(DMA2_CHANNEL3, FALSE);
    s_sine[0] = s_sine[1] = 0x800;
    dac_play(2, 4000);
}

void an_tools_input(int input, uint8_t gain_idx)
{
    tools_enter();
    if (input == AN_IN_KELVIN) {
        gpio_bits_reset(GPIOC, GPIO_PINS_2 | GPIO_PINS_3);
        adc_ordinary_channel_set(ADC1, ADC_CHANNEL_2, 1, ADC_SAMPLETIME_1_5);
        an_set_pga(1, gain_idx);
    } else adc_ordinary_channel_set(ADC1, ADC_CHANNEL_10, 1, ADC_SAMPLETIME_1_5);   /* battery input, x35 */
}

static uint32_t s_cap_n;
float an_cap_start(float fs, uint32_t n, bool sync)
{
    tools_enter();
    if (n > AN_CAP_MAX) n = AN_CAP_MAX;
    s_cap_n = n;
    tmr_counter_enable(TMR1, FALSE);
    DMA1_CHANNEL1->ctrl_bit.chen = FALSE;
    DMA1_CHANNEL1->ctrl_bit.lm = FALSE;
    ADC1->ctrl2_bit.ocdmaen = 0;
    uint32_t div = (uint32_t)((float)system_core_clock / fs + 0.5f);
    if (div < 112) div = 112;               /* 14 ADC clocks at 24 MHz */
    uint32_t pre = (div - 1) >> 16;
    const uint32_t per = div / (pre + 1);
    tmr_base_init(TMR1, per - 1, pre);
    tmr_cnt_dir_set(TMR1, TMR_COUNT_UP);
    tmr_primary_mode_select(TMR1, TMR_PRIMARY_SEL_OVERFLOW);
    delay_us(2);                            /* let a conversion started by the update event finish */
    (void)ADC1->odt;
    dma_flag_clear(DMA1_GL1_FLAG);
    DMA1_CHANNEL1->maddr = (uint32_t)s_cap;
    DMA1_CHANNEL1->dtcnt = n;
    ADC1->ctrl2_bit.ocdmaen = 1;
    DMA1_CHANNEL1->ctrl |= 1u;
    tmr_counter_value_set(TMR1, per / 2);
    if (sync) {                             /* start on the generator's period boundary */
        __disable_irq();
        DMA2->clr = DMA2_GL3_FLAG & 0x0FFFFFFFu;
        uint32_t guard = 0;
        while (!(DMA2->sts & (DMA2_FDT3_FLAG & 0x0FFFFFFFu)) && guard++ < 30000000u) if (!(guard & 0xFFFF)) wdt_feed();
        tmr_counter_enable(TMR1, TRUE);
        __enable_irq();
    } else tmr_counter_enable(TMR1, TRUE);
    return (float)system_core_clock / (float)(per * (pre + 1));
}

/* Continuous capture for the decoders: the same ADC1 path, DMA in loop mode over s_cap. */
static uint32_t s_srd, s_slast;
static float s_sfs;
float an_stream_start(float fs)
{
    const float real = an_cap_start(fs, AN_CAP_MAX, false);
    DMA1_CHANNEL1->ctrl_bit.chen = FALSE;
    DMA1_CHANNEL1->ctrl_bit.lm = TRUE;              /* loop */
    DMA1_CHANNEL1->dtcnt = AN_CAP_MAX;
    DMA1_CHANNEL1->ctrl_bit.chen = TRUE;
    s_srd = 0;
    s_sfs = real;
    s_slast = millis();
    return real;
}

uint32_t an_stream_read(int16_t *dst, uint32_t max, bool *overrun)
{
    const uint32_t now = millis(), wr = AN_CAP_MAX - DMA1_CHANNEL1->dtcnt;
    /* the ring holds AN_CAP_MAX samples: a longer pause lost some */
    *overrun = (float)(now - s_slast) * s_sfs > 0.95e3f * AN_CAP_MAX;
    s_slast = now;
    uint32_t n = 0;
    while (s_srd != wr % AN_CAP_MAX && n < max) {
        dst[n++] = (int16_t)(s_cap[s_srd] - 2048);
        s_srd = (s_srd + 1) % AN_CAP_MAX;
    }
    return n;
}

void an_stream_stop(void)
{
    tmr_counter_enable(TMR1, FALSE);
    DMA1_CHANNEL1->ctrl_bit.chen = FALSE;
    DMA1_CHANNEL1->ctrl_bit.lm = FALSE;
}

/* Logic analyzer: ADC1 (Kelvin) and ADC3 (current input) on the same TMR1 trigger, both DMAs
 * in loop mode over two buffers; DMA1 ch1's half and full interrupts hand each half to cb. */
static const uint16_t *s_lb1, *s_lb3;
static uint32_t s_ln;
static void (*s_lcb)(const uint16_t *c1, const uint16_t *c2, int n);

float an_logic_start(float fs, uint16_t *b1, uint16_t *b3, uint32_t n, uint8_t gain1, uint8_t step2,
                     void (*cb)(const uint16_t *c1, const uint16_t *c2, int n))
{
    tools_enter();
    tmr_counter_enable(TMR1, FALSE);
    s_lb1 = b1; s_lb3 = b3; s_ln = n; s_lcb = cb;
    gpio_bits_reset(GPIOC, GPIO_PINS_2 | GPIO_PINS_3);          /* LCR inputs */
    adc_ordinary_channel_set(ADC1, ADC_CHANNEL_2, 1, ADC_SAMPLETIME_1_5);
    adc_ordinary_channel_set(ADC3, ADC_CHANNEL_1, 1, ADC_SAMPLETIME_1_5);
    an_set_pga(1, gain1);
    an_set_step(step2);
    dma_channel_type *const ch[2] = { DMA1_CHANNEL1, DMA2_CHANNEL5 };
    uint16_t *const buf[2] = { b1, b3 };
    for (int k = 0; k < 2; k++) {
        dma_init_type d;
        dma_reset(ch[k]);
        dma_default_para_init(&d);
        d.peripheral_base_addr = k ? (uint32_t)&ADC3->odt : (uint32_t)&ADC1->odt;
        d.memory_base_addr = (uint32_t)buf[k];
        d.direction = DMA_DIR_PERIPHERAL_TO_MEMORY;
        d.buffer_size = (uint16_t)n;
        d.memory_inc_enable = TRUE;
        d.peripheral_data_width = DMA_PERIPHERAL_DATA_WIDTH_HALFWORD;
        d.memory_data_width = DMA_MEMORY_DATA_WIDTH_HALFWORD;
        d.loop_mode_enable = TRUE;
        d.priority = DMA_PRIORITY_VERY_HIGH;
        dma_init(ch[k], &d);
    }
    if (cb) {
        dma_interrupt_enable(DMA1_CHANNEL1, DMA_HDT_INT | DMA_FDT_INT, TRUE);
        nvic_irq_enable(DMA1_Channel1_IRQn, 3, 0);              /* below USB and the tick */
    }
    uint32_t div = (uint32_t)((float)system_core_clock / fs + 0.5f);
    if (div < 112) div = 112;
    const uint32_t pre = (div - 1) >> 16, per = div / (pre + 1);
    tmr_base_init(TMR1, per - 1, pre);
    tmr_cnt_dir_set(TMR1, TMR_COUNT_UP);
    tmr_primary_mode_select(TMR1, TMR_PRIMARY_SEL_OVERFLOW);
    delay_us(2);
    ADC1->ctrl2_bit.ocdmaen = 0; ADC3->ctrl2_bit.ocdmaen = 0;
    (void)ADC1->odt; (void)ADC3->odt;
    ADC1->ctrl2_bit.ocdmaen = 1; ADC3->ctrl2_bit.ocdmaen = 1;
    const uint32_t c1 = DMA1_CHANNEL1->ctrl | 1u, c5 = DMA2_CHANNEL5->ctrl | 1u;
    DMA1_CHANNEL1->ctrl = c1;
    DMA2_CHANNEL5->ctrl = c5;
    tmr_counter_value_set(TMR1, 0);
    tmr_counter_enable(TMR1, TRUE);
    return (float)system_core_clock / (float)(per * (pre + 1));
}

void an_logic_gain(uint8_t gain1, uint8_t step2) { an_set_pga(1, gain1); an_set_step(step2); }

void an_logic_stop(void)
{
    tmr_counter_enable(TMR1, FALSE);
    dma_interrupt_enable(DMA1_CHANNEL1, DMA_HDT_INT | DMA_FDT_INT, FALSE);
    nvic_irq_disable(DMA1_Channel1_IRQn);
    DMA1_CHANNEL1->ctrl_bit.chen = FALSE;
    DMA2_CHANNEL5->ctrl_bit.chen = FALSE;
    s_lcb = 0;
    ADC3->ctrl2_bit.ocdmaen = 0;
}

void DMA1_Channel1_IRQHandler(void)
{
    g_noinit.isr = 1;
    const uint32_t st = DMA1->sts;
    DMA1->clr = DMA1_HDT1_FLAG | DMA1_FDT1_FLAG | DMA1_GL1_FLAG;
    if (!s_lcb) { g_noinit.isr = 0; return; }
    const uint32_t h = s_ln / 2;
    const uint32_t off = (st & DMA1_FDT1_FLAG) ? h : 0;
    /* ADC3's DMA writes the same sample a moment later: wait until it is past this half */
    for (int g = 0; g < 200; g++) {
        const uint32_t p3 = (s_ln - DMA2_CHANNEL5->dtcnt) % s_ln;
        if (off ? p3 < h : p3 >= h) break;
    }
    s_lcb(s_lb1 + off, s_lb3 + off, (int)h);
    g_noinit.isr = 0;
}

bool an_cap_done(void) { return DMA1_CHANNEL1->dtcnt == 0; }
uint32_t an_cap_left(void) { return DMA1_CHANNEL1->dtcnt; }
const uint16_t *an_cap_data(void) { return s_cap; }
void *an_tools_scratch(size_t *n) { *n = sizeof s_buf; return s_buf; }

/* ---- meter supply: PA3 on ADC2, divider 1:2 (as stock) ---- */
float an_meter_battery(void)
{
    static float avg;
    static bool running;
    if (running && adc_flag_get(ADC2, ADC_CCE_FLAG)) {
        float v = adc_ordinary_conversion_data_get(ADC2) * 2.0f * 3.3f / 4095.0f;
        adc_flag_clear(ADC2, ADC_CCE_FLAG);
        avg = avg == 0 ? v : avg + (v - avg) * 0.1f;
    }
    adc_ordinary_software_trigger_enable(ADC2, TRUE);
    running = true;
    return avg;
}

void an_init(void)
{
    crm_adc_clock_div_set(CRM_ADC_DIV_4);           /* 96 MHz / 4 = 24 MHz, as stock */
    crm_periph_clock_enable(CRM_DMA1_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_DMA2_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_ADC1_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_ADC2_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_ADC3_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_TMR1_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_TMR5_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_DAC_PERIPH_CLOCK, TRUE);

    /* Front-end control outputs, stock reset states */
    out_pins(GPIOB, GPIO_PINS_1 | GPIO_PINS_2);
    out_pins(GPIOC, GPIO_PINS_2 | GPIO_PINS_3 | GPIO_PINS_8 | GPIO_PINS_9);
    out_pins(GPIOE, GPIO_PINS_3 | GPIO_PINS_4 | GPIO_PINS_5 | GPIO_PINS_6);
    gpio_bits_reset(GPIOC, GPIO_PINS_2 | GPIO_PINS_3);          /* LCR mode */
    gpio_bits_set(GPIOE, GPIO_PINS_3 | GPIO_PINS_6);            /* PGA CS idle */
    gpio_bits_reset(GPIOE, GPIO_PINS_4 | GPIO_PINS_5);

    /* Analog inputs/outputs: PA0..PA5, PC0..PC1 (stock) */
    analog_pins(GPIOA, GPIO_PINS_0 | GPIO_PINS_1 | GPIO_PINS_2 | GPIO_PINS_3 | GPIO_PINS_4 | GPIO_PINS_5);
    analog_pins(GPIOC, GPIO_PINS_0 | GPIO_PINS_1);

    an_set_pga(1, 0);
    an_set_step(0);

    /* DAC1/DAC2: TMR5 trigger, no wave generation, output buffer on (as stock) */
    dac_trigger_select(DAC1_SELECT, DAC_TMR5_TRGOUT_EVENT);
    dac_trigger_select(DAC2_SELECT, DAC_TMR5_TRGOUT_EVENT);
    dac_trigger_enable(DAC1_SELECT, TRUE);
    dac_trigger_enable(DAC2_SELECT, TRUE);
    dac_wave_generate(DAC1_SELECT, DAC_WAVE_GENERATE_NONE);
    dac_wave_generate(DAC2_SELECT, DAC_WAVE_GENERATE_NONE);
    dac_output_buffer_enable(DAC1_SELECT, TRUE);
    dac_output_buffer_enable(DAC2_SELECT, TRUE);
    dac_dma_enable(DAC1_SELECT, TRUE);
    dac_enable(DAC1_SELECT, TRUE);
    dac_enable(DAC2_SELECT, TRUE);

    /* ADC1 ch2 (PA2) = voltage, ADC3 ch1 (PA1) = current; DMA one-shot frames */
    adc_combine_mode_select(ADC_INDEPENDENT_MODE);
    adc_dma_setup(DMA1_CHANNEL1, (uint32_t)&ADC1->odt);
    adc_dma_setup(DMA2_CHANNEL5, (uint32_t)&ADC3->odt);
    adc_setup(ADC1, ADC_CHANNEL_2);
    adc_setup(ADC3, ADC_CHANNEL_1);

    /* ADC2 ch3 (PA3): meter supply, software triggered, slow sampling */
    adc_base_config_type b;
    adc_base_default_para_init(&b);
    b.ordinary_channel_length = 1;
    adc_base_config(ADC2, &b);
    adc_ordinary_channel_set(ADC2, ADC_CHANNEL_3, 1, ADC_SAMPLETIME_239_5);
    adc_ordinary_conversion_trigger_set(ADC2, ADC12_ORDINARY_TRIG_SOFTWARE, TRUE);
    adc_enable(ADC2, TRUE);
    adc_calibration_init(ADC2);
    while (adc_calibration_init_status_get(ADC2)) { }
    adc_calibration_start(ADC2);
    while (adc_calibration_status_get(ADC2)) { }

    nvic_irq_enable(DMA2_Channel3_IRQn, 1, 0);
}
