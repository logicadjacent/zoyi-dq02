#include "settings.h"
#include "nvstore.h"
#include "ui.h"
#include "therm.h"
#include <string.h>
#include <math.h>
#include <stddef.h>

_Static_assert(offsetof(settings_t, nav_arrows) == 34 && offsetof(settings_t, nav_arrows) + 2 == SETTINGS_V2_SIZE, "v2 layout");

_Static_assert(offsetof(settings_t, sc_min) == SETTINGS_V5_SIZE, "v5 layout");

settings_t g_set;
const float settings_sc_min[SC_MIN_N] = { 0, 1e-3f, 2e-3f, 5e-3f, 10e-3f, 20e-3f, 50e-3f, 100e-3f };
const float settings_fft_min[FFT_MIN_N] = { -999, -70, -60, -50, -40, -30, -20, -10 };
const float settings_fft_bot[FFT_BOT_N] = { -999, -120, -110, -100, -90, -80, -70, -60 };
static settings_t s_saved;
static bool s_migrated;

static void v3_defaults(settings_t *s)
{
    s->nav_arrows = 0;
    s->nav_ok = 0;
    s->extras = 1;
    s->lat_spk = 0;
    s->hide = 1u << ML_HAM;             /* the radio decoders are opt-in */
    s->th_type = 5;                     /* NTC 50k B3950 */
    s->th_n = 0;
    s->th_cal_type = 0;
    s->pad3 = 0;
    for (int i = 0; i < 3; i++) s->th_r[i] = s->th_t[i] = 0;
}

static void v5_defaults(settings_t *s)
{
    static const uint16_t st[TM_STAGES] = { 60, 30, 30, 30, 30, 30 };
    memcpy(s->tm_s, st, sizeof st);
    s->tm_n = 1;
    s->tm_rep = 0;
    s->tm_watch = 0;
    s->pad5 = 0;
}

static void v6_defaults(settings_t *s)
{
    s->sc_min = 7;                      /* 100 mV/div: the input is linear to about 0.35 V */
    s->fft_min = 7;                     /* -10 dBV */
    s->fft_bot = 5;                     /* -80 dBV: the input noise (about -70 dBV) stays near the bottom */
    s->pad6 = 0;
}

void settings_defaults(settings_t *s)
{
    memset(s, 0, sizeof *s);
    s->startup_mode = STARTUP_REMEMBER;
    s->last_mode = MODE_AUTO;
    s->brightness = 100;
    s->volume = 100;
    s->key_beep = 1;
    s->apo_min = 15;
    s->graph = 1;
    s->speed = SPD_QUICK;
    s->fi = 2;
    s->li = 0;
    s->beep_ohm = 10.0f;
    s->use_cal = 1;
    s->guard = GUARD_GREY;
    s->zoom = 1;
    static const uint8_t lo[LIM_COUNT] = { 0, 3, 2, 0, 1, 0 }, hi[LIM_COUNT] = { 4, 5, 5, 5, 5, 5 };
    memcpy(s->lim_lo, lo, sizeof lo);       /* C 1 pF, L 50 nH, V 10 mV */
    memcpy(s->lim_hi, hi, sizeof hi);       /* R 2 M, C 0.1 F, L 100 H, Z 5 M, 100 V, 200 ohm */
    v3_defaults(s);
    v5_defaults(s);
    v6_defaults(s);
}

static void sanitize(settings_t *s)
{
    settings_t d;
    settings_defaults(&d);
    if (s->sc_min >= SC_MIN_N) s->sc_min = d.sc_min;
    if (s->fft_min >= FFT_MIN_N) s->fft_min = d.fft_min;
    if (s->fft_bot >= FFT_BOT_N) s->fft_bot = d.fft_bot;
    if (s->tm_n < 1 || s->tm_n > TM_STAGES) s->tm_n = 1;
    for (int i = 0; i < TM_STAGES; i++) if (!s->tm_s[i]) s->tm_s[i] = d.tm_s[i];
    s->tm_rep = s->tm_rep ? 1 : 0;
    s->tm_watch = s->tm_watch ? 1 : 0;
    if (s->startup_mode != STARTUP_REMEMBER && s->startup_mode >= MODE_COUNT) s->startup_mode = d.startup_mode;
    if (s->last_mode >= MODE_COUNT) s->last_mode = d.last_mode;
    if (s->brightness < 10 || s->brightness > 100) s->brightness = d.brightness;
    if (s->volume > 100) s->volume = d.volume;
    if (s->apo_min > 60) s->apo_min = d.apo_min;
    if (s->speed >= SPD_COUNT) s->speed = d.speed;
    if (s->fi >= 5) s->fi = d.fi;
    if (s->li >= 3) s->li = d.li;
    if (s->eq >= EQ_COUNT) s->eq = d.eq;
    if (s->range > 4) s->range = 0;
    if (s->guard >= GUARD_COUNT) s->guard = d.guard;
    if (s->zoom > 4) s->zoom = d.zoom;
    for (int i = 0; i < LIM_COUNT; i++) {
        if (s->lim_lo[i] >= limit_count(i, 0)) s->lim_lo[i] = d.lim_lo[i];
        if (s->lim_hi[i] >= limit_count(i, 1)) s->lim_hi[i] = d.lim_hi[i];
    }
    s->nav_arrows = s->nav_arrows ? 1 : 0;
    s->nav_ok = s->nav_ok ? 1 : 0;
    s->extras = s->extras ? 1 : 0;
    s->lat_spk = s->lat_spk ? 1 : 0;
    s->hide &= (1u << ML_COUNT) - 1;
    if (s->th_type >= TH_TYPES) s->th_type = 0;
    if (s->th_n > 3) s->th_n = 0;
    for (int i = 0; i < s->th_n; i++) if (!(s->th_r[i] > 0) || !isfinite(s->th_t[i])) s->th_n = 0;
    if (!isfinite(s->beep_ohm) || s->beep_ohm < 0.1f || s->beep_ohm > 1000.0f) s->beep_ohm = d.beep_ohm;
}

void settings_load(void)
{
    settings_defaults(&g_set);
    settings_t t;
    _Static_assert(__builtin_offsetof(settings_t, tm_s) == SETTINGS_V4_SIZE, "v4 layout");
    bool found = nv_load(NV_SETTINGS, SETTINGS_VERSION, &t, sizeof t) == sizeof t;
    if (!found) settings_defaults(&t);      /* older records leave the new fields at their defaults */
    if (!found && nv_load(NV_SETTINGS, 7, &t, sizeof t) == sizeof t) {      /* 1.3.0-rc4: the new field was padding */
        t.fft_bot = 5; t.pad6 = 0;
        found = s_migrated = true;
    }
    if (!found && nv_load(NV_SETTINGS, 6, &t, sizeof t) == sizeof t) {      /* 1.3.0 rc1-rc3: the limit indices meant other values */
        v6_defaults(&t);
        found = s_migrated = true;
    }
    if (!found && nv_load(NV_SETTINGS, 5, &t, sizeof t) == SETTINGS_V5_SIZE) found = s_migrated = true;
    if (!found && nv_load(NV_SETTINGS, 4, &t, sizeof t) == SETTINGS_V4_SIZE) found = s_migrated = true;
    if (!found && nv_load(NV_SETTINGS, 3, &t, sizeof t) == SETTINGS_V4_SIZE) {     /* 1.1.0-rc1 */
        if (t.th_type == 0 && t.th_n == 0) t.th_type = 5;                   /* the old default: now 50k B3950 */
        found = s_migrated = true;
    }
    if (!found) {                           /* version 2: keep it, the new fields start at their defaults */
        settings_defaults(&t);
        if (nv_load(NV_SETTINGS, 2, &t, SETTINGS_V2_SIZE) == SETTINGS_V2_SIZE) { v3_defaults(&t); found = true; s_migrated = true; }
    }
    if (found) { sanitize(&t); g_set = t; }
    s_saved = g_set;
    if (!found || s_migrated) s_saved.pad[0] = 0xA5;      /* forces the first save */
}

int settings_save(void)
{
    if (!memcmp(&g_set, &s_saved, sizeof g_set)) return NV_OK;
    nv_status_t st = nv_save(NV_SETTINGS, SETTINGS_VERSION, &g_set, sizeof g_set);
    if (st == NV_OK) s_saved = g_set;
    return st;
}
