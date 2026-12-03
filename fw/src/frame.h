/* Frame maths shared by the LCR and battery engines. */
#ifndef FRAME_H
#define FRAME_H
#include <stdint.h>
#include "cplx.h"
#define FRAME_N 128
typedef struct { cplx_t c; uint16_t min, max; } chan_t;
void frame_set_bin(uint32_t bin);
void frame_dft(const uint16_t *x, chan_t *out);

/* Mean without outliers; *spread = robust standard deviation (1.48 MAD). n <= 64. */
cplx_t robust_mean(const cplx_t *v, int n, float *spread);
#endif
