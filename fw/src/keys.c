#include "keys.h"
#include "at32f403a_407.h"
#include <string.h>

typedef struct { gpio_type *port; uint16_t pin; uint8_t active_high; } key_pin_t;

static const key_pin_t k_pins[KEY_COUNT] = {
    { GPIOB, GPIO_PINS_13, 0 }, /* POWER */
    { GPIOB, GPIO_PINS_7,  1 }, /* FUNC  */
    { GPIOC, GPIO_PINS_5,  0 }, /* HOLD  */
    { GPIOC, GPIO_PINS_4,  0 }, /* REL   */
    { GPIOB, GPIO_PINS_15, 0 }, /* FREQ  */
    { GPIOB, GPIO_PINS_14, 0 }, /* LEVEL */
    { GPIOA, GPIO_PINS_8,  0 }, /* SPEED */
    { GPIOA, GPIO_PINS_10, 0 }, /* XDQ   */
    { GPIOB, GPIO_PINS_0,  0 }, /* LEFT  */
    { GPIOC, GPIO_PINS_7,  0 }, /* RIGHT */
    { GPIOC, GPIO_PINS_6,  0 }, /* SETUP */
    { GPIOA, GPIO_PINS_6,  0 }, /* UP    */
    { GPIOA, GPIO_PINS_7,  0 }, /* DOWN  */
};

static const char *const k_names[KEY_COUNT] = {
    "POWER", "FUNC", "HOLD", "REL/TOL", "FREQ", "LEVEL", "SPEED",
    "X/D/Q", "LEFT", "RIGHT", "SETUP", "UP", "DOWN",
};

#define LONG_TICKS     100   /* 1 s, as stock */
#define DEBOUNCE_TICKS 4     /* stock accepts a release after >3 ticks */
#define QLEN 8

static volatile uint16_t s_raw, s_prev;
static volatile uint32_t s_held_ticks;
static volatile uint8_t s_stage;         /* 1 = LONG sent */
static volatile uint16_t s_held_mask;
static key_event_t s_q[QLEN];
static volatile uint8_t s_qh, s_qt;

static void push(key_event_type_t t, uint16_t k)
{
    uint8_t n = (s_qh + 1) % QLEN;
    if (n == s_qt) return;
    s_q[s_qh].type = t; s_q[s_qh].keys = k;
    s_qh = n;
}

void keys_init(void)
{
    gpio_init_type g;
    gpio_default_para_init(&g);
    g.gpio_mode = GPIO_MODE_INPUT;
    for (int i = 0; i < KEY_COUNT; i++) {
        g.gpio_pins = k_pins[i].pin;
        g.gpio_pull = k_pins[i].active_high ? GPIO_PULL_NONE : GPIO_PULL_UP;  /* as stock */
        gpio_init(k_pins[i].port, &g);
    }
    /* PB4/PB5: hardware variant straps, pulled up (stock reads them for the splash screen). */
    g.gpio_pins = GPIO_PINS_4 | GPIO_PINS_5;
    g.gpio_pull = GPIO_PULL_UP;
    gpio_init(GPIOB, &g);
}

uint8_t keys_variant_straps(void)
{
    return (gpio_input_data_bit_read(GPIOB, GPIO_PINS_5) ? 2 : 0) |
           (gpio_input_data_bit_read(GPIOB, GPIO_PINS_4) ? 1 : 0);
}

static uint16_t read_keys(void)
{
    uint16_t m = 0;
    for (int i = 0; i < KEY_COUNT; i++) {
        int level = gpio_input_data_bit_read(k_pins[i].port, k_pins[i].pin) == SET;
        if (level == k_pins[i].active_high) m |= 1u << i;
    }
    return m;
}

void keys_scan_10ms(void)
{
    uint16_t now = read_keys();
    uint16_t pressed = now & ~s_prev;
    uint16_t released = s_prev & ~now;
    s_prev = now;
    s_raw = now;

    if (pressed) { s_held_ticks = 0; s_stage = 0; }
    s_held_mask |= now;
    if (now) {
        s_held_ticks++;
        if (s_held_ticks >= LONG_TICKS && s_stage == 0) { s_stage = 1; push(KEV_LONG, now); }
    }
    if (released && !now) {
        if (s_stage == 0 && s_held_ticks >= DEBOUNCE_TICKS) push(KEV_SHORT, s_held_mask);
        s_held_mask = 0;
        s_held_ticks = 0;
        s_stage = 0;
    }
}

void keys_inject(key_event_type_t t, uint16_t keys)
{
    __disable_irq();            /* the scanner pushes from the SysTick interrupt */
    push(t, keys);
    __enable_irq();
}

uint16_t keys_raw(void) { return s_raw; }

int keys_get_event(key_event_t *ev)
{
    if (s_qt == s_qh) return 0;
    *ev = s_q[s_qt];
    s_qt = (s_qt + 1) % QLEN;
    return 1;
}

const char *key_name(uint16_t key)
{
    for (int i = 0; i < KEY_COUNT; i++)
        if (key == (1u << i)) return k_names[i];
    return "?";
}
