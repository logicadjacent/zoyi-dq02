/* Decoder screens: DTMF, IR remote, ham radio. Input as in the other tools (tools_int.h);
 * samples arrive continuously (an_stream_*) and go to decode.c. */
#include "tools_int.h"
#include "decode.h"
#include "analog.h"
#include "dsp.h"
#include "hal.h"
#include "gen/icons.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SPEC_N 512
typedef struct {
    union { dtmf_t dtmf; ir_t ir; ham_t ham; } d;
    float re[SPEC_N], im[SPEC_N];
    int16_t hist[SPEC_N];
    uint8_t spec[SPEC_N / 2];           /* dB above the floor, 0..60 */
} work_t;
static work_t *w;
static int s_tool, s_hmode, s_sstv_mode;
static bool s_on, s_auto = true, s_overrun, s_spec_ok;
static float s_fs, s_dc, s_rms = -120;
static int s_hn;
static uint32_t s_t_spec, s_t_gain;
static uint16_t s_mn = 4095, s_mx;
static int s_text_seen;
/* IR: commands and their repeats (unknown frames are left out) */
#define IR_HIST 24
typedef struct { char proto[12]; uint32_t addr, cmd, t; uint16_t reps; bool cmd_ok; } ir_hist_t;
static ir_hist_t s_irh[IR_HIST];
static uint32_t s_irn;                  /* entries so far */
static ir_code_t s_ir_cmd;              /* the last valid command */
static bool s_ir_have, s_ir_newer;      /* something else came after it */
static void ir_note(const ir_code_t *c)
{
    if (!c->ok) { s_ir_newer = s_ir_have; return; }
    ir_hist_t *l = s_irn ? &s_irh[(s_irn - 1) % IR_HIST] : 0;
    if (c->repeat) {
        s_ir_newer = s_ir_have;
        if (l && !strcmp(l->proto, c->proto) && millis() - l->t < 2000) { if (l->reps < 9999) l->reps++; l->t = millis(); return; }
    } else {
        s_ir_cmd = *c; s_ir_have = true; s_ir_newer = false;
        /* the same command again right away: a remote that resends whole frames while held (Sony, RC5) */
        if (l && l->cmd_ok && !strcmp(l->proto, c->proto) && l->addr == c->addr && l->cmd == c->cmd && millis() - l->t < 300) {
            if (l->reps < 9999) l->reps++;
            l->t = millis();
            return;
        }
    }
    ir_hist_t *e = &s_irh[s_irn++ % IR_HIST];
    memset(e, 0, sizeof *e);
    snprintf(e->proto, sizeof e->proto, "%s", c->proto);
    e->addr = c->addr; e->cmd = c->cmd; e->t = millis();
    e->cmd_ok = !c->repeat;
    e->reps = c->repeat ? 1 : 0;
}
static void ir_hist_line(char *b, size_t n, const ir_hist_t *e)
{
    char r[12] = "";
    if (e->cmd_ok && e->reps) snprintf(r, sizeof r, " +%u rep", e->reps);
    if (e->cmd_ok) snprintf(b, n, "%-9s %04lX %04lX%s", e->proto, (unsigned long)e->addr, (unsigned long)e->cmd, r);
    else snprintf(b, n, "%-9s repeat x%u", e->proto, e->reps);
}

/* ---- input ---- */
static void stream_start(void)
{
    s_fs = an_stream_start(s_tool == TOOL_IR ? IR_FS : DEC_FS);
    tl_restart = false;
    s_mn = 4095; s_mx = 0;
}

static void sstv_line(int y, int lines, const uint8_t *r, const uint8_t *g, const uint8_t *b);

static void dec_reset(void)
{
    memset(&w->d, 0, sizeof w->d);
    if (s_tool == TOOL_DTMF) dtmf_init(&w->d.dtmf);
    else if (s_tool == TOOL_IR) ir_init(&w->d.ir);
    else {
        ham_init(&w->d.ham, s_hmode);
        sstv_line_out = sstv_line;
    }
    s_spec_ok = false;
}

void dec_enter(int tool)
{
    size_t n;
    w = tl_work(&n);
    _Static_assert(sizeof(work_t) <= (2048 * 2 + 1024) * sizeof(float), "decoder work area");
    s_tool = tool;
    s_on = true;
    dec_text_clear();
    s_text_seen = 0;
    s_irn = 0; s_ir_have = s_ir_newer = false;
    dec_reset();
    if (tool == TOOL_HAM && s_hmode == HAM_SSTV) { gfx_photo(true); gfx_clear(C_BLACK); }
    stream_start();
}

void dec_leave(void)
{
    if (!s_on) return;
    s_on = false;
    an_stream_stop();
    gfx_photo(false);
}

/* spectrum of the last SPEC_N samples, for the picture and the automatic tuning */
static void spectrum(void)
{
    for (int i = 0; i < SPEC_N; i++) {
        const int k = (s_hn + i) % SPEC_N;
        w->re[i] = (float)w->hist[k] * (0.5f - 0.5f * cosf(6.2831853f * (float)i / SPEC_N));
        w->im[i] = 0;
    }
    dsp_fft(w->re, w->im, SPEC_N);
    float floor_db = 200;
    for (int i = 1; i < SPEC_N / 2; i++) {
        const float p = 10 * log10f(w->re[i] * w->re[i] + w->im[i] * w->im[i] + 1);
        w->re[i] = p;
        if (p < floor_db) floor_db = p;
    }
    for (int i = 1; i < SPEC_N / 2; i++) {
        const float v = w->re[i] - floor_db - 6;
        w->spec[i] = (uint8_t)(v < 0 ? 0 : v > 60 ? 60 : v);
    }
    s_spec_ok = true;
}

static float bin_hz(void) { return s_fs / SPEC_N; }

/* strongest peak between f0 and f1, if it stands 15 dB above the typical bin there */
static int median(int a, int b)
{
    int hist[61] = { 0 }, n = 0, med = 0;
    for (int i = a; i <= b && i < SPEC_N / 2 - 1; i++) { hist[w->spec[i]]++; n++; }
    for (int c = 0; med < 60 && c + hist[med] <= n / 2; med++) c += hist[med];
    return med;
}

static float peak(float f0, float f1)
{
    const int a = (int)(f0 / bin_hz()), b = (int)(f1 / bin_hz());
    int k = a;
    for (int i = a; i <= b && i < SPEC_N / 2 - 1; i++) if (w->spec[i] > w->spec[k]) k = i;
    if (w->spec[k] < median(a, b) + 15) return 0;
    const float l = w->spec[k - 1], c = w->spec[k], r = w->spec[k + 1];
    const float d = (l - r) / (2 * (l - 2 * c + r) - 1e-3f);
    return ((float)k + (d > -1 && d < 1 ? d : 0)) * bin_hz();
}

static void auto_tune(void)
{
    ham_t *h = &w->d.ham;
    float f = 0;
    switch (h->mode) {
    case HAM_CW: f = peak(300, 1500); if (f && fabsf(f - h->tone) > 25) { h->tone = f; ham_retune(h); } break;
    case HAM_PSK: f = peak(300, 2700); if (f && fabsf(f - h->tone) > 15) { h->tone = f; ham_retune(h); } break;
    case HAM_HELL: f = peak(300, 2500); if (f && fabsf(f - h->tone) > 25) { h->tone = f; ham_retune(h); } break;
    case HAM_RTTY: {
        int best = 0, bk = 0;
        const int sh = (int)(h->shift / 2 / bin_hz() + 0.5f);
        for (int k = (int)(600 / bin_hz()); k < (int)(2600 / bin_hz()) && k + sh < SPEC_N / 2; k++) {
            const int m = w->spec[k - sh] < w->spec[k + sh] ? w->spec[k - sh] : w->spec[k + sh];
            if (m > best) { best = m; bk = k; }
        }
        f = (float)bk * bin_hz();
        if (best > median((int)(400 / bin_hz()), (int)(2800 / bin_hz())) + 15 && fabsf(f - h->tone) > 20) { h->tone = f; ham_retune(h); }
        break;
    }
    default: break;
    }
}

static void poll_dec(void)
{
    if (!s_on) return;
    if (tl_restart) { stream_start(); return; }
    static int16_t buf[512];
    bool over;
    uint32_t n;
    bool fresh = false;
    while ((n = an_stream_read(buf, sizeof buf / sizeof *buf, &over)) > 0) {
        if (over) s_overrun = true;
        double e = 0;
        for (uint32_t i = 0; i < n; i++) {
            const int raw = buf[i] + 2048;
            if (raw < s_mn) s_mn = (uint16_t)raw;
            if (raw > s_mx) s_mx = (uint16_t)raw;
            if (s_tool != TOOL_IR) {            /* audio: no DC */
                s_dc += 0.001f * ((float)buf[i] - s_dc);
                buf[i] = (int16_t)((float)buf[i] - s_dc);
            }
            e += (double)buf[i] * buf[i];
            w->hist[s_hn] = buf[i];
            s_hn = (s_hn + 1) % SPEC_N;
        }
        s_rms = 10 * log10f((float)(e / n) / (2048.0f * 2048.0f) + 1e-12f);
        if (s_tool == TOOL_DTMF) dtmf_feed(&w->d.dtmf, buf, (int)n);
        else if (s_tool == TOOL_IR) {
            if (ir_feed(&w->d.ir, buf, (int)n)) {
                const ir_code_t *c = &w->d.ir.last;
                ir_note(c);
                char t[48];
                if (c->ok && !c->repeat) snprintf(t, sizeof t, "%s  %04lX  %04lX\n", c->proto, (unsigned long)c->addr, (unsigned long)c->cmd);
                else if (c->ok) snprintf(t, sizeof t, "%s  repeat\n", c->proto);
                else snprintf(t, sizeof t, "unknown, %d pulses\n", c->npulse);
                dec_text_str(t);
                fresh = true;
            }
        } else if (!tl_hold) ham_feed(&w->d.ham, buf, (int)n);
        wdt_feed();
    }
    const uint32_t now = millis();
    /* gain: every 300 ms from the extremes seen */
    if (now - s_t_gain > 300) {
        s_t_gain = now;
        /* IR: only less gain on clipping; more gain on a quiet input would move the idle level */
        const bool clip = s_mx >= 4000 || s_mn <= 95;
        if (s_mx > s_mn && (s_tool != TOOL_IR || clip) && tl_auto_gain(s_mn, s_mx)) { s_mn = 4095; s_mx = 0; return; }
        s_mn = 4095; s_mx = 0;
    }
    if (s_tool != TOOL_IR && now - s_t_spec > 250) {
        s_t_spec = now;
        spectrum();
        if (s_tool == TOOL_HAM && s_auto) auto_tune();
        if (s_tool != TOOL_HAM || s_hmode != HAM_SSTV) fresh = true;
    }
    if (g_dec_text.n != s_text_seen) { s_text_seen = g_dec_text.n; fresh = true; }
    if (fresh) ui_redraw();
}

/* ---- drawing helpers ---- */
static void level_text(char *b, size_t n) { snprintf(b, n, "%.0f dBFS%s", (double)s_rms, tl_clip ? " CLIP" : s_overrun ? " LOST" : ""); }

/* the end of the text, wrapped into lines of cols characters */
static void draw_text(int x, int y, int lines, int cols, const font_t *f, uint8_t c)
{
    static char ln[8][48];
    int nl = 0, col = 0;
    memset(ln, 0, sizeof ln);
    const int total = g_dec_text.n, start = total > DEC_TEXT ? total - DEC_TEXT : 0;
    for (int i = start; i < total; i++) {
        const char ch = g_dec_text.t[i % DEC_TEXT];
        if (ch == '\n' || col == cols) {
            nl++; col = 0;
            if (nl >= 8) { memmove(ln[0], ln[1], sizeof ln - sizeof ln[0]); nl = 7; memset(ln[7], 0, sizeof ln[7]); }
            if (ch == '\n') continue;
        }
        if (ch >= 32 && ch < 127) ln[nl][col++] = ch;
    }
    const int last = nl, first = last - lines + 1 < 0 ? 0 : last - lines + 1;
    for (int i = first; i <= last; i++) gfx_text(x, y + (i - first) * (f->h + 2), ln[i], f, c);
    /* cursor */
    gfx_rect(x + gfx_width(ln[last], f), y + (last - first) * (f->h + 2) + f->h - 3, 8, 2, C_DIM);
}

static void draw_spectrum(int top, int h, float fmax, const float *marks, int nm)
{
    gfx_rect(0, top, GFX_W, h, C_PANEL);
    if (!s_spec_ok) return;
    static uint8_t ys[320];
    for (int x = 0; x < 320; x++) {
        const int k = (int)((float)x * fmax / 320 / bin_hz());
        const int v = k > 0 && k < SPEC_N / 2 ? w->spec[k] : 0;
        ys[x] = (uint8_t)(top + h - 1 - v * (h - 2) / 60);
    }
    gfx_bars(0, ys, 320, top + h - 1, C_GRAPH, C_CYAN);
    for (int i = 0; i < nm; i++) {
        const int x = (int)(marks[i] / fmax * 320);
        if (x >= 0 && x < 320) gfx_vline(x, top, top + h - 1, C_ORANGE);
    }
    for (float f = 500; f < fmax; f += 500) gfx_rect((int)(f / fmax * 320), top + h - 3, 1, 3, C_GREY);
}

/* ---- DTMF ---- */
static void g_clr(char *b, size_t n) { snprintf(b, n, "REL"); }
static void c_clr(int d) { (void)d; dec_text_clear(); s_overrun = false; s_irn = 0; s_ir_have = s_ir_newer = false; }
static const field_t f_dtmf[] = { { "IN", tl_g_in, tl_c_in }, { "CLEAR", g_clr, c_clr } };

static void draw_dtmf(void)
{
    char t[40];
    level_text(t, sizeof t);
    tl_head("DTMF decoder", IC_DTMF, C_CYAN, t);
    const dtmf_t *d = &w->d.dtmf;
    for (int i = 0; i < 8; i++) {
        const int x = 6 + i * 26 + (i >= 4 ? 8 : 0);
        float v = (d->lvl[i] + 70) / 70;
        v = v < 0 ? 0 : v > 1 ? 1 : v;
        const int hgt = (int)(v * 86);
        gfx_rect(x, 34, 20, 86, C_PANEL);
        gfx_rect(x, 120 - hgt, 20, hgt, i < 4 ? C_CYAN : C_GREEN);
        snprintf(t, sizeof t, "%d", (int)dtmf_freq[i]);
        gfx_textc(x + 10, i >= 4 && (i & 1) ? 138 : 122, t, &font_8x16, C_DIM);
    }
    gfx_text(6, 140, "rows", &font_8x16, C_DIM);
    /* the digit now */
    gfx_rect(230, 34, 84, 86, d->cur ? C_SEL : C_PANEL);
    t[0] = d->cur ? d->cur : '-'; t[1] = 0;
    gfx_textc(272, 58, t, &font_16x32, d->cur ? C_WHITE : C_DIM);
    /* overall level */
    float v = (s_rms + 60) / 60;
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    gfx_frame(230, 124, 84, 12, C_GREY);
    gfx_rect(232, 126, (int)(v * 80), 8, s_rms > -3 ? C_RED : C_GREEN);
    gfx_text(230, 140, "level", &font_8x16, C_DIM);
    draw_text(6, 160, 1, 25, &font_12x24, C_YELLOW);
    tl_bar(f_dtmf, 2);
}

static void key_dec(const key_event_t *ev, const field_t *f, int n)
{
    if (ev->type == KEV_SHORT && ev->keys == KEY_REL) { c_clr(0); return; }
    tl_keys(ev, f, n);
}
static void key_dtmf(const key_event_t *ev) { key_dec(ev, f_dtmf, 2); }

/* ---- IR ---- */
static const field_t f_ir[] = { { "IN", tl_g_in, tl_c_in }, { "CLEAR", g_clr, c_clr } };
static void draw_ir(void)
{
    char t[48];
    const ir_t *r = &w->d.ir;
    snprintf(t, sizeof t, "%d frames", r->frames);
    tl_head(tl_hold ? "IR history" : "IR remote", IC_IR, C_RED, t);
    if (tl_hold) {                          /* HOLD: the commands and repeats, newest at the bottom */
        const int rows = 9, n = s_irn < IR_HIST ? (int)s_irn : IR_HIST, k0 = n > rows ? n - rows : 0;
        if (!n) gfx_textc(160, 90, "no commands yet", &font_8x16, C_DIM);
        for (int k = k0; k < n; k++) {
            const ir_hist_t *e = &s_irh[(s_irn - (uint32_t)n + (uint32_t)k) % IR_HIST];
            ir_hist_line(t, sizeof t, e);
            const uint32_t age = (millis() - e->t) / 1000;
            char a[12];
            if (age < 60) snprintf(a, sizeof a, "%lus", (unsigned long)age); else if (age < 3600) snprintf(a, sizeof a, "%lum", (unsigned long)(age / 60)); else snprintf(a, sizeof a, "%luh", (unsigned long)(age / 3600));
            const int y = 32 + (k - k0) * 17;
            const bool newest = k == n - 1;
            gfx_text(6, y, t, &font_8x16, !e->cmd_ok ? C_GREY : newest ? C_WHITE : C_YELLOW);
            gfx_textr(314, y, a, &font_8x16, C_DIM);
        }
    } else if (!s_ir_have) {
        if (!r->frames) {
            gfx_textc(160, 50, "Point a remote at the receiver", &font_8x16, C_GREY);
            gfx_textc(160, 72, "photodiode or IR receiver module", &font_8x16, C_DIM);
            gfx_textc(160, 90, "on the scope input (IN)", &font_8x16, C_DIM);
        } else gfx_textc(160, 60, "no valid command yet", &font_8x16, C_GREY);
    } else {
        /* the last valid command; greyed when something else (a repeat, an unknown frame) came after it */
        const ir_code_t *c = &s_ir_cmd;
        const bool old = s_ir_newer;
        gfx_text(6, 32, c->proto, &font_16x32, old ? C_GREY : C_WHITE);
        snprintf(t, sizeof t, "addr %04lX", (unsigned long)c->addr); gfx_text(6, 66, t, &font_12x24, old ? C_GREY : C_YELLOW);
        snprintf(t, sizeof t, "cmd %04lX", (unsigned long)c->cmd); gfx_text(170, 66, t, &font_12x24, old ? C_GREY : C_YELLOW);
        snprintf(t, sizeof t, "%d bits  %s", c->bits, c->modulated ? "carrier" : "demodulated");
        gfx_textr(314, 40, t, &font_8x16, C_GREY);
    }
    if (!tl_hold && r->frames) {
        /* the last frame received (any kind): marks as blocks */
        uint32_t tot = 0;
        for (int i = 0; i < r->nshown; i++) tot += r->shown[i];
        if (tot) {
            uint32_t at = 0;
            gfx_rect(0, 96, GFX_W, 26, C_PANEL);
            for (int i = 0; i < r->nshown; i++) {
                const int x0 = (int)((uint64_t)at * 316 / tot) + 2, x1 = (int)((uint64_t)(at + r->shown[i]) * 316 / tot) + 2;
                if (!(i & 1)) gfx_rect(x0, 100, x1 - x0 < 1 ? 1 : x1 - x0, 18, r->last.ok ? C_RED : C_DIM);
                at += r->shown[i];
            }
            const ir_code_t *l = &r->last;
            snprintf(t, sizeof t, "last frame: %s", !l->ok ? "unknown" : l->repeat ? "repeat" : l->proto);
            gfx_text(6, 124, t, &font_8x16, C_DIM);
            snprintf(t, sizeof t, "%.1f ms", (double)tot / 1000);
            gfx_textr(314, 124, t, &font_8x16, C_DIM);
        }
        /* the latest history entries, HOLD shows more */
        const int n = s_irn < IR_HIST ? (int)s_irn : IR_HIST, show = n < 2 ? n : 2;
        for (int k = 0; k < show; k++) {
            ir_hist_line(t, sizeof t, &s_irh[(s_irn - 1 - (uint32_t)k) % IR_HIST]);
            gfx_text(6, 144 + k * 17, t, &font_8x16, C_DIM);
        }
    }
    tl_bar(f_ir, 2);
}
static void key_ir(const key_event_t *ev) { key_dec(ev, f_ir, 2); }

/* ---- ham radio ---- */
static void g_mode(char *b, size_t n) { snprintf(b, n, "%s", ham_name[s_hmode]); }
static void set_hmode(int m)
{
    const bool was = s_hmode == HAM_SSTV;
    s_hmode = (m + HAM_COUNT) % HAM_COUNT;
    if (s_hmode == HAM_SSTV) w->d.ham.tone = 0;
    dec_reset();
    dec_text_clear();
    if (s_hmode == HAM_SSTV && !was) { gfx_photo(true); gfx_clear(C_BLACK); }
    if (s_hmode != HAM_SSTV && was) gfx_photo(false);
    ui_redraw();
}
static void c_mode(int d) { set_hmode(s_hmode + d); }
static void g_tone(char *b, size_t n) { if (s_auto) snprintf(b, n, "A %.0f", (double)w->d.ham.tone); else snprintf(b, n, "%.0fHz", (double)w->d.ham.tone); }
static void c_tone(int d) { s_auto = false; w->d.ham.tone += 10.0f * (float)d; ham_retune(&w->d.ham); }
static void g_shift(char *b, size_t n) { snprintf(b, n, "%.0fHz", (double)w->d.ham.shift); }
static void c_shift(int d) { static const float s[] = { 170, 200, 425, 850 }; int k = 0; for (int i = 0; i < 4; i++) if (s[i] == w->d.ham.shift) k = i; w->d.ham.shift = s[(k + 4 + d) % 4]; ham_retune(&w->d.ham); }
static void g_baud(char *b, size_t n) { snprintf(b, n, "%.4g", (double)w->d.ham.baud); }
static void c_baud(int d) { static const float s[] = { 45.45f, 50, 75, 100 }; int k = 0; for (int i = 0; i < 4; i++) if (fabsf(s[i] - w->d.ham.baud) < 0.1f) k = i; w->d.ham.baud = s[(k + 4 + d) % 4]; ham_retune(&w->d.ham); }
static void g_rev(char *b, size_t n) { snprintf(b, n, "%s", w->d.ham.rev ? "REV" : "NORM"); }
static void c_rev(int d) { (void)d; w->d.ham.rev = !w->d.ham.rev; }
static void g_rate(char *b, size_t n) { snprintf(b, n, "BPSK%d", w->d.ham.psk_rate); }
static void c_rate(int d) { (void)d; w->d.ham.psk_rate = w->d.ham.psk_rate == 31 ? 63 : 31; ham_init(&w->d.ham, HAM_PSK); }
static void g_wpm(char *b, size_t n) { snprintf(b, n, "%.0f", (double)ham_wpm(&w->d.ham)); }
static void c_none(int d) { (void)d; }
static void g_frames(char *b, size_t n) { snprintf(b, n, "%d/%d", w->d.ham.u.aprs.frames, w->d.ham.u.aprs.bad); }

static int ham_fields(const field_t **out)
{
    static field_t f[6];
    int n = 0;
    f[n++] = (field_t){ "MODE", g_mode, c_mode };
    f[n++] = (field_t){ "IN", tl_g_in, tl_c_in };
    switch (s_hmode) {
    case HAM_CW: f[n++] = (field_t){ "TONE", g_tone, c_tone }; f[n++] = (field_t){ "WPM", g_wpm, c_none }; f[n++] = (field_t){ "CLEAR", g_clr, c_clr }; break;
    case HAM_RTTY: f[n++] = (field_t){ "MID", g_tone, c_tone }; f[n++] = (field_t){ "SHIFT", g_shift, c_shift }; f[n++] = (field_t){ "BAUD", g_baud, c_baud }; f[n++] = (field_t){ "POL", g_rev, c_rev }; break;
    case HAM_PSK: f[n++] = (field_t){ "TONE", g_tone, c_tone }; f[n++] = (field_t){ "RATE", g_rate, c_rate }; f[n++] = (field_t){ "CLEAR", g_clr, c_clr }; break;
    case HAM_APRS: f[n++] = (field_t){ "OK/BAD", g_frames, c_none }; f[n++] = (field_t){ "CLEAR", g_clr, c_clr }; break;
    case HAM_HELL: f[n++] = (field_t){ "TONE", g_tone, c_tone }; break;
    default: break;
    }
    *out = f;
    return n;
}

/* SSTV: lines straight into the screen, 256 picture lines on 224 screen lines below a status bar */
static void sstv_line(int y, int lines, const uint8_t *r, const uint8_t *g, const uint8_t *b)
{
    if (s_tool != TOOL_HAM || s_hmode != HAM_SSTV || ui_current() == &scr_help) return;     /* not over the help pages */
    const int sy = 16 + y * 224 / lines;
    if (sy < 16 || sy >= GFX_H) return;
    for (int x = 0; x < 320; x++) gfx_fb[sy][x] = gfx_photo_index(r[x], g[x], b[x], x, sy);
    ui_redraw();
}

static void draw_sstv(void)
{
    /* only the status bar: the picture stays in the frame buffer */
    char t[64];
    gfx_mirror_restart(C_BLACK);
    const sstv_t *s = &w->d.ham.u.sstv;
    gfx_rect(0, 0, GFX_W, 16, C_PANEL);
    if (s->mode) snprintf(t, sizeof t, "SSTV %s  line %d/%d", sstv_name[s->mode], s->line + 1, s->lines);
    else snprintf(t, sizeof t, "SSTV  waiting for VIS  (%s)", sstv_name[s_sstv_mode]);
    gfx_text(4, 0, t, &font_8x16, s->mode ? C_GREEN : C_GREY);
    level_text(t, sizeof t);
    gfx_textr(316, 0, t, &font_8x16, C_DIM);
}

static void draw_ham(void)
{
    if (s_hmode == HAM_SSTV) { draw_sstv(); return; }
    char t[48];
    snprintf(t, sizeof t, "Ham radio: %s", ham_name[s_hmode]);
    char lv[24];
    level_text(lv, sizeof lv);
    tl_head(t, IC_HAM, C_ORANGE, lv);
    const ham_t *h = &w->d.ham;
    float marks[2] = { h->tone, 0 };
    int nm = 1;
    if (s_hmode == HAM_RTTY) { marks[0] = h->tone - h->shift / 2; marks[1] = h->tone + h->shift / 2; nm = 2; }
    if (s_hmode == HAM_APRS) { marks[0] = 1200; marks[1] = 2200; nm = 2; }
    draw_spectrum(30, 50, 3000, marks, nm);
    if (s_hmode == HAM_HELL) {
        const hell_t *f = &h->u.hell;
        static const uint8_t shade[4] = { C_BLACK, C_DIM, C_GREY, C_WHITE };
        for (int i = 0; i < f->count; i++) {
            const int col = (f->head - f->count + i + HELL_COLS) % HELL_COLS, x = 320 - f->count + i;
            for (int r = 0; r < 14; r++) {
                const uint8_t c = shade[f->cols[col][r]];
                if (c == C_BLACK) continue;
                /* two copies, bottom row first (the pattern is sent bottom up) */
                gfx_rect(x, 84 + (13 - r) * 3, 1, 3, c);
                gfx_rect(x, 130 + (13 - r) * 3, 1, 3, c);
            }
        }
    } else draw_text(4, 84, 5, 39, &font_8x16, C_WHITE);
    const field_t *f;
    const int n = ham_fields(&f);
    tl_bar(f, n);
}

static pop_item_t s_hpop[HAM_COUNT];
static void hpop_done(int i) { set_hmode(i); }

static void key_ham(const key_event_t *ev)
{
    if (ev->keys == KEY_XDQ) {
        if (ev->type == KEV_LONG) {
            for (int i = 0; i < HAM_COUNT; i++) s_hpop[i] = (pop_item_t){ ham_name[i], IC_HAM, C_ORANGE };
            ui_popup("Ham mode", s_hpop, HAM_COUNT, s_hmode, hpop_done);
        } else if (ev->type == KEV_SHORT) set_hmode(s_hmode + 1);
        return;
    }
    if (s_hmode == HAM_SSTV && ev->type == KEV_SHORT) {
        sstv_t *s = &w->d.ham.u.sstv;
        switch (ev->keys) {
        case KEY_FREQ: case KEY_RIGHT: case KEY_UP: s_sstv_mode = (s_sstv_mode + 1) % SSTV_MODES; return;
        case KEY_LEFT: case KEY_DOWN: s_sstv_mode = (s_sstv_mode + SSTV_MODES - 1) % SSTV_MODES; return;
        case KEY_FUNC: if (s_sstv_mode) { s->mode = 0; s->force = s_sstv_mode; } return;   /* start at the next sync */
        case KEY_REL: s->mode = 0; gfx_clear(C_BLACK); return;
        case KEY_LEVEL: tl_c_in(1); return;
        default: break;
        }
    }
    if (ev->type == KEV_SHORT && ev->keys == KEY_FUNC) { s_auto = !s_auto; return; }
    const field_t *f;
    const int n = ham_fields(&f);
    key_dec(ev, f, n);
}

const screen_t scr_dtmf = { draw_dtmf, key_dtmf, 120, poll_dec, true };
const screen_t scr_ir = { draw_ir, key_ir, 500, poll_dec, true };
const screen_t scr_ham = { draw_ham, key_ham, 250, poll_dec, true };

/* serial access */
const ir_code_t *dec_ir_last(void) { return s_on && s_tool == TOOL_IR && w->d.ir.frames ? &w->d.ir.last : 0; }
char dec_dtmf_now(void) { return s_on && s_tool == TOOL_DTMF ? w->d.dtmf.cur : 0; }
int dec_ham_mode(void) { return s_hmode; }
void dec_status(char *b, size_t n)
{
    if (!s_on) { snprintf(b, n, "off"); return; }
    const ham_t *h = &w->d.ham;
    if (s_tool == TOOL_DTMF) snprintf(b, n, "dtmf level %.1f now %c", (double)s_rms, w->d.dtmf.cur ? w->d.dtmf.cur : '-');
    else if (s_tool == TOOL_IR) snprintf(b, n, "ir frames %d", w->d.ir.frames);
    else if (s_hmode == HAM_SSTV) snprintf(b, n, "sstv level %.1f vis %d mode %s line %d/%d", (double)s_rms, h->u.sstv.vis, sstv_name[h->u.sstv.mode], h->u.sstv.line, h->u.sstv.lines);
    else if (s_hmode == HAM_APRS) snprintf(b, n, "aprs level %.1f frames %d bad %d", (double)s_rms, h->u.aprs.frames, h->u.aprs.bad);
    else snprintf(b, n, "%s level %.1f tone %.1f auto %d wpm %.1f", ham_name[s_hmode], (double)s_rms, (double)h->tone, s_auto, (double)ham_wpm(h));
}
float dec_ham_tone(void) { return s_on && s_tool == TOOL_HAM ? w->d.ham.tone : 0; }
void dec_set_ham_tone(float f) { if (s_on && s_tool == TOOL_HAM) { if (f > 0) { s_auto = false; w->d.ham.tone = f; ham_retune(&w->d.ham); } else s_auto = true; } }
void dec_set_ham_mode(int m) { if (s_on && s_tool == TOOL_HAM) set_hmode(m); else s_hmode = m; }
