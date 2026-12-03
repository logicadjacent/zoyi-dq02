#include "calstore.h"
#include <math.h>

const uint32_t cal_freqs[CAL_NFREQ] = { 100, 120, 1000, 10000, 100000 };
const float cal_nominal[CAL_NPOINTS] = { 0, 0.01f, 0.1f, 1, 10, 100, 1e3f, 1e4f, 1e5f, 1e6f, 1e7f, 1e12f };

#ifdef HOST_TEST
extern uint8_t host_stock_record[];
#define REC host_stock_record
#else
#define REC ((const uint8_t *)CAL_FLASH_ADDR)
#endif

bool cal_valid(void)
{
    return *(const uint32_t *)REC == CAL_MAGIC && *(const uint32_t *)(REC + 0xCF8) == CAL_MAGIC;
}

static const float *tab(uint32_t base, int fi, int li)
{
    return (const float *)(REC + base + fi * 0x90 + li * 0x30);
}

const float *cal_z_table(int fi, int li)   { return tab(0x5A4, fi, li); }
const float *cal_z_table2(int fi, int li)  { return tab(0x874, fi, li); }
const float *cal_z_factory(int fi, int li) { return tab(0x004, fi, li); }
float cal_open_c(int fi, int li)  { return *(const float *)(REC + 0xBB8 + fi * 0x18 + li * 8); }
float cal_short_l(int fi, int li) { return *(const float *)(REC + 0xBB4 + fi * 0x18 + li * 8); }

static int level_index(float l)
{
    return l < 0.2f ? 0 : l < 0.5f ? 1 : 2;   /* same thresholds as stock */
}

static bool table_sane(const float *p)
{
    for (int k = 3; k <= 8; k++)
        if (!(p[k] > 0.5f * cal_nominal[k] && p[k] < 2.0f * cal_nominal[k])) return false;
    return true;
}

/* The 1 kHz magnitudes serve every frequency: they are resistor and gain tolerances. The rows
 * of the other frequencies also contain phase, capacitance and bandwidth effects of whatever
 * gains the factory run happened to use; hwmodel.c handles those by their cause. */
#define FI_1K 2

bool cal_gain(float level, float raw, float *gain)
{
    *gain = 1;
    if (!cal_valid()) return false;
    const float *p = cal_z_table(FI_1K, level_index(level));
    if (!table_sane(p)) return false;
    if (raw <= p[3]) *gain = cal_nominal[3] / p[3];
    else if (raw >= p[8]) *gain = cal_nominal[8] / p[8];
    else {
        int j = 3;
        while (j < 7 && raw >= p[j + 1]) j++;
        float t = (logf(raw) - logf(p[j])) / (logf(p[j + 1]) - logf(p[j]));
        float a = cal_nominal[j] / p[j], b = cal_nominal[j + 1] / p[j + 1];
        *gain = a + t * (b - a);
    }
    return true;
}

/* Piecewise-linear raw -> nominal with extrapolated ends. Raw points must be increasing. */
static float map_points(const float *raw, const float *nom, int n, float x)
{
    for (int k = 0; k < n - 1; k++) if (!(raw[k + 1] > raw[k])) return x;   /* bad table: raw */
    int k = 0;
    while (k < n - 2 && x >= raw[k + 1]) k++;
    return nom[k] + (x - raw[k]) * (nom[k + 1] - nom[k]) / (raw[k + 1] - raw[k]);
}

float cal_batt_r(float raw)
{
    static const float nom[8] = { 0, 1e-3f, 1e-2f, 0.1f, 1, 10, 100, 1000 };
    return cal_valid() ? map_points((const float *)(REC + 0xB7C), nom, 8, raw) : raw;
}

/* Factory points by state (docs/calibration.md): 0.1 ohm in (20, x385), 1 ohm in (20, x35) with
 * its own zero of about 1.2 mohm, 10 ohm in (200, ...). */
bool cal_batt_gain(int st, float *g)
{
    if (!cal_valid() || st < 0 || st > 3) return false;
    const float *p = (const float *)(REC + 0xB7C);
    *g = st == 0 ? (p[3] - p[0]) / 0.1f : st == 1 ? p[4] - 0.0012f : p[5] / 10.0f;
    return *g > 0.8f && *g < 1.2f;
}

float cal_batt_raw_small(float ohm)
{
    const float *p = (const float *)(REC + 0xB7C);
    return cal_valid() && p[1] > p[0] ? p[0] + ohm * (p[1] - p[0]) / 1e-3f : ohm;
}

float cal_batt_v(float raw)
{
    static const float nom[6] = { -60, -10, -1, 1, 10, 60 };
    return cal_valid() ? map_points((const float *)(REC + 0xB7C + 0x20), nom, 6, raw) : raw;
}

bool cal_apply(float level, float *zm)
{
    if (!cal_valid()) return false;
    const int li = level_index(level);
    const float *p = cal_z_table(FI_1K, li);
    if (!table_sane(p)) return false;
    float pts[11];
    for (int k = 0; k < 11; k++) pts[k] = p[k];
    if (!(pts[0] < pts[1])) pts[0] = cal_z_factory(FI_1K, li)[0];   /* bad short zero */
    if (!(pts[0] < pts[1])) pts[0] = 0;

    /* piecewise-linear measured -> nominal, extrapolating the end segments */
    float z = *zm;
    int k = 0;
    while (k < 9 && z >= pts[k + 1]) k++;
    float span = pts[k + 1] - pts[k];
    if (span > 0)
        z = cal_nominal[k] + (z - pts[k]) * (cal_nominal[k + 1] - cal_nominal[k]) / span;
    *zm = z < 0 ? 0 : z;
    return true;
}
