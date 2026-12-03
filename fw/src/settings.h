#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdint.h>
#include <stdbool.h>

/* Measurement modes, in FUNC-key order. */
enum { MODE_AUTO, MODE_R, MODE_C, MODE_L, MODE_Z, MODE_ECAP, MODE_BATT, MODE_THERM, MODE_COUNT };
#define MODE_CORE 7             /* AUTO..BATT; the rest are extras */
enum { SPD_QUICK, SPD_FAST, SPD_MED, SPD_SLOW, SPD_COUNT };
enum { EQ_AUTO, EQ_SER, EQ_PAR, EQ_COUNT };

/* Reading limits, per displayed quantity. */
enum { LIM_R, LIM_C, LIM_L, LIM_Z, LIM_BV, LIM_BR, LIM_COUNT };
enum { GUARD_GREY, GUARD_OL, GUARD_OFF, GUARD_COUNT };

#define SETTINGS_VERSION 5         /* 5: timer; 4: same layout as 3 (rc1), new thermistor default */
#define TM_STAGES 6
#define STARTUP_REMEMBER 0xFF

typedef struct {
    uint8_t startup_mode;       /* STARTUP_REMEMBER or MODE_x */
    uint8_t last_mode;
    uint8_t brightness;         /* 10..100 % */
    uint8_t volume;             /* 0..100 % */
    uint8_t key_beep;
    uint8_t apo_min;            /* 0 = never */
    uint8_t graph;
    uint8_t speed;              /* at power-on */
    uint8_t fi, li, eq, range;  /* last frequency / level index, equivalent circuit, range (0 = auto) */
    float beep_ohm;             /* continuity threshold */
    uint8_t use_cal;            /* 1 = corrected readings */
    uint8_t guard;              /* GUARD_x: what an invalid reading shows */
    uint8_t zoom;               /* graph: smallest span, index into k_zoom (ui_main.c) */
    uint8_t lim_lo[LIM_COUNT], lim_hi[LIM_COUNT];   /* indices into the lists in limits.c */
    uint8_t pad[3];
    /* v3 */
    uint8_t nav_arrows;         /* 0: LEFT/RIGHT choose, UP/DOWN change (stock); 1: the other way */
    uint8_t nav_ok;             /* 0: FUNC selects, SETUP goes back (stock); 1: the other way */
    uint8_t extras;             /* extra modes in the mode list */
    uint8_t lat_spk;            /* latency: the pattern also on the speaker */
    uint32_t hide;              /* bit per mode list entry (ui.h ML_x): hidden */
    uint8_t th_type;            /* thermistor type (therm.h) */
    uint8_t th_n;               /* user calibration points, 0..3 */
    uint8_t th_cal_type;        /* the type they were taken with */
    uint8_t pad3;
    float th_r[3], th_t[3];     /* user points: ohm, deg C */
    /* v5 */
    uint16_t tm_s[TM_STAGES];   /* timer stages, seconds */
    uint8_t tm_n;               /* stages in use, 1..TM_STAGES */
    uint8_t tm_rep;             /* start over after the last stage */
    uint8_t tm_watch;           /* 1: stopwatch */
    uint8_t pad5;
} settings_t;
#define SETTINGS_V4_SIZE 72     /* payload of versions 3 and 4 */
#define SETTINGS_V2_SIZE 36     /* payload of version 2 (it ended at pad[3] + 2 bytes of padding) */

extern settings_t g_set;
/* limits.c */
float limit_value(int lim, int hi, int idx);
int limit_count(int lim, int hi);
void settings_defaults(settings_t *s);
void settings_load(void);
/* Writes flash only if something changed. Returns an nv_status_t. */
int settings_save(void);
#endif
