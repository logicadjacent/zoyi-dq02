#include "decode.h"
#include "dsp.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define TWO_PI 6.28318531f

/* ---- text ring ---- */
dec_text_t g_dec_text;
void dec_text_put(char c) { g_dec_text.t[g_dec_text.n++ % DEC_TEXT] = c; }
void dec_text_str(const char *s) { while (*s) dec_text_put(*s++); }
void dec_text_clear(void) { g_dec_text.n = 0; }

/* ---- oscillator and filters ---- */
void osc_set(osc_t *o, float f, float fs)
{
    if (o->c == 0 && o->s == 0) o->c = 1;
    o->wc = cosf(TWO_PI * f / fs);
    o->ws = sinf(TWO_PI * f / fs);
}

static inline void osc_step(osc_t *o)
{
    const float c = o->c * o->wc - o->s * o->ws, s = o->c * o->ws + o->s * o->wc;
    o->c = c; o->s = s;
    if (++o->n >= 512) {                    /* keep |phasor| = 1 */
        const float m = 1.0f / sqrtf(c * c + s * s);
        o->c *= m; o->s *= m; o->n = 0;
    }
}

static void lp_set(lp_t *f, float bw, float fs) { f->a = 1.0f - expf(-TWO_PI * bw / fs); }

static inline void lp_run(lp_t *f, float *i, float *q)
{
    f->i1 += f->a * (*i - f->i1); f->q1 += f->a * (*q - f->q1);
    f->i2 += f->a * (f->i1 - f->i2); f->q2 += f->a * (f->q1 - f->q2);
    *i = f->i2; *q = f->q2;
}

/* ======================= DTMF ======================= */
const float dtmf_freq[8] = { 697, 770, 852, 941, 1209, 1336, 1477, 1633 };
static const char k_dtmf[4][4] = { { '1', '2', '3', 'A' }, { '4', '5', '6', 'B' }, { '7', '8', '9', 'C' }, { '*', '0', '#', 'D' } };

void dtmf_init(dtmf_t *d) { memset(d, 0, sizeof *d); for (int i = 0; i < 8; i++) d->lvl[i] = -120; d->rms = -120; }

static float dbfs(float p) { return 10 * log10f(p + 1e-12f); }       /* p: mean square / 2048^2 */

static void dtmf_block(dtmf_t *d)
{
    float pw[8];
    const float n = DTMF_N, ms = (float)(d->e / n);
    for (int i = 0; i < 8; i++) {
        const float cf = 2 * cosf(TWO_PI * dtmf_freq[i] / DEC_FS), s1 = d->q[i][0], s2 = d->q[i][1];
        pw[i] = (s1 * s1 + s2 * s2 - cf * s1 * s2) / (n * n / 4);         /* amplitude^2 */
        d->lvl[i] = dbfs(pw[i] / 2 / (2048.0f * 2048.0f));
    }
    d->rms = dbfs(ms / (2048.0f * 2048.0f));
    int r = 0, c = 4;
    for (int i = 1; i < 4; i++) if (pw[i] > pw[r]) r = i;
    for (int i = 5; i < 8; i++) if (pw[i] > pw[c]) c = i;
    char k = 0;
    const float tones = (pw[r] + pw[c]) / 2;            /* mean square of the two */
    bool ok = tones > 0.5f * ms && pw[r] > 64 && pw[c] > 64;  /* most of the energy; amplitude above 8 counts */
    ok = ok && pw[r] < 6.3f * pw[c] && pw[c] < 6.3f * pw[r];  /* twist within 8 dB */
    for (int i = 0; i < 4 && ok; i++) if (i != r && pw[i] * 4 > pw[r]) ok = false;
    for (int i = 4; i < 8 && ok; i++) if (i != c && pw[i] * 4 > pw[c]) ok = false;
    if (ok) k = k_dtmf[r][c - 4];
    /* two blocks in a row (53 ms) make a digit. It is over after two blocks in a row without it
     * (the standard pause is 40 ms at least): one bad block in a long tone (a gain step, a burst
     * of noise) used to end it, and the same digit came again. */
    if (k && k == d->cand) d->cand_n++; else { d->cand = k; d->cand_n = 1; }
    if (k && d->cand_n == 2 && d->cur != k) { d->cur = k; dec_text_put(k); }
    if (k && k == d->cur) d->miss = 0;
    else if (d->cur && ++d->miss >= 2) { d->cur = 0; d->miss = 0; }
    d->nblk++;
}

void dtmf_feed(dtmf_t *d, const int16_t *x, int n)
{
    static float cf[8];
    if (!cf[0]) for (int i = 0; i < 8; i++) cf[i] = 2 * cosf(TWO_PI * dtmf_freq[i] / DEC_FS);
    for (int j = 0; j < n; j++) {
        const float v = x[j];
        for (int i = 0; i < 8; i++) {
            const float s0 = v + cf[i] * d->q[i][0] - d->q[i][1];
            d->q[i][1] = d->q[i][0]; d->q[i][0] = s0;
        }
        d->e += (double)v * v;
        if (++d->k == DTMF_N) {
            dtmf_block(d);
            memset(d->q, 0, sizeof d->q);
            d->k = 0; d->e = 0;
        }
    }
}

/* ======================= IR remotes ======================= */
void ir_init(ir_t *r) { memset(r, 0, sizeof *r); r->peak = 50; }

static bool near(int d, int ref) { int tol = ref * 3 / 10 + 120; return d > ref - tol && d < ref + tol; }

/* pulse-distance coding: mark m, space s0 (0) / s1 (1), LSB first */
static int pd_bits(const uint16_t *d, int n, int m, int s0, int s1, int nbits, uint32_t *v, uint32_t *v2)
{
    *v = 0; if (v2) *v2 = 0;
    int k = 0;
    for (; k < nbits; k++) {
        if (2 * k + 1 >= n || !near(d[2 * k], m)) break;
        const int s = d[2 * k + 1];
        int bit;
        if (near(s, s0)) bit = 0;
        else if (near(s, s1) || (2 * k + 2 >= n && s > s1)) bit = 1;
        else break;
        if (k < 32) *v |= (uint32_t)bit << k; else if (v2) *v2 |= (uint32_t)bit << (k - 32);
    }
    return k;
}

/* Manchester: durations -> half-bit levels (1 = IR on), unit t us */
static int halves(const uint16_t *d, int n, int t, uint8_t *lv, int max, int skip)
{
    int k = 0;
    for (int i = skip; i < n && k < max; i++) {
        const int u = (d[i] + t / 2) / t;
        if (u < 1 || u > 6) { if (i == n - 1 || u > 6) { /* final space: fill one half */ if ((i - skip) & 1) { lv[k++] = 0; } break; } return -1; }
        for (int j = 0; j < u && k < max; j++) lv[k++] = (uint8_t)(((i - skip) & 1) == 0);
    }
    return k;
}

bool ir_decode(const uint16_t *d, int n, ir_code_t *c)
{
    memset(c, 0, sizeof *c);
    c->npulse = n;
    uint32_t v, v2;
    if (n >= 3 && near(d[0], 9000) && near(d[1], 2250) && n <= 4) { snprintf(c->proto, sizeof c->proto, "NEC"); c->repeat = c->ok = true; return true; }
    if (n >= 66 && near(d[0], 9000) && near(d[1], 4500) && pd_bits(d + 2, n - 2, 560, 560, 1690, 32, &v, 0) == 32) {
        const uint8_t a = v & 0xFF, na = v >> 8 & 0xFF, cm = v >> 16 & 0xFF, ncm = v >> 24;
        snprintf(c->proto, sizeof c->proto, (uint8_t)(cm ^ ncm) == 0xFF ? "NEC" : "NEC32");
        c->addr = (uint8_t)(a ^ na) == 0xFF ? a : (v & 0xFFFF);
        c->cmd = (uint8_t)(cm ^ ncm) == 0xFF ? cm : v >> 16;
        if ((uint8_t)(a ^ na) != 0xFF && (uint8_t)(cm ^ ncm) == 0xFF) snprintf(c->proto, sizeof c->proto, "NECext");
        c->bits = 32; c->ok = true; return true;
    }
    if (n >= 66 && near(d[0], 4500) && near(d[1], 4500) && pd_bits(d + 2, n - 2, 560, 560, 1690, 32, &v, 0) == 32) {
        snprintf(c->proto, sizeof c->proto, "Samsung");
        c->addr = v & 0xFFFF; c->cmd = v >> 16 & 0xFF; c->bits = 32;
        c->ok = (uint8_t)((v >> 16) ^ (v >> 24)) == 0xFF;
        return true;
    }
    if (n >= 34 && near(d[0], 8400) && near(d[1], 4200) && pd_bits(d + 2, n - 2, 525, 525, 1575, 16, &v, 0) == 16) {
        snprintf(c->proto, sizeof c->proto, "JVC"); c->addr = v & 0xFF; c->cmd = v >> 8 & 0xFF; c->bits = 16; c->ok = true; return true;
    }
    if (n >= 98 && near(d[0], 3456) && near(d[1], 1728) && pd_bits(d + 2, n - 2, 432, 432, 1296, 48, &v, &v2) == 48) {
        snprintf(c->proto, sizeof c->proto, "Kaseikyo");
        c->addr = v & 0xFFFF;                   /* vendor */
        c->cmd = v >> 16 | v2 << 16; c->bits = 48; c->ok = true; return true;
    }
    if (n >= 25 && near(d[0], 2400) && near(d[1], 600)) {         /* Sony: mark-length coding */
        uint32_t b = 0;
        int k = 0;
        for (; k < 20 && 2 + 2 * k < n; k++) {
            const int m = d[2 + 2 * k];
            if (near(m, 1200)) b |= 1u << k; else if (!near(m, 600)) break;
            if (3 + 2 * k < n && !near(d[3 + 2 * k], 600) && 3 + 2 * k != n - 1) break;
        }
        if (k == 12 || k == 15 || k == 20) {
            snprintf(c->proto, sizeof c->proto, "Sony%d", k);
            c->cmd = b & 0x7F; c->addr = b >> 7; c->bits = k; c->ok = true; return true;
        }
    }
    uint8_t lv[80];
    if (n >= 6 && near(d[0], 2666) && near(d[1], 889)) {           /* RC6 mode 0, T = 444 us */
        const int k = halves(d, n, 444, lv, 80, 2);
        if (k >= 2 + 6 + 4 + 32 - 1) {
            /* start bit (1 = on, off), mode bits, trailer (double), 16 data bits */
            int p = 0, bits = 0;
            uint32_t val = 0;
            bool okk = lv[0] == 1 && lv[1] == 0;
            p = 2;
            for (int i = 0; i < 3; i++, p += 2) { okk &= lv[p] != lv[p + 1]; }
            const int tog = lv[p];
            okk &= lv[p] == lv[p + 1] && lv[p + 2] == lv[p + 3] && lv[p] != lv[p + 2];
            p += 4;
            for (int i = 0; i < 16 && p + 1 < k + 1; i++, p += 2) {
                const int a = lv[p], b2 = p + 1 < k ? lv[p + 1] : !a;
                if (a == b2) { okk = false; break; }
                val = val << 1 | (uint32_t)a; bits++;
            }
            if (okk && bits == 16) {
                snprintf(c->proto, sizeof c->proto, "RC6");
                c->addr = val >> 8; c->cmd = val & 0xFF; c->bits = 16; c->repeat = tog; c->ok = true; return true;
            }
        }
    }
    if (n >= 10 && (near(d[0], 889) || near(d[0], 1778))) {        /* RC5, T = 889 us */
        lv[0] = 0;                              /* the first half of the start bit is dark */
        const int k = halves(d, n, 889, lv + 1, 79, 0) + 1;
        if (k >= 27) {
            uint32_t val = 0;
            bool okk = true;
            for (int i = 0; i < 14; i++) {
                const int a = lv[2 * i], b2 = 2 * i + 1 < k ? lv[2 * i + 1] : !a;
                if (a == b2) { okk = false; break; }
                val = val << 1 | (uint32_t)b2;  /* 1 = dark then light */
            }
            if (okk && (val >> 13) == 1) {
                snprintf(c->proto, sizeof c->proto, "RC5");
                c->addr = val >> 6 & 0x1F;
                c->cmd = (val & 0x3F) | ((~val >> 12 & 1) << 6);   /* field bit: inverted 7th command bit */
                c->repeat = val >> 11 & 1;              /* toggle */
                c->bits = 14; c->ok = true; return true;
            }
        }
    }
    snprintf(c->proto, sizeof c->proto, "unknown");
    return false;
}

bool ir_feed(ir_t *r, const int16_t *x, int n)
{
    const uint32_t gap = (uint32_t)(IR_FS * 150e-6f), end = (uint32_t)(IR_FS * 25e-3f);
    bool got = false;
    for (int i = 0; i < n; i++, r->t++) {
        const float v = x[i];
        if (!r->on) r->idle += 0.0005f * (v - r->idle);
        const float dv = fabsf(v - r->idle);
        r->peak *= 0.99998f;
        if (dv > r->peak) r->peak = dv;
        float thr = 0.3f * r->peak;
        if (thr < 30) thr = 30;
        const bool act = dv > thr;
        if (act) {
            if (r->on && r->t - r->lastact > 1) r->gaps++;
            r->lastact = r->t;
            if (!r->on) {
                if (r->n > 0 && r->n < IR_MAXP) r->dur[r->n++] = (uint16_t)((r->t - r->edge) * 1e6f / IR_FS > 65000 ? 65000 : (r->t - r->edge) * 1e6f / IR_FS);
                if (r->n == 0) { r->gaps = 0; r->n = 0; }
                r->on = true;
                r->edge = r->t;
                if (r->n == 0) r->n = 0;
            }
        } else if (r->on && r->t - r->lastact > gap) {
            r->on = false;
            const uint32_t m = r->lastact + 1 - r->edge;
            if (r->n < IR_MAXP) r->dur[r->n++] = (uint16_t)(m * 1e6f / IR_FS > 65000 ? 65000 : m * 1e6f / IR_FS);
            r->edge = r->lastact + 1;
        }
        if (!r->on && r->n > 0 && r->t - r->edge > end) {
            /* frame over (r->n is odd: it ends with a mark) */
            memcpy(r->shown, r->dur, (size_t)r->n * sizeof *r->dur);
            r->nshown = r->n;
            const bool mod = r->gaps > r->n;
            ir_decode(r->dur, r->n, &r->last);
            r->last.modulated = mod;
            r->frames++;
            r->n = 0;
            r->gaps = 0;
            got = true;
        }
    }
    return got;
}

/* ======================= ham radio ======================= */
const char *const ham_name[HAM_COUNT] = { "CW", "RTTY", "PSK", "APRS", "HELL", "SSTV" };

static void ham_char(char c) { dec_text_put(c); }

/* ---- CW ---- */
static const struct { const char *code; char c; } k_morse[] = {
    { ".-", 'A' }, { "-...", 'B' }, { "-.-.", 'C' }, { "-..", 'D' }, { ".", 'E' }, { "..-.", 'F' }, { "--.", 'G' }, { "....", 'H' },
    { "..", 'I' }, { ".---", 'J' }, { "-.-", 'K' }, { ".-..", 'L' }, { "--", 'M' }, { "-.", 'N' }, { "---", 'O' }, { ".--.", 'P' },
    { "--.-", 'Q' }, { ".-.", 'R' }, { "...", 'S' }, { "-", 'T' }, { "..-", 'U' }, { "...-", 'V' }, { ".--", 'W' }, { "-..-", 'X' },
    { "-.--", 'Y' }, { "--..", 'Z' }, { "-----", '0' }, { ".----", '1' }, { "..---", '2' }, { "...--", '3' }, { "....-", '4' },
    { ".....", '5' }, { "-....", '6' }, { "--...", '7' }, { "---..", '8' }, { "----.", '9' }, { ".-.-.-", '.' }, { "--..--", ',' },
    { "..--..", '?' }, { "-..-.", '/' }, { "-...-", '=' }, { ".-.-.", '+' }, { "-....-", '-' }, { ".--.-.", '@' }, { ".----.", '\'' },
    { "-.--.", '(' }, { "-.--.-", ')' }, { "---...", ':' }, { "-.-.-.", ';' }, { ".-..-.", '"' }, { "..--.-", '_' }, { "-.-.--", '!' },
};
const char *cw_code_of(char c)
{
    for (unsigned i = 0; i < sizeof k_morse / sizeof *k_morse; i++) if (k_morse[i].c == c) return k_morse[i].code;
    return 0;
}

static void cw_flush(cw_t *w)
{
    if (!w->clen) return;
    w->code[w->clen] = 0;
    char c = '*';
    for (unsigned i = 0; i < sizeof k_morse / sizeof *k_morse; i++) if (!strcmp(k_morse[i].code, w->code)) c = k_morse[i].c;
    ham_char(c);
    w->clen = 0;
}

static void cw_feed(ham_t *h, const int16_t *x, int n)
{
    cw_t *w = &h->u.cw;
    for (int k = 0; k < n; k++) {
        float i = x[k] * w->o.c, q = x[k] * w->o.s;
        osc_step(&w->o);
        lp_run(&w->f, &i, &q);
        if (++w->t % 8) continue;                       /* envelope at 1200 /s */
        const float e = sqrtf(i * i + q * q);
        w->env = e;
        /* signal level: quick up, slow down; noise: slow up, quick down */
        w->sig += (e > w->sig ? 0.05f : 0.0008f) * (e - w->sig);
        w->noise += (e < w->noise ? 0.05f : 0.0005f) * (e - w->noise);
        if (w->sig < w->noise) w->sig = w->noise;
        const float mid = w->noise + 0.5f * (w->sig - w->noise);
        const bool strong = w->sig > 2.5f * w->noise + 2;
        const bool on = w->on ? e > mid * 0.85f : (e > mid * 1.15f && strong);
        const float ms = (float)(w->t - w->edge) / 9.6f;
        if (on != w->on) {
            if (w->on) {                                /* end of a mark */
                const bool dash = ms > 2 * w->dot;
                if (ms > 8) {
                    if (w->clen < 8) w->code[w->clen++] = dash ? '-' : '.';
                    const float est = dash ? ms / 3 : ms;
                    w->dot += 0.25f * (est - w->dot);
                    if (w->dot < 15) w->dot = 15;
                    if (w->dot > 300) w->dot = 300;
                }
            }
            w->on = on;
            w->edge = w->t;
            if (on) w->word = false;
        } else if (!w->on) {
            if (ms > 2.2f * w->dot && w->clen) cw_flush(w);
            if (ms > 5.5f * w->dot && !w->word) { w->word = true; ham_char(' '); }
        }
    }
}

float ham_wpm(const ham_t *h) { return h->mode == HAM_CW ? 1200.0f / h->u.cw.dot : 0; }

/* ---- RTTY (ITA2) ---- */
static const char k_ltrs[32] = { 0, 'E', '\n', 'A', ' ', 'S', 'I', 'U', '\r', 'D', 'R', 'J', 'N', 'F', 'C', 'K',
                                 'T', 'Z', 'L', 'W', 'H', 'Y', 'P', 'Q', 'O', 'B', 'G', 0, 'M', 'X', 'V', 0 };
static const char k_figs[32] = { 0, '3', '\n', '-', ' ', '\'', '8', '7', '\r', '$', '4', '\a', ',', '!', ':', '(',
                                 '5', '"', ')', '2', '#', '6', '0', '1', '9', '?', '&', 0, '.', '/', ';', 0 };
int rtty_code_of(char c, bool *figs)
{
    for (int i = 0; i < 32; i++) if (k_ltrs[i] == c && c) { *figs = false; return i; }
    for (int i = 0; i < 32; i++) if (k_figs[i] == c && c) { *figs = true; return i; }
    return -1;
}

static void rtty_feed(ham_t *h, const int16_t *x, int n)
{
    rtty_t *r = &h->u.rtty;
    for (int k = 0; k < n; k++) {
        float mi = x[k] * r->om.c, mq = x[k] * r->om.s, si = x[k] * r->os.c, sq = x[k] * r->os.s;
        osc_step(&r->om); osc_step(&r->os);
        lp_run(&r->fm, &mi, &mq); lp_run(&r->fs, &si, &sq);
        const float m = mi * mi + mq * mq, s = si * si + sq * sq;
        float d = (m - s) / (m + s + 1e-3f);
        if (h->rev) d = -d;
        const bool mark = d > 0;
        if (r->state == 0) {
            if (!mark && r->lastmark && m + s > 50) { r->state = 1; r->pos = 0; r->bit = 0; r->val = 0; }
        } else {
            r->pos += 1;
            /* sample in the middle of each bit: start at 0.5, data 1.5 .. 5.5, stop 6.5 */
            const float at = (0.5f + (float)r->bit) * r->bitlen;
            if (r->pos >= at) {
                if (r->bit == 0) { if (mark) r->state = 0; }               /* a glitch, not a start bit */
                else if (r->bit <= 5) r->val |= (mark ? 1 : 0) << (r->bit - 1);
                else {
                    r->state = 0;
                    if (mark) {
                        if (r->val == 31) r->figs = false;
                        else if (r->val == 27) r->figs = true;
                        else {
                            const char c = r->figs ? k_figs[r->val] : k_ltrs[r->val];
                            if (c == '\n' || c == '\r') { if (c == '\n') ham_char('\n'); }
                            else if (c) ham_char(c);
                            if (c == ' ') r->figs = false;          /* unshift on space */
                        }
                    }
                }
                r->bit++;
            }
        }
        r->lastmark = mark;
    }
}

/* ---- PSK31 / PSK63, varicode ---- */
static const uint16_t k_vari[128] = {
    0x2AB, 0x2DB, 0x2ED, 0x377, 0x2EB, 0x35F, 0x2EF, 0x2FD, 0x2FF, 0xEF, 0x1D, 0x36F, 0x2DD, 0x1F, 0x375, 0x3AB,
    0x2F7, 0x2F5, 0x3AD, 0x3AF, 0x35B, 0x36B, 0x36D, 0x357, 0x37B, 0x37D, 0x3B7, 0x355, 0x35D, 0x3BB, 0x2FB, 0x37F,
    0x1, 0x1FF, 0x15F, 0x1F5, 0x1DB, 0x2D5, 0x2BB, 0x17F, 0xFB, 0xF7, 0x16F, 0x1DF, 0x75, 0x35, 0x57, 0x1AF,
    0xB7, 0xBD, 0xED, 0xFF, 0x177, 0x15B, 0x16B, 0x1AD, 0x1AB, 0x1B7, 0xF5, 0x1BD, 0x1ED, 0x55, 0x1D7, 0x2AF,
    0x2BD, 0x7D, 0xEB, 0xAD, 0xB5, 0x77, 0xDB, 0xFD, 0x155, 0x7F, 0x1FD, 0x17D, 0xD7, 0xBB, 0xDD, 0xAB,
    0xD5, 0x1DD, 0xAF, 0x6F, 0x6D, 0x157, 0x1B5, 0x15D, 0x175, 0x17B, 0x2AD, 0x1F7, 0x1EF, 0x1FB, 0x2BF, 0x16D,
    0x2DF, 0xB, 0x5F, 0x2F, 0x2D, 0x3, 0x3D, 0x5B, 0x2B, 0xD, 0x1EB, 0xBF, 0x1B, 0x3B, 0xF, 0x7,
    0x3F, 0x1BF, 0x15, 0x17, 0x5, 0x37, 0x7B, 0x6B, 0xDF, 0x5D, 0x1D5, 0x2B7, 0x1BB, 0x2B5, 0x2D7, 0x3B5,
};
uint16_t psk_varicode(char c) { return k_vari[(uint8_t)c & 0x7F]; }

static void psk_feed(ham_t *h, const int16_t *x, int n)
{
    psk_t *p = &h->u.psk;
    for (int k = 0; k < n; k++) {
        float i = x[k] * p->o.c, q = x[k] * p->o.s;
        osc_step(&p->o);
        lp_run(&p->f, &i, &q);
        p->acc += 1;
        if (p->acc < p->step) continue;
        p->acc -= p->step;
        const float a = sqrtf(i * i + q * q);
        p->amp[p->slot] += 0.04f * (a - p->amp[p->slot]);
        p->since++;
        /* one decision per symbol, at the best point; the point moves one slot at a time */
        if ((p->slot == p->best && p->since >= 10) || p->since >= 22) {
            p->since = 0;
            /* symbol: no phase change = 1, reversal = 0 */
            const float re = i * p->pi + q * p->pq, im = q * p->pi - i * p->pq;
            const int bit = re > 0;
            float err = atan2f(bit ? im : -im, bit ? re : -re);
            if (a > 4) p->afc += 0.02f * err;           /* phase drift per symbol -> frequency */
            p->quality += 0.05f * ((fabsf(re) / (sqrtf(re * re + im * im) + 1e-6f)) - p->quality);
            p->pi = i; p->pq = q;
            p->sh = p->sh << 1 | (uint32_t)bit;
            if ((p->sh & 3) == 0) {                     /* "00": the bits before it are a character */
                const uint32_t code = p->sh >> 2;
                if (code) for (int c = 0; c < 128; c++) if (k_vari[c] == code) {
                    if (c == '\n' || c == '\r') { if (c == '\n') ham_char('\n'); }
                    else if (c >= 32 && c < 127) ham_char((char)c);
                    break;
                }
                p->sh = 0;
            }
            if (p->sh > 0xFFF) p->sh &= 0xFFF;          /* longer than any code: junk */
            /* the best sampling point: largest average amplitude */
            int b = 0;
            for (int s = 1; s < 16; s++) if (p->amp[s] > p->amp[b]) b = s;
            const int dd = ((b - p->best + 24) & 15) - 8;           /* -8 .. 7 */
            if (dd) p->best = (p->best + (dd > 0 ? 1 : -1)) & 15;
            /* AFC: move the carrier towards the signal */
            if (fabsf(p->afc) > 0.05f) {
                const float rate = h->psk_rate == 63 ? 62.5f : 31.25f;
                h->tone -= p->afc * rate / TWO_PI * 0.5f;     /* the baseband turns backwards */
                osc_set(&p->o, h->tone, DEC_FS);
                p->afc = 0;
            }
        }
        p->slot = (p->slot + 1) & 15;
    }
}

/* ---- AFSK 1200 (Bell 202) / AX.25 ---- */
static uint16_t crc_x25(const uint8_t *b, int n)
{
    uint16_t c = 0xFFFF;
    for (int i = 0; i < n; i++) { c ^= b[i]; for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0x8408 : c >> 1; }
    return (uint16_t)~c;
}
uint16_t ax25_crc(const uint8_t *b, int n) { return crc_x25(b, n); }

static void ax25_call(const uint8_t *a, char *o)
{
    int k = 0;
    for (int i = 0; i < 6; i++) { const char c = (char)(a[i] >> 1); if (c != ' ') o[k++] = c; }
    const int ssid = a[6] >> 1 & 15;
    if (ssid) k += sprintf(o + k, "-%d", ssid);
    o[k] = 0;
}

static void ax25_frame(aprs_t *a)
{
    const int n = a->nb;
    if (n < 18) return;
    const uint16_t fcs = (uint16_t)(a->frame[n - 2] | a->frame[n - 1] << 8);
    if (crc_x25(a->frame, n - 2) != fcs) { a->bad++; return; }
    a->frames++;
    char call[12], line[128];
    int p = 14, k = 0;
    ax25_call(a->frame + 7, call);
    k += snprintf(line + k, sizeof line - (size_t)k, "%s>", call);
    ax25_call(a->frame, call);
    k += snprintf(line + k, sizeof line - (size_t)k, "%s", call);
    bool last = a->frame[13] & 1;
    while (!last && p + 7 <= n - 2) {
        ax25_call(a->frame + p, call);
        k += snprintf(line + k, sizeof line - (size_t)k, ",%s%s", call, a->frame[p + 6] & 0x80 ? "*" : "");
        last = a->frame[p + 6] & 1;
        p += 7;
    }
    dec_text_str(line);
    dec_text_put(':');
    for (int i = p + 2; i < n - 2; i++) { const char c = (char)a->frame[i]; dec_text_put(c >= 32 && c < 127 ? c : '.'); }
    dec_text_put('\n');
}

static void hdlc_bit(aprs_t *a, int bit)
{
    if (bit) {
        a->ones++;
        if (a->ones > 6) { a->inframe = false; a->nb = 0; }        /* abort */
    } else {
        if (a->ones == 6) {                                         /* flag */
            if (a->inframe && a->nbit == 7) {} /* flag ends with the 7 bits of it in byte */
            if (a->nb >= 18) ax25_frame(a);
            a->inframe = true; a->nb = 0; a->nbit = 0; a->byte = 0; a->ones = 0;
            return;
        }
        if (a->ones == 5) { a->ones = 0; return; }                  /* stuffed */
        a->ones = 0;
    }
    if (!a->inframe) return;
    a->byte = (uint8_t)(a->byte >> 1 | (bit ? 0x80 : 0));
    if (++a->nbit == 8) {
        if (a->nb < (int)sizeof a->frame) a->frame[a->nb++] = a->byte; else { a->inframe = false; a->nb = 0; }
        a->nbit = 0;
    }
}

static void aprs_feed(ham_t *h, const int16_t *x, int n)
{
    aprs_t *a = &h->u.aprs;
    for (int k = 0; k < n; k++) {
        /* one-bit (8 sample) correlations with both tones, as running sums */
        const float v = x[k];
        const float mi = v * a->om.c, mq = v * a->om.s, si = v * a->os.c, sq = v * a->os.s;
        osc_step(&a->om); osc_step(&a->os);
        const int j = a->k;
        a->smi += mi - a->bi[j]; a->smq += mq - a->bq[j]; a->ssi += si - a->ci[j]; a->ssq += sq - a->cq[j];
        a->bi[j] = mi; a->bq[j] = mq; a->ci[j] = si; a->cq[j] = sq;
        a->k = (j + 1) & 7;
        const float d = (a->smi * a->smi + a->smq * a->smq) - (a->ssi * a->ssi + a->ssq * a->ssq);
        const int tone = d > 0;
        /* clock: 8 samples per bit; transitions pull the phase towards 0 */
        /* the sign flips when the window straddles a bit edge: half a bit later it covers one bit */
        if ((d > 0) != (a->d > 0)) a->ph += (0.5f - a->ph) * 0.3f;
        a->d = d;
        a->ph += 1.0f / 8;
        if (a->ph >= 1) {                       /* the window covers the bit centred near here */
            a->ph -= 1;
            hdlc_bit(a, tone == a->last);       /* NRZI: no change = 1 */
            a->last = tone;
        }
    }
}

/* ---- Feld Hell: 245 pixels/s, 14 per column ---- */
static void hell_feed(ham_t *h, const int16_t *x, int n)
{
    hell_t *f = &h->u.hell;
    const float pix = DEC_FS / 245.0f;
    for (int k = 0; k < n; k++) {
        float i = x[k] * f->o.c, q = x[k] * f->o.s;
        osc_step(&f->o);
        lp_run(&f->f, &i, &q);
        const float e = sqrtf(i * i + q * q);
        f->acc += e; f->na++;
        f->pos += 1;
        if (f->pos < pix) continue;
        f->pos -= pix;
        const float m = f->acc / (float)f->na;
        f->acc = 0; f->na = 0;
        f->peak += (m > f->peak ? 0.3f : 0.002f) * (m - f->peak);
        const float r = f->peak > 1 ? m / f->peak : 0;
        f->col[f->row] = (uint8_t)(r > 0.75f ? 3 : r > 0.5f ? 2 : r > 0.25f ? 1 : 0);
        if (++f->row == 14) {
            f->row = 0;
            memcpy(f->cols[f->head], f->col, 14);
            f->head = (f->head + 1) % HELL_COLS;
            if (f->count < HELL_COLS) f->count++;
        }
    }
}

/* ---- SSTV ---- */
const char *const sstv_name[SSTV_MODES] = { "AUTO", "Martin 1", "Martin 2", "Scottie 1", "Scottie 2", "Robot 36" };
static const struct { uint8_t vis; float scan, line; int lines; } k_sstv[SSTV_MODES] = {
    [SSTV_M1] = { 44, 146.432f, 446.446f, 256 }, [SSTV_M2] = { 40, 73.216f, 226.798f, 256 },
    [SSTV_S1] = { 60, 138.240f, 428.220f, 256 }, [SSTV_S2] = { 56, 88.064f, 277.692f, 256 },
    [SSTV_R36] = { 8, 88.0f, 150.0f, 240 },
};
void (*sstv_line_out)(int y, int lines, const uint8_t *r, const uint8_t *g, const uint8_t *b);

int sstv_mode_of_vis(int vis) { for (int m = 1; m < SSTV_MODES; m++) if (k_sstv[m].vis == vis) return m; return 0; }
float sstv_line_ms(int m) { return k_sstv[m].line; }
float sstv_scan_ms(int m) { return k_sstv[m].scan; }
int sstv_lines(int m) { return k_sstv[m].lines; }

static uint8_t lum(float f) { const float v = (f - 1500) / 800 * 255; return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* channel segments of a line, in ms from the line start (the sync pulse) */
static int sstv_segment(int m, float t, float *u)
{
    const float sc = k_sstv[m].scan;
    switch (m) {
    case SSTV_M1: case SSTV_M2: {
        const float s0 = 4.862f + 0.572f;
        for (int c = 0; c < 3; c++) { const float a = s0 + c * (sc + 0.572f); if (t >= a && t < a + sc) { *u = (t - a) / sc; return c; } }
        return -1;                              /* G, B, R */
    }
    case SSTV_S1: case SSTV_S2: {
        /* sep 1.5, G, sep 1.5, B, sync 9, porch 1.5, R */
        const float g0 = 1.5f, b0 = g0 + sc + 1.5f, r0 = b0 + sc + 9.0f + 1.5f;
        if (t >= r0 && t < r0 + sc) { *u = (t - r0) / sc; return 2; }
        if (t >= g0 && t < g0 + sc) { *u = (t - g0) / sc; return 0; }
        if (t >= b0 && t < b0 + sc) { *u = (t - b0) / sc; return 1; }
        return -1;
    }
    default: {                                  /* Robot 36: sync 9, porch 3, Y 88, sep 4.5, porch 1.5, chroma 44 */
        const float y0 = 12.0f, c0 = y0 + 88 + 6.0f;
        if (t >= y0 && t < y0 + 88) { *u = (t - y0) / 88; return 0; }
        if (t >= y0 + 88 && t < y0 + 88 + 4.5f) { *u = 0; return 3; }   /* separator: which chroma */
        if (t >= c0 && t < c0 + 44) { *u = (t - c0) / 44; return 1; }
        return -1;
    }
    }
}

static uint8_t clamp8(float v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

static void sstv_line_done(sstv_t *s)
{
    static uint8_t r[320], g[320], b[320];
    uint8_t ch[3][320];
    for (int c = 0; c < 3; c++)
        for (int i = 0; i < 320; i++) {
            if (s->cnt[c][i]) ch[c][i] = lum(s->sum[c][i] / s->cnt[c][i]);
            else ch[c][i] = i ? ch[c][i - 1] : 0;
        }
    if (s->mode == SSTV_R36) {
        /* even lines carry R-Y, odd lines B-Y (separator 1500 / 2300 Hz) */
        const bool odd = s->sum[2][0] / (s->cnt[2][0] ? s->cnt[2][0] : 1) > 1900;
        if (!odd) { memcpy(s->y2, ch[0], 320); memcpy(s->cr, ch[1], 320); }
        else if (s->line > 0) {
            for (int line = 0; line < 2; line++) {
                const uint8_t *yy = line ? ch[0] : s->y2;
                for (int i = 0; i < 320; i++) {
                    const float Y = (yy[i] - 16) * 1.164f, V = (float)s->cr[i] - 128, U = (float)ch[1][i] - 128;
                    r[i] = clamp8(Y + 1.596f * V); g[i] = clamp8(Y - 0.813f * V - 0.391f * U); b[i] = clamp8(Y + 2.018f * U);
                }
                if (sstv_line_out) sstv_line_out(s->line - 1 + line, s->lines, r, g, b);
            }
        }
    } else if (sstv_line_out) sstv_line_out(s->line, s->lines, ch[2], ch[0], ch[1]);
    memset(s->sum, 0, sizeof s->sum);
    memset(s->cnt, 0, sizeof s->cnt);
}

void sstv_start(sstv_t *s, int m)
{
    s->mode = m;
    s->line = 0;
    s->lines = k_sstv[m].lines;
    s->line_len = k_sstv[m].line * DEC_FS / 1000;
    s->lt = 0;
    s->slant = 0;
    s->sync_run = 0;
    memset(s->sum, 0, sizeof s->sum);
    memset(s->cnt, 0, sizeof s->cnt);
    /* Scottie starts with a sync of its own before the first line */
    if (m == SSTV_S1 || m == SSTV_S2) s->lt = -9.0f * DEC_FS / 1000;
}

static void sstv_vis(sstv_t *s)
{
    /* hist: 10 ms averages, newest last. Leader 300 ms 1900 Hz, break 10 ms 1200, leader 300 ms,
     * start bit 30 ms 1200, 8 bits x 30 ms (1100 = 1, 1300 = 0, LSB first, even parity), stop 30 ms 1200.
     * Ages count buckets back from now: bucket k covers ages (k, k+1]. The start bit's edge falls
     * inside bucket a+1 (fraction p of it already at 1200 Hz), so bucket a is the first full one. */
    const int N = s->hn < 96 ? s->hn : 96;
    #define AT(k) s->hist[95 - (k)]
    for (int a = 29; a <= 30; a++) {
        if (N < a + 16) return;
        if (!(AT(a) < 1350 && AT(a) > 1000 && AT(a + 1) > 1300)) continue;
        float p = (1900 - AT(a + 1)) / 700;
        if (p < 0.1f) p = 0;
        if (p > 0.9f) continue;                     /* then bucket a + 1 is the first full one */
        const float edge = (float)a + 1 + p;        /* age of the start bit's leading edge */
        if (edge - 30 < 0) continue;                /* the stop bit is not over yet */
        int lead = 0;
        for (int k = a + 1 + (p > 0); k < N && AT(k) > 1750 && AT(k) < 2050; k++) lead++;
        if (lead < 12) continue;
        #define MID(t) AT((int)floorf(edge - (t)))  /* the bucket at t buckets after the edge */
        if (fabsf(MID(1.5f) - 1200) > 80 || fabsf(MID(28.5f) - 1200) > 80) continue;
        int val = 0;
        bool ok = true;
        for (int b = 0; b < 8 && ok; b++) {
            const float f = MID(4.5f + 3 * b);
            if (fabsf(f - 1100) < 70) val |= 1 << b;
            else if (fabsf(f - 1300) >= 70) ok = false;
        }
        #undef MID
        if (!ok) continue;
        int par = 0;
        for (int b = 0; b < 7; b++) par ^= val >> b & 1;
        if (par != (val >> 7 & 1)) continue;
        s->vis = val & 0x7F;
        const int m = sstv_mode_of_vis(s->vis);
        if (!m) return;
        sstv_start(s, m);
        s->lt += (double)(edge - 30) * 96;          /* the stop bit ended that long ago */
        s->hn = 0;
        return;
    }
    #undef AT
}

static void sstv_feed(ham_t *h, const int16_t *x, int n)
{
    sstv_t *s = &h->u.sstv;
    for (int k = 0; k < n; k++) {
        float i = x[k] * s->o.c, q = x[k] * s->o.s;
        osc_step(&s->o);
        lp_run(&s->f, &i, &q);                          /* 4 poles: the sum frequency must go */
        lp_run(&s->f2, &i, &q);
        /* instantaneous frequency: phase step between samples */
        const float re = i * s->pi + q * s->pq, im = q * s->pi - i * s->pq;
        s->pi = i; s->pq = q;
        float f = 1900 - atan2f(im, re) * DEC_FS / TWO_PI;     /* the baseband turns backwards */
        if (i * i + q * q < 4) f = 0;                   /* no signal */
        s->freq = f;
        /* 10 ms averages for the VIS code */
        s->bucket += f;
        if (++s->bn == 96) {
            memmove(s->hist, s->hist + 1, sizeof s->hist - sizeof *s->hist);
            s->hist[95] = s->bucket / 96;
            if (s->hn < 96) s->hn++;
            s->bucket = 0; s->bn = 0;
            if (!s->mode) sstv_vis(s);
        }
        if (!s->mode) {
            if (s->force && f > 1000 && f < 1350) {             /* forced start at a sync */
                if (++s->sync_run > 0.004f * DEC_FS) { sstv_start(s, s->force); s->lt = s->sync_run; s->force = 0; }
            } else s->sync_run = 0;
            continue;
        }
        /* inside a line */
        const float t = (float)(s->lt * 1000 / DEC_FS);
        float u;
        const int c = sstv_segment(s->mode, t, &u);
        if (c >= 0 && c < 3) {
            const int px = (int)(u * 320);
            if (px >= 0 && px < 320 && f > 0) { s->sum[c][px] += f; if (s->cnt[c][px] < 255) s->cnt[c][px]++; }
        } else if (c == 3) { s->sum[2][0] += f; s->cnt[2][0]++; }
        /* sync tracking: a 1200 Hz pulse starting within 8 ms of the expected line start */
        if (f > 900 && f < 1350) {
            if (s->sync_run == 0) s->sync_at = s->lt;
            s->sync_run++;
        } else {
            if (s->sync_run > 0.003f * DEC_FS) {
                /* where it started, relative to where it belongs (Scottie: in the middle of the line) */
                const double at = s->mode == SSTV_S1 || s->mode == SSTV_S2 ? (3.0 + 2 * k_sstv[s->mode].scan) * DEC_FS / 1000 : 0;
                double e = s->sync_at - at;
                if (e > s->line_len / 2) e -= s->line_len;
                if (e < -s->line_len / 2) e += s->line_len;
                if (fabs(e) < 0.008 * DEC_FS && s->line > 0) {
                    s->lt -= e * 0.5;                           /* phase */
                    s->slant += (float)e * 0.05f;
                }
            }
            s->sync_run = 0;
        }
        s->lt += 1;
        if (s->lt >= s->line_len + s->slant) {
            s->lt -= s->line_len + s->slant;
            sstv_line_done(s);
            if (++s->line >= s->lines) { s->mode = 0; s->hn = 0; }
        }
    }
}

/* ---- spectrum and automatic tuning ---- */
float ham_spectrum(const int16_t *hist, int head, float *re, float *im, uint8_t *spec)
{
    for (int i = 0; i < HAM_SPEC_N; i++) {
        re[i] = (float)hist[(head + i) % HAM_SPEC_N] * (0.5f - 0.5f * cosf(TWO_PI * (float)i / HAM_SPEC_N));
        im[i] = 0;
    }
    dsp_fft(re, im, HAM_SPEC_N);
    float floor_db = 200;
    for (int i = 1; i < HAM_SPEC_N / 2; i++) {
        const float p = 10 * log10f(re[i] * re[i] + im[i] * im[i] + 1);
        re[i] = p;
        if (p < floor_db) floor_db = p;
    }
    spec[0] = 0;
    for (int i = 1; i < HAM_SPEC_N / 2; i++) {
        const float v = re[i] - floor_db - 6;
        spec[i] = (uint8_t)(v < 0 ? 0 : v > 60 ? 60 : v);
    }
    return floor_db;
}

/* the typical bin between a and b */
static int spec_median(const uint8_t *spec, int a, int b)
{
    int hist[61] = { 0 }, n = 0, med = 0;
    for (int i = a; i <= b && i < HAM_SPEC_N / 2 - 1; i++) { hist[spec[i]]++; n++; }
    for (int c = 0; med < 60 && c + hist[med] <= n / 2; med++) c += hist[med];
    return med;
}

/* strongest peak between f0 and f1, if it stands 15 dB above the typical bin there */
static float spec_peak(const uint8_t *spec, float bin_hz, float f0, float f1)
{
    const int a = (int)(f0 / bin_hz), b = (int)(f1 / bin_hz);
    int k = a;
    for (int i = a; i <= b && i < HAM_SPEC_N / 2 - 1; i++) if (spec[i] > spec[k]) k = i;
    if (spec[k] < spec_median(spec, a, b) + 15) return 0;
    const float l = spec[k - 1], c = spec[k], r = spec[k + 1];
    const float d = (l - r) / (2 * (l - 2 * c + r) - 1e-3f);
    return ((float)k + (d > -1 && d < 1 ? d : 0)) * bin_hz;
}

/* a move needs two estimates in a row that agree within tol: one odd spectrum does not retune */
static bool tune_agree(ham_t *h, float *f, float tol)
{
    if (h->tune_n && fabsf(*f - h->tune_cand) < tol) {
        *f = 0.5f * (*f + h->tune_cand);
        h->tune_n = 0;
        return true;
    }
    h->tune_cand = *f;
    h->tune_n = 1;
    return false;
}

static float spec_at(const uint8_t *spec, float x)     /* between bins */
{
    const int k = (int)x;
    if (k < 1 || k >= HAM_SPEC_N / 2 - 1) return 0;
    return (float)spec[k] + (x - (float)k) * (float)(spec[k + 1] - spec[k]);
}

void ham_autotune(ham_t *h, const uint8_t *spec, float bin_hz)
{
    float f = 0;
    switch (h->mode) {
    case HAM_CW: case HAM_HELL:
        f = spec_peak(spec, bin_hz, 300, h->mode == HAM_CW ? 1500 : 2500);
        if (!f || fabsf(f - h->tone) <= 25) { h->tune_n = 0; break; }
        if (tune_agree(h, &f, 15)) { h->tone = f; ham_retune(h); }
        break;
    case HAM_PSK: {
        /* Locked: the AFC follows the carrier. The spectrum of PSK has its peaks on the sidebands
         * (+-rate/2 for reversals), so the carrier is the centre of the energy around the peak. */
        if (h->u.psk.quality > 0.8f) { h->tune_n = 0; break; }
        f = spec_peak(spec, bin_hz, 300, 2700);
        if (!f) { h->tune_n = 0; break; }
        const float rate = h->psk_rate == 63 ? 62.5f : 31.25f;
        const int k0 = (int)(f / bin_hz + 0.5f), w = (int)(rate / bin_hz) + 1;
        float sw = 0, sf = 0;
        for (int k = k0 - w; k <= k0 + w; k++) {
            if (k < 1 || k >= HAM_SPEC_N / 2) continue;
            const float p = powf(10.0f, (float)spec[k] / 10);
            sw += p; sf += p * (float)k;
        }
        f = sw > 0 ? sf / sw * bin_hz : f;
        if (fabsf(f - h->tone) <= 15) { h->tune_n = 0; break; }
        if (tune_agree(h, &f, 10)) { h->tone = f; ham_retune(h); }
        break;
    }
    case HAM_RTTY: {
        /* the pair of peaks one shift apart, on a quarter-bin grid (the shift is no whole number of bins) */
        float best = 0, bk = 0;
        const float sh = h->shift / 2 / bin_hz;
        for (float k = 600 / bin_hz; k < 2600 / bin_hz && k + sh < HAM_SPEC_N / 2 - 1; k += 0.25f) {
            const float a = spec_at(spec, k - sh), b = spec_at(spec, k + sh), m = a < b ? a : b;
            if (m > best) { best = m; bk = k; }
        }
        f = bk * bin_hz;
        if (best <= (float)spec_median(spec, (int)(400 / bin_hz), (int)(2800 / bin_hz)) + 15 || fabsf(f - h->tone) <= 25) { h->tune_n = 0; break; }
        if (tune_agree(h, &f, 15)) { h->tone = f; ham_retune(h); }
        break;
    }
    default: break;
    }
}

/* ---- dispatch ---- */
void ham_retune(ham_t *h)
{
    switch (h->mode) {
    case HAM_CW: osc_set(&h->u.cw.o, h->tone, DEC_FS); lp_set(&h->u.cw.f, 60, DEC_FS); break;
    case HAM_RTTY:
        /* mark is the higher tone (POL NORM), as fldigi sends it in USB; REV for LSB (2125 / 2295 Hz) */
        osc_set(&h->u.rtty.om, h->tone + h->shift / 2, DEC_FS); osc_set(&h->u.rtty.os, h->tone - h->shift / 2, DEC_FS);
        lp_set(&h->u.rtty.fm, h->baud * 0.9f, DEC_FS); lp_set(&h->u.rtty.fs, h->baud * 0.9f, DEC_FS);
        h->u.rtty.bitlen = DEC_FS / h->baud;
        break;
    case HAM_PSK: {
        const float rate = h->psk_rate == 63 ? 62.5f : 31.25f;
        osc_set(&h->u.psk.o, h->tone, DEC_FS); lp_set(&h->u.psk.f, rate * 1.0f, DEC_FS);
        h->u.psk.step = DEC_FS / rate / 16;
        break;
    }
    case HAM_APRS: osc_set(&h->u.aprs.om, 1200, DEC_FS); osc_set(&h->u.aprs.os, 2200, DEC_FS); break;
    case HAM_HELL: osc_set(&h->u.hell.o, h->tone, DEC_FS); lp_set(&h->u.hell.f, 150, DEC_FS); break;
    case HAM_SSTV: osc_set(&h->u.sstv.o, 1900, DEC_FS); lp_set(&h->u.sstv.f, 900, DEC_FS); lp_set(&h->u.sstv.f2, 900, DEC_FS); break;
    default: break;
    }
}

void ham_init(ham_t *h, int mode)
{
    const float tone = h->tone, shift = h->shift, baud = h->baud;
    const bool rev = h->rev;
    const int rate = h->psk_rate;
    memset(&h->u, 0, sizeof h->u);
    h->mode = mode;
    h->tone = tone > 100 ? tone : mode == HAM_RTTY ? 2210 : mode == HAM_HELL ? 1000 : mode == HAM_PSK ? 1000 : 700;
    h->shift = shift > 0 ? shift : 170;
    h->baud = baud > 0 ? baud : 45.45f;
    h->rev = rev;
    h->psk_rate = rate ? rate : 31;
    h->tune_cand = 0;
    h->tune_n = 0;
    if (mode == HAM_CW) h->u.cw.dot = 60;
    ham_retune(h);
}

void ham_feed(ham_t *h, const int16_t *x, int n)
{
    switch (h->mode) {
    case HAM_CW: cw_feed(h, x, n); break;
    case HAM_RTTY: rtty_feed(h, x, n); break;
    case HAM_PSK: psk_feed(h, x, n); break;
    case HAM_APRS: aprs_feed(h, x, n); break;
    case HAM_HELL: hell_feed(h, x, n); break;
    case HAM_SSTV: sstv_feed(h, x, n); break;
    default: break;
    }
}
