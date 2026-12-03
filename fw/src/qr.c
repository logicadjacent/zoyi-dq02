/* After the ISO/IEC 18004 procedure as laid out in Nayuki's QR Code generator (MIT). */
#include "qr.h"
#include <string.h>

#define VMAX 10
static const int8_t k_ecc[VMAX + 1] = { -1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26 };    /* level M, per block */
static const int8_t k_blocks[VMAX + 1] = { -1, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5 };

/* modules and the function-pattern mask as bits: this runs on a small RAM */
#define QB ((QR_MAX_SIZE * QR_MAX_SIZE + 7) / 8)
static uint8_t s_modb[QB], s_fnb[QB];
static int s_n;
static inline int bget(const uint8_t *b, int x, int y) { const int i = y * s_n + x; return b[i >> 3] >> (i & 7) & 1; }
static inline void bput(uint8_t *b, int x, int y, int v) { const int i = y * s_n + x; if (v) b[i >> 3] |= (uint8_t)(1 << (i & 7)); else b[i >> 3] &= (uint8_t)~(1 << (i & 7)); }
#define MOD(x, y) bget(s_modb, x, y)
#define FN(x, y) bget(s_fnb, x, y)

static int raw_modules(int v)
{
    int r = (16 * v + 128) * v + 64;
    if (v >= 2) { const int na = v / 7 + 2; r -= (25 * na - 10) * na - 55; if (v >= 7) r -= 36; }
    return r;
}
static int data_codewords(int v) { return raw_modules(v) / 8 - k_ecc[v] * k_blocks[v]; }

static void setf(int x, int y, bool dark) { if (x >= 0 && y >= 0 && x < s_n && y < s_n) { bput(s_modb, x, y, dark); bput(s_fnb, x, y, 1); } }

static uint8_t gmul(uint8_t x, uint8_t y)
{
    int z = 0;
    for (int i = 7; i >= 0; i--) { z = (z << 1) ^ ((z >> 7) * 0x11D); z ^= ((y >> i) & 1) * x; }
    return (uint8_t)z;
}

static void rs_remainder(const uint8_t *data, int len, const uint8_t *div, int deg, uint8_t *out)
{
    memset(out, 0, (size_t)deg);
    for (int i = 0; i < len; i++) {
        const uint8_t f = data[i] ^ out[0];
        memmove(out, out + 1, (size_t)deg - 1);
        out[deg - 1] = 0;
        for (int j = 0; j < deg; j++) out[j] ^= gmul(div[j], f);
    }
}

static int align_pos(int v, int *p)
{
    if (v == 1) return 0;
    const int na = v / 7 + 2, step = (v * 4 + na * 2 + 1) / (na * 2 - 2) * 2;
    p[0] = 6;
    for (int i = na - 1, pos = s_n - 7; i >= 1; i--, pos -= step) p[i] = pos;
    return na;
}

static void format_bits(int mask)
{
    const int data = 0 << 3 | mask;                /* level M = 00 */
    int rem = data;
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int b = (data << 10 | rem) ^ 0x5412;
#define BIT(i) ((b >> (i)) & 1)
    for (int i = 0; i <= 5; i++) setf(8, i, BIT(i));
    setf(8, 7, BIT(6)); setf(8, 8, BIT(7)); setf(7, 8, BIT(8));
    for (int i = 9; i < 15; i++) setf(14 - i, 8, BIT(i));
    for (int i = 0; i < 8; i++) setf(s_n - 1 - i, 8, BIT(i));
    for (int i = 8; i < 15; i++) setf(8, s_n - 15 + i, BIT(i));
    setf(8, s_n - 8, true);
#undef BIT
}

static void function_patterns(int v)
{
    for (int i = 0; i < s_n; i++) { setf(6, i, i % 2 == 0); setf(i, 6, i % 2 == 0); }
    const int fc[3][2] = { { 3, 3 }, { s_n - 4, 3 }, { 3, s_n - 4 } };
    for (int k = 0; k < 3; k++)
        for (int dy = -4; dy <= 4; dy++) for (int dx = -4; dx <= 4; dx++) {
            const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, d = ax > ay ? ax : ay;
            setf(fc[k][0] + dx, fc[k][1] + dy, d != 2 && d != 4);
        }
    int p[7];
    const int na = align_pos(v, p);
    for (int i = 0; i < na; i++) for (int j = 0; j < na; j++) {
        if ((i == 0 && j == 0) || (i == 0 && j == na - 1) || (i == na - 1 && j == 0)) continue;
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
            const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            setf(p[i] + dx, p[j] + dy, (ax > ay ? ax : ay) != 1);
        }
    }
    format_bits(0);                                 /* reserve the area */
    if (v >= 7) {
        int rem = v;
        for (int i = 0; i < 12; i++) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
        const long b = (long)v << 12 | rem;
        for (int i = 0; i < 18; i++) {
            const bool bit = (b >> i) & 1;
            const int a = s_n - 11 + i % 3, c = i / 3;
            setf(a, c, bit); setf(c, a, bit);
        }
    }
}

static bool mask_bit(int m, int x, int y)
{
    switch (m) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

static void apply_mask(int m)
{
    for (int y = 0; y < s_n; y++) for (int x = 0; x < s_n; x++) if (!FN(x, y) && mask_bit(m, x, y)) bput(s_modb, x, y, !MOD(x, y));
}

static long penalty(void)
{
    long p = 0;
    int dark = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int a = 0; a < s_n; a++) {
            int run = 0, prev = -1;
            for (int b = 0; b < s_n; b++) {
                const int m = pass ? MOD(a, b) : MOD(b, a);
                if (m == prev) { run++; if (run == 5) p += 3; else if (run > 5) p++; }
                else { run = 1; prev = m; }
                /* finder-like 1011101 with four light modules on one side */
                if (b >= 10) {
                    int w[11];
                    for (int k = 0; k < 11; k++) w[k] = pass ? MOD(a, b - 10 + k) : MOD(b - 10 + k, a);
                    static const int f1[11] = { 1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0 }, f2[11] = { 0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1 };
                    if (!memcmp(w, f1, sizeof w) || !memcmp(w, f2, sizeof w)) p += 40;
                }
            }
        }
    for (int y = 0; y < s_n; y++) for (int x = 0; x < s_n; x++) {
        dark += MOD(x, y);
        if (x < s_n - 1 && y < s_n - 1) {
            const int c = MOD(x, y);
            if (c == MOD(x + 1, y) && c == MOD(x, y + 1) && c == MOD(x + 1, y + 1)) p += 3;
        }
    }
    const int total = s_n * s_n;
    int k = 0;
    while ((dark * 20 - total * 10 < 0 ? total * 10 - dark * 20 : dark * 20 - total * 10) > total * (k + 1)) k++;
    return p + 10L * k;
}

bool qr_encode(qr_t *q, const char *text)
{
    const int len = (int)strlen(text);
    bool utf8 = false;                              /* announce UTF-8 (ECI 26) when it is not plain ASCII */
    for (int i = 0; i < len; i++) if ((uint8_t)text[i] >= 0x80) utf8 = true;
    const int eci = utf8 ? 12 : 0;
    int v = 1;
    while (v <= VMAX && eci + 4 + (v < 10 ? 8 : 16) + 8 * len > data_codewords(v) * 8) v++;
    q->size = 0;
    if (v > VMAX) return false;
    s_n = 17 + 4 * v;
    memset(s_modb, 0, sizeof s_modb);
    memset(s_fnb, 0, sizeof s_fnb);

    /* data codewords */
    static uint8_t dat[352], all[352];
    const int ndc = data_codewords(v);
    memset(dat, 0, sizeof dat);
    int bit = 0;
#define PUT(val, nb) do { for (int _i = (nb) - 1; _i >= 0; _i--, bit++) if (((val) >> _i) & 1) dat[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7)); } while (0)
    if (utf8) { PUT(7, 4); PUT(26, 8); }
    PUT(4, 4);
    PUT(len, v < 10 ? 8 : 16);
    for (int i = 0; i < len; i++) PUT((uint8_t)text[i], 8);
    const int cap = ndc * 8;
    int term = cap - bit < 4 ? cap - bit : 4;
    bit += term;
    bit = (bit + 7) & ~7;
    for (uint8_t pad = 0xEC; bit < cap; pad ^= 0xEC ^ 0x11) { PUT(pad, 8); }
#undef PUT

    /* error correction, interleaved */
    const int nb = k_blocks[v], ecl = k_ecc[v], raw = raw_modules(v) / 8;
    const int nshort = nb - raw % nb, slen = raw / nb;
    uint8_t div[30];
    memset(div, 0, sizeof div);
    div[ecl - 1] = 1;
    for (int i = 0, root = 1; i < ecl; i++) {
        for (int j = 0; j < ecl; j++) { div[j] = gmul(div[j], (uint8_t)root); if (j + 1 < ecl) div[j] ^= div[j + 1]; }
        root = gmul((uint8_t)root, 2);
    }
    static uint8_t blk[5][72];
    for (int i = 0, k = 0; i < nb; i++) {
        const int dl = slen - ecl + (i < nshort ? 0 : 1);
        uint8_t e[30];
        rs_remainder(dat + k, dl, div, ecl, e);
        memcpy(blk[i], dat + k, (size_t)dl);
        k += dl;
        if (i < nshort) { blk[i][dl] = 0; memcpy(blk[i] + dl + 1, e, (size_t)ecl); }
        else memcpy(blk[i] + dl, e, (size_t)ecl);
    }
    int n = 0;
    for (int i = 0; i <= slen; i++)
        for (int j = 0; j < nb; j++)
            if (i != slen - ecl || j >= nshort) all[n++] = blk[j][i];

    function_patterns(v);
    /* zigzag placement */
    int i = 0;
    for (int right = s_n - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < s_n; vert++)
            for (int j = 0; j < 2; j++) {
                const int x = right - j, up = ((right + 1) & 2) == 0, y = up ? s_n - 1 - vert : vert;
                if (!FN(x, y) && i < n * 8) { bput(s_modb, x, y, (all[i >> 3] >> (7 - (i & 7))) & 1); i++; }
            }
    }
    /* best mask */
    int best = 0;
    long bp = -1;
    for (int m = 0; m < 8; m++) {
        apply_mask(m);
        format_bits(m);
        const long p = penalty();
        if (bp < 0 || p < bp) { bp = p; best = m; }
        apply_mask(m);
    }
    apply_mask(best);
    format_bits(best);

    q->size = s_n;
    memset(q->bits, 0, sizeof q->bits);
    for (int y = 0; y < s_n; y++) for (int x = 0; x < s_n; x++) if (MOD(x, y)) { const int k = y * s_n + x; q->bits[k >> 3] |= (uint8_t)(0x80 >> (k & 7)); }
    return true;
}
