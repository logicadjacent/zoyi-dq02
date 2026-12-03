/* QR code encoder: byte mode, error correction level M, versions 1..10 (up to 213 bytes). */
#ifndef QR_H
#define QR_H
#include <stdint.h>
#include <stdbool.h>
#define QR_MAX_SIZE 57
typedef struct {
    int size;                                       /* modules per side, 0 = failed */
    uint8_t bits[(QR_MAX_SIZE * QR_MAX_SIZE + 7) / 8];  /* row-major, MSB first, 1 = dark */
} qr_t;
bool qr_encode(qr_t *q, const char *text);
static inline bool qr_get(const qr_t *q, int x, int y) { const int i = y * q->size + x; return q->bits[i >> 3] >> (7 - (i & 7)) & 1; }
#endif
