/* Number formatting with the unit policy of the UI (UTF-8 units). */
#ifndef FMT_H
#define FMT_H
#include <stddef.h>
typedef enum { U_OHM, U_FARAD, U_HENRY, U_VOLT, U_DEG, U_NONE, U_PERCENT, U_CELSIUS } unit_t;
/* num: e.g. "0.5123", unit: e.g. "kΩ". digits = significant digits (4..6). */
void fmt_value(float v, unit_t u, int digits, char *num, size_t nn, char *unit, size_t nu);
/* A live reading with an SI prefix (n µ m k M G) and always the same number of significant
 * digits, trailing zeros kept: "12.10Hz", "1.000kHz". Right-aligned, the decimal point then only
 * moves when the value crosses a decade. */
void fmt_si(char *b, size_t n, float v, const char *unit, int digits);
#endif
