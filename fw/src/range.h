/* Auto-range logic. Pure: decides, does not touch hardware (host-testable).
 * Thresholds from stock, applied to the size of the test signal
 * itself. Rails are judged on an envelope over at least one mains period: high-impedance parts
 * pick up 50/60 Hz, which moves 1 ms frames up and down by hundreds of counts. */
#ifndef RANGE_H
#define RANGE_H
#include <stdint.h>
#include <stdbool.h>

#define RANGE_STEPS 14
#define RANGE_AUTO_MAX 12       /* stock auto never goes beyond step 12 */
#define RANGE_HIGH 5            /* manual value: highest resistor, all gains */
#define RANGE_STEP0 6           /* manual value for fixed step 0 */
#define RANGE_MAX_CHANGES 24    /* then accept whatever we have */

typedef struct { uint16_t wait; float ref; uint8_t lim, fails; } range_block_t;  /* a raise that failed */

typedef struct {
    uint8_t step, g1;           /* ladder step, PGA#1 gain index */
    uint8_t manual;             /* 0 auto, 1..4 = 100..100k, RANGE_HIGH, RANGE_STEP0 + n = fixed step */
    uint8_t force_g1;           /* diagnostics: 1 + PGA#1 gain index, 0 = automatic */
    uint8_t changes;            /* since the last settled period */
    uint16_t env_n, env_clip;   /* frames in the envelope, frames touching a rail */
    uint16_t vmin, vmax, imin, imax;
    float isum;                 /* of ipp over the envelope */
    range_block_t bv, bi;
    bool forced;                /* accepted although a limit is violated */
} range_t;

typedef struct {
    uint16_t vmin, vmax, imin, imax;
    float vpp, ipp;             /* fundamental, counts peak to peak */
    float z;                    /* |Z| estimate, ohm */
} range_frame_t;

void range_reset(range_t *r);                    /* new stimulus: forget the history */
void range_set_manual(range_t *r, uint8_t manual);
void range_decode(uint8_t step, uint8_t *range, uint8_t *gain2);
bool range_clipped(const range_frame_t *f);
bool range_amp_over(float ipp, uint8_t step);     /* current amplifier beyond its linear range */
/* Returns true if step or g1 changed (apply it, discard the frame). */
bool range_update(range_t *r, const range_frame_t *f, uint32_t freq);
extern const uint8_t range_pga_gain[8];
#endif
