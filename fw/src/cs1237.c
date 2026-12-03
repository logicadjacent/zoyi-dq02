#include "cs1237.h"
#include "board.h"

#define DIO GPIO_PINS_0
#define CLK GPIO_PINS_1

static enum { ST_WAIT_CONFIG, ST_RUN } s_state;
static uint32_t s_last;

static void dio_mode(gpio_mode_type m)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_pins = DIO;
    g.gpio_mode = m;
    g.gpio_pull = m == GPIO_MODE_INPUT ? GPIO_PULL_UP : GPIO_PULL_NONE;
    g.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    g.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    gpio_init(GPIOE, &g);
}

static int dio(void) { return gpio_input_data_bit_read(GPIOE, DIO) == SET; }

/* CLK high for more than 100 us powers the chip down, so no interrupts while it is high. */
static int clk(void)
{
    __disable_irq();
    gpio_bits_set(GPIOE, CLK);
    delay_us(2);
    int b = dio();
    gpio_bits_reset(GPIOE, CLK);
    __enable_irq();
    delay_us(2);
    return b;
}

static void send(uint32_t v, int bits)
{
    while (bits--) {
        gpio_bits_write(GPIOE, DIO, (v >> bits) & 1 ? TRUE : FALSE);
        clk();
    }
}

void cs1237_init(void)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_pins = CLK;
    g.gpio_mode = GPIO_MODE_OUTPUT;
    g.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    g.gpio_pull = GPIO_PULL_NONE;
    g.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    gpio_init(GPIOE, &g);
    gpio_bits_reset(GPIOE, CLK);
    dio_mode(GPIO_MODE_INPUT);
    s_state = ST_WAIT_CONFIG;
}

bool cs1237_poll(float *volts)
{
    if (dio()) {                                    /* not ready */
        if (s_state == ST_RUN && millis() - s_last > 2000) { s_state = ST_WAIT_CONFIG; s_last = millis(); }
        return false;
    }
    if (s_state == ST_WAIT_CONFIG) {
        /* as stock: 29 clocks, write command 0x65, one turnaround clock, config 0x40 */
        for (int i = 0; i < 29; i++) clk();
        dio_mode(GPIO_MODE_OUTPUT);
        send(0x65 << 1, 8);
        send(0x40, 8);
        dio_mode(GPIO_MODE_INPUT);
        clk();
        s_state = ST_RUN;
        s_last = millis();
        return false;
    }
    uint32_t v = 0;
    for (int i = 0; i < 24; i++) v = v << 1 | (uint32_t)clk();
    for (int i = 0; i < 3; i++) clk();
    s_last = millis();
    int32_t sv = (int32_t)(v << 8) >> 8;
    float f = (float)sv * 100.0f / 8388607.0f * 1.25f;
    if (!(f > -120.5f && f < 120.5f)) return false; /* stock drops these too */
    *volts = f;
    return true;
}
