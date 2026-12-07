#include "fmt.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Ranges: value used from `from` (in base units) up; divided by `div`. Policy (tune here):
 *  - ohm stays in Ω below 1 kΩ, never mΩ: 0.5000 Ω, 0.00031 Ω
 *  - farad: pF, nF, µF; µF up to 99999, then mF
 *  - volt: always V;  henry: µH, mH, H */
typedef struct { float from, div; const char *name; unsigned char maxdec; } rng_t;
static const rng_t k_ohm[]  = { { 0, 1, "Ω", 5 }, { 1e3f, 1e3f, "kΩ", 5 }, { 1e6f, 1e6f, "MΩ", 5 }, { 1e9f, 1e9f, "GΩ", 3 } };
static const rng_t k_f[]    = { { 0, 1e-12f, "pF", 3 }, { 1e-9f, 1e-9f, "nF", 5 }, { 1e-6f, 1e-6f, "µF", 5 }, { 0.1f, 1e-3f, "mF", 3 } };
static const rng_t k_h[]    = { { 0, 1e-6f, "µH", 3 }, { 1e-3f, 1e-3f, "mH", 5 }, { 1, 1, "H", 5 } };
static const rng_t k_v[]    = { { 0, 1, "V", 4 } };
static const rng_t k_deg[]  = { { 0, 1, "°", 3 } };
static const rng_t k_none[] = { { 0, 1, "", 5 } };
static const rng_t k_pct[]  = { { 0, 1, "%", 2 } };
static const rng_t k_cel[]  = { { 0, 1, "°C", 2 } };
static const struct { const rng_t *r; int n; } k_tab[] = {
    { k_ohm, 4 }, { k_f, 4 }, { k_h, 3 }, { k_v, 1 }, { k_deg, 1 }, { k_none, 1 }, { k_pct, 1 }, { k_cel, 1 },
};

static int decimals(float a, int digits, int maxdec)
{
    int id = 1;
    for (float t = a; t >= 10.0f && id < 12; t /= 10.0f) id++;
    int d = digits - id;
    return d < 0 ? 0 : d > maxdec ? maxdec : d;
}

void fmt_value(float v, unit_t u, int digits, char *num, size_t nn, char *unit, size_t nu)
{
    if (!isfinite(v)) {
        snprintf(num, nn, "----");
        snprintf(unit, nu, "%s", k_tab[u].r[0].name);
        return;
    }
    const rng_t *r = k_tab[u].r;
    const int n = k_tab[u].n;
    int k = 0;
    const float a = fabsf(v);
    while (k < n - 1 && a >= r[k + 1].from) k++;
    for (;;) {
        float s = a / r[k].div;
        int d = decimals(s, digits, r[k].maxdec);
        /* rounding may push the value over a boundary: recheck digits and range */
        float p = powf(10.0f, (float)d), rs = floorf(s * p + 0.5f) / p;
        if (k < n - 1 && rs * r[k].div >= r[k + 1].from * 0.9999995f && s < r[k + 1].from / r[k].div) { k++; continue; }
        d = decimals(rs, digits, r[k].maxdec);
        if (u == U_NONE && rs < 1.0f) d = 5;             /* D of good parts */
        snprintf(num, nn, "%.*f", d, (double)(v < 0 ? -s : s));
        break;
    }
    /* no "-0.000" */
    if (num[0] == '-' && strspn(num + 1, "0.") == strlen(num + 1)) memmove(num, num + 1, strlen(num));
    snprintf(unit, nu, "%s", r[k].name);
}

void fmt_si(char *b, size_t n, float v, const char *unit, int digits)
{
    static const char *const pre[] = { "n", "µ", "m", "", "k", "M", "G" };
    if (!isfinite(v)) { snprintf(b, n, "----%s", unit); return; }
    float a = fabsf(v);
    int e = 3;
    if (a > 0) {
        while (a >= 1000.0f && e < 6) { a /= 1000.0f; e++; }
        while (a < 1.0f && e > 0) { a *= 1000.0f; e--; }
    }
    int id = a >= 100.0f ? 3 : a >= 10.0f ? 2 : 1;
    int d = digits - id < 0 ? 0 : digits - id;
    const float r = floorf(a * powf(10.0f, (float)d) + 0.5f) / powf(10.0f, (float)d);
    if (r >= 1000.0f && e < 6) { a = r / 1000.0f; e++; d = digits - 1; }         /* 999.96 -> 1.000k */
    else if (id < 3 && r >= (id == 1 ? 10.0f : 100.0f)) { id++; d = digits - id < 0 ? 0 : digits - id; }
    if (d < 0) d = 0;
    snprintf(b, n, "%s%.*f%s%s", v < 0 && r > 0 ? "-" : "", d, (double)a, pre[e], unit);
}
