/* "Magic Smoke": one-button eye candy. A capacitor charges up; press any key to discharge
 * it. The closer to the limit, the bigger the fireworks. Too late: it pops, with confetti
 * and smoke, and a new one drops in. Nothing is ever lost. */
#ifndef GAME_H
#define GAME_H
#include <stdint.h>
#include <stdbool.h>
#define GP 160
typedef struct { float x, y, vx, vy; uint8_t color, size; int8_t life; bool smoke; } spark_t;
typedef enum { GS_DROP, GS_CHARGE, GS_SHOW, GS_POP } gstate_t;
typedef struct {
    gstate_t st;
    float charge, rate, y;      /* 0..1 of the limit; charge per tick; falling position */
    int t, color, combo;
    uint32_t score, best, rng;
    const char *word;
    spark_t p[GP];
} game_t;
void game_init(game_t *g, uint32_t seed);
void game_press(game_t *g);
void game_tick(game_t *g);      /* 25 per second */
#endif
