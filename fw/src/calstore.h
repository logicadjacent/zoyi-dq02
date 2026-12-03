/* Read-only access to the stock settings/calibration record (flash 0x080FF000, 0xCFC bytes).
 * Layout: docs/calibration.md. This firmware never writes it. */
#ifndef CALSTORE_H
#define CALSTORE_H

#include <stdint.h>
#include <stdbool.h>

#define CAL_FLASH_ADDR   0x080FF000u
#define CAL_SIZE         0xCFCu
#define CAL_MAGIC        0x12345678u
#define CAL_NFREQ        5
#define CAL_NLEVEL       3
#define CAL_NPOINTS      12

extern const uint32_t cal_freqs[CAL_NFREQ];      /* 100, 120, 1k, 10k, 100k */
extern const float cal_nominal[CAL_NPOINTS];     /* 0, 10m ... 10M, open */

bool cal_valid(void);
/* level index: 0 = 0.1 V, 1 = 0.3 V, 2 = 0.6 V (stock lookup order) */
const float *cal_z_table(int fi, int li);        /* active |Z| table (+0x5A4) */
const float *cal_z_table2(int fi, int li);       /* measured phase, deg (+0x874) */
const float *cal_z_factory(int fi, int li);      /* factory backup (+0x004) */
float cal_open_c(int fi, int li);                /* +0xBB8 + fi*0x18 + li*8 */
float cal_short_l(int fi, int li);               /* +0xBB4 + fi*0x18 + li*8 */

/* Stock magnitude calibration (read-only), 1 kHz row of the level. False without stock data.
 * cal_apply: piecewise map of |Z| incl. the short point. cal_gain: factor only, 1 ohm..100 kohm,
 * for use with our own short/open data. Phase is not taken from the stock tables. */
bool cal_apply(float level_v, float *z_mag);
bool cal_gain(float level_v, float z_raw, float *gain);
/* Stock battery tables (+0xB7C): 8 resistance points, 6 voltage points. */
float cal_batt_r(float raw_ohm);
float cal_batt_v(float raw_volt);
bool cal_batt_gain(int bstate, float *gain);     /* raw/true of a state, from the factory points */
float cal_batt_raw_small(float ohm);            /* inverse of the map near 0 */

#endif
