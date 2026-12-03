/* Application state: what is measured, and every displayed parameter derived from it. */
#ifndef APP_H
#define APP_H
#include <stdint.h>
#include <stdbool.h>
#include "settings.h"
#include "cplx.h"
#include "fmt.h"
#include "meas.h"
#include "battir.h"

/* Displayable parameters. */
enum { P_R, P_C, P_L, P_Z, P_TH, P_D, P_Q, P_ESR, P_X, P_V, P_RB, P_T, P_COUNT, P_NONE = 0xFF };   /* P_T: temperature (thermistor) */

/* Why a reading is not shown as valid. */
typedef enum { INV_NONE, INV_WAIT, INV_UNSTABLE, INV_NEGATIVE, INV_LIMIT, INV_CLIP, INV_SIGNAL } inv_t;

typedef struct {
    bool valid;             /* p[] holds a reading */
    bool par;               /* parallel model in use */
    bool corrected;
    uint8_t prim;           /* resolved primary parameter (AUTO) */
    cplx_t z;               /* corrected impedance */
    float spread;           /* robust sd of the averaged blocks, ohm (volt in battery mode) */
    uint16_t blocks;
    float p[P_COUNT];       /* every parameter, base units */
    meas_result_t m;
    battir_t b;
} reading_t;

typedef struct {
    uint8_t mode, speed, fi, li, bias, eq, range;   /* range: 0 auto, 1..4, 5+n = fixed step */
    uint8_t sec[MODE_COUNT];                        /* secondary parameter per mode (this boot) */
    bool hold, beep, rel, tol;
    float rel_ref[P_COUNT];
    bool rel_ok[P_COUNT];
    float tol_nom, tol_pct;
    reading_t rd;           /* the last valid reading (what is displayed) */
    inv_t inv;              /* INV_NONE: rd is current; otherwise rd is stale */
    uint8_t auto_prim;
    uint32_t ms_override;   /* readout window from AVG over USB, 0 = speed setting */
} app_t;

extern app_t g_app;
#define HIST_N 320
extern float g_hist[HIST_N];        /* ring, NAN = gap */
extern int g_hist_len, g_hist_head; /* head = next slot */

void app_init(void);
void app_poll(void);                /* engines -> readings, history, continuity */
bool app_take_update(void);         /* display should refresh */
void app_apply(void);               /* (re)configure the engine */
void app_changed(void);             /* a measurement setting changed: drops REL and HOLD, then app_apply */
void app_window_reset(void);        /* speed change: new readout window, same stimulus */
void app_stop(void);                /* the tools take the hardware */
void app_set_mode(int mode);
void app_next_secondary(void);
int app_secondary(void);            /* for the current (resolved) mode */
const uint8_t *app_secondary_list(int *n);
const uint8_t *app_secondaries(int prim, int mode, int *n);
void app_rel_toggle(void);
float app_shown(const reading_t *r, int p);     /* value after relative */
unit_t app_unit(int p);
const char *app_label(const reading_t *r, int p);
void app_compute(reading_t *r);     /* fill p[] from z (testable) */
uint32_t app_window_ms(int speed, uint32_t f, bool batt);   /* readout period */
const char *app_tol_result(void);   /* "PASS", "FAIL" or NULL */
const char *app_inv_text(inv_t i);
int app_bias_fix(void);             /* enforce level <= 0.3 V with bias */
void app_hist_clear(void);
uint32_t app_activity(void);        /* millis() when a part was last connected */
void app_record(void);              /* RECORD line on the serial port */
extern void (*app_raw_hook)(const meas_result_t *q);    /* calibration */
extern void (*app_batt_hook)(const battir_t *q);
extern bool app_calibrating;

static inline bool app_is_batt(void) { return g_app.mode == MODE_BATT; }
extern const char *const k_mode_name[MODE_COUNT];
extern const char *const k_speed_name[SPD_COUNT];
extern const char *const k_eq_name[EQ_COUNT];
#endif
