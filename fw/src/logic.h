/* Logic analyzer: two analog channels turned into logic levels (automatic thresholds with
 * hysteresis), an edge history for the picture, and protocol decoders that run on the edges.
 * la_block() runs in the capture interrupt; everything else reads what it leaves. */
#ifndef LOGIC_H
#define LOGIC_H
#include <stdint.h>
#include <stdbool.h>

enum { LA_UART, LA_I2C, LA_SPI, LA_1WIRE, LA_CAN, LA_TIMING, LA_PROTOS };
extern const char *const la_proto_name[LA_PROTOS];

#define LA_ANN 40
typedef struct { uint32_t t; uint8_t ch; char s[10]; } la_ann_t;     /* a label on the picture */

typedef struct {                            /* timing statistics of one channel */
    uint32_t rise, fall;                    /* last edges */
    float period, high;                     /* averaged, in samples */
    uint32_t edges;
} la_timing_t;

typedef struct {
    /* settings (main loop) */
    int proto;
    float fs;                               /* samples per second */
    uint32_t baud;                          /* UART; 0 = automatic */
    uint8_t bits, parity, stop;             /* UART: 7/8, 0 none 1 odd 2 even, 1/2 */
    uint8_t uart_ch;                        /* bit 0: CH1, bit 1: CH2 */
    bool swap;                              /* I2C: SDA CH2, SCL CH1; SPI: data CH2, clock CH1 */
    bool spi_fall;                          /* SPI: sample on the falling clock edge */
    uint32_t can_rate;
    uint8_t inv;                            /* bit per channel: the line's logic is inverted (user setting) */
    uint8_t hwinv;                          /* bit per channel: the front end inverts (set by the UI, 0 in tests) */
    uint8_t off;                            /* bit per channel: switched off (never armed) */
    /* thresholds (main loop writes, interrupt reads) */
    volatile uint16_t hi[2], lo[2];
    volatile bool armed[2];
    uint16_t sw[2];                         /* the swing the thresholds came from, 0 = none (a gain change clears it) */
    volatile uint32_t noisy[2];             /* blocks dropped for too many edges (noise, or too fast for the rate) */
    float bl[2];                            /* UART bit length in samples, 0 = unknown (main loop sets it) */
    int budget;                             /* edges per channel and block; 0 = a quarter of the block */
    /* interrupt -> main loop */
    volatile uint16_t mn[2], mx[2];         /* since the main loop last reset them */
    volatile uint32_t t;                    /* sample counter */
    uint8_t lv[2];                          /* level now */
    uint32_t *ring;                         /* edge history: t << 2 | ch << 1 | level */
    int ring_n;
    volatile uint32_t head;                 /* edges written so far */
    la_ann_t ann[LA_ANN];
    volatile uint32_t nann;
    la_timing_t tim[2];
    /* UART automatic baud: bit length in samples, from the edges of the last window. Slow edges
     * and the hysteresis make high pulses longer and low pulses shorter by the same amount, so
     * only skew-free measures are used: (shortest high + shortest low) / 2, and half the shortest
     * interval between edges of the same direction; then the mean over intervals of 2..6 bits. */
    float auto_w[2];
    uint32_t aw_hi[2], aw_lo[2], aw_per[2], aw_cnt[2], aw_k[2];
    float aw_sum[2];
    /* UART, any baud setting: high pulses are this many samples longer than they should be, low
     * ones shorter (half the difference of the shortest of each). A front end driven into
     * saturation (3.3 V logic straight into Hpot) gave 4.3 us, half a bit at 115200. The sample
     * points move by half of it, to the middle of the bit as the edges show it. */
    float skew[2];
    uint8_t skew_n[2];
    volatile uint16_t pr_n[2];                 /* logic probe: edges since the main loop last looked */
    volatile uint8_t pr_first[2];              /* and the level the first of them went to */                         /* skew measurements so far (the first one counts in full) */
    uint8_t eol[2];                         /* UART: the line end just seen (CR or LF), 0 = none */
    uint32_t errors;
    /* decoder state */
    struct { bool busy, resync; uint32_t t0; int k; uint32_t v; float next; uint32_t last; } u[2];
    struct { int bits; uint32_t v; bool first, active; uint32_t last; } i2c;
    struct { int bits; uint32_t v, last, per; bool open; } spi;
    struct { uint32_t fall; bool reset; int bits; uint32_t v; } ow;
    struct { int state; uint32_t te, k, last_rec; int run, prev; int nb; uint8_t b[16]; int bitc; uint16_t crc; } can;
} la_t;

void la_init(la_t *a, uint32_t *ring, int ring_n);
void la_block(la_t *a, const uint16_t *c1, const uint16_t *c2, int n);  /* the capture interrupt */
void la_thresholds(la_t *a);                /* from the levels seen since the last call (main loop) */
float la_baud(const la_t *a, int ch);       /* in use (automatic: the estimate), 0 = none yet */
int la_level_at(const la_t *a, int ch, uint32_t t, uint32_t *next);    /* level at t, and the next edge after it */
#endif
