/* C access to a ZOYI ZT-DQ02 LCR meter running the open firmware, over its USB serial port.
 * Linux, macOS (POSIX) and Windows. Two files: zoyi.h, zoyi.c. Command reference: docs/scpi.md.
 *
 *   zoyi_t *m = zoyi_open(NULL);           // finds the meter by its USB id 2E3C:5740
 *   zoyi_reading_t r;
 *   if (m && zoyi_read(m, &r) == 0) printf("%s %g %s\n", r.parameter, r.value, r.unit);
 *   zoyi_close(m);
 *
 * Functions return 0 (or a count) on success and a negative ZOYI_E* code on failure;
 * zoyi_error() describes the last failure. */
#ifndef ZOYI_H
#define ZOYI_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ZOYI_VID 0x2E3C
#define ZOYI_PID 0x5740

enum { ZOYI_OK = 0, ZOYI_EOPEN = -1, ZOYI_EIO = -2, ZOYI_ETIMEOUT = -3, ZOYI_EREPLY = -4, ZOYI_ENOTFOUND = -5, ZOYI_EARG = -6 };

typedef struct zoyi zoyi_t;

/* A reading (FETCh?). Values in base units: ohm, farad, henry, volt, degree C. */
typedef struct {
    double value, second;       /* NAN when OL / invalid */
    int valid;
    char function[8];           /* AUTO R C L Z ECAP BATT THERM */
    char parameter[4];          /* R C L Z V T */
    char secondary[4];          /* P (phase, degrees) D Q R X Z */
    char unit[8], second_unit[8];   /* UTF-8: "Ω" "F" "H" "V" "°C" "°" "" */
    char circuit[4];            /* SER / PAR */
    char speed[8], range[12];
    double frequency, level, bias;  /* Hz, V, V */
    int recorded;               /* RECORD number, 0 = asked for */
} zoyi_reading_t;

/* Serial ports: names[i] gets a device name (/dev/ttyACM0, COM5). meter_only: only the meter's USB id.
 * Returns the number found (at most max). */
int zoyi_list_ports(char names[][64], int max, int meter_only);

/* port: NULL = search by USB id. */
zoyi_t *zoyi_open(const char *port);
void zoyi_close(zoyi_t *m);
const char *zoyi_error(const zoyi_t *m);       /* also for m == NULL: the last zoyi_open failure */

/* One command line; reply lines are written to reply joined with '\n' (may be NULL).
 * Returns the number of reply lines. */
int zoyi_query(zoyi_t *m, const char *cmd, char *reply, size_t n, int timeout_ms);
/* A setting: fails with ZOYI_EREPLY when the meter rejects it (error queue / "ERR ..."). */
int zoyi_command(zoyi_t *m, const char *fmt, ...);

int zoyi_identity(zoyi_t *m, char *buf, size_t n);
int zoyi_read(zoyi_t *m, zoyi_reading_t *r);
int zoyi_parse_reading(const char *line, zoyi_reading_t *r);
int zoyi_mode(zoyi_t *m, char *buf, size_t n);
int zoyi_set_mode(zoyi_t *m, const char *mode);         /* AUTO R C L Z ECAP BATT THERM GEN SCOPE LOGIC FFT SWEEP LAT DTMF IR HAM TIMER */
int zoyi_key(zoyi_t *m, const char *key, int long_press);   /* FUNC HOLD REL FREQ LEVEL SPEED XDQ LEFT RIGHT SETUP UP DOWN POWER */
int zoyi_set_frequency(zoyi_t *m, double hz);           /* 100 120 1000 10000 100000 */
int zoyi_set_level(zoyi_t *m, double volts);            /* 0.6 0.3 0.1 */
int zoyi_set_speed(zoyi_t *m, const char *speed);       /* QUICK FAST MED SLOW */
double zoyi_battery(zoyi_t *m);                         /* meter supply, V; NAN on error */

/* Screen: rgb gets 320 x 240 x 3 bytes. */
int zoyi_screenshot(zoyi_t *m, uint8_t *rgb, int *w, int *h);
int zoyi_write_ppm(const char *path, const uint8_t *rgb, int w, int h);

/* Decoders (DTMF, IR, ham): the text so far, '\n' between lines. */
int zoyi_decoder_text(zoyi_t *m, char *buf, size_t n);

/* Readings recorded on the meter (HOLD > Record) arrive unasked; set a callback to get them. */
void zoyi_on_record(zoyi_t *m, void (*cb)(const zoyi_reading_t *r, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif
#endif
