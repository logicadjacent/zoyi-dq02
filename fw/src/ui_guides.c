#include "ui.h"
#include <stdio.h>

static void key_back(const key_event_t *ev)
{
    if (ev->type == KEV_SHORT) ui_show(&scr_main);
}

static void draw_bands(void)
{
    static const struct { const char *n; uint8_t c; const char *mul, *tol; } t[] = {
        { "Black", C_BLACK, "x1", "" },       { "Brown", C_BROWN, "x10", "1%" },   { "Red", C_RED, "x100", "2%" },
        { "Orange", C_ORANGE, "x1k", "" },    { "Yellow", C_YELLOW, "x10k", "" },  { "Green", C_GREEN, "x100k", "0.5%" },
        { "Blue", C_BLUE, "x1M", "0.25%" },   { "Violet", C_VIOLET, "x10M", "0.1%" },
        { "Grey", C_GREY, "x100M", "0.05%" }, { "White", C_WHITE, "x1G", "" },
        { "Gold", C_GOLD, "x0.1", "5%" },     { "Silver", C_SILVER, "x0.01", "10%" },
    };
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 22, C_PANEL);
    gfx_text(6, 3, "Colour   Digit   Multiplier   Tolerance", &font_8x16, C_CYAN);
    for (int i = 0; i < 12; i++) {
        const int y = 24 + i * 16;
        gfx_rect(4, y + 1, 22, 14, t[i].c);
        gfx_frame(4, y + 1, 22, 14, C_DIM);
        gfx_text(32, y, t[i].n, &font_8x16, C_WHITE);
        if (i < 10) gfx_printf(96, y, &font_8x16, C_WHITE, "%d", i);
        gfx_text(142, y, t[i].mul, &font_8x16, C_YELLOW);
        if (t[i].tol[0]) gfx_printf(246, y, &font_8x16, C_GREEN, "±%s", t[i].tol);
    }
    gfx_text(4, 220, "4 bands: 2 digits   5 bands: 3 digits", &font_8x16, C_GREY);
}

static void draw_batt(void)
{
    static const struct { const char *n, *r; } t[] = {
        { "18650 Li-ion", "20-90 mΩ" }, { "Li-polymer", "10-50 mΩ" }, { "LiPo, high rate", "1-5 mΩ" },
        { "LiFePO4", "10-30 mΩ" }, { "NiMH AA/AAA", "50-200 mΩ" }, { "NiMH high capacity", "20-100 mΩ" },
        { "NiCd AA/AAA", "50-150 mΩ" }, { "Alkaline AA/AAA", "100-300 mΩ" }, { "Zinc-carbon AA/AAA", "200-600 mΩ" },
        { "Lead-acid starter", "2-5 mΩ" }, { "Lead-acid deep cycle", "5-20 mΩ" }, { "VRLA", "2-10 mΩ" },
        { "Supercapacitor", "0.1-10 mΩ" },
    };
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 20, C_PANEL);
    gfx_text(6, 2, "Healthy internal resistance", &font_8x16, C_CYAN);
    for (int i = 0; i < 13; i++) {
        gfx_text(8, 22 + i * 16, t[i].n, &font_8x16, C_WHITE);
        gfx_textr(312, 22 + i * 16, t[i].r, &font_8x16, C_YELLOW);
    }
}

const screen_t scr_guide_r = { draw_bands, key_back, 0, 0, true };
const screen_t scr_guide_b = { draw_batt, key_back, 0, 0, true };
