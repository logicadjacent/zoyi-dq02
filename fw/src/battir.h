/* Battery voltage and internal resistance (as stock does it). Raw values;
 * calib_batt_r / calib_batt_v apply the corrections. */
#ifndef BATTIR_H
#define BATTIR_H
#include <stdint.h>
#include <stdbool.h>

/* Excitation/gain ladder, pure (host-testable). */
typedef struct { uint8_t amp, sense; bool x385; } bir_range_t;   /* amp idx 0..3 = 0.1/0.3/0.7/1.4 V; sense idx 0..2 = 20/200/2000 */
typedef enum { BIR_STABLE, BIR_AMP, BIR_SENSE, BIR_GAIN } bir_change_t;
bir_change_t bir_update(bir_range_t *r, uint16_t vmin, uint16_t vmax);
extern const float bir_amp_v[4];
extern const uint16_t bir_sense_ohm[3];

typedef struct {
    float r, v;                 /* raw ohm, raw volt */
    bool r_valid, v_valid;
    uint16_t p2p_v, p2p_i;
    bir_range_t range;
} battir_t;

void battir_start(void);
void battir_poll(void);
/* Diagnostics: hold one state (amp 0..3, sense 0..2, gain); amp < 0 = automatic. Back to
 * automatic with battir_start(). */
void battir_fix(int amp, int sense, bool x385);
const battir_t *battir_last(void);  /* last block, valid or not */
bool battir_get(battir_t *out);     /* one block, about 100 ms */
#endif
