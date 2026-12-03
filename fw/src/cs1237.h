/* CS1237 24-bit ADC (battery voltage): DOUT/DRDY = PE0, SCLK = PE1. 10 SPS, PGA 1.
 * Non-blocking: stock's driver can wait for DRDY forever. */
#ifndef CS1237_H
#define CS1237_H
#include <stdbool.h>
void cs1237_init(void);
bool cs1237_poll(float *volts);     /* true when a new raw voltage is available */
#endif
