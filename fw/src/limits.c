/* Selectable reading limits (base units). The first entry of every low list is "no limit". */
#include "settings.h"

typedef struct { const float *v; int n; } list_t;
#define L(a) { a, (int)(sizeof a / sizeof *a) }
static const float r_lo[] = { 0, 1e-3f, 1e-2f, 0.1f, 1, 10, 100, 1e3f };
static const float r_hi[] = { 1e5f, 2e5f, 5e5f, 1e6f, 2e6f, 5e6f, 1e7f, 2e7f, 5e7f, 1e8f };
static const float c_lo[] = { 0, 0.2e-12f, 0.5e-12f, 1e-12f, 2e-12f, 5e-12f, 1e-11f, 5e-11f, 1e-10f, 1e-9f };
static const float c_hi[] = { 1e-6f, 1e-5f, 1e-4f, 1e-3f, 1e-2f, 0.1f, 0.5f };
static const float l_lo[] = { 0, 1e-8f, 5e-8f, 1e-7f, 5e-7f, 1e-6f, 1e-5f };
static const float l_hi[] = { 1e-3f, 1e-2f, 0.1f, 1, 10, 100, 1000 };
static const float v_lo[] = { 0, 0.01f, 0.05f, 0.1f, 0.5f, 1 };
static const float v_hi[] = { 5, 10, 20, 30, 60, 100 };
static const float b_lo[] = { 0, 1e-4f, 1e-3f, 1e-2f };
static const float b_hi[] = { 0.1f, 1, 10, 50, 100, 200 };
static const list_t k_lo[LIM_COUNT] = { L(r_lo), L(c_lo), L(l_lo), L(r_lo), L(v_lo), L(b_lo) };
static const list_t k_hi[LIM_COUNT] = { L(r_hi), L(c_hi), L(l_hi), L(r_hi), L(v_hi), L(b_hi) };

int limit_count(int lim, int hi) { return hi ? k_hi[lim].n : k_lo[lim].n; }
float limit_value(int lim, int hi, int idx)
{
    const list_t *l = hi ? &k_hi[lim] : &k_lo[lim];
    return l->v[idx < 0 ? 0 : idx >= l->n ? l->n - 1 : idx];
}
