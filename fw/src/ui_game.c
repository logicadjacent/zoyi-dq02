#include "ui.h"
#include "game.h"
#include "hal.h"
#include <math.h>

static game_t s_g;
static uint32_t s_last;

void game_start(void)
{
    game_init(&s_g, millis() * 2654435761u + 12345u);
    s_last = millis();
}

static void draw_game(void)
{
    static const uint8_t col[] = { C_RED, C_ORANGE, C_YELLOW, C_GREEN, C_CYAN, C_BLUE, C_VIOLET, C_PINK };
    game_t *g = &s_g;
    for (int k = 0; k < 3 && millis() - s_last >= 40; k++) { s_last += 40; game_tick(g); }
    if (millis() - s_last > 200) s_last = millis();
    gfx_clear(C_BLACK);
    if (g->st == GS_DROP || g->st == GS_CHARGE) {
        const float c = g->charge;
        const int sh = c > 0.7f ? (int)(sinf((float)g->t * 1.9f) * (c - 0.7f) * 14) : 0;      /* shakes when full */
        const int w = 46 + (int)(c * 26), h = 80 + (int)(c * 18), x = 160 - w / 2 + sh, y = 120 - h / 2 + (int)g->y;
        for (int r = 3; r > 0 && c > 0.3f; r--) gfx_frame(x - r * 4, y - r * 4, w + r * 8, h + r * 8, c > 0.8f ? (g->t & 2 ? C_WHITE : C_YELLOW) : C_GRAPH);
        gfx_rect(x + w / 2 - 12, y + h, 3, 34, C_SILVER);
        gfx_rect(x + w / 2 + 9, y + h, 3, 34, C_SILVER);
        gfx_rect(x, y, w, h, col[g->color]);
        gfx_rect(x + w - 10, y, 7, h, C_PANEL);
        for (int k = 0; k < 4; k++) gfx_rect(x + w - 9, y + 8 + k * h / 4, 5, 2, C_WHITE);
        gfx_rect(x, y, w, 5, C_SILVER);
        gfx_rect(x + w / 2 - 1, y, 2, 5, C_DIM);
        gfx_disc(x + w / 3 - 2, y + h / 3, 3, C_BLACK);             /* a worried face */
        gfx_disc(x + w * 2 / 3 - 8, y + h / 3, 3, C_BLACK);
        if (c > 0.75f) gfx_disc(x + w / 2 - 5, y + h * 3 / 5, 5 + (g->t & 1), C_BLACK);
        else gfx_rect(x + w / 2 - 12, y + h * 3 / 5, 14, 3, C_BLACK);
        /* charge bar */
        for (int k = 0; k < 20; k++) if ((float)k < c * 20) gfx_rect(300, 214 - k * 9, 14, 7, col[7 - k * 8 / 20]);
        gfx_frame(298, 36, 18, 188, C_DIM);
    }
    for (int i = 0; i < GP; i++) {
        const spark_t *s = &g->p[i];
        if (s->life <= 0) continue;
        if (s->smoke) gfx_disc((int)s->x, (int)s->y, s->size * (s->life > 20 ? 20 : s->life) / 20, s->color);
        else gfx_rect((int)s->x, (int)s->y, s->size + 1, s->size + 1, s->color);
    }
    gfx_printf(6, 4, &font_8x16, C_GREY, "Score %lu", (unsigned long)g->score);
    gfx_printf(130, 4, &font_8x16, C_DIM, "Best %lu", (unsigned long)g->best);
    if (g->combo > 1) gfx_printf(236, 4, &font_8x16, C_PINK, "x%d", g->combo);
    if (g->st >= GS_SHOW) gfx_textc(160, 40, g->word, &font_16x32, col[(g->t / 3) & 7]);
    gfx_text(6, 222, "any key: discharge   SETUP: exit", &font_8x16, C_DIM);
}

static void key_game(const key_event_t *ev)
{
    if (ev->type != KEV_SHORT) return;
    if (ev->keys == KEY_SETUP) ui_show(&scr_main);
    else game_press(&s_g);
}

static void poll_game(void) { }
const screen_t scr_game = { draw_game, key_game, 40, poll_game, false };
