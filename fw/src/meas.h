/* LCR measurement engine: capture -> DFT -> auto range -> blocks.
 * Results are raw (uncorrected) complex impedance; see calib.h for the corrections. */
#ifndef MEAS_H
#define MEAS_H
#include <stdint.h>
#include <stdbool.h>
#include "cplx.h"
#include "range.h"

typedef struct {
    cplx_t z;                    /* V/I with the hardware model removed, ohm */
    cplx_t raw;                  /* plain V/I */
    float amp_i, amp_v;          /* fundamental amplitude at the ADC, counts */
    bool clip, forced;           /* saturated frames / range limits violated */
    uint8_t step, range, g1, g2;
    uint16_t p2p_v, p2p_i, mid_v, mid_i;
    uint16_t gaps;               /* signal periods lost inside the block */
} meas_result_t;

void meas_init(void);
void meas_config(uint32_t freq_hz, float level_v, float bias_v);
void meas_set_range(uint8_t manual);    /* see range_t.manual */
void meas_force_gain(uint8_t g1_plus1);  /* diagnostics, 0 = automatic; with a fixed range step */
void meas_poll(void);                   /* call often */
bool meas_get(meas_result_t *out);      /* one block, about 100 ms */
uint32_t meas_block_frames(uint32_t freq);
#endif
