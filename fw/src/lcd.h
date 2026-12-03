/* ST7789 320x240 TFT on a 16-bit 8080 bus, bit-banged on the XMC pins (as stock).
 * D0-D1=PD14-15, D2-D3=PD0-1, D4-D12=PE7-15, D13-D15=PD8-10,
 * WR=PD5, RD=PD4, CS=PD7, RS=PD13, RESET=PB10. */
#ifndef LCD_DRV_H
#define LCD_DRV_H

#include <stdint.h>

#define LCD_W 320
#define LCD_H 240

#ifndef LCD_POWERUP_DELAY_MS
#define LCD_POWERUP_DELAY_MS 300
#endif

void lcd_init(void);
uint32_t lcd_read_id(void);
uint32_t lcd_bus_selftest(void);
void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
void lcd_push_color(uint16_t color, uint32_t count);
void lcd_push_pixels(const uint16_t *px, uint32_t count);
void lcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);

#endif
