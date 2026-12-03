/* Corrections and our own calibration.
 *
 * Z (hardware model already removed, hwmodel.h) -> base (stock magnitude, read-only) -> complex short/open -> load factor.
 * Without our own short/open data the stock map is applied as in fw v0.2.1. */
#ifndef CALIB_H
#define CALIB_H
#include <stdint.h>
#include <stdbool.h>
#include "cplx.h"

#define CAL_VERSION 4                   /* 2: behind the hardware model; 3: 100k range refined; 4: battery zero per state */
#define CAL_BSTATES 4                   /* sense 20 x385, 20 x35, 200 x385, 200 x35 */
#define CAL_NF 5
#define CAL_NL 3
#define CAL_LOADS 9                     /* 100 mohm .. 10 Mohm, decades */

/* Freq x level measurement set; level index li as in the UI (0 = 0.6 V, 1 = 0.3, 2 = 0.1). */
typedef struct {
    uint16_t has_short, has_open;       /* bit fi*3+li */
    uint16_t has_load[CAL_LOADS];
    cplx_t zshort[CAL_NF][CAL_NL];      /* ohm */
    cplx_t yopen[CAL_NF][CAL_NL];       /* siemens */
    cplx_t load[CAL_LOADS][CAL_NF][CAL_NL]; /* factor: actual / corrected reading */
    float load_ohm[CAL_LOADS];          /* actual value used */
    /* battery input */
    uint8_t b_short, b_vzero, b_vpos, b_vneg, b_rload, pad[3];
    float b_r0;                         /* ohm */
    float b_v0;                         /* volt */
    float b_kpos, b_kneg, b_kr;         /* gain factors */
    float b_z[CAL_BSTATES];             /* version 4: raw ohm with shorted probes, per state */
    uint32_t b_zmask;
} calib_t;

extern calib_t g_cal;
extern const float calib_load_nominal[CAL_LOADS];
extern const uint32_t calib_freq[CAL_NF];
extern const float calib_level[CAL_NL];

void calib_load_flash(void);
void calib_migrate_v2(calib_t *c);
int calib_save_flash(void);             /* nv_status_t */
bool calib_all(uint16_t mask);          /* all 15 combinations present */

/* fi/li: indices into calib_freq/calib_level. */
cplx_t calib_base(int fi, int li, cplx_t raw, bool *ok);        /* gain only, for short/open data */
cplx_t calib_correct(int fi, int li, cplx_t raw, bool *ok);     /* full chain */
int calib_bstate(int sense_idx, bool x385);     /* 0..3, -1 = other */
float calib_batt_r(float raw_ohm, int bstate);
float calib_batt_v(float raw_volt);

/* ---- procedure ---- */
typedef enum { CP_SHORT, CP_OPEN, CP_LOAD, CP_BATT_SHORT, CP_BATT_V, CP_BATT_R } cal_kind_t;
typedef enum { CS_IDLE, CS_RUN, CS_OK, CS_FAIL } cal_state_t;

typedef struct {
    cal_state_t state;
    cal_kind_t kind;
    int load;                           /* CP_LOAD index */
    float actual;                       /* CP_LOAD / CP_BATT_V / CP_BATT_R value */
    int step, steps;                    /* progress */
    char msg[64];                       /* failure reason / result summary */
} cal_proc_t;

extern cal_proc_t g_calp;
/* run one step of 15: configure callback is meas_config; feed every quick block */
void calib_start(cal_kind_t kind, int load, float actual);
void calib_abort(void);
/* LCR kinds: returns true if a new frequency/level must be configured (fi, li). */
bool calib_feed(cplx_t raw, bool clip, int *fi, int *li);
/* Battery kinds. */
/* True if the next state of a battery short must be set: *bstate. */
bool calib_feed_batt(float raw_r, float raw_v, bool r_valid, int bstate_now, int *bstate);

#endif
