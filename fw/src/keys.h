/* Front-panel keys. Pins and polarity as the stock key scanner reads them.
 * Key-to-function names confirmed on hardware (fw v0.0.2). */
#ifndef KEYS_H
#define KEYS_H

#include <stdint.h>

enum {
    KEY_POWER = 1u << 0,   /* PB13, active low */
    KEY_FUNC  = 1u << 1,   /* PB7,  active HIGH  - main parameter (AUTO/L/C/R/Z) */
    KEY_HOLD  = 1u << 2,   /* PC5  - HOLD/REC */
    KEY_REL   = 1u << 3,   /* PC4  - REL/TOL */
    KEY_FREQ  = 1u << 4,   /* PB15 - frequency */
    KEY_LEVEL = 1u << 5,   /* PB14 - level  (confirmed on hardware) */
    KEY_SPEED = 1u << 6,   /* PA8  - speed  (confirmed on hardware) */
    KEY_XDQ   = 1u << 7,   /* PA10 - secondary parameter X/D/Q (also the USB-Boot key) */
    KEY_LEFT  = 1u << 8,   /* PB0 */
    KEY_RIGHT = 1u << 9,   /* PC7 */
    KEY_SETUP = 1u << 10,  /* PC6  - S/P, long: settings */
    KEY_UP    = 1u << 11,  /* PA6 */
    KEY_DOWN  = 1u << 12,  /* PA7 */
    KEY_COUNT = 13,
};

/* SHORT: released before 1 s.  LONG: held for 1 s (fires once, no SHORT afterwards). */
typedef enum { KEV_NONE = 0, KEV_SHORT, KEV_LONG } key_event_type_t;

typedef struct {
    key_event_type_t type;
    uint16_t keys;          /* bitmask of keys involved */
} key_event_t;

void keys_init(void);
void keys_scan_10ms(void);          /* from the 1 ms tick */
uint16_t keys_raw(void);            /* currently pressed */
int keys_get_event(key_event_t *ev);/* returns 1 if an event was dequeued */
void keys_inject(key_event_type_t t, uint16_t keys);   /* from the serial port */
const char *key_name(uint16_t key);
uint8_t keys_variant_straps(void);  /* PB5:PB4 (read by stock at boot to pick the splash) */

#endif
