#include "therm.h"
#include "settings.h"
#include <math.h>

/* NTC: beta model from 25 C. RTD: Callendar-Van Dusen (IEC 60751). KTY81: datasheet table. */
typedef enum { K_NTC, K_RTD, K_KTY } kind_t;
static const struct { kind_t k; float r25, b; } k_type[TH_TYPES] = {
    { K_NTC, 10e3f, 3950 }, { K_NTC, 10e3f, 3435 }, { K_NTC, 10e3f, 3380 }, { K_NTC, 5e3f, 3950 },
    { K_NTC, 1e3f, 3950 }, { K_NTC, 50e3f, 3950 }, { K_NTC, 100e3f, 3950 }, { K_NTC, 100e3f, 4267 },
    { K_RTD, 100, 0 }, { K_RTD, 1000, 0 }, { K_KTY, 1000, 0 }, { K_KTY, 2000, 0 },
};
const char *const therm_name[TH_TYPES] = {
    "NTC 10k B3950", "NTC 10k B3435", "NTC 10k B3380", "NTC 5k B3950", "NTC 1k B3950", "NTC 50k B3950",
    "NTC 100k B3950", "NTC 100k B4267", "PT100", "PT1000", "KTY81-110", "KTY81-210",
};

/* KTY81-110 typical resistance (NXP datasheet table); -210 is twice that. */
static const int16_t k_kty_t[] = { -55, -50, -40, -30, -20, -10, 0, 10, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 125, 130, 140, 150 };
static const float k_kty[] = { 490, 515, 567, 624, 684, 747, 815, 886, 961, 1000, 1040, 1122, 1209, 1299, 1392, 1490, 1591, 1696, 1805,
                               1915, 1970, 2023, 2124, 2211 };
#define KTY_N ((int)(sizeof k_kty / sizeof *k_kty))

#define CVD_A 3.9083e-3f
#define CVD_B (-5.775e-7f)
#define CVD_C (-4.183e-12f)

static float rtd_r(float r0, float t)
{
    float r = 1 + CVD_A * t + CVD_B * t * t;
    if (t < 0) r += CVD_C * (t - 100) * t * t * t;
    return r0 * r;
}

float therm_ohm(int type, float t)
{
    if (type < 0 || type >= TH_TYPES) return NAN;
    switch (k_type[type].k) {
    case K_NTC: return k_type[type].r25 * expf(k_type[type].b * (1 / (t + 273.15f) - 1 / 298.15f));
    case K_RTD: return rtd_r(k_type[type].r25, t);
    default: {
        int i = 0;
        while (i < KTY_N - 2 && t > k_kty_t[i + 1]) i++;
        const float f = (t - k_kty_t[i]) / (float)(k_kty_t[i + 1] - k_kty_t[i]), s = k_type[type].r25 / 1000;
        return s * (k_kty[i] + (k_kty[i + 1] - k_kty[i]) * f);
    }
    }
}

float therm_model(int type, float ohm)
{
    if (type < 0 || type >= TH_TYPES || !(ohm > 0) || !isfinite(ohm)) return NAN;
    switch (k_type[type].k) {
    case K_NTC: {
        const float t = 1 / (1 / 298.15f + logf(ohm / k_type[type].r25) / k_type[type].b) - 273.15f;
        return t < -80 || t > 300 ? NAN : t;
    }
    case K_RTD: {
        const float r0 = k_type[type].r25, q = ohm / r0;
        if (q < 0.18f || q > 3.9f) return NAN;          /* -200 .. 850 C */
        float t = (-CVD_A + sqrtf(CVD_A * CVD_A - 4 * CVD_B * (1 - q))) / (2 * CVD_B);
        if (t < 0) for (int i = 0; i < 6; i++) {        /* Newton with the C term */
            const float d = (rtd_r(r0, t + 0.01f) - rtd_r(r0, t)) / 0.01f;
            t -= (rtd_r(r0, t) - ohm) / d;
        }
        return t;
    }
    default: {
        const float r = ohm * 1000 / k_type[type].r25;
        if (r < k_kty[0] * 0.98f || r > k_kty[KTY_N - 1] * 1.02f) return NAN;
        int i = 0;
        while (i < KTY_N - 2 && r > k_kty[i + 1]) i++;
        return k_kty_t[i] + (float)(k_kty_t[i + 1] - k_kty_t[i]) * (r - k_kty[i]) / (k_kty[i + 1] - k_kty[i]);
    }
    }
}

/* User points: the first one scales the resistance (the part's tolerance at 25 C is the main
 * error), the others bend the result through them (linear for two, quadratic for three). */
static bool user_ok(int type) { return g_set.th_n > 0 && g_set.th_cal_type == type; }

static float scale(int type)
{
    if (!user_ok(type)) return 1;
    const float rn = therm_ohm(type, g_set.th_t[0]);
    return rn > 0 ? g_set.th_r[0] / rn : 1;
}

float therm_temp(int type, float ohm)
{
    const float s = scale(type), u = therm_model(type, ohm / s);
    if (!user_ok(type) || g_set.th_n < 2 || !isfinite(u)) return u;
    float x[3], y[3];
    const int n = g_set.th_n;
    for (int i = 0; i < n; i++) { x[i] = therm_model(type, g_set.th_r[i] / s); y[i] = g_set.th_t[i]; }
    /* Lagrange through the points (x0 maps to y0 already, up to rounding) */
    float t = 0;
    for (int i = 0; i < n; i++) {
        float w = y[i];
        for (int j = 0; j < n; j++) if (j != i) {
            if (fabsf(x[i] - x[j]) < 0.05f) return u;   /* points too close: ignore the bend */
            w *= (u - x[j]) / (x[i] - x[j]);
        }
        t += w;
    }
    return t;
}

int therm_add_point(float ohm, float t)
{
    if (g_set.th_cal_type != g_set.th_type) g_set.th_n = 0;
    g_set.th_cal_type = g_set.th_type;
    if (g_set.th_n == 3) {                  /* full: the new point replaces the closest one */
        int k = 0;
        for (int i = 1; i < 3; i++) if (fabsf(g_set.th_t[i] - t) < fabsf(g_set.th_t[k] - t)) k = i;
        g_set.th_r[k] = ohm; g_set.th_t[k] = t;
        return 3;
    }
    g_set.th_r[g_set.th_n] = ohm;
    g_set.th_t[g_set.th_n] = t;
    return ++g_set.th_n;
}

void therm_clear(void) { g_set.th_n = 0; }
