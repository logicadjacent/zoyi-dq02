#include "lcd.h"
#include "board.h"
#include "gfx.h"

#define PD_ODT   (GPIOD->odt)
#define PE_ODT   (GPIOE->odt)
#define PD_SET(m) (GPIOD->scr = (m))
#define PD_CLR(m) (GPIOD->clr = (m))

#define WR  GPIO_PINS_5
#define RD  GPIO_PINS_4
#define CS  GPIO_PINS_7
#define RS  GPIO_PINS_13

static inline void bus_put(uint16_t v)
{
    PD_ODT = ((v >> 5) & 0x0700) | (PD_ODT & 0x38FC) | ((uint32_t)(v & 3) << 14) | ((v & 0xF) >> 2);
    PE_ODT = ((uint32_t)(v & 0x1FF0) << 3) | (PE_ODT & 0x7F);
}

/* ST7789 8080 timing: WR low >= 15 ns, write cycle >= 66 ns. GPIO sits on APB2 (96 MHz);
 * read back the port after each edge so the strobe really reaches the pin before we go on. */
static inline void wr_pulse(void)
{
    PD_CLR(WR);
    (void)GPIOD->odt;
    PD_SET(WR);
    (void)GPIOD->odt;
}

static void lcd_data(uint16_t v) { bus_put(v); wr_pulse(); }

static void lcd_cmd(uint16_t c)
{
    PD_CLR(RS);
    bus_put(c);
    wr_pulse();
    PD_SET(RS);
}

static void bus_gpio_init(void)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_mode = GPIO_MODE_OUTPUT;
    g.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    g.gpio_pull = GPIO_PULL_NONE;
    g.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    g.gpio_pins = GPIO_PINS_4 | GPIO_PINS_5 | GPIO_PINS_7 | GPIO_PINS_13;           /* RD WR CS RS */
    gpio_init(GPIOD, &g);
    g.gpio_pins = GPIO_PINS_0 | GPIO_PINS_1 | GPIO_PINS_8 | GPIO_PINS_9 | GPIO_PINS_10 |
                  GPIO_PINS_14 | GPIO_PINS_15;                                       /* data */
    gpio_init(GPIOD, &g);
    g.gpio_pins = 0xFF80;                                                             /* PE7..PE15 */
    gpio_init(GPIOE, &g);
    g.gpio_pins = GPIO_PINS_10;                                                       /* RESET */
    gpio_init(GPIOB, &g);
    PD_CLR(CS);
    PD_SET(RD | WR | RS);
}

static const uint8_t k_init[] = {
    /* cmd, nargs, args...  (sequence copied from stock) */
    0x36, 1, 0xA0,
    0x3A, 1, 0x05,
    0xB2, 5, 0x0C, 0x0C, 0x00, 0x33, 0x33,
    0xB7, 1, 0x35,
    0xBB, 1, 0x28,
    0xC0, 1, 0x2C,
    0xC2, 1, 0x01,
    0xC3, 1, 0x0B,
    0xC4, 1, 0x20,
    0xC6, 1, 0x0F,
    0xD0, 2, 0xA4, 0xA1,
    0xE0, 14, 0xD0, 0x01, 0x08, 0x0F, 0x11, 0x2A, 0x36, 0x55, 0x44, 0x3A, 0x0B, 0x06, 0x11, 0x20,
    0xE1, 14, 0xD0, 0x02, 0x07, 0x0A, 0x0B, 0x18, 0x34, 0x43, 0x4A, 0x2B, 0x1B, 0x1C, 0x22, 0x1F,
    0x21, 0,
};

static void data_pins_mode(gpio_mode_type mode)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_mode = mode;
    g.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    g.gpio_pull = GPIO_PULL_NONE;
    g.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    g.gpio_pins = GPIO_PINS_0 | GPIO_PINS_1 | GPIO_PINS_8 | GPIO_PINS_9 | GPIO_PINS_10 |
                  GPIO_PINS_14 | GPIO_PINS_15;
    gpio_init(GPIOD, &g);
    g.gpio_pins = 0xFF80;
    gpio_init(GPIOE, &g);
}

static uint16_t bus_get(void)
{
    uint32_t d = GPIOD->idt, e = GPIOE->idt;
    return (uint16_t)(((d >> 14) & 3) | ((d & 3) << 2) | ((e >> 3) & 0x1FF0) | ((d & 0x0700) << 5));
}

/* Read the 24-bit display ID (cmd 0x04). ST7789V answers 0x858552. Returns 0 or 0xFFFFFF
 * when nothing drives the bus. */
uint32_t lcd_read_id(void)
{
    lcd_cmd(0x04);
    data_pins_mode(GPIO_MODE_INPUT);
    uint32_t id = 0;
    for (int i = 0; i < 4; i++) {          /* dummy read + 3 parameters */
        PD_CLR(RD);
        delay_us(1);
        uint16_t v = bus_get();
        PD_SET(RD);
        delay_us(1);
        if (i) id = (id << 8) | (v & 0xFF);
    }
    data_pins_mode(GPIO_MODE_OUTPUT);
    return id;
}

uint32_t lcd_bus_selftest(void)
{
    /* Drive every data line high then low and read the port input registers back.
     * Returns (readback_when_high << 16) | readback_when_low. */
    bus_put(0xFFFF);
    delay_us(2);
    uint16_t hi = bus_get();
    bus_put(0x0000);
    delay_us(2);
    uint16_t lo = bus_get();
    return ((uint32_t)hi << 16) | lo;
}

void lcd_init(void)
{
    bus_gpio_init();
    /* Stock initialises the panel only after several hundred ms of other start-up work;
     * give the panel supply time to settle, then do a spec-compliant hardware reset. */
    delay_ms(LCD_POWERUP_DELAY_MS);
    gpio_bits_set(GPIOB, GPIO_PINS_10);
    delay_ms(5);
    gpio_bits_reset(GPIOB, GPIO_PINS_10);
    delay_ms(10);
    gpio_bits_set(GPIOB, GPIO_PINS_10);
    delay_ms(120);
    lcd_cmd(0x01);                 /* software reset as well */
    delay_ms(150);
    lcd_cmd(0x11);                 /* sleep out */
    delay_ms(120);
    for (unsigned i = 0; i < sizeof k_init;) {
        uint8_t c = k_init[i++], n = k_init[i++];
        lcd_cmd(c);
        while (n--) lcd_data(k_init[i++]);
    }
    lcd_fill_rect(0, 0, LCD_W, LCD_H, 0x0000);
    lcd_cmd(0x29);                 /* display on */
}

void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    lcd_cmd(0x2A);
    lcd_data(x0 >> 8); lcd_data(x0 & 0xFF); lcd_data(x1 >> 8); lcd_data(x1 & 0xFF);
    lcd_cmd(0x2B);
    lcd_data(y0 >> 8); lcd_data(y0 & 0xFF); lcd_data(y1 >> 8); lcd_data(y1 & 0xFF);
    lcd_cmd(0x2C);
}

void lcd_push_color(uint16_t color, uint32_t count)
{
    bus_put(color);
    while (count--) wr_pulse();
}

void lcd_push_pixels(const uint16_t *px, uint32_t count)
{
    while (count--) lcd_data(*px++);
}

void lcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    if (!w || !h) return;
    lcd_set_window(x, y, x + w - 1, y + h - 1);
    lcd_push_color(color, (uint32_t)w * h);
}

/* Push whole rows of the indexed framebuffer. */
void gfx_panel_row(int y, int rows, const uint8_t *fb)
{
    lcd_set_window(0, (uint16_t)y, LCD_W - 1, (uint16_t)(y + rows - 1));
    for (int n = rows * LCD_W; n; n--) lcd_data(gfx_palette[*fb++]);
}
