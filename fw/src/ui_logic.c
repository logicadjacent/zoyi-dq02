/* Logic analyzer screen. CH1 = Kelvin input (Hpot - Lpot), CH2 = current input (into Lcur,
 * through a series resistor). Capture and decoding run in the DMA interrupt (logic.c). */
#include "tools_int.h"
#include "logic.h"
#include "decode.h"
#include "analog.h"
#include "range.h"
#include "hal.h"
#include "fmt.h"
#include "gen/icons.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LA_BUF 2048
#define LA_RING 2048
typedef struct {
    uint16_t b1[LA_BUF], b3[LA_BUF];
    uint32_t ring[LA_RING];
    la_t la;
} lwork_t;
static lwork_t *w;
static bool s_on, s_test;
static int s_rate = 3, s_span = 12, s_g1, s_s2i;     /* 500 kS/s (1 MS/s slows the remote apps), 1 s */
static uint32_t s_freeze, s_tgain, s_tnoise, s_nnoise, s_tprobe;
static uint8_t s_probe, s_pturn;            /* logic probe: bit per channel; whose turn when both sound */
static float s_fs;
static const float k_rate[] = { 50e3f, 100e3f, 200e3f, 500e3f, 1e6f, 1.714e6f };
#define N_RATE 6
static const float k_span[] = { 100e-6f, 200e-6f, 500e-6f, 1e-3f, 2e-3f, 5e-3f, 10e-3f, 20e-3f, 50e-3f, 100e-3f, 200e-3f, 500e-3f, 1 };
#define N_SPAN 13
static const uint32_t k_bauds[] = { 0, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 250000, 460800 };
#define N_BAUD 12
static const uint32_t k_can[] = { 50000, 100000, 125000, 250000, 500000 };   /* 1 Mbit/s: under 2 samples a bit */
static uint8_t s_steps[14];                  /* current-input steps, least sensitive first */

/* The interrupt keeps itself under about 85 % of the time a block lasts: when a block took
 * longer, the edge budget halves; below 50 % it grows back. At 60 % a dense UART burst at
 * 115200 (a run of 'U', a paste) halved it and switched the channel off for 100 ms (rc4). */
#ifndef HOST_TEST
#include "board.h"
#define CYCLES() (DWT->CYCCNT)
#else
#define CYCLES() 0u
#endif
static uint32_t s_isr_max;
/* debugging (DBG:LA): 1 no decoding in the interrupt, 2 no interrupt, 4 no capture, 8 no picture, 16 no gain changes */
uint32_t g_la_dbg;
static void irq_cb(const uint16_t *c1, const uint16_t *c2, int n)
{
    if ((g_la_dbg & 1) || tl_hold) return;     /* HOLD: no edges, no decoding */
    const uint32_t c0 = CYCLES();
    la_block(&w->la, c1, c2, n);
    const uint32_t used = CYCLES() - c0, avail = (uint32_t)((float)n / s_fs * 192e6f);
    if (used > s_isr_max) s_isr_max = used;
    la_t *a = &w->la;
    if (!a->budget) a->budget = n / 4;
    if (used > avail * 85 / 100 && a->budget > 16) a->budget /= 2;
    else if (used < avail / 2 && a->budget < n / 4) a->budget += a->budget / 8 + 1;
}

static void la_restart(void)
{
    an_logic_stop();                        /* the interrupt must not run while la_init clears */
    w->la.fs = k_rate[s_rate];
    la_init(&w->la, w->ring, LA_RING);
    s_fs = k_rate[s_rate];                  /* the interrupt needs it before the start returns */
    if (!(g_la_dbg & 4)) s_fs = an_logic_start(k_rate[s_rate], w->b1, w->b3, LA_BUF, (uint8_t)s_g1, s_steps[s_s2i], g_la_dbg & 2 ? 0 : irq_cb);
    w->la.fs = s_fs;
    tl_restart = false;
}

void logic_enter(void)
{
    size_t n;
    w = tl_work(&n);
    _Static_assert(sizeof(lwork_t) <= (2048 * 2 + 1024) * sizeof(float), "logic work area");
    memset(w, 0, sizeof *w);
    /* order the current input's steps by sensitivity (range resistor x PGA gain) */
    float ti[14];
    for (int i = 0; i < 14; i++) { uint8_t r, g; range_decode((uint8_t)i, &r, &g); ti[i] = an_range_ohms[r] * range_pga_gain[g]; s_steps[i] = (uint8_t)i; }
    for (int i = 1; i < 14; i++) for (int k = i; k > 0 && ti[s_steps[k - 1]] > ti[s_steps[k]]; k--) { uint8_t t = s_steps[k]; s_steps[k] = s_steps[k - 1]; s_steps[k - 1] = t; }
    s_g1 = 0; s_s2i = 0;
    w->la.baud = 0; w->la.bits = 8; w->la.stop = 1; w->la.uart_ch = 1; w->la.can_rate = 500000;
    w->la.off = 2;                          /* CH2 (the current input) only when asked for */
    /* Both inputs come out inverted: the current input is a virtual-ground amplifier, and the
     * voltage channel matches it (the LCR side divides V by I without a sign change). A TTL
     * adapter and the TEST signal confirm it on CH1. INV is then the line's own logic only. */
    w->la.hwinv = 3;
    dec_text_clear();
    s_on = true;
    s_test = false;
    s_freeze = 0;
    s_probe = 0;
    la_restart();
}

void logic_leave(void)
{
    if (!s_on) return;
    s_on = false;
    an_logic_stop();
}

/* gain: less on clipping, more while a signal stays small */
static void auto_gain(void)
{
    la_t *a = &w->la;
    const int mn1 = a->mn[0], mx1 = a->mx[0], mn2 = a->mn[1], mx2 = a->mx[1];
    la_thresholds(a);
    bool ch = false;
    /* more gain only for a channel that shows a clean logic signal (edges, no noise flood),
     * or noise alone would be amplified until it looks like a signal */
    static uint32_t e0[2], n0[2];
    bool clean[2];
    for (int c = 0; c < 2; c++) { clean[c] = a->tim[c].edges != e0[c] && a->noisy[c] == n0[c]; e0[c] = a->tim[c].edges; n0[c] = a->noisy[c]; }
    if ((mx1 >= 4000 || mn1 <= 95) && s_g1 > 0) { s_g1--; ch = true; a->armed[0] = false; a->sw[0] = 0; }
    else if (clean[0] && mx1 - mn1 > 100 && mx1 - mn1 < 500 && s_g1 < 7) { s_g1++; ch = true; a->armed[0] = false; a->sw[0] = 0; }
    if (a->off & 2) { if (s_s2i) { s_s2i = 0; ch = true; } }
    else if ((mx2 >= 4000 || mn2 <= 95) && s_s2i > 0) { s_s2i--; ch = true; a->armed[1] = false; a->sw[1] = 0; }
    else if (clean[1] && mx2 - mn2 > 100 && mx2 - mn2 < 500 && s_s2i < 13) { s_s2i++; ch = true; a->armed[1] = false; a->sw[1] = 0; }
    if (ch) an_logic_gain((uint8_t)s_g1, s_steps[s_s2i]);
}

/* Logic probe, as the old pen probes did it: every 50 ms, a channel that changed beeps high
 * when its first change went to 1, low when it went to 0; one that keeps changing (4 edges or
 * more in the window, 40 Hz and up) holds a middle tone. With both channels on and both
 * active, they take turns. */
static void ch2_on(void) { w->la.off &= (uint8_t)~2; }

#define PROBE_MS 50
#define PROBE_HI 3200
#define PROBE_MID 2160
#define PROBE_LO 1100
static void probe(void)
{
    la_t *a = &w->la;
    uint16_t n[2];
    uint8_t first[2];
    for (int c = 0; c < 2; c++) { n[c] = a->pr_n[c]; first[c] = a->pr_first[c]; a->pr_n[c] = 0; }
    if (!s_probe) return;
    int c = -1;
    for (int k = 0; k < 2; k++) {
        const int cc = (s_pturn + k) & 1;
        if (s_probe >> cc & 1 && n[cc]) { c = cc; break; }
    }
    if (c < 0) return;
    s_pturn = (uint8_t)(c ^ 1);
    if (n[c] >= 4) buzzer_note(PROBE_MS + 30, PROBE_MID);
    else buzzer_note(35, first[c] ? PROBE_HI : PROBE_LO);
}

static void probe_done(int i)
{
    if (i == 0) { tl_hold = !tl_hold; return; }
    const int c = i - 1;
    s_probe ^= (uint8_t)(1 << c);
    if (c == 1 && (s_probe & 2)) ch2_on();
}

static void probe_popup(void)
{
    static char n1[24], n2[24];
    snprintf(n1, sizeof n1, "Probe 1: %s", s_probe & 1 ? "ON" : "off");
    snprintf(n2, sizeof n2, "Probe 2: %s", s_probe & 2 ? "ON" : "off");
    static pop_item_t it[3];                /* the popup keeps the pointer */
    it[0] = (pop_item_t){ tl_hold ? "Hold off" : "Hold", IC_HOLD, C_ORANGE };
    it[1] = (pop_item_t){ n1, IC_BEEP, C_GREEN };
    it[2] = (pop_item_t){ n2, IC_BEEP, C_YELLOW };
    ui_popup("Hold / Probe", it, 3, 0, probe_done);
}

static void poll_logic(void)
{
    if (!s_on) return;
    static bool held;
    if (tl_restart) { la_restart(); return; }
    if (tl_hold) { held = true; return; }   /* the interrupt stops too */
    if (held) { held = false; la_restart(); return; }    /* decoders start clean after the gap */
    const uint32_t now = millis();
    if (now - s_tgain >= 100 && !(g_la_dbg & 16)) { s_tgain = now; auto_gain(); }
    if (now - s_tprobe >= PROBE_MS) { s_tprobe = now; probe(); }
    if (w->la.noisy[0] + w->la.noisy[1] != s_nnoise) { s_nnoise = w->la.noisy[0] + w->la.noisy[1]; s_tnoise = now; }
}

/* ---- test signal: UART text on Hcur ---- */
static void test_out(void)
{
    if (!s_test) { an_gen_stop(); la_restart(); return; }
    static int8_t pat[160];
    const char *msg = "Hello 123\r\n";
    int n = 0;
    for (int i = 0; i < 6; i++) pat[n++] = 1;                   /* idle */
    for (const char *p = msg; *p; p++) {
        pat[n++] = -1;
        for (int b = 0; b < 8; b++) pat[n++] = (int8_t)(*p >> b & 1 ? 1 : -1);
        pat[n++] = 1;
    }
    const uint32_t baud = w->la.baud ? w->la.baud : 9600;
    an_gen_pattern(pat, (uint32_t)n, (float)baud, 0.6f, false);
    la_restart();
}

/* ---- fields ---- */
static void g_proto(char *b, size_t n) { snprintf(b, n, "%s", la_proto_name[w->la.proto]); }
static void c_proto(int d)
{
    w->la.proto = (w->la.proto + LA_PROTOS + d) % LA_PROTOS;
    if (w->la.proto == LA_I2C || w->la.proto == LA_SPI) ch2_on();      /* two lines */
    dec_text_clear();
    la_restart();
}
static void g_rate(char *b, size_t n) { const float r = k_rate[s_rate]; if (r >= 1e6f) snprintf(b, n, "%.3gM", (double)r / 1e6); else snprintf(b, n, "%.0fk", (double)r / 1e3); }
static void c_rate(int d) { s_rate = s_rate + d < 0 ? 0 : s_rate + d >= N_RATE ? N_RATE - 1 : s_rate + d; tl_restart = true; }
static void g_span(char *b, size_t n)
{
    const float t = k_span[s_span];
    if (t >= 1) snprintf(b, n, "%gs", (double)t); else if (t >= 1e-3f) snprintf(b, n, "%gms", (double)roundf(t * 1e3f)); else snprintf(b, n, "%gus", (double)roundf(t * 1e6f));
}
static void c_span(int d) { s_span = s_span + d < 0 ? 0 : s_span + d >= N_SPAN ? N_SPAN - 1 : s_span + d; }
static void g_baud(char *b, size_t n)
{
    if (w->la.baud) { snprintf(b, n, "%lu", (unsigned long)w->la.baud); return; }
    const float e = la_baud(&w->la, 0);
    if (e > 0) snprintf(b, n, "A %.0f", (double)e); else snprintf(b, n, "AUTO");
}
static void c_baud(int d)
{
    int k = 0;
    for (int i = 0; i < N_BAUD; i++) if (k_bauds[i] == w->la.baud) k = i;
    w->la.baud = k_bauds[(k + N_BAUD + d) % N_BAUD];
    if (s_test) test_out();
}
static void g_fmt(char *b, size_t n) { snprintf(b, n, "%d%c%d", w->la.bits, "NOE"[w->la.parity], w->la.stop); }
static void c_fmt(int d)
{
    static const uint8_t f[][3] = { { 8, 0, 1 }, { 8, 2, 1 }, { 8, 1, 1 }, { 7, 2, 1 }, { 7, 1, 1 }, { 8, 0, 2 } };
    int k = 0;
    for (int i = 0; i < 6; i++) if (f[i][0] == w->la.bits && f[i][1] == w->la.parity && f[i][2] == w->la.stop) k = i;
    k = (k + 6 + d) % 6;
    w->la.bits = f[k][0]; w->la.parity = f[k][1]; w->la.stop = f[k][2];
}
static void g_uch(char *b, size_t n) { static const char *const t[] = { "-", "CH1", "CH2", "BOTH" }; snprintf(b, n, "%s", t[w->la.uart_ch & 3]); }
static void c_uch(int d) { w->la.uart_ch = (uint8_t)((w->la.uart_ch - 1 + 3 + d) % 3 + 1); if (w->la.uart_ch & 2) ch2_on(); }
static void g_swap(char *b, size_t n)
{
    if (w->la.proto == LA_I2C) snprintf(b, n, "%s", w->la.swap ? "SDA=2" : "SDA=1");
    else snprintf(b, n, "%s", w->la.swap ? "DAT=2" : "DAT=1");
}
static void c_swap(int d) { (void)d; w->la.swap = !w->la.swap; }
static void g_edge(char *b, size_t n) { snprintf(b, n, "%s", w->la.spi_fall ? "FALL" : "RISE"); }
static void c_edge(int d) { (void)d; w->la.spi_fall = !w->la.spi_fall; }
static void g_can(char *b, size_t n) { snprintf(b, n, "%luk", (unsigned long)(w->la.can_rate / 1000)); }
static void c_can(int d) { int k = 0; for (int i = 0; i < 5; i++) if (k_can[i] == w->la.can_rate) k = i; k = (k + 5 + d) % 5; w->la.can_rate = k_can[k]; }
static void g_inv(char *b, size_t n) { static const char *const t[] = { "none", "CH1", "CH2", "both" }; snprintf(b, n, "%s", t[w->la.inv & 3]); }
static void c_inv(int d) { w->la.inv = (uint8_t)((w->la.inv + 4 + d) % 4); tl_restart = true; }
static void g_test(char *b, size_t n) { snprintf(b, n, "%s", s_test ? "UART" : "off"); }
static void c_test(int d) { (void)d; s_test = !s_test; test_out(); }
static void g_ch2(char *b, size_t n) { snprintf(b, n, "%s", w->la.off & 2 ? "off" : "on"); }
static void c_ch2(int d) { (void)d; w->la.off ^= 2; }
static void c_clr(int d) { (void)d; dec_text_clear(); w->la.errors = 0; }
static void g_none(char *b, size_t n) { snprintf(b, n, "-"); }
static void c_none(int d) { (void)d; }

static int fields(const field_t **out)
{
    static field_t f[9];
    int n = 0;
    f[n++] = (field_t){ "PROTO", g_proto, c_proto };
    f[n++] = (field_t){ "RATE", g_rate, c_rate };
    f[n++] = (field_t){ "SPAN", g_span, c_span };
    switch (w->la.proto) {
    case LA_UART: f[n++] = (field_t){ "BAUD", g_baud, c_baud }; f[n++] = (field_t){ "FMT", g_fmt, c_fmt }; f[n++] = (field_t){ "LINE", g_uch, c_uch }; break;
    case LA_I2C: f[n++] = (field_t){ "PINS", g_swap, c_swap }; f[n++] = (field_t){ "", g_none, c_none }; f[n++] = (field_t){ "", g_none, c_none }; break;
    case LA_SPI: f[n++] = (field_t){ "PINS", g_swap, c_swap }; f[n++] = (field_t){ "EDGE", g_edge, c_edge }; f[n++] = (field_t){ "", g_none, c_none }; break;
    case LA_CAN: f[n++] = (field_t){ "BITS", g_can, c_can }; f[n++] = (field_t){ "", g_none, c_none }; f[n++] = (field_t){ "", g_none, c_none }; break;
    default: f[n++] = (field_t){ "", g_none, c_none }; f[n++] = (field_t){ "", g_none, c_none }; f[n++] = (field_t){ "", g_none, c_none }; break;
    }
    f[n++] = (field_t){ "INV", g_inv, c_inv };
    f[n++] = (field_t){ "CH2", g_ch2, c_ch2 };
    f[n++] = (field_t){ "TEST", g_test, c_test };
    *out = f;
    return n;
}

/* ---- drawing ---- */
#define T1 46
#define T2 90
#define TH 16

static void draw_channel(int ch, int y0, uint32_t t0, float per_px, uint8_t c)
{
    static uint8_t ys[320];
    const la_t *a = &w->la;
    uint32_t next;
    int lv = la_level_at(a, ch, t0, &next);
    /* walk the history forwards from the first edge after t0 */
    const uint32_t head = a->head, n = head < LA_RING ? head : LA_RING;
    uint32_t k = 0;                         /* edges back from the newest */
    while (k < n) {
        const uint32_t e = a->ring[(head - 1 - k) % LA_RING];
        if ((int32_t)(((e >> 2) - (t0 & 0x3FFFFFFFu)) << 2) <= 0) break;
        k++;
    }
    /* once the history has wrapped, nothing is known before its oldest edge */
    const bool wrapped = head > LA_RING;
    const uint32_t oldest = wrapped ? a->ring[head % LA_RING] >> 2 : 0;
    int cnt = 0;
    for (int x = 0; x < 320; x++) {
        const uint32_t tx = (t0 + (uint32_t)((float)(x + 1) * per_px)) & 0x3FFFFFFFu;
        if (wrapped && (int32_t)((oldest - tx) << 2) > 0) { ys[x] = GFX_GAP; continue; }
        int edges = 0;
        while (k > 0) {
            const uint32_t e = a->ring[(head - k) % LA_RING];
            if ((int32_t)(((e >> 2) - tx) << 2) > 0) break;
            k--;
            if ((int)(e >> 1 & 1) != ch) continue;
            lv = e & 1;
            edges++;
        }
        cnt += edges;
        ys[x] = (uint8_t)(edges >= 2 ? ((x & 1) ? y0 : y0 + TH) : lv ? y0 : y0 + TH);
    }
    gfx_trace(0, ys, 320, c, false);
    (void)cnt;
}

static void draw_logic(void)
{
    char t[48], r[32];
    la_t *a = &w->la;
    snprintf(t, sizeof t, "Logic: %s", la_proto_name[a->proto]);
    if (a->noisy[0] + a->noisy[1] && millis() - s_tnoise < 1500) snprintf(r, sizeof r, "noise / too fast");
    else if (a->errors) snprintf(r, sizeof r, "%lu errors", (unsigned long)a->errors);
    else snprintf(r, sizeof r, "x%d / %d", range_pga_gain[s_g1], s_steps[s_s2i]);
    tl_head(t, IC_LOGIC, C_CYAN, r);
    const uint32_t tnow = tl_hold ? (s_freeze ? s_freeze : (s_freeze = a->t)) : (s_freeze = 0, a->t);
    const float span = k_span[s_span] * s_fs, per_px = span / 320;
    const uint32_t t0 = tnow - (uint32_t)span;
    for (int i = 0; i <= 10; i++) gfx_vline(i * 32 > 319 ? 319 : i * 32, 30, 110, C_PANEL);
    if (a->armed[0] && !(g_la_dbg & 8)) draw_channel(0, T1, t0, per_px, C_GREEN);
    if (a->armed[1] && !(g_la_dbg & 8)) draw_channel(1, T2, t0, per_px, C_YELLOW);
    /* a channel with the logic probe on: its number on a lit box */
    gfx_rect(0, T1, 10, TH + 1, s_probe & 1 ? C_GREEN : C_PANEL);
    gfx_rect(0, T2, 10, TH + 1, s_probe & 2 ? C_YELLOW : C_PANEL);
    gfx_text(1, T1, "1", &font_8x16, s_probe & 1 ? C_BLACK : a->armed[0] ? C_GREEN : C_DIM);
    gfx_text(1, T2, "2", &font_8x16, s_probe & 2 ? C_BLACK : a->armed[1] ? C_YELLOW : C_DIM);
    /* labels of what was decoded in the window */
    int endx[2] = { -1, -1 };
    const uint32_t na = a->nann;
    for (uint32_t i = na > LA_ANN ? na - LA_ANN : 0; i < na; i++) {
        const la_ann_t *x = &a->ann[i % LA_ANN];
        const int32_t dt = (int32_t)(x->t - t0);
        if (dt < 0 || (float)dt > span) continue;
        const int px = (int)((float)dt / per_px), ch = x->ch & 1, wd = gfx_width(x->s, &font_8x16);
        if (px <= endx[ch] || px + wd > 320) continue;
        gfx_text(px, (ch ? T2 : T1) - 17, x->s, &font_8x16, C_WHITE);
        endx[ch] = px + wd + 2;
    }
    if (a->proto == LA_TIMING) {
        for (int ch = 0; ch < 2; ch++) {
            const la_timing_t *m = &a->tim[ch];
            const float f = m->period > 0 ? s_fs / m->period : 0, duty = m->period > 0 ? m->high / m->period * 100 : 0;
            const uint8_t c = ch ? C_YELLOW : C_GREEN;
            const int y = 116 + ch * 20;
            /* fixed columns, right-aligned, constant digits */
            snprintf(t, sizeof t, "CH%d", ch + 1);
            gfx_text(2, y, t, &font_8x16, c);
            if (m->edges) fmt_si(t, sizeof t, f, "Hz", 4); else snprintf(t, sizeof t, "-");
            gfx_textr(110, y, t, &font_8x16, c);
            gfx_text(118, y, "duty", &font_8x16, C_GREY);
            snprintf(t, sizeof t, "%.1f%%", (double)duty);
            gfx_textr(206, y, t, &font_8x16, c);
            gfx_text(214, y, "hi", &font_8x16, C_GREY);
            fmt_si(t, sizeof t, m->high / s_fs, "s", 4);
            gfx_textr(318, y, t, &font_8x16, c);
        }
        snprintf(t, sizeof t, "edges %lu / %lu", (unsigned long)a->tim[0].edges, (unsigned long)a->tim[1].edges);
        gfx_text(4, 160, t, &font_8x16, C_DIM);
    } else if (!(g_la_dbg & 8)) {
        /* the text so far, as in the decoders */
        static char ln[6][41];
        int nl = 0, col = 0;
        memset(ln, 0, sizeof ln);
        const int total = g_dec_text.n, start = total > DEC_TEXT ? total - DEC_TEXT : 0;
        for (int i = start; i < total; i++) {
            const char ch = g_dec_text.t[i % DEC_TEXT];
            if (ch == '\n' || col == 39) {
                if (nl == 5) memmove(ln[0], ln[1], sizeof ln - sizeof ln[0]); else nl++;
                memset(ln[nl], 0, sizeof ln[nl]);
                col = 0;
                if (ch == '\n') continue;
            }
            if (ch >= 32 && ch < 127) ln[nl][col++] = ch;
        }
        const int first = nl >= 3 ? nl - 3 : 0;
        for (int i = first; i <= nl; i++) gfx_text(4, 114 + (i - first) * 18, ln[i], &font_8x16, C_WHITE);
    }
    const field_t *f;
    const int nf = fields(&f);              /* before f is read: argument order is unspecified */
    tl_bar(f, nf);
}

static void key_logic(const key_event_t *ev)
{
    if (ev->type == KEV_SHORT && ev->keys == KEY_REL) { c_clr(0); return; }
    if (ev->type == KEV_SHORT && ev->keys == KEY_XDQ) { c_proto(1); return; }
    if (ev->type == KEV_LONG && ev->keys == KEY_HOLD) { probe_popup(); return; }
    const field_t *f;
    const int n = fields(&f);
    tl_keys(ev, f, n);
}

const screen_t scr_logic = { draw_logic, key_logic, 150, poll_logic, true };

/* serial access */
void logic_status(char *b, size_t n)
{
    if (!s_on) { snprintf(b, n, "off"); return; }
    const la_t *a = &w->la;
    snprintf(b, n, "%s fs %.0f armed %d %d edges %lu %lu errors %lu baud %.0f gain %d step %d noisy %lu %lu budget %d isr %lu%% probe %d", la_proto_name[a->proto], (double)s_fs,
             a->armed[0], a->armed[1], (unsigned long)a->tim[0].edges, (unsigned long)a->tim[1].edges, (unsigned long)a->errors, (double)la_baud(a, 0), s_g1,
             s_steps[s_s2i], (unsigned long)a->noisy[0], (unsigned long)a->noisy[1], a->budget,
             (unsigned long)(s_isr_max / (uint32_t)(LA_BUF / 2 / s_fs * 192e6f / 100 + 1)), s_probe);
    s_isr_max = 0;
}

int logic_set(const char *what, const char *val)
{
    if (!s_on) return -1;
    la_t *a = &w->la;
    if (!strcmp(what, "PROTO")) { for (int i = 0; i < LA_PROTOS; i++) if (!strcmp(val, la_proto_name[i])) { a->proto = i; if (i == LA_I2C || i == LA_SPI) ch2_on(); dec_text_clear(); la_restart(); return 0; } return -1; }
    if (!strcmp(what, "BAUD")) { a->baud = (uint32_t)strtoul(val, 0, 10); return 0; }
    if (!strcmp(what, "RATE")) { const float r = strtof(val, 0); for (int i = 0; i < N_RATE; i++) if (fabsf(k_rate[i] - r) < 0.02f * r) { s_rate = i; la_restart(); return 0; } return -1; }
    if (!strcmp(what, "TEST")) { s_test = strcmp(val, "OFF") != 0; test_out(); return 0; }
    if (!strcmp(what, "INV")) { a->inv = (uint8_t)(strtoul(val, 0, 10) & 3); la_restart(); return 0; }
    if (!strcmp(what, "CH2")) { if (!strcmp(val, "ON")) a->off &= (uint8_t)~2; else a->off |= 2; return 0; }
    if (!strcmp(what, "PROBE")) { s_probe = (uint8_t)(strtoul(val, 0, 10) & 3); if (s_probe & 2) ch2_on(); return 0; }
    if (!strcmp(what, "CAN")) { a->can_rate = (uint32_t)strtoul(val, 0, 10); return 0; }
    return -1;
}
