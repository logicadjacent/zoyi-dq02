#ifndef CPLX_H
#define CPLX_H
#include <math.h>
typedef struct { float re, im; } cplx_t;
static inline cplx_t cx(float re, float im) { cplx_t r = { re, im }; return r; }
static inline cplx_t cx_add(cplx_t a, cplx_t b) { return cx(a.re + b.re, a.im + b.im); }
static inline cplx_t cx_sub(cplx_t a, cplx_t b) { return cx(a.re - b.re, a.im - b.im); }
static inline cplx_t cx_mul(cplx_t a, cplx_t b) { return cx(a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re); }
static inline float cx_abs(cplx_t a) { return hypotf(a.re, a.im); }
static inline float cx_arg(cplx_t a) { return atan2f(a.im, a.re); }
static inline cplx_t cx_polar(float m, float a) { return cx(m * cosf(a), m * sinf(a)); }
static inline cplx_t cx_div(cplx_t a, cplx_t b)
{
    float s = fabsf(b.re) > fabsf(b.im) ? fabsf(b.re) : fabsf(b.im);
    if (s == 0) return cx(INFINITY, 0);
    float br = b.re / s, bi = b.im / s, ar = a.re / s, ai = a.im / s, d = br * br + bi * bi;
    return cx((ar * br + ai * bi) / d, (ai * br - ar * bi) / d);
}
#endif
