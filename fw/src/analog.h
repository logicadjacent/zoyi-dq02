/* Analog front end of the ZT-DQ02, as driven by stock firmware V1.1.2 (docs/measurement.md).
 *
 *  DAC1 (PA4) -> band filter (PB1/PB2) -> range resistor (CH444G via PC9/PC8) -> DUT
 *  DUT voltage  -> INA826 -> PGA113 #1 (CS PE6) -> ADC1 ch2 (PA2)
 *  range current-> INA826 -> PGA113 #2 (CS PE3) -> ADC3 ch1 (PA1)
 *  PGA113 SPI (bit-banged): SCLK PE5, DIO PE4.  PC2/PC3: low = LCR mode, high = battery-IR mode.
 */
#ifndef ANALOG_H
#define ANALOG_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define AN_RANGES      4
#define AN_FRAME       128

extern const float an_range_ohms[AN_RANGES];   /* 100, 1k, 10k, 100k */

void an_init(void);                             /* GPIO + ADC + DAC + DMA + timers */
void an_set_pga(int which, uint8_t gain_idx);   /* which: 1 = voltage (PE6), 2 = current (PE3) */
void an_set_step(uint8_t step);                 /* 0..13: range + PGA#2 gain, like stock */

/* LCR stimulus: sine on DAC1 plus DC bias, and the matching ADC sample clock. */
void an_set_stimulus(uint32_t freq_hz, float level_v, float bias_v);
uint32_t an_bin(void);                          /* DFT bin of the fundamental in a frame */

/* Battery-IR mode: 1 kHz on DAC2, other ADC inputs. amp: 1.4/0.7/0.3/0.1 (stock). */
void an_battery_start(float amp);
void an_battery_amp(float amp);
void an_battery_gain(bool x385);                /* ADC1 ch11 (x385) or ch10 (x35) */
void an_battery_sense(int sense);               /* 20, 200 or 2000 (PC2/PC3) */

/* Capture: a ring of buffers, filled from the DAC period interrupt. Take returns the oldest
 * complete frame or false; the buffers stay valid until an_frame_release(). */
void an_capture_restart(void);                  /* drop everything, e.g. after a range change */
bool an_frame_take(const uint16_t **v, const uint16_t **i);
void an_frame_release(void);

extern volatile uint32_t an_frames, an_dropped; /* frames captured / periods lost because the consumer was late */

/* Tools: generator on DAC1, one-shot captures from ADC1. The LCR / battery engines take the
 * hardware back with an_set_stimulus() / an_battery_start(). */
#define AN_CAP_MAX 4096
enum { AN_IN_KELVIN, AN_IN_BATT, AN_IN_COUNT };   /* BATT: the battery input at x35 */
/* wave: 0 sine 1 square 2 triangle 3 saw 4 noise; duty 0..1 (square, triangle); returns the real frequency */
float an_gen_start(float freq_hz, float level_v, int wave, float duty);
/* +-1 sequence, looped; spk: the same sequence on the speaker, from the same clock */
void an_gen_pattern(const int8_t *pat, uint32_t n, float rate, float level_v, bool spk);
void an_gen_stop(void);
void an_tools_input(int input, uint8_t gain_idx);
float an_cap_start(float fs, uint32_t n, bool sync);         /* returns the real sample rate */
bool an_cap_done(void);
/* continuous capture (decoders): samples minus 2048; overrun: the reader was too slow */
float an_stream_start(float fs);
uint32_t an_stream_read(int16_t *dst, uint32_t max, bool *overrun);
void an_stream_stop(void);
/* logic analyzer: both inputs continuously (Kelvin on ADC1 with PGA#1 gain1, the current input on
 * ADC3 with range step step2), n samples per buffer; cb gets each half from the DMA interrupt */
float an_logic_start(float fs, uint16_t *b1, uint16_t *b3, uint32_t n, uint8_t gain1, uint8_t step2,
                     void (*cb)(const uint16_t *c1, const uint16_t *c2, int n));
void an_logic_gain(uint8_t gain1, uint8_t step2);
void an_logic_stop(void);
uint32_t an_cap_left(void);
const uint16_t *an_cap_data(void);
/* The LCR engine's frame buffers (16 KB), idle while a tool owns the hardware: scratch for the
 * tools (the spectrum's waterfall). Gone once the LCR side runs again. */
void *an_tools_scratch(size_t *n);

float an_meter_battery(void);                   /* volts, 0 until the first reading; call ~10x/s */

#endif
