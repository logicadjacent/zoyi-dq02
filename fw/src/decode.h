/* Signal decoders for the tools: DTMF, IR remotes, and the ham radio modes.
 * Audio decoders take signed samples at DEC_FS; the IR decoder at IR_FS.
 * State lives in the caller's work area (dec_bind), so only the active one uses RAM. */
#ifndef DECODE_H
#define DECODE_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define DEC_FS 9600.0f
#define IR_FS 50000.0f

/* ---- decoded text: a ring the screens show the end of ---- */
#define DEC_TEXT 640
typedef struct { char t[DEC_TEXT]; int n; } dec_text_t;   /* n: total characters written */
extern dec_text_t g_dec_text;
void dec_text_put(char c);
void dec_text_str(const char *s);
void dec_text_clear(void);

/* ---- DTMF ---- */
#define DTMF_N 256
typedef struct {
    float lvl[8];           /* dBFS of each tone in the last block */
    float rms;              /* dBFS of the whole signal */
    char cur;               /* digit present now, 0 = none */
    int nblk;
    char cand;
    int cand_n;
    int miss;               /* blocks in a row without the current digit */
    float q[8][2];
    int k;
    double e;               /* energy of the block */
} dtmf_t;
extern const float dtmf_freq[8];
void dtmf_init(dtmf_t *d);
void dtmf_feed(dtmf_t *d, const int16_t *x, int n);     /* digits go to the text */

/* ---- IR remotes ---- */
#define IR_MAXP 200
typedef struct {
    char proto[12];
    uint32_t addr, cmd;
    int bits;
    bool repeat, ok, modulated;
    int npulse;
} ir_code_t;
typedef struct {
    float idle, peak;
    bool on, act_any;
    uint32_t t, edge, lastact;
    int gaps;                           /* short gaps inside marks: a carrier */
    uint16_t dur[IR_MAXP];              /* us, mark first */
    int n;
    ir_code_t last;
    uint16_t shown[IR_MAXP];            /* durations of the last frame, for the picture */
    int nshown;
    int frames;
} ir_t;
void ir_init(ir_t *r);
bool ir_feed(ir_t *r, const int16_t *x, int n);         /* true: a frame was decoded into r->last */
bool ir_decode(const uint16_t *d, int n, ir_code_t *c);  /* durations in us, mark first */

/* ---- ham radio ---- */
enum { HAM_CW, HAM_RTTY, HAM_PSK, HAM_APRS, HAM_HELL, HAM_SSTV, HAM_COUNT };
extern const char *const ham_name[HAM_COUNT];

typedef struct { float c, s, wc, ws; int n; } osc_t;
typedef struct { float a, i1, q1, i2, q2; } lp_t;

typedef struct {                        /* CW */
    osc_t o; lp_t f;
    float env, sig, noise;
    bool on;
    uint32_t t, edge;
    float dot;                          /* ms */
    char code[10];
    int clen;
    bool word;
} cw_t;

typedef struct {                        /* RTTY */
    osc_t om, os; lp_t fm, fs;
    float d;
    int state;                          /* 0 idle, 1 in a character */
    float pos, bitlen;
    int bit, val;
    bool figs, lastmark;
} rtty_t;

typedef struct {                        /* PSK31 / PSK63 */
    osc_t o; lp_t f;
    float acc, step;                    /* decimation to 16 points per symbol */
    int slot;
    float amp[16];
    float pi, pq;                       /* previous symbol */
    uint32_t sh;                        /* varicode shift register */
    int best, since;
    float afc;                          /* Hz to add to the carrier */
    float quality;
} psk_t;

typedef struct {                        /* AFSK 1200 / AX.25 */
    osc_t om, os;
    float bi[8], bq[8], ci[8], cq[8];
    float smi, smq, ssi, ssq;
    int k;
    float d, ph;                        /* clock phase 0..1 */
    int last, ones;
    uint8_t byte, frame[330];
    int nb, nbit;
    bool inframe;
    int frames, bad;
} aprs_t;

#define HELL_COLS 320
typedef struct {                        /* Feld Hell */
    osc_t o; lp_t f;
    float pos, pix, peak, acc;
    int na, row;
    uint8_t col[14];
    uint8_t cols[HELL_COLS][14];        /* 0..3 intensity */
    int head, count;
} hell_t;

enum { SSTV_AUTO, SSTV_M1, SSTV_M2, SSTV_S1, SSTV_S2, SSTV_R36, SSTV_MODES };
extern const char *const sstv_name[SSTV_MODES];
typedef struct {
    osc_t o; lp_t f, f2;
    float pi, pq, freq;
    float bucket; int bn;               /* 10 ms averages for VIS */
    float hist[96];                     /* the last 960 ms of 10 ms averages */
    int hn;
    int mode;                           /* SSTV_x while receiving, 0 = waiting */
    int force;                          /* mode to start without VIS at the next sync */
    double lt;                          /* sample position in the current line */
    double line_len;                    /* samples */
    int line, lines;
    float sum[3][320];
    uint8_t cnt[3][320];
    uint8_t y2[320], cr[320];           /* Robot 36: previous line's luma and chroma */
    float sync_run;                     /* samples below 1350 Hz in a row */
    double sync_at;                     /* where the last sync started, in line samples */
    float slant;                        /* samples per line, correction */
    int vis;
    uint32_t idle;
} sstv_t;
/* SSTV draws through this: line y (0..lines-1) of RGB pixels, 320 wide */
extern void (*sstv_line_out)(int y, int lines, const uint8_t *r, const uint8_t *g, const uint8_t *b);

typedef struct {
    int mode;
    float tone;                         /* Hz (CW, PSK, Hell: carrier; RTTY: centre) */
    float shift, baud;                  /* RTTY */
    bool rev;
    int psk_rate;                       /* 31 or 63 */
    union { cw_t cw; rtty_t rtty; psk_t psk; aprs_t aprs; hell_t hell; sstv_t sstv; } u;
    float tune_cand;                    /* automatic tone: the last estimate, waiting for a second one */
    int tune_n;
} ham_t;
void ham_init(ham_t *h, int mode);
void ham_retune(ham_t *h);              /* after a change of tone or parameters */
void ham_feed(ham_t *h, const int16_t *x, int n);
float ham_wpm(const ham_t *h);
/* Spectrum of the last HAM_SPEC_N samples (hist is a ring, head the oldest): spec = dB above the
 * floor + 6, 0..60, per bin of DEC_FS / HAM_SPEC_N; re and im are work space. Returns the floor
 * in dB of counts^2 (spec 0 is that + 6). */
#define HAM_SPEC_N 512
float ham_spectrum(const int16_t *hist, int head, float *re, float *im, uint8_t *spec);
/* automatic tone from that spectrum (every 250 ms) */
void ham_autotune(ham_t *h, const uint8_t *spec, float bin_hz);

const ir_code_t *dec_ir_last(void);     /* ui_decode.c: NULL unless the IR tool has a frame */

/* helpers shared with the screens */
void osc_set(osc_t *o, float f, float fs);
#endif
