#include "logic.h"
#include "decode.h"
#include <stdio.h>
#include <string.h>

const char *const la_proto_name[LA_PROTOS] = { "UART", "I2C", "SPI", "1-WIRE", "CAN", "TIMING" };

#define TMASK 0x3FFFFFFFu

void la_init(la_t *a, uint32_t *ring, int ring_n)
{
    la_t keep = *a;
    memset(a, 0, sizeof *a);
    a->proto = keep.proto; a->fs = keep.fs > 0 ? keep.fs : 1e6f; a->baud = keep.baud; a->bits = keep.bits ? keep.bits : 8;
    a->parity = keep.parity; a->stop = keep.stop ? keep.stop : 1; a->uart_ch = keep.uart_ch ? keep.uart_ch : 1;
    a->swap = keep.swap; a->spi_fall = keep.spi_fall; a->can_rate = keep.can_rate ? keep.can_rate : 500000; a->inv = keep.inv;
    a->hwinv = keep.hwinv; a->off = keep.off;
    for (int ch = 0; ch < 2; ch++) { a->hi[ch] = keep.hi[ch]; a->lo[ch] = keep.lo[ch]; a->armed[ch] = keep.armed[ch]; a->sw[ch] = keep.sw[ch]; }   /* same gains */
    a->ring = ring;
    a->ring_n = ring_n;
    a->mn[0] = a->mn[1] = 4095;
    a->lv[0] = a->lv[1] = 1;
    for (int ch = 0; ch < 2; ch++) a->aw_hi[ch] = a->aw_lo[ch] = a->aw_per[ch] = 0xFFFFFFFF;
}

static void ann(la_t *a, int ch, uint32_t t, const char *s)
{
    la_ann_t *x = &a->ann[a->nann % LA_ANN];
    x->t = t;
    x->ch = (uint8_t)ch;
    snprintf(x->s, sizeof x->s, "%.9s", s);
    a->nann++;
}

/* CR, LF and CR+LF (or LF+CR) each end one line */
static void text_byte(la_t *a, int ch, uint8_t c)
{
    char h[8];
    if (c == '\r' || c == '\n') {
        if (a->eol[ch] && a->eol[ch] != c) { a->eol[ch] = 0; return; }     /* the second half of a pair */
        a->eol[ch] = c;
        dec_text_put('\n');
        return;
    }
    a->eol[ch] = 0;
    if (c >= 32 && c < 127) dec_text_put((char)c);
    else { snprintf(h, sizeof h, "<%02X>", c); dec_text_str(h); }
}

/* ---- UART ---- */
static const uint32_t k_bauds[] = { 300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 28800, 31250, 38400, 57600, 76800,
                                    115200, 230400, 250000, 460800, 500000, 921600, 1000000 };

float la_baud(const la_t *a, int ch)
{
    if (a->baud) return (float)a->baud;
    const float w = a->auto_w[ch];
    if (!(w >= 1.5f)) return 0;
    const float b = a->fs / w;
    for (unsigned i = 0; i < sizeof k_bauds / sizeof *k_bauds; i++)
        if (b > k_bauds[i] * 0.9f && b < k_bauds[i] * 1.1f) return (float)k_bauds[i];
    return b;
}

static void uart_bit(la_t *a, int ch, int lv)
{
    typeof(a->u[0]) *u = &a->u[ch];
    const int nd = a->bits, np = a->parity ? 1 : 0;
    const int k = u->k++;
    if (k == 0) { if (lv) u->busy = false; return; }                  /* not a start bit */
    if (k <= nd) { u->v |= (uint32_t)lv << (k - 1); return; }
    if (np && k == nd + 1) {
        int ones = lv;
        for (int i = 0; i < nd; i++) ones += u->v >> i & 1;
        if ((ones & 1) != (a->parity == 1)) u->v |= 1u << 30;         /* parity error */
        return;
    }
    /* stop bit */
    u->busy = false;
    char s[10];
    const uint8_t c = (uint8_t)(u->v & 0xFF);
    if (!lv && !(u->v & 0xFF)) { snprintf(s, sizeof s, "BRK"); dec_text_str("<BRK>"); }
    else if (!lv) { snprintf(s, sizeof s, "%02X!", c); dec_text_str("<FE>"); a->errors++; u->resync = true; }
    else {
        if (u->v >> 30) { snprintf(s, sizeof s, "%02X?", c); a->errors++; }
        else if (c >= 32 && c < 127) snprintf(s, sizeof s, "%c", c);
        else snprintf(s, sizeof s, "%02X", c);
        if (a->uart_ch == 3) {                                          /* both lines: mark changes of direction */
            static int lastch = -1;
            if (ch != lastch) { dec_text_str(ch ? "\n2> " : "\n1> "); lastch = ch; }
        }
        text_byte(a, ch, c);
    }
    ann(a, ch, u->t0, s);
}

static void uart_advance(la_t *a, int ch, uint32_t t, int lv)
{
    typeof(a->u[0]) *u = &a->u[ch];
    const float bl = a->bl[ch];
    if (bl < 1.5f) { u->busy = false; return; }
    const int total = 1 + a->bits + (a->parity ? 1 : 0) + 1;
    while (u->busy && u->k < total && (float)(int32_t)(t - u->t0) >= u->next) {
        uart_bit(a, ch, lv);
        u->next = (0.5f + (float)u->k) * bl - 0.5f * a->skew[ch];
    }
}

/* ---- CAN ---- */
static void can_frame_done(la_t *a, bool ok)
{
    typeof(a->can) *c = &a->can;
    /* fields from the destuffed bits in c->b (MSB first): 1 SOF, 11 ID, RTR, IDE, r0, 4 DLC, data, 15 CRC */
    #define BIT(i) ((c->b[(i) >> 3] >> (7 - ((i) & 7))) & 1)
    uint32_t id = 0;
    int p = 1;
    for (int i = 0; i < 11; i++) id = id << 1 | BIT(p + i);
    p += 11;
    int rtr = BIT(p), ide = BIT(p + 1);
    p += 3;
    if (ide) {                                  /* SRR, IDE, 18 more id bits, RTR, r1, r0 */
        p -= 1;
        for (int i = 0; i < 18; i++) id = id << 1 | BIT(p + i);
        p += 18;
        rtr = BIT(p);
        p += 3;
    }
    int dlc = 0;
    for (int i = 0; i < 4; i++) dlc = dlc << 1 | BIT(p + i);
    p += 4;
    char line[80], s[10];
    int k = snprintf(line, sizeof line, ide ? "%08lX%s [%d]" : "%03lX%s [%d]", (unsigned long)id, rtr ? " RTR" : "", dlc);
    const int nb = rtr ? 0 : dlc > 8 ? 8 : dlc;
    for (int i = 0; i < nb; i++) {
        int v = 0;
        for (int j = 0; j < 8; j++) v = v << 1 | BIT(p + i * 8 + j);
        k += snprintf(line + k, sizeof line - (size_t)k, " %02X", v);
    }
    #undef BIT
    k += snprintf(line + k, sizeof line - (size_t)k, ok ? "\n" : " CRC!\n");
    if (!ok) a->errors++;
    dec_text_str(line);
    snprintf(s, sizeof s, "%03lX%s", (unsigned long)(id & 0xFFF), ok ? "" : "!");
    ann(a, 0, c->te, s);
}

static void can_bit(la_t *a, int bit)
{
    typeof(a->can) *c = &a->can;
    if (c->run == 5) {                          /* a stuff bit: must differ, and is dropped */
        if (bit == c->prev) { dec_text_str("<stuff error>\n"); a->errors++; c->state = 2; return; }
        c->run = 1;
        c->prev = bit;
        return;
    }
    c->run = bit == c->prev ? c->run + 1 : 1;
    c->prev = bit;
    if (c->bitc < (int)sizeof c->b * 8) {
        if (bit) c->b[c->bitc >> 3] |= (uint8_t)(0x80 >> (c->bitc & 7));
        c->bitc++;
    }
    /* CRC-15 over everything up to the CRC field */
    const int n = c->bitc;
    /* where the CRC field begins: needs IDE and DLC, known after enough bits */
    #define B(i) ((c->b[(i) >> 3] >> (7 - ((i) & 7))) & 1)
    if (n >= 19) {
        const int ide = B(13);
        const int dlc_at = ide ? 1 + 11 + 1 + 1 + 18 + 1 + 2 : 1 + 11 + 1 + 1 + 1;
        if (n >= dlc_at + 4) {
            int dlc = 0;
            for (int i = 0; i < 4; i++) dlc = dlc << 1 | B(dlc_at + i);
            const int rtr = ide ? B(dlc_at - 3) : B(12);
            const int crc_at = dlc_at + 4 + (rtr ? 0 : 8 * (dlc > 8 ? 8 : dlc));
            if (n == crc_at + 15) {
                uint16_t crc = 0;
                for (int i = 0; i < crc_at; i++) {
                    const int nxt = B(i) ^ (crc >> 14 & 1);
                    crc = (uint16_t)((crc << 1) & 0x7FFF);
                    if (nxt) crc ^= 0x4599;
                }
                uint16_t got = 0;
                for (int i = 0; i < 15; i++) got = (uint16_t)(got << 1 | B(crc_at + i));
                can_frame_done(a, crc == got);
                c->state = 2;                   /* wait for the bus to go idle */
            }
        }
    }
    #undef B
}

static void can_advance(la_t *a, uint32_t t, int lv)
{
    typeof(a->can) *c = &a->can;
    const float bl = a->fs / (float)a->can_rate;
    if (bl < 2) return;
    while (c->state == 1) {
        /* sample point at 55 % (short bits at the highest rate); an edge is seen half a sample late */
        const float at = ((float)c->k + 0.55f) * bl - 0.5f;
        if ((float)(int32_t)(t - c->te) < at) break;
        c->k++;
        can_bit(a, lv);
        if (c->bitc > 120) c->state = 2;
    }
}

/* The first baud estimate needs 16 edges: about three typed characters. Decode them again from
 * the edge history once it is known, so the first keys at a terminal are not lost. The current
 * edge (t, the newest in the ring) is left to the caller. */
static void uart_replay(la_t *a, int ch, uint32_t t)
{
    typeof(a->u[0]) *u = &a->u[ch];
    const uint32_t head = a->head - 1, n = head < (uint32_t)a->ring_n ? head : (uint32_t)a->ring_n;
    const float bl = a->bl[ch];
    int old = 1;
    u->busy = false; u->resync = false;
    for (uint32_t k = n; k > 0; k--) {
        const uint32_t e = a->ring[(head - k) % (uint32_t)a->ring_n];
        if ((int)(e >> 1 & 1) != ch) continue;
        const uint32_t et = t - (((t & TMASK) - (e >> 2)) & TMASK), lv = e & 1;
        uart_advance(a, ch, et, old);
        if (u->resync && (float)(et - u->last) > bl * 10) u->resync = false;
        if (!u->busy && !u->resync && !lv && old) { u->busy = true; u->t0 = et; u->k = 0; u->v = 0; u->next = 0.5f * bl - 0.5f * a->skew[ch]; }
        u->last = et;
        old = (int)lv;
    }
}

/* ---- per edge ---- */
static void edge(la_t *a, int ch, int lv, uint32_t t)
{
    const int old = a->lv[ch];
    a->ring[a->head % (uint32_t)a->ring_n] = (t << 2) | (uint32_t)ch << 1 | (uint32_t)lv;
    a->head++;
    la_timing_t *tm = &a->tim[ch];
    tm->edges++;
    if (!a->pr_n[ch]) a->pr_first[ch] = (uint8_t)lv;
    if (a->pr_n[ch] < 0xFFFF) a->pr_n[ch]++;
    /* automatic baud rate and the skew (before rise / fall move on) */
    if (a->proto == LA_UART) {
        const uint32_t other = lv ? tm->fall : tm->rise, same = lv ? tm->rise : tm->fall;
        if (other) {                        /* the pulse that just ended: low if this edge rises */
            const uint32_t w = t - other;
            uint32_t *m = lv ? &a->aw_lo[ch] : &a->aw_hi[ch];
            if (w >= 1 && w < *m) *m = w;
        }
        if (same && !a->baud) {
            const uint32_t iv = t - same;
            if (iv >= 2 && iv < a->aw_per[ch]) a->aw_per[ch] = iv;
            if (a->auto_w[ch] > 0) {        /* an interval of a whole number of bits, by the last estimate */
                const float r = (float)iv / a->auto_w[ch];
                const int k = (int)(r + 0.5f);
                if (k >= 2 && k <= 6 && r - (float)k < 0.3f && r - (float)k > -0.3f) { a->aw_sum[ch] += (float)iv; a->aw_k[ch] += (uint32_t)k; }
            }
        }
        if (++a->aw_cnt[ch] >= (a->auto_w[ch] > 0 ? 64u : 16u)) {
            float rough = 1e30f;
            if (a->aw_hi[ch] != 0xFFFFFFFF && a->aw_lo[ch] != 0xFFFFFFFF) rough = 0.5f * (float)(a->aw_hi[ch] + a->aw_lo[ch]);
            if (a->aw_per[ch] != 0xFFFFFFFF && 0.5f * (float)a->aw_per[ch] < rough) rough = 0.5f * (float)a->aw_per[ch];
            bool first = false;
            if (!a->baud && rough < 1e29f) {
                /* the mean is better than the shortest; the shortest stays the upper bound (no multiple of a bit) */
                const float mean = a->aw_k[ch] >= 8 ? a->aw_sum[ch] / (float)a->aw_k[ch] : 0;
                first = !(a->auto_w[ch] > 0);
                a->auto_w[ch] = mean > 0 && mean < rough * 1.15f ? mean : rough;
                const float b = la_baud(a, ch);
                a->bl[ch] = b > 0 ? a->fs / b : 0;
            }
            /* skew: only from a window with one-bit pulses of both levels (their sum is two bits) */
            const float bl = a->bl[ch];
            if (bl > 0 && a->aw_hi[ch] != 0xFFFFFFFF && a->aw_lo[ch] != 0xFFFFFFFF) {
                const float hi = (float)a->aw_hi[ch], lo = (float)a->aw_lo[ch];
                if (hi + lo > 1.6f * bl && hi + lo < 2.4f * bl) {
                    float d = 0.5f * (hi - lo);
                    if (d > 0.45f * bl) d = 0.45f * bl;
                    if (d < -0.45f * bl) d = -0.45f * bl;
                    a->skew[ch] += (a->skew_n[ch] ? 0.5f : 1.0f) * (d - a->skew[ch]);
                    if (a->skew_n[ch] < 255) a->skew_n[ch]++;
                }
            }
            if (first && a->bl[ch] >= 1.5f && (a->uart_ch >> ch & 1)) uart_replay(a, ch, t);
            a->aw_hi[ch] = a->aw_lo[ch] = a->aw_per[ch] = 0xFFFFFFFF;
            a->aw_cnt[ch] = a->aw_k[ch] = 0;
            a->aw_sum[ch] = 0;
        }
    }
    if (a->proto == LA_TIMING || a->proto == LA_UART) {          /* only where needed: floats are dear here */
        if (lv) {
            if (tm->rise && t - tm->rise < (uint32_t)(a->fs * 2)) tm->period += (tm->period > 0 ? 0.2f : 1.0f) * ((float)(t - tm->rise) - tm->period);
            tm->rise = t;
        } else {
            if (tm->rise && t - tm->rise < (uint32_t)(a->fs * 2)) tm->high += (tm->high > 0 ? 0.2f : 1.0f) * ((float)(t - tm->rise) - tm->high);
            tm->fall = t;
        }
    }

    switch (a->proto) {
    case LA_UART:
        if (a->uart_ch >> ch & 1) {
            uart_advance(a, ch, t, old);
            /* after a framing error, wait for a quiet line (one frame long) before the next start bit */
            if (a->u[ch].resync && a->bl[ch] > 0 && (float)(t - a->u[ch].last) > a->bl[ch] * 10) a->u[ch].resync = false;
            if (!a->u[ch].busy && !a->u[ch].resync && !lv && old) {
                typeof(a->u[0]) *u = &a->u[ch];
                const float bl = a->bl[ch];
                if (bl >= 1.5f) { u->busy = true; u->t0 = t; u->k = 0; u->v = 0; u->next = 0.5f * bl - 0.5f * a->skew[ch]; }
            }
        }
        break;
    case LA_I2C: {
        const int sda = a->swap ? 1 : 0, scl = 1 - sda;
        if (ch == sda && a->lv[scl]) {
            if (!lv) { dec_text_str(a->i2c.active ? " Sr " : "S "); a->i2c.active = true; a->i2c.first = true; a->i2c.bits = 0; a->i2c.v = 0; ann(a, ch, t, "S"); }
            else if (a->i2c.active) { dec_text_str("P\n"); a->i2c.active = false; ann(a, ch, t, "P"); }
        } else if (ch == scl && lv && a->i2c.active) {
            const int bit = a->lv[sda];
            if (a->i2c.bits < 8) { a->i2c.v = a->i2c.v << 1 | (uint32_t)bit; a->i2c.bits++; if (a->i2c.bits == 1) a->i2c.last = t; }
            else {
                char s[12];
                const uint8_t v = (uint8_t)a->i2c.v;
                if (a->i2c.first) snprintf(s, sizeof s, "%02X%c%c", v >> 1, v & 1 ? 'R' : 'W', bit ? '-' : '+');
                else snprintf(s, sizeof s, "%02X%c", v, bit ? '-' : '+');
                dec_text_str(s);
                dec_text_put(' ');
                ann(a, sda, a->i2c.last, s);
                if (!bit) { } else a->errors += a->i2c.first;      /* address not acknowledged */
                a->i2c.first = false; a->i2c.bits = 0; a->i2c.v = 0;
            }
        }
        break;
    }
    case LA_SPI: {
        const int data = a->swap ? 1 : 0, clk = 1 - data;
        if (ch == clk && lv == (a->spi_fall ? 0 : 1)) {
            if (a->spi.last && a->spi.open) a->spi.per = t - a->spi.last;
            a->spi.last = t;
            a->spi.open = true;
            a->spi.v = a->spi.v << 1 | a->lv[data];
            if (++a->spi.bits == 8) {
                char s[6];
                snprintf(s, sizeof s, "%02X", (unsigned)(a->spi.v & 0xFF));
                dec_text_str(s); dec_text_put(' ');
                ann(a, data, t, s);
                a->spi.bits = 0; a->spi.v = 0;
            }
        }
        break;
    }
    case LA_1WIRE:
        if (ch != 0) break;
        if (!lv) a->ow.fall = t;
        else if (a->ow.fall) {
            const float us = (float)(t - a->ow.fall) * 1e6f / a->fs;
            if (us > 400) { dec_text_str("\nR "); a->ow.reset = true; a->ow.bits = 0; a->ow.v = 0; ann(a, 0, a->ow.fall, "RST"); }
            else if (a->ow.reset && us > 50) { dec_text_str("P "); a->ow.reset = false; ann(a, 0, a->ow.fall, "PRES"); }
            else {
                a->ow.reset = false;
                a->ow.v |= (uint32_t)(us < 15 ? 1 : 0) << a->ow.bits;
                if (++a->ow.bits == 8) {
                    char s[6];
                    snprintf(s, sizeof s, "%02X", (unsigned)a->ow.v);
                    dec_text_str(s); dec_text_put(' ');
                    ann(a, 0, t, s);
                    a->ow.bits = 0; a->ow.v = 0;
                }
            }
        }
        break;
    case LA_CAN:
        if (ch != 0) break;
        can_advance(a, t, old);
        if (a->can.state == 0 && !lv && old && t - a->can.last_rec >= (uint32_t)(a->fs / (float)a->can_rate * 10)) {
            memset(&a->can, 0, sizeof a->can);              /* start of frame: hard sync */
            a->can.state = 1; a->can.te = t; a->can.prev = -1;
        } else if (a->can.state == 1 && !lv) {             /* resynchronise on recessive -> dominant */
            const float bl = a->fs / (float)a->can_rate;
            const float pos = (float)(int32_t)(t - a->can.te) / bl;
            const uint32_t k = (uint32_t)(pos + 0.5f);
            a->can.te = t - (uint32_t)((float)k * bl);
        }
        if (lv) a->can.last_rec = t;
        break;
    default: break;
    }
    a->u[ch].last = t;
    a->lv[ch] = (uint8_t)lv;
}

static void tick(la_t *a, uint32_t t)
{
    if (a->proto == LA_UART)
        for (int ch = 0; ch < 2; ch++) if (a->uart_ch >> ch & 1) uart_advance(a, ch, t, a->lv[ch]);
    if (a->proto == LA_CAN) {
        can_advance(a, t, a->lv[0]);
        if (a->can.state == 2 && a->lv[0] && t - a->can.last_rec >= (uint32_t)(a->fs / (float)a->can_rate * 7)) a->can.state = 0;
        if (a->can.state == 2 && !a->lv[0]) a->can.last_rec = t;
    }
    if (a->proto == LA_SPI && a->spi.open && a->spi.per && t - a->spi.last > 16 * a->spi.per + (uint32_t)(a->fs * 20e-6f)) {
        dec_text_put('\n');                     /* the clock stopped: end of a transfer */
        a->spi.open = false; a->spi.bits = 0; a->spi.v = 0;
    }
}

/* One channel's samples: min/max and the threshold crossings. Everything the loop needs is in
 * locals: through the struct, every sample reloaded it after each edge() call, which cost about
 * half of the interrupt's time at 500 kS/s and more than all of it at 1 MS/s. Edges of both
 * channels are kept in sample order (I2C and SPI need it), so the two channels go sample by
 * sample. */
void la_block(la_t *a, const uint16_t *c1, const uint16_t *c2, int n)
{
    uint16_t mn0 = a->mn[0], mx0 = a->mx[0], mn1 = a->mn[1], mx1 = a->mx[1];
    const uint32_t t0 = a->t;
    /* At most one edge per 4 samples a block: more is noise or a signal too fast for the rate,
     * and would take the interrupt longer than the block lasts. Such a channel is switched off
     * until the next thresholds (100 ms later). */
    const int bud = a->budget > 0 && a->budget < n / 4 ? a->budget : n / 4;
    int b0 = bud, b1 = bud;
    bool on0 = a->armed[0], on1 = a->armed[1];
    const int inv0 = (a->inv ^ a->hwinv) & 1, inv1 = (a->inv ^ a->hwinv) >> 1 & 1;
    int raw0 = a->lv[0] ^ inv0, raw1 = a->lv[1] ^ inv1;     /* the level the ADC sees */
    const uint16_t lo0 = a->lo[0], hi0 = a->hi[0], lo1 = a->lo[1], hi1 = a->hi[1];
    for (int i = 0; i < n; i++) {
        const uint16_t v0 = c1[i], v1 = c2[i];
        if (v0 < mn0) mn0 = v0;
        if (v0 > mx0) mx0 = v0;
        if (v1 < mn1) mn1 = v1;
        if (v1 > mx1) mx1 = v1;
        if (on0 && (raw0 ? v0 < lo0 : v0 > hi0)) {
            if (--b0 < 0) { on0 = false; a->armed[0] = false; a->noisy[0]++; }
            else { raw0 ^= 1; edge(a, 0, raw0 ^ inv0, t0 + (uint32_t)i); }
        }
        if (on1 && (raw1 ? v1 < lo1 : v1 > hi1)) {
            if (--b1 < 0) { on1 = false; a->armed[1] = false; a->noisy[1]++; }
            else { raw1 ^= 1; edge(a, 1, raw1 ^ inv1, t0 + (uint32_t)i); }
        }
    }
    a->mn[0] = mn0; a->mx[0] = mx0; a->mn[1] = mn1; a->mx[1] = mx1;
    a->t = t0 + (uint32_t)n;
    tick(a, a->t);
}

void la_thresholds(la_t *a)
{
    for (int ch = 0; ch < 2; ch++) {
        const float b = la_baud(a, ch);
        a->bl[ch] = b > 0 ? a->fs / b : 0;
        const int mn = a->mn[ch], mx = a->mx[ch];
        a->mn[ch] = 4095; a->mx[ch] = 0;
        if (a->off >> ch & 1) { a->armed[ch] = false; continue; }
        if (mx - mn < 60) continue;             /* quiet: keep what we had (a line between bursts) */
        /* A line at rest shows only its noise: switching spikes of 100-150 mV on the meter, well
         * over the quiet limit. New thresholds from such a window sat in the noise, and typing
         * at a terminal (pauses between the keys) gave a flood of false edges (rc5). So a window
         * that does not cross the thresholds and swings less than half of the signal they came
         * from keeps them, and re-arms a channel that noise had switched off. */
        if (a->sw[ch] && mx - mn < a->sw[ch] / 2 && !(mn < a->lo[ch] && mx > a->hi[ch])) { a->armed[ch] = true; continue; }
        a->sw[ch] = (uint16_t)(mx - mn);
        const int mid = (mn + mx) / 2, h = (mx - mn) / 6;
        a->lo[ch] = (uint16_t)(mid - h);
        a->hi[ch] = (uint16_t)(mid + h);
        a->armed[ch] = true;
    }
}

int la_level_at(const la_t *a, int ch, uint32_t t, uint32_t *next)
{
    /* walk back through the history; the level before the first edge after t is the answer */
    const uint32_t head = a->head, n = head < (uint32_t)a->ring_n ? head : (uint32_t)a->ring_n;
    int lv = a->lv[ch];
    *next = 0;
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t e = a->ring[(head - 1 - k) % (uint32_t)a->ring_n];
        if ((int)(e >> 1 & 1) != ch) continue;
        const uint32_t et = e >> 2;
        if ((int32_t)((et - (t & TMASK)) << 2) <= 0) break;            /* at or before t */
        *next = et;
        lv = !(e & 1);
    }
    return lv;
}
