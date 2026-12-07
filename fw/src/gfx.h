/* 320x240 indexed framebuffer, text and simple drawing. UTF-8 strings. */
#ifndef GFX_LIB_H
#define GFX_LIB_H
#include <stdint.h>
#include <stdbool.h>

#define GFX_W 320
#define GFX_H 240

typedef struct {
    uint8_t w, h;                       /* w = 0: proportional */
    uint16_t count;
    const uint16_t *cp;                 /* sorted code points */
    const uint8_t *adv;
    const uint16_t *off;
    const uint8_t *data;
} font_t;
extern const font_t font_8x16, font_12x24, font_16x32, font_big;

/* palette indices */
enum { C_BLACK, C_WHITE, C_GREY, C_DIM, C_CYAN, C_YELLOW, C_GREEN, C_RED, C_ORANGE, C_PANEL, C_SEL, C_GRAPH,
       C_BROWN, C_BLUE, C_VIOLET, C_GOLD, C_SILVER, C_STALE, C_POP, C_PINK, C_COUNT };
/* C_COUNT..C_FIXED-1: colours of the built-in pictures (gen/images.h).
 * C_FIXED.. up to 255: blended edge colours, allocated on demand for antialiasing. */
#define C_IMG C_COUNT
#define C_FIXED (C_IMG + 48)
extern uint16_t gfx_palette[256];               /* RGB565 */
extern int gfx_palette_n;
extern uint8_t gfx_fb[GFX_H][GFX_W];

void gfx_clear(uint8_t c);
void gfx_rect(int x, int y, int w, int h, uint8_t c);
void gfx_frame(int x, int y, int w, int h, uint8_t c);
void gfx_pixel(int x, int y, uint8_t c);
void gfx_vline(int x, int y0, int y1, uint8_t c);
int gfx_text(int x, int y, const char *s, const font_t *f, uint8_t c);      /* transparent; returns end x */
int gfx_textr(int xr, int y, const char *s, const font_t *f, uint8_t c);    /* right-aligned */
int gfx_textc(int xc, int y, const char *s, const font_t *f, uint8_t c);    /* centred */
int gfx_printf(int x, int y, const font_t *f, uint8_t c, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
int gfx_width(const char *s, const font_t *f);
void gfx_icon(int x, int y, int icon, uint8_t c);
void gfx_line(int x0, int y0, int x1, int y1, uint8_t c);
void gfx_disc(int x, int y, int r, uint8_t c);
void gfx_clip(int x, int y, int w, int h);      /* w or h <= 0: whole screen; gfx_clear resets it */
/* 1-bit picture, row-major, MSB first; each set bit is an sc x sc square */
void gfx_bitmap(int x, int y, int w, int h, int sc, const uint8_t *bits, uint8_t c);
void gfx_image(int x, int y, int id);           /* built-in picture (gen/images.h) */
void gfx_photo(bool on);                        /* colour cube for pictures (SSTV); no edge blending */
uint8_t gfx_photo_index(int r, int g, int b, int x, int y);   /* dithered */
#define GFX_GAP 255
void gfx_trace(int x0, const uint8_t *y, int n, uint8_t c, bool thick);  /* joined columns; GFX_GAP breaks */
void gfx_bars(int x0, const uint8_t *y, int n, int base, uint8_t c, uint8_t top);
/* cols x rows cells of cw x ch pixels, row-major; each cell an index (0..15) into ramp (a waterfall) */
void gfx_cells(int x, int y, int cw, int ch, int cols, int rows, const uint8_t *idx, const uint8_t ramp[16]);

/* Remote screen: while enabled, the drawing calls of each new frame are sent as text lines
 * "@..." (docs/scpi.md). Needs a keep-alive: gfx_mirror(true) at least every 5 s. */
void gfx_mirror(bool on);
void gfx_mirror_poll(void);
void gfx_mirror_restart(uint8_t c);     /* a frame drawn without gfx_clear: start the remote's copy over */
bool gfx_mirror_write(const char *s, uint32_t n);       /* main.c / host */

void gfx_flush(void);                   /* push changed rows to the panel */
void gfx_invalidate(void);              /* next flush pushes everything */
/* implemented by the panel driver (or the host) */
void gfx_panel_row(int y, int rows, const uint8_t *fb);
#endif
