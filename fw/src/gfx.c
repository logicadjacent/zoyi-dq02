#include "gfx.h"
#include "gen/icons.h"
#include "gen/images.h"
#include "hal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

uint16_t gfx_palette[256] = {
    [C_BLACK] = 0, [C_WHITE] = RGB(255, 255, 255), [C_GREY] = RGB(150, 150, 150), [C_DIM] = RGB(90, 90, 90),
    [C_CYAN] = RGB(0, 200, 255), [C_YELLOW] = RGB(255, 220, 0), [C_GREEN] = RGB(40, 220, 40),
    [C_RED] = RGB(255, 60, 60), [C_ORANGE] = RGB(255, 140, 0), [C_PANEL] = RGB(28, 32, 40),
    [C_SEL] = RGB(0, 70, 110), [C_GRAPH] = RGB(0, 72, 72),
    [C_BROWN] = RGB(130, 70, 20), [C_BLUE] = RGB(50, 90, 255), [C_VIOLET] = RGB(170, 80, 220),
    [C_GOLD] = RGB(205, 160, 50), [C_SILVER] = RGB(190, 190, 200),
    [C_STALE] = RGB(105, 105, 115), [C_POP] = RGB(20, 40, 64), [C_PINK] = RGB(255, 90, 170),
};
int gfx_palette_n = C_FIXED;

uint8_t gfx_fb[GFX_H][GFX_W] __attribute__((aligned(4)));
static uint32_t s_hash[GFX_H];
static bool s_all = true;

/* ---- remote screen ---- */
#define MIR_MAX 9000
#define MIR_PERIOD 70
static char s_mir[MIR_MAX];
static uint32_t s_mn, s_mhash, s_msent, s_mkeep;
static bool s_mon, s_mfull, s_mready, s_mhead;
static int s_depth;                         /* >0 inside another drawing call */
static int s_cx0, s_cy0, s_cx1 = GFX_W, s_cy1 = GFX_H;     /* clip rectangle, end exclusive */

static void op(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void op(const char *fmt, ...)
{
    if (!s_mon || s_depth || s_mfull) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(s_mir + s_mn, MIR_MAX - s_mn, fmt, ap);
    va_end(ap);
    if (n < 0 || (uint32_t)n + 8 >= MIR_MAX - s_mn) { s_mfull = true; return; }     /* keep what fits */
    s_mn += (uint32_t)n;
}

/* y values as two hex digits each */
static void op_ys(const uint8_t *y, int n)
{
    static const char hx[] = "0123456789ABCDEF";
    if (!s_mon || s_depth || s_mfull) return;
    if (s_mn + 2 * (uint32_t)n + 10 >= MIR_MAX) { s_mfull = true; return; }
    for (int i = 0; i < n; i++) { s_mir[s_mn++] = hx[y[i] >> 4]; s_mir[s_mn++] = hx[y[i] & 15]; }
    s_mir[s_mn++] = '\n';
}

void gfx_mirror(bool on)
{
    s_mkeep = millis();
    if (on == s_mon) return;
    s_mon = on;
    s_mready = false;
    s_mn = 0;
    s_mhash = 0;
    s_mhead = on;
}

void gfx_mirror_poll(void)
{
    if (!s_mon) return;
    const uint32_t now = millis();
    if (now - s_mkeep > 5000) { gfx_mirror(false); return; }
    if (!s_mready || now - s_msent < MIR_PERIOD) return;
    s_mready = false;
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < s_mn; i++) h = (h ^ (uint8_t)s_mir[i]) * 16777619u;
    if (h == s_mhash) return;
    s_msent = now;
    char l[16 + C_FIXED * 5];
    if (s_mhead) {
        int n = snprintf(l, sizeof l, "@P");
        for (int i = 0; i < C_FIXED; i++) n += snprintf(l + n, sizeof l - (size_t)n, " %04X", gfx_palette[i]);
        n += snprintf(l + n, sizeof l - (size_t)n, "\n");
        if (!gfx_mirror_write(l, (uint32_t)n)) { gfx_mirror(false); return; }
        s_mhead = false;
    }
    /* a host that stops reading must not stall the meter: give up at the first timeout */
    if (!gfx_mirror_write("@B\n", 3) || !gfx_mirror_write(s_mir, s_mn) || !gfx_mirror_write("@E\n", 3)) { gfx_mirror(false); return; }
    s_mhash = h;
}

void gfx_mirror_restart(uint8_t c)
{
    s_mn = 0;
    s_mfull = s_mready = false;
    op("@C %d\n", c);
}

void gfx_clear(uint8_t c)
{
    static bool init;
    if (!init) { init = true; memcpy(&gfx_palette[C_IMG], img_palette, sizeof img_palette); }
    s_cx0 = s_cy0 = 0; s_cx1 = GFX_W; s_cy1 = GFX_H;
    memset(gfx_fb, c, sizeof gfx_fb);
    s_mn = 0;
    s_mfull = s_mready = false;
    op("@C %d\n", c);
}


void gfx_clip(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) { x = y = 0; w = GFX_W; h = GFX_H; }
    s_cx0 = x < 0 ? 0 : x; s_cy0 = y < 0 ? 0 : y;
    s_cx1 = x + w > GFX_W ? GFX_W : x + w; s_cy1 = y + h > GFX_H ? GFX_H : y + h;
    if (x == 0 && y == 0 && w == GFX_W && h == GFX_H) op("@X 0 0 0 0\n");
    else op("@X %d %d %d %d\n", x, y, w, h);
}

static inline bool inclip(int x, int y) { return x >= s_cx0 && x < s_cx1 && y >= s_cy0 && y < s_cy1; }

void gfx_pixel(int x, int y, uint8_t c)
{
    if (!inclip(x, y)) return;
    gfx_fb[y][x] = c;
    op("@R %d %d 1 1 %d\n", x, y, c);
}

void gfx_rect(int x, int y, int w, int h, uint8_t c)
{
    op("@R %d %d %d %d %d\n", x, y, w, h, c);
    if (x < s_cx0) { w -= s_cx0 - x; x = s_cx0; }
    if (y < s_cy0) { h -= s_cy0 - y; y = s_cy0; }
    if (x + w > s_cx1) w = s_cx1 - x;
    if (y + h > s_cy1) h = s_cy1 - y;
    if (w <= 0 || h <= 0) return;
    for (; h > 0; h--, y++) memset(&gfx_fb[y][x], c, (size_t)w);
}

void gfx_frame(int x, int y, int w, int h, uint8_t c)
{
    op("@F %d %d %d %d %d\n", x, y, w, h, c);
    s_depth++;
    gfx_rect(x, y, w, 1, c);
    gfx_rect(x, y + h - 1, w, 1, c);
    gfx_rect(x, y, 1, h, c);
    gfx_rect(x + w - 1, y, 1, h, c);
    s_depth--;
}

void gfx_vline(int x, int y0, int y1, uint8_t c)
{
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    gfx_rect(x, y0, 1, y1 - y0 + 1, c);
}

static uint32_t next_cp(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = *p++;
    int n = c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (n) c &= n == 2 ? 0x0F : 0x1F;
    while (n-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
    *s = (const char *)p;
    return c;
}

static int find(const font_t *f, uint32_t cp)
{
    int lo = 0, hi = f->count - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (f->cp[m] == cp) return m;
        if (f->cp[m] < cp) lo = m + 1; else hi = m - 1;
    }
    return cp == '?' ? 0 : find(f, '?');
}

int gfx_width(const char *s, const font_t *f)
{
    int w = 0;
    while (*s) w += f->adv[find(f, next_cp(&s))];
    return w;
}

/* Antialiased edges: one palette entry per (colour, background, level), made on first use.
 * Backgrounds are a handful of plain colours, so a few dozen entries are enough. */
static uint8_t s_blend[C_COUNT][C_COUNT][2];

static uint8_t mix(uint8_t fg, uint8_t bg, int level)
{
    if (level >= 3) return fg;
    if (bg >= C_COUNT || fg >= C_COUNT) return level >= 2 ? fg : bg;       /* on top of another edge */
    uint8_t *e = &s_blend[fg][bg][level - 1];
    if (*e) return *e;
    if (fg == bg) return *e = fg;
    if (gfx_palette_n > 255) return level >= 2 ? fg : bg;
    const unsigned a = gfx_palette[fg], d = gfx_palette[bg], wf = level == 1 ? 85 : 170, wb = 255 - wf;
    const unsigned r = ((a >> 11) * wf + (d >> 11) * wb) / 255;
    const unsigned g = ((a >> 5 & 63) * wf + (d >> 5 & 63) * wb) / 255;
    const unsigned bl = ((a & 31) * wf + (d & 31) * wb) / 255;
    gfx_palette[gfx_palette_n] = (uint16_t)(r << 11 | g << 5 | bl);
    return *e = (uint8_t)gfx_palette_n++;
}

static void blit(int x, int y, int w, int h, const uint8_t *g, uint8_t c)
{
    const int bpr = (w + 3) / 4;
    for (int r = 0; r < h; r++, g += bpr) {
        if (y + r < s_cy0 || y + r >= s_cy1) continue;
        for (int k = 0; k < w; k++) {
            const int lv = g[k >> 2] >> (6 - 2 * (k & 3)) & 3;
            if (lv && x + k >= s_cx0 && x + k < s_cx1) {
                uint8_t *p = &gfx_fb[y + r][x + k];
                *p = mix(c, *p, lv);
            }
        }
    }
}

void gfx_icon(int x, int y, int icon, uint8_t c)
{
    op("@I %d %d %d %d\n", x, y, icon, c);
    blit(x, y, ICON_N, ICON_N, icon_data[icon], c);
}

int gfx_text(int x, int y, const char *s, const font_t *f, uint8_t c)
{
    if (*s) op("@T %d %d %d %d %s\n", x, y, f == &font_8x16 ? 0 : f == &font_12x24 ? 1 : f == &font_16x32 ? 2 : 3, c, s);
    while (*s) {
        const int i = find(f, next_cp(&s));
        blit(x, y, f->adv[i], f->h, f->data + f->off[i], c);
        x += f->adv[i];
    }
    return x;
}

void gfx_line(int x0, int y0, int x1, int y1, uint8_t c)
{
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int e = dx - dy;
    op("@L %d %d %d %d %d\n", x0, y0, x1, y1, c);
    s_depth++;
    for (;;) {
        gfx_pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1) { s_depth--; return; }
        const int e2 = 2 * e;
        if (e2 > -dy) { e -= dy; x0 += sx; }
        if (e2 < dx) { e += dx; y0 += sy; }
    }
}

void gfx_trace(int x0, const uint8_t *y, int n, uint8_t c, bool thick)
{
    op("@G %d %d %d ", x0, c, thick);
    op_ys(y, n);
    s_depth++;
    int py = -1;
    for (int i = 0; i < n; i++) {
        if (y[i] == GFX_GAP) { py = -1; continue; }
        gfx_vline(x0 + i, py < 0 ? y[i] : py, y[i], c);
        if (thick) gfx_pixel(x0 + i, y[i] - 1, c);
        py = y[i];
    }
    s_depth--;
}

void gfx_bars(int x0, const uint8_t *y, int n, int base, uint8_t c, uint8_t top)
{
    op("@H %d %d %d %d ", x0, base, c, top);
    op_ys(y, n);
    s_depth++;
    for (int i = 0; i < n; i++) {
        gfx_vline(x0 + i, y[i], base, c);
        gfx_pixel(x0 + i, y[i], top);
    }
    s_depth--;
}

void gfx_cells(int x, int y, int cw, int ch, int cols, int rows, const uint8_t *idx, const uint8_t ramp[16])
{
    static const char hx[] = "0123456789ABCDEF";
    op("@W %d %d %d %d %d %d ", x, y, cw, ch, cols, rows);
    if (s_mon && !s_depth && !s_mfull) {        /* the ramp as 16 two-digit indices, then one digit per cell */
        if (s_mn + 32 + (uint32_t)(cols * rows) + 4 >= MIR_MAX) s_mfull = true;
        else {
            for (int i = 0; i < 16; i++) { s_mir[s_mn++] = hx[ramp[i] >> 4]; s_mir[s_mn++] = hx[ramp[i] & 15]; }
            s_mir[s_mn++] = ' ';
            for (int i = 0; i < cols * rows; i++) s_mir[s_mn++] = hx[idx[i] & 15];
            s_mir[s_mn++] = '\n';
        }
    }
    s_depth++;
    for (int r = 0; r < rows; r++)
        for (int k = 0; k < cols;) {            /* a run of one colour is one rectangle */
            const uint8_t c = ramp[idx[r * cols + k] & 15];
            int e = k + 1;
            while (e < cols && ramp[idx[r * cols + e] & 15] == c) e++;
            gfx_rect(x + k * cw, y + r * ch, (e - k) * cw, ch, c);
            k = e;
        }
    s_depth--;
}

void gfx_disc(int x, int y, int r, uint8_t c)
{
    op("@D %d %d %d %d\n", x, y, r, c);
    s_depth++;
    for (int d = -r; d <= r; d++) {
        int w = 0;
        while (w * w + d * d <= r * r) w++;
        gfx_rect(x - w + 1, y + d, 2 * w - 1, 1, c);
    }
    s_depth--;
}

void gfx_bitmap(int x, int y, int w, int h, int sc, const uint8_t *bits, uint8_t c)
{
    static const char hx[] = "0123456789ABCDEF";
    op("@K %d %d %d %d %d %d ", x, y, w, h, sc, c);
    const int nb = (w * h + 7) / 8;
    if (s_mon && !s_depth && !s_mfull) {
        if (s_mn + 2 * (uint32_t)nb + 4 >= MIR_MAX) s_mfull = true;
        else { for (int i = 0; i < nb; i++) { s_mir[s_mn++] = hx[bits[i] >> 4]; s_mir[s_mn++] = hx[bits[i] & 15]; } s_mir[s_mn++] = '\n'; }
    }
    s_depth++;
    for (int r = 0; r < h; r++)
        for (int k = 0; k < w; k++) {
            const int i = r * w + k;
            if (bits[i >> 3] & (0x80 >> (i & 7))) gfx_rect(x + k * sc, y + r * sc, sc, sc, c);
        }
    s_depth--;
}

void gfx_image(int x, int y, int id)
{
    if (id < 0 || id >= IMG_COUNT) return;
    op("@M %d %d %d\n", x, y, id);
    const img_t *m = &img_data[id];
    for (int r = 0; r < m->h; r++)
        for (int k = 0; k < m->w; k++) {
            const uint8_t v = m->px[r * m->w + k];
            if (v != IMG_CLEAR && inclip(x + k, y + r)) gfx_fb[y + r][x + k] = (uint8_t)(m->base + v);
        }
}

int gfx_textr(int xr, int y, const char *s, const font_t *f, uint8_t c) { return gfx_text(xr - gfx_width(s, f), y, s, f, c); }
int gfx_textc(int xc, int y, const char *s, const font_t *f, uint8_t c) { return gfx_text(xc - gfx_width(s, f) / 2, y, s, f, c); }

int gfx_printf(int x, int y, const font_t *f, uint8_t c, const char *fmt, ...)
{
    char buf[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return gfx_text(x, y, buf, f, c);
}

void gfx_invalidate(void) { s_all = true; }

/* Photo palette: a 6x6x5 colour cube in the entries after the fixed ones. Edge blending stops
 * (no free entries); the old blends are forgotten. */
void gfx_photo(bool on)
{
    memset(s_blend, 0, sizeof s_blend);
    if (on) {
        int k = C_FIXED;
        for (int r = 0; r < 6; r++) for (int g = 0; g < 6; g++) for (int b = 0; b < 5; b++)
            gfx_palette[k++] = RGB(r * 51, g * 51, b * 255 / 4);
        gfx_palette_n = 256;
    } else gfx_palette_n = C_FIXED;
    s_all = true;
}

uint8_t gfx_photo_index(int r, int g, int b, int x, int y)
{
    static const uint8_t bay[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    const int t = bay[y & 3][x & 3];                        /* ordered dither */
    int R = (r * 5 * 16 + t * 255) / (255 * 16), G = (g * 5 * 16 + t * 255) / (255 * 16), B = (b * 4 * 16 + t * 255) / (255 * 16);
    R = R > 5 ? 5 : R; G = G > 5 ? 5 : G; B = B > 4 ? 4 : B;
    return (uint8_t)(C_FIXED + (R * 6 + G) * 5 + B);
}

static uint32_t row_hash(int y)
{
    const uint32_t *p = (const uint32_t *)(const void *)gfx_fb[y];
    uint32_t h = 2166136261u;
    for (int i = 0; i < GFX_W / 4; i++) { h = (h ^ p[i]) * 16777619u; h = h << 13 | h >> 19; }
    return h;
}

void gfx_flush(void)
{
    s_mready = s_mon && s_mn;
    int start = -1;
    for (int y = 0; y <= GFX_H; y++) {
        bool dirty = false;
        if (y < GFX_H) {
            uint32_t h = row_hash(y);
            dirty = s_all || h != s_hash[y];
            s_hash[y] = h;
        }
        if (dirty && start < 0) start = y;
        if (!dirty && start >= 0) { gfx_panel_row(start, y - start, gfx_fb[start]); start = -1; }
    }
    s_all = false;
}
