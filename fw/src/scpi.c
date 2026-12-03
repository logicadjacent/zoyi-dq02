#include "scpi.h"
#ifndef HOST_TEST
#include "board.h"
#endif
#include "app.h"
#include "calib.h"
#include "calstore.h"
#include "gfx.h"
#include "hal.h"
#include "keys.h"
#include "nvstore.h"
#include "analog.h"
#include "tools.h"
#include "decode.h"
#include "therm.h"
#include "ui.h"
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "timer.h"
#include <string.h>
#include <strings.h>

uint32_t g_uid;
static bool s_stream;

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...)
{
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    scpi_out(b);
}

/* ---- error queue (SYST:ERR?) ---- */
#define ERRQ 8
static struct { int code; const char *msg; } s_err[ERRQ];
static int s_nerr;
static void err(int code, const char *msg)
{
    if (s_nerr < ERRQ) { s_err[s_nerr].code = code; s_err[s_nerr].msg = msg; s_nerr++; }
}

static void err_pop(void)
{
    if (!s_nerr) { out("0,\"No error\"\r\n"); return; }
    out("%d,\"%s\"\r\n", s_err[0].code, s_err[0].msg);
    memmove(s_err, s_err + 1, sizeof s_err[0] * (size_t)--s_nerr);
}

/* ---- header matching: "FUNCtion:IMPedance:MAIN?" accepts short or long form ---- */
static bool word_eq(const char *pat, size_t pn, const char *s, size_t sn)
{
    size_t shortn = 0;
    while (shortn < pn && !islower((unsigned char)pat[shortn])) shortn++;
    if (sn != pn && sn != shortn) return false;
    return strncasecmp(pat, s, sn) == 0;
}

static bool match(const char *pat, const char *hdr)
{
    if (*hdr == ':') hdr++;
    for (;;) {
        const size_t pn = strcspn(pat, ":"), hn = strcspn(hdr, ":");
        size_t pw = pn, hw = hn;
        const bool pq = pn && pat[pn - 1] == '?', hq = hn && hdr[hn - 1] == '?';
        if (pq != hq) return false;
        if (pq) { pw--; hw--; }
        if (!word_eq(pat, pw, hdr, hw)) return false;
        pat += pn;
        hdr += hn;
        if (!*pat || !*hdr) return !*pat && !*hdr;
        pat++;
        hdr++;
    }
}

static int pick(const char *arg, const char *const *names, int n)
{
    for (int i = 0; i < n; i++) if (!strcasecmp(arg, names[i])) return i;
    return -1;
}

static void bad(void) { err(-224, "Illegal parameter value"); }


/* ---- readings ---- */
static void stream_header(void)
{
    out("# cal,freq,level,step,range,g1,g2,Z,theta,Rs,Xs,p2pV,p2pI,invalid,midV,midI,clip,spread,blocks\r\n");
}

static void print_lcr(const reading_t *r)
{
    const meas_result_t *m = &r->m;
    out("%d,%lu,%.2f,%u,%u,%u,%u,%.7g,%.4f,%.7g,%.7g,%u,%u,%u,%u,%u,%u,%.3g,%u\r\n", r->corrected,
        (unsigned long)calib_freq[g_app.fi], (double)calib_level[g_app.li], m->step, m->range, m->g1, m->g2,
        (double)cx_abs(r->z), (double)r->p[P_TH], (double)r->z.re, (double)r->z.im, m->p2p_v, m->p2p_i, g_app.inv,
        m->mid_v, m->mid_i, m->clip, (double)r->spread, r->blocks);
}

/* BATT:RAW?  last block whatever the guard thinks of it.  BATT:FIX amp sense gain | AUTO */
static void batt_raw(void)
{
    const battir_t *b = battir_last();
    out("%.7g,%.5f,%d,%d,amp,%.1f,sense,%u,gain,%d,p2p,%u,%u\r\n", (double)b->r, (double)b->v, b->r_valid, b->v_valid,
        (double)bir_amp_v[b->range.amp & 3], bir_sense_ohm[b->range.sense % 3], b->range.x385 ? 385 : 35, b->p2p_v, b->p2p_i);
}

static void batt_fix(const char *a)
{
    int am = -1, se = 0, g = 35;
    if (!app_is_batt()) { err(-221, "Battery mode only"); return; }
    if (strcasecmp(a, "AUTO")) {
        char *e;
        am = (int)strtol(a, &e, 10);
        se = (int)strtol(e, &e, 10);
        g = (int)strtol(e, &e, 10);
        if (am < 0 || am > 3 || se < 0 || se > 2 || (g != 35 && g != 385)) { err(-224, "BATT:FIX amp(0-3) sense(0-2) gain(35|385)"); return; }
    }
    battir_fix(am, se, g == 385);
}

static void print_batt(const reading_t *r)
{
    const battir_t *b = &r->b;
    out("BATT,%.5f,%.6g,raw,%.5f,%.6g,valid,%d,%d,amp,%.1f,sense,%u,gain,%d,p2p,%u,%u\r\n", (double)r->p[P_V], (double)r->p[P_RB],
        (double)b->v, (double)b->r, b->v_valid, b->r_valid, (double)bir_amp_v[b->range.amp], bir_sense_ohm[b->range.sense],
        b->range.x385 ? 385 : 35, b->p2p_v, b->p2p_i);
}

static void print_reading(void)
{
    if (app_is_batt()) print_batt(&g_app.rd); else print_lcr(&g_app.rd);
}

/* Stock FETCh? line: primary,secondary,function,main,sub,eq set,eq used,speed,range,freq,
 * level mV,bias mV,tol on,tol param,nominal,tol %,result. */
static void fetch(const char *prefix)
{
    const reading_t *r = &g_app.rd;
    static const char *const pn[] = { "R", "C", "L", "Z", "P", "D", "Q", "R", "X", "V", "R", "T" };
    static const char *const rg[] = { "AUTO", "100", "1000", "10000", "100000", "HIGH" };
    const int sec = app_secondary(), prim = r->prim;
    char a[24], b[24];
    if (!r->valid || g_app.inv != INV_NONE) { strcpy(a, "9.9E37"); strcpy(b, "9.9E37"); }
    else {
        snprintf(a, sizeof a, "%.6G", (double)app_shown(r, prim));
        snprintf(b, sizeof b, "%.6G", (double)app_shown(r, sec));
    }
    const char *tr = app_tol_result();
    out("%s%s,%s,%s,%s,%s,%s,%s,%s,%s,%lu,%.0f,%.0f,%d,%s,%.6G,%.1f,%d\r\n", prefix, a, b, k_mode_name[g_app.mode], pn[prim], pn[sec],
        k_eq_name[g_app.eq], r->par ? "PAR" : "SER", k_speed_name[g_app.speed], g_app.range <= 5 ? rg[g_app.range] : "STEP",
        app_is_batt() ? 1000ul : (unsigned long)calib_freq[g_app.fi], (double)calib_level[g_app.li] * 1000,
        g_app.bias || g_app.mode == MODE_ECAP ? 500.0 : 0.0, g_app.tol, pn[prim], (double)g_app.tol_nom, (double)g_app.tol_pct,
        tr && tr[0] == 'P');
}

/* HOLD menu, Record: "RECORD,<n>,<ms since power-on>,<FETCh? line>" */
void app_record(void)
{
    static unsigned n;
    char p[40];
    snprintf(p, sizeof p, "RECORD,%u,%lu,", ++n, (unsigned long)millis());
    fetch(p);
    buzzer_beep(60);
}

static const char *const k_tool_name[TOOL_COUNT + 1] = { "GEN", "SCOPE", "FFT", "SWEEP", "LAT", "DTMF", "IR", "HAM", "LOGIC", "TIMER", "OFF" };
static void set_tool(const char *a)
{
    const int k = pick(a, k_tool_name, TOOL_COUNT + 1);
    if (k < 0) { bad(); return; }
    if (k < TOOL_COUNT) tool_enter(k);
    else if (ui_tool_active()) { tool_leave(); ui_show(&scr_main); app_apply(); }
}

/* any entry of the mode list by its short name */
static void set_any_mode(const char *a)
{
    int k = pick(a, k_mode_name, MODE_COUNT);
    if (k >= 0) { ml_enter(k); return; }
    k = pick(a, k_tool_name, TOOL_COUNT);
    if (k >= 0) { ml_enter(MODE_COUNT + k); return; }
    bad();
}

static void dec_text(void)
{
    /* the decoded text, newlines as \n, at most the last 600 characters */
    char b[DEC_TEXT * 2 + 4];
    int k = 0;
    const int total = g_dec_text.n, start = total > 600 ? total - 600 : 0;
    for (int i = start; i < total; i++) {
        const char c = g_dec_text.t[i % DEC_TEXT];
        if (c == '\n') { b[k++] = '\\'; b[k++] = 'n'; }
        else if (c == '\\') { b[k++] = '\\'; b[k++] = '\\'; }
        else if (c >= 32 && c < 127) b[k++] = c;
    }
    b[k] = 0;
    out("%s\r\n", b);
}

static void ir_last(void)
{
    const ir_code_t *c = dec_ir_last();
    if (!c) out("NONE\r\n");
    else out("%s,%lX,%lX,%d,%d\r\n", c->proto, (unsigned long)c->addr, (unsigned long)c->cmd, c->repeat, c->bits);
}

static void cap_dump(void)
{
    const uint32_t n = ui_tool_active() ? 1024 : 0;
    const uint16_t *x = an_cap_data();
    out("CAP %lu fs %.2f lsb %.6g\r\n", (unsigned long)n, (double)tools_fs(), (double)tools_lsb());
    for (uint32_t i = 0; i < n; i += 16) {
        char l[100];
        int k = 0;
        for (uint32_t j = i; j < i + 16; j++) k += snprintf(l + k, sizeof l - (size_t)k, "%u ", x[j]);
        out("%s\r\n", l);
        wdt_feed();
    }
    out("END\r\n");
}

static void gen_cmd(char *a)
{
    /* GEN OFF | GEN <hz> [<volt>] */
    if (!ui_tool_active()) { err(-221, "Enter a tool first"); return; }
    if (!strcasecmp(a, "OFF")) { tools_gen(false, 0, 0); return; }
    char *e;
    const float f = strtof(a, &e), l = *e ? strtof(e, 0) : 0.2f;
    if (!(f >= 10 && f <= 100000)) { bad(); return; }
    tools_gen(true, f, l);
    out("%.4f\r\n", (double)tools_gen_freq());
}

static void sweep_dump(void)
{
    float f, db;
    for (int i = 0; i < tools_sweep(i, &f, &db); i++) out("%.3f,%.3f\r\n", (double)f, (double)db);
    out("END\r\n");
}

/* ---- screenshot ---- */
static void screenshot(void)
{
    static const char hx[] = "0123456789ABCDEF";
    char line[132];
    int n = 0;
    out("SCREEN %d %d %d\r\nPAL", GFX_W, GFX_H, gfx_palette_n);
    for (int i = 0; i < gfx_palette_n; i++) out(" %04X", gfx_palette[i]);
    out("\r\n");
    const uint8_t *p = &gfx_fb[0][0];
    for (uint32_t i = 0; i < GFX_W * GFX_H;) {
        uint32_t k = 1;
        while (k < 255 && i + k < GFX_W * GFX_H && p[i + k] == p[i]) k++;
        line[n++] = hx[k >> 4]; line[n++] = hx[k & 15];
        line[n++] = hx[p[i] >> 4]; line[n++] = hx[p[i] & 15];
        i += k;
        if (n >= 120) { line[n] = 0; scpi_out(line); scpi_out("\r\n"); n = 0; wdt_feed(); }
    }
    line[n] = 0;
    if (n) { scpi_out(line); scpi_out("\r\n"); }
    out("END\r\n");
}

/* ---- calibration backup ---- */
static uint8_t s_imp[sizeof(calib_t)];
static uint32_t s_imp_n;

static void cal_export(void)
{
    const uint8_t *p = (const uint8_t *)&g_cal;
    out("CALDATA %u %u %08lX\r\n", CAL_VERSION, (unsigned)sizeof g_cal, (unsigned long)nv_crc32(p, sizeof g_cal, 0));
    for (uint32_t o = 0; o < sizeof g_cal; o += 32) {
        char l[80];
        int n = 0;
        for (uint32_t i = o; i < o + 32 && i < sizeof g_cal; i++) n += snprintf(l + n, sizeof l - (size_t)n, "%02X", p[i]);
        out("%s\r\n", l);
        wdt_feed();
    }
    out("END\r\n");
}

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

/* CAL:IMPORT BEGIN <version> | <hex> | COMMIT <crc> */
static void cal_import(const char *arg)
{
    if (!strncasecmp(arg, "BEGIN", 5)) {        /* BEGIN <version>: the number after CALDATA */
        if (strtoul(arg + 5, 0, 10) != CAL_VERSION) { out("ERR version, this firmware has %d\r\n", CAL_VERSION); s_imp_n = sizeof s_imp + 1; return; }
        s_imp_n = 0;
        out("OK\r\n");
        return;
    }
    if (!strncasecmp(arg, "COMMIT ", 7)) {
        if (s_imp_n != sizeof g_cal || nv_crc32(s_imp, s_imp_n, 0) != strtoul(arg + 7, 0, 16)) {
            out("ERR length or crc\r\n");
            return;
        }
        calib_t old = g_cal;
        memcpy(&g_cal, s_imp, sizeof g_cal);
        int st = calib_save_flash();
        if (st != NV_OK) g_cal = old;
        out(st == NV_OK ? "OK\r\n" : "ERR %s\r\n", nv_strerror(st));
        return;
    }
    for (; arg[0] && arg[1]; arg += 2) {
        int h = hexv(arg[0]), l = hexv(arg[1]);
        if (h < 0 || l < 0 || s_imp_n >= sizeof s_imp) { out("ERR data\r\n"); return; }
        s_imp[s_imp_n++] = (uint8_t)(h << 4 | l);
    }
    out("OK %lu\r\n", (unsigned long)s_imp_n);
}

static void cal_tables(void)
{
    static const char *const lv[] = { "0.1", "0.3", "0.6" };
    out("# valid=%d  rows: table,freq,level,points[0..11]\r\n", cal_valid());
    for (int t = 0; t < 3; t++)
        for (int fi = 0; fi < CAL_NFREQ; fi++)
            for (int li = 0; li < CAL_NLEVEL; li++) {
                const float *z = t == 0 ? cal_z_table(fi, li) : t == 1 ? cal_z_table2(fi, li) : cal_z_factory(fi, li);
                out("%s,%lu,%s", t == 0 ? "active" : t == 1 ? "table2" : "factory", (unsigned long)cal_freqs[fi], lv[li]);
                for (int k = 0; k < CAL_NPOINTS; k++) out(",%.6g", (double)z[k]);
                out("\r\n");
                wdt_feed();
            }
}

static void cal_own(void)
{
    out("# own: kind,freq,level,re,im (short ohm / open siemens / load factor)\r\n");
    for (int c = 0; c < CAL_NF * CAL_NL; c++) {
        const int f = c / CAL_NL, l = c % CAL_NL;
        const unsigned long hz = (unsigned long)calib_freq[f];
        const double lv = (double)calib_level[l];
        if (g_cal.has_short >> c & 1) out("short,%lu,%.1f,%.6g,%.6g\r\n", hz, lv, (double)g_cal.zshort[f][l].re, (double)g_cal.zshort[f][l].im);
        if (g_cal.has_open >> c & 1) out("open,%lu,%.1f,%.6g,%.6g\r\n", hz, lv, (double)g_cal.yopen[f][l].re, (double)g_cal.yopen[f][l].im);
        for (int k = 0; k < CAL_LOADS; k++)
            if (g_cal.has_load[k] >> c & 1)
                out("load%.6g,%lu,%.1f,%.6g,%.6g\r\n", (double)g_cal.load_ohm[k], hz, lv, (double)g_cal.load[k][f][l].re, (double)g_cal.load[k][f][l].im);
        wdt_feed();
    }
    out("batt,short=%d r0=%.6g v0=%.6g,vpos=%d %.6g,vneg=%d %.6g,rload=%d %.6g\r\nEND\r\n", g_cal.b_short, (double)g_cal.b_r0,
        (double)g_cal.b_v0, g_cal.b_vpos, (double)g_cal.b_kpos, g_cal.b_vneg, (double)g_cal.b_kneg, g_cal.b_rload, (double)g_cal.b_kr);
    out("battzero,mask=%lu,%.6g,%.6g,%.6g,%.6g\r\n", (unsigned long)g_cal.b_zmask, (double)g_cal.b_z[0], (double)g_cal.b_z[1], (double)g_cal.b_z[2], (double)g_cal.b_z[3]);
}

static void stock_dump(void)
{
    const uint8_t *p = (const uint8_t *)CAL_FLASH_ADDR;
    for (uint32_t o = 0; o < 0x1000; o += 32) {
        char l[80];
        int n = snprintf(l, sizeof l, "%08lX:", (unsigned long)(CAL_FLASH_ADDR + o));
        for (int i = 0; i < 32; i++) n += snprintf(l + n, sizeof l - (size_t)n, "%02X", p[o + (uint32_t)i]);
        out("%s\r\n", l);
        wdt_feed();
    }
    out("END\r\n");
}

/* ---- setters ---- */
/* Stock setters take no argument and step to the next value; with an argument ours set it. */
static void set_freq(const char *a)
{
    if (!*a) g_app.fi = (uint8_t)((g_app.fi + 1) % 5);
    else {
        float f = strtof(a, 0);
        if (strchr(a, 'k') || strchr(a, 'K')) f *= 1000;
        int k = -1;
        for (int i = 0; i < CAL_NF; i++) if (fabsf((float)calib_freq[i] - f) < 0.5f) k = i;
        if (k < 0) { bad(); return; }
        g_app.fi = (uint8_t)k;
    }
    app_changed();
}

static void set_level(const char *a)
{
    if (!*a) g_app.li = (uint8_t)((g_app.li + 1) % 3);
    else {
        float l = strtof(a, 0);
        if (l > 2) l /= 1000;           /* mV */
        int k = -1;
        for (int i = 0; i < CAL_NL; i++) if (fabsf(calib_level[i] - l) < 0.01f) k = i;
        if (k < 0) { bad(); return; }
        g_app.li = (uint8_t)k;
    }
    if (g_app.mode == MODE_ECAP && g_app.li == 0) g_app.li = 1;
    app_changed();
}

static void set_speed(const char *a)
{
    int k = *a ? pick(a, k_speed_name, SPD_COUNT) : (g_app.speed + 1) % SPD_COUNT;
    if (k < 0) { bad(); return; }
    g_app.speed = (uint8_t)k;
    g_app.ms_override = 0;
    app_window_reset();
}

static void set_mode(const char *a)
{
    int k = *a ? pick(a, k_mode_name, MODE_COUNT) : (g_app.mode + 1) % MODE_COUNT;
    if (k < 0 && !strcasecmp(a, "BAT")) k = MODE_BATT;
    if (k < 0) { bad(); return; }
    app_set_mode(k);
}

static void set_sub(const char *a)
{
    static const char *const nm[] = { "R", "C", "L", "Z", "TH", "D", "Q", "ESR", "X" };
    if (!*a) { app_next_secondary(); return; }
    int k = pick(a, nm, 9);
    for (int i = 0; k >= 0 && i < 8; i++) {
        app_next_secondary();
        if (app_secondary() == k) return;
    }
    bad();
}

static void set_eq(const char *a)
{
    int k = *a ? pick(a, k_eq_name, EQ_COUNT) : (g_app.eq + 1) % EQ_COUNT;
    if (k < 0) { bad(); return; }
    g_app.eq = (uint8_t)k;
    app_changed();
}

static void set_range(const char *a)
{
    static const char *const rg[] = { "AUTO", "100", "1000", "10000", "100000", "HIGH" };
    int k;
    if (!*a) k = ((g_app.range > 5 ? 0 : g_app.range) + 1) % 6;
    else if (!strncasecmp(a, "STEP ", 5)) { k = RANGE_STEP0 + atoi(a + 5); if (k < RANGE_STEP0 || k > RANGE_STEP0 + 13) k = -1; }
    else k = pick(a, rg, 6);
    if (k < 0) { bad(); return; }
    g_app.range = (uint8_t)k;
    app_changed();
}

static void set_bias(const char *a)
{
    if (!*a) g_app.bias = !g_app.bias;
    else { float v = strtof(a, 0); g_app.bias = v > 0.2f; }
    app_changed();
}

static void set_comp(const char *a)
{
    if (!*a) g_app.tol = !g_app.tol;
    else g_app.tol = !strcasecmp(a, "ON") || !strcmp(a, "1");
    if (g_app.tol && g_app.tol_nom == 0 && g_app.rd.valid) g_app.tol_nom = g_app.rd.p[g_app.rd.prim];
}

static void do_key(char *a)
{
    static const char *const nm[KEY_COUNT] = { "POWER", "FUNC", "HOLD", "REL", "FREQ", "LEVEL", "SPEED", "XDQ", "LEFT", "RIGHT", "SETUP", "UP", "DOWN" };
    char *sp = strchr(a, ' ');
    if (sp) { *sp++ = 0; while (*sp == ' ') sp++; }
    int k = pick(a, nm, KEY_COUNT);
    if (k < 0) { bad(); return; }
    key_event_type_t t = !sp || !*sp || !strcasecmp(sp, "SHORT") ? KEV_SHORT : !strcasecmp(sp, "LONG") ? KEV_LONG : KEV_NONE;
    if (t == KEV_NONE) { bad(); return; }
    keys_inject(t, (uint16_t)(1u << k));
    out("OK\r\n");
}

static void diag(void)
{
    static uint32_t f0, t0;
    const uint32_t f = an_frames, t = millis();
    out("ms %lu frames/s %.1f mode %d prim %d inv %d hold %d rel %d range %d bias %d beep %d win %lu\r\n", (unsigned long)t,
        t != t0 ? (double)(f - f0) * 1000.0 / (double)(t - t0) : 0.0, g_app.mode, g_app.auto_prim, g_app.inv, g_app.hold, g_app.rel,
        g_app.range, g_app.bias, g_app.beep, (unsigned long)app_window_ms(g_app.speed, calib_freq[g_app.fi], app_is_batt()));
    const meas_result_t *m = &g_app.rd.m;
#ifndef HOST_TEST
    {
        extern diag_noinit_t g_last;
        const uint32_t f = g_reset_flags;
        out("last reset:%s%s%s%s%s  previous run: %lu ms, mode list entry %lu, logic interrupt %s\r\n", f >> 26 & 1 ? " pin" : "", f >> 27 & 1 ? " power-on" : "",
            f >> 28 & 1 ? " software" : "", f >> 29 & 1 ? " watchdog" : "", f >> 30 & 1 ? " window-watchdog" : "",
            (unsigned long)g_last.ms, (unsigned long)g_last.screen, g_last.isr ? "RUNNING" : "idle");
        if (g_last.kind) out("FAULT kind %lu pc %08lX lr %08lX cfsr %08lX hfsr %08lX bfar %08lX (faults so far %lu)\r\n", (unsigned long)g_last.kind,
            (unsigned long)g_last.pc, (unsigned long)g_last.lr, (unsigned long)g_last.cfsr, (unsigned long)g_last.hfsr, (unsigned long)g_last.bfar, (unsigned long)g_last.faults);
    }
#endif
    out("dropped %lu gaps %u ampV %.1f ampI %.2f spread %.4g\r\n", (unsigned long)an_dropped, m->gaps, (double)m->amp_v, (double)m->amp_i, (double)g_app.rd.spread);
    f0 = f;
    t0 = t;
}

static void command(char *c)
{
    while (*c == ' ' || *c == '\t') c++;
    if (!*c) return;
    char *a = c + strcspn(c, " \t");
    if (*a) { *a++ = 0; while (*a == ' ' || *a == '\t') a++; }
    for (size_t n = strlen(a); n && (a[n - 1] == ' ' || a[n - 1] == '\t'); ) a[--n] = 0;
    static const char *const rg[] = { "AUTO", "100", "1000", "10000", "100000", "HIGH" };

    if (match("*IDN?", c)) out("ZOYI,ZT-DQ02,%08lX,OPEN-V%s\r\n", (unsigned long)g_uid, FW_VERSION);
    else if (match("*CLS", c)) s_nerr = 0;
    else if (match("*RST", c)) { g_app.hold = g_app.rel = g_app.tol = false; app_set_mode(MODE_AUTO); }
    else if (match("*OPC?", c)) out("1\r\n");
    else if (match("*TST?", c)) out("0\r\n");
    else if (match("*ESE?", c) || match("*ESR?", c) || match("*SRE?", c) || match("*STB?", c)) out("0\r\n");
    else if (match("*OPC", c) || match("*WAI", c) || match("*ESE", c) || match("*SRE", c)) { }
    else if (match("SYSTem:ERRor?", c) || match("SYSTem:ERRor:NEXT?", c)) err_pop();
    else if (match("SYSTem:ERRor:COUNt?", c)) out("%d\r\n", s_nerr);
    else if (match("SYSTem:ERRor:CLEAR", c)) s_nerr = 0;
    else if (match("SYSTem:VERSion?", c)) out("1999.0\r\n");
    else if (match("SYSTem:BEEP", c)) buzzer_beep(80);
    else if (match("SYSTem:BATTery?", c)) out("%.3f\r\n", (double)g_ui_supply);
    else if (match("FETCh?", c)) fetch("");
    else if (match("FREQuency?", c)) out("%lu\r\n", app_is_batt() ? 1000ul : (unsigned long)calib_freq[g_app.fi]);
    else if (match("FREQuency", c)) set_freq(a);
    else if (match("VOLTage?", c)) out("%.1f\r\n", (double)calib_level[g_app.li]);
    else if (match("VOLTage", c) || match("LEVEL", c)) set_level(a);
    else if (match("BIAS:VOLTage?", c)) out("%.1f\r\n", g_app.bias || g_app.mode == MODE_ECAP ? 0.5 : 0.0);
    else if (match("BIAS:VOLTage", c)) set_bias(a);
    else if (match("APERture?", c) || match("SPEED?", c)) out("%s\r\n", k_speed_name[g_app.speed]);
    else if (match("APERture", c) || match("SPEED", c)) set_speed(a);
    else if (match("FUNCtion:IMPedance:MAIN?", c)) out("%s\r\n", k_mode_name[g_app.mode]);
    else if (match("FUNCtion:IMPedance:MAIN", c)) set_mode(a);
    else if (match("FUNCtion:IMPedance:SUB?", c)) out("%s\r\n", app_label(&g_app.rd, app_secondary()));
    else if (match("FUNCtion:IMPedance:SUB", c)) set_sub(a);
    else if (match("FUNCtion:IMPedance:Model?", c) || match("FUNCtion:IMPedance:MODEL?", c)) out("%s\r\n", k_eq_name[g_app.eq]);
    else if (match("FUNCtion:IMPedance:Model", c) || match("FUNCtion:IMPedance:MODEL", c)) set_eq(a);
    else if (match("FUNCtion:IMPedance:RANGe?", c) || match("RANGe?", c)) {
        if (g_app.range <= 5) out("%s\r\n", rg[g_app.range]); else out("STEP %d\r\n", g_app.range - RANGE_STEP0);
    }
    else if (match("FUNCtion:IMPedance:RANGe", c) || match("RANGe", c)) set_range(a);
    else if (match("COMParator?", c)) out("%d\r\n", g_app.tol);
    else if (match("COMParator", c)) set_comp(a);
    else if (match("COMParator:NOMinal?", c)) out("%.6G\r\n", (double)g_app.tol_nom);
    else if (match("COMParator:NOMinal", c)) { if (*a) g_app.tol_nom = strtof(a, 0); else bad(); }
    else if (match("COMParator:RANGe?", c)) out("%.1f\r\n", (double)g_app.tol_pct);
    else if (match("COMParator:RANGe", c) || match("COMParator:ERRor", c)) {
        float v = strtof(a, 0);
        if (v > 0 && v <= 100) g_app.tol_pct = v; else bad();
    }
    else if (match("COMParator:RESult?", c)) { const char *t = app_tol_result(); out("%s\r\n", t ? t : "NONE"); }
    /* ours */
    else if (match("MEAS?", c)) { stream_header(); print_reading(); }
    else if (match("STREAM", c)) { s_stream = !strcasecmp(a, "ON"); if (s_stream && !app_is_batt()) stream_header(); }
    else if (match("AVG", c)) { g_app.ms_override = strtoul(a, 0, 10); app_window_reset(); }
    else if (match("HOLD", c)) g_app.hold = !strcasecmp(a, "ON");
    else if (match("RECORD", c)) app_record();
    else if (match("TOOL", c)) set_tool(a);
    else if (match("SYNC", c)) out("SYNC %s\r\n", a);
    else if (match("MODE?", c)) { const int m = ml_current(); out("%s\r\n", m < MODE_COUNT ? k_mode_name[m] : k_tool_name[m - MODE_COUNT]); }
    else if (match("MODE", c)) set_any_mode(a);
    else if (match("HAM:MODE?", c)) out("%s\r\n", ham_name[dec_ham_mode()]);
    else if (match("HAM:MODE", c)) { const int k = pick(a, ham_name, HAM_COUNT); if (k < 0) bad(); else dec_set_ham_mode(k); }
    else if (match("HAM:TONE?", c)) out("%.1f\r\n", (double)dec_ham_tone());
    else if (match("HAM:TONE", c)) dec_set_ham_tone(strcasecmp(a, "AUTO") ? strtof(a, 0) : 0);
    else if (match("DEC:TEXT?", c)) dec_text();
    else if (match("LOGIC:STATus?", c)) { char b[160]; logic_status(b, sizeof b); out("%s\r\n", b); }
    else if (match("LOGIC:SET", c)) {
        char what[12] = "", val[24] = "";
        if (sscanf(a, "%11s %23s", what, val) != 2) bad();
        else { for (char *p = what; *p; p++) *p = (char)toupper((unsigned char)*p); for (char *p = val; *p; p++) *p = (char)toupper((unsigned char)*p); if (logic_set(what, val)) bad(); }
    }
    else if (match("DBG:LA?", c)) { extern uint32_t g_la_dbg; out("%lu\r\n", (unsigned long)g_la_dbg); }
    else if (match("DBG:LA", c)) { extern uint32_t g_la_dbg; g_la_dbg = (uint32_t)strtoul(a, 0, 0); }
    else if (match("TIMER?", c)) {
        static const char *const st[] = { "IDLE", "RUN", "PAUSE", "DONE" };
        out("%s,%s,%d,%lu,%lu,%lu\r\n", g_set.tm_watch ? "WATCH" : "TIMER", st[timer_state()], timer_stage() + 1,
            (unsigned long)(g_set.tm_watch ? timer_elapsed() : timer_left()), (unsigned long)timer_cycles(), (unsigned long)g_set.tm_rep);
    }
    else if (match("TIMER:STAGes?", c)) { for (int i = 0; i < g_set.tm_n; i++) out("%s%u", i ? "," : "", g_set.tm_s[i]); out("\r\n"); }
    else if (match("TIMER:STAGes", c)) {
        uint16_t s[TM_STAGES]; int n = 0; char *p = a;
        while (*p && n < TM_STAGES) { const long v = strtol(p, &p, 10); if (v < 1 || v > 35999) { n = -1; break; } s[n++] = (uint16_t)v; while (*p == ',' || *p == ' ') p++; }
        if (n < 1 || *p) bad(); else { for (int i = 0; i < n; i++) g_set.tm_s[i] = s[i]; g_set.tm_n = (uint8_t)n; settings_save(); timer_reset(); }
    }
    else if (match("TIMER:REPeat", c)) { g_set.tm_rep = !strcasecmp(a, "ON") || !strcmp(a, "1"); settings_save(); }
    else if (match("TIMER:MODE", c)) { if (!strcasecmp(a, "WATCH")) timer_set_watch(true); else if (!strcasecmp(a, "TIMER")) timer_set_watch(false); else bad(); settings_save(); }
    else if (match("TIMER", c)) {
        if (!strcasecmp(a, "START")) { if (timer_state() != TM_RUN) timer_toggle(); }
        else if (!strcasecmp(a, "PAUSE") || !strcasecmp(a, "STOP")) { if (timer_state() == TM_RUN) timer_toggle(); }
        else if (!strcasecmp(a, "RESET")) timer_reset();
        else bad();
    }
    else if (match("DEC:STATus?", c)) { char b[120]; dec_status(b, sizeof b); out("%s\r\n", b); }
    else if (match("DEC:CLEAR", c)) dec_text_clear();
    else if (match("IR?", c)) ir_last();
    else if (match("DTMF?", c)) { const char d = dec_dtmf_now(); out("%c\r\n", d ? d : '-'); }
    else if (match("THERM:TYPE?", c)) out("%d,%s\r\n", g_set.th_type, therm_name[g_set.th_type]);
    else if (match("THERM:TYPE", c)) { const int k = atoi(a); if (k >= 0 && k < TH_TYPES) { g_set.th_type = (uint8_t)k; app_changed(); } else bad(); }
    else if (match("TOOL:STATus?", c)) { char b[230]; tools_status(b, sizeof b); out("%s\r\n", b); }
    else if (match("TOOL:INPut", c)) tools_input(atoi(a));
    else if (match("GEN", c)) gen_cmd(a);
    else if (match("CAPture?", c)) cap_dump();
    else if (match("SWEEP?", c)) sweep_dump();
    else if (match("GAIN", c)) meas_force_gain(strcasecmp(a, "AUTO") && *a ? (uint8_t)(1 + (atoi(a) & 7)) : 0);
    else if (match("BATT:RAW?", c)) batt_raw();
    else if (match("BATT:FIX", c)) batt_fix(a);
    else if (match("DIAG?", c)) diag();
#ifndef HOST_TEST
    else if (match("CRASHTEST", c)) { if (!strcasecmp(a, "FAULT")) *(volatile uint32_t *)0xFFFFFFF0u = 1; else if (!strcasecmp(a, "STALL")) for (;;) { } }
    else if (match("PEEK", c)) { uint32_t ad = strtoul(a, 0, 16) & ~3u; out("%08lX: %08lX\r\n", (unsigned long)ad, (unsigned long)*(volatile uint32_t *)ad); }
#endif
    else if (match("MIRROR", c)) gfx_mirror(!strcasecmp(a, "ON"));
    else if (match("SCREEN?", c)) screenshot();
    else if (match("KEY", c)) do_key(a);
    else if (match("DISP:BRIG", c)) backlight_set(strtoul(a, 0, 10));
    else if (match("CAL:STATE?", c)) out("%d,%d/%d,%s\r\n", g_calp.state, g_calp.step, g_calp.steps, g_calp.msg);
    else if (match("CAL:OWN?", c)) cal_own();
    else if (match("CAL:TABLES?", c)) cal_tables();
    else if (match("CAL:DUMP?", c)) stock_dump();
    else if (match("CAL:EXPORT?", c)) cal_export();
    else if (match("CAL:IMPORT", c)) cal_import(a);
    else if (match("CAL", c)) g_set.use_cal = !strcasecmp(a, "ON");
    else { err(-113, "Undefined header"); out("ERR unknown command\r\n"); }
    ui_redraw();
}

void scpi_line(char *l)
{
    while (l) {
        char *n = strchr(l, ';');
        if (n) *n++ = 0;
        command(l);
        l = n;
    }
}

void scpi_poll(void)
{
    static uint32_t last;
    if (!s_stream || !g_app.rd.valid || millis() - last < 100) return;
    last = millis();
    print_reading();
}
