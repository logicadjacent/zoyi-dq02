/* Analog errors that follow the hardware state (gain, range, frequency), not the part.
 * Identified on the meter, see docs/measurement.md ("Hardware model"). */
#ifndef HWMODEL_H
#define HWMODEL_H
#include <stdint.h>
#include "cplx.h"
/* Measured Z = true Z * hw_error(); the engine divides by it. */
cplx_t hw_error(uint32_t freq, uint8_t range, uint8_t g1, uint8_t g2);
cplx_t hw_open_migration(uint32_t freq);    /* calibration record version 2 -> 3 */
#endif
