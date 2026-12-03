#include "game.h"
#include "gfx.h"
#include <math.h>
#include <string.h>

static const uint8_t k_col[] = { C_RED, C_ORANGE, C_YELLOW, C_GREEN, C_CYAN, C_BLUE, C_VIOLET, C_PINK };
static uint32_t rnd(game_t *g) { g->rng ^= g->rng << 13; g->rng ^= g->rng >> 17; g->rng ^= g->rng << 5; return g->rng; }
static float frnd(game_t *g) { return (float)(rnd(g) & 0xFFFF) / 65535.0f; }

static void burst(game_t *g, float x, float y, int n, float speed, bool smoke)
{
    for (int i = 0; i < GP && n; i++) {
        spark_t *s = &g->p[i];
        if (s->life > 0) continue;
        const float a = frnd(g) * 6.2831853f, v = speed * (0.3f + 0.7f * frnd(g));
        *s = (spark_t){ x, y, v * cosf(a), v * sinf(a) - (smoke ? 0.8f : 1.5f), smoke ? (uint8_t)(rnd(g) & 1 ? C_GREY : C_DIM) : k_col[rnd(g) % 8],
                        (uint8_t)(smoke ? 5 + rnd(g) % 6 : 1 + rnd(g) % 3), (int8_t)(25 + rnd(g) % 40), smoke };
        n--;
    }
}

static void next(game_t *g)
{
    g->st = GS_DROP;
    g->charge = 0;
    g->y = -70;
    g->t = 0;
    g->color = (g->color + 1 + (int)(rnd(g) % 6)) % 8;
    g->rate = 0.0085f + 0.004f * frnd(g);       /* about 3-5 s to the limit */
    g->word = "";
}

void game_init(game_t *g, uint32_t seed)
{
    const uint32_t best = g->best;
    memset(g, 0, sizeof *g);
    g->best = best;
    g->rng = seed ? seed : 1;
    next(g);
}

void game_press(game_t *g)
{
    if (g->st != GS_CHARGE) return;
    const float c = g->charge;
    g->combo = c > 0.75f ? g->combo + 1 : 0;
    const uint32_t pts = (uint32_t)(c * c * c * 100) * (uint32_t)(1 + (g->combo > 4 ? 4 : g->combo));
    g->score += pts;
    if (g->score > g->best) g->best = g->score;
    g->word = c > 0.96f ? "PERFECT!" : c > 0.85f ? "WOW!" : c > 0.65f ? "Nice" : c > 0.35f ? "Meh" : "fizzle";
    burst(g, 160, 120, (int)(6 + 130 * c * c), 1.5f + 6 * c, false);
    g->st = GS_SHOW;
    g->t = 0;
}

void game_tick(game_t *g)
{
    for (int i = 0; i < GP; i++) {
        spark_t *s = &g->p[i];
        if (s->life <= 0) continue;
        s->life--;
        s->x += s->vx;
        s->y += s->vy;
        s->vx *= 0.97f;
        s->vy = s->smoke ? s->vy * 0.97f - 0.02f : s->vy + 0.14f;
    }
    g->t++;
    switch (g->st) {
    case GS_DROP:
        g->y += (float)g->t * 0.9f;
        if (g->y >= 0) { g->y = 0; g->st = GS_CHARGE; g->t = 0; }
        break;
    case GS_CHARGE:
        g->charge += g->rate * (0.6f + g->charge);
        if (g->charge > 0.6f && (rnd(g) & 7) == 0) burst(g, 160 + (frnd(g) - 0.5f) * 60, 80, 1, 1.5f, false);
        if (g->charge >= 1) {
            g->st = GS_POP;
            g->t = 0;
            g->combo = 0;
            g->word = "POP!";
            burst(g, 160, 120, 70, 7, false);
            burst(g, 160, 110, 60, 2.2f, true);
        }
        break;
    default:
        if (g->t > 45) next(g);
        break;
    }
}
