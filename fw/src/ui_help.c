/* Help pages for every mode (REL long press > Help): how to wire the probes, with a small
 * picture, and the side effects and limits as the last page. LEFT/RIGHT (or UP/DOWN) turn
 * the pages, any other key goes back. The mode underneath keeps running. */
#include "ui.h"
#include "app.h"
#include "gen/icons.h"
#include <stdio.h>

/* pictures */
enum { PIC_NONE, PIC_KELVIN, PIC_PINS, PIC_BATT, PIC_SOURCE, PIC_BATSRC, PIC_LOOP, PIC_GENOUT, PIC_LOGIC, PIC_THERM, PIC_SPEAKER, PIC_IRRX };
typedef struct { uint8_t pic; const char *head, *text; } hpage_t;

/* ---- shared pages ---- */
#define PG_KELVIN { PIC_KELVIN, "Kelvin clips (4-wire)", \
    "Red clip = Hcur + Hpot, black clip = Lpot + Lcur. Each jaw drives and senses: clip them onto the two leads, close to the body. Best for low values (under 10 Ω) and for accuracy." }
#define PG_PINS { PIC_PINS, "Sockets / test pins (2-wire)", \
    "Leads straight into H and L, or test pins on + and -. The lead and contact resistance adds (tens of mΩ): fine above about 10 Ω. GND stays free." }
#define PG_CAL { PIC_NONE, "Before measuring", \
    "Short and open calibration (Settings > Calibration) with the same clips or pins you measure with. REL zeroes a reading by hand. Discharge capacitors first: the LCR terminals must never see a voltage." }
#define PG_LCR_LIMITS { PIC_NONE, "Limits and side effects", \
    "The meter drives the part with up to 0.6 V AC (LEVEL), through Hcur. Do not measure in a live circuit, and parts on a board read together with what is parallel to them.\n" \
    "100 kHz: small inductances and large capacitors need the Kelvin clips; long leads add their own L and C.\n" \
    "USB: the PC's ground is the meter's ground; other mains equipment on the part makes a loop." }
#define PG_SIG_LIMITS { PIC_NONE, "Limits and side effects", \
    "Kelvin input (Hpot-Lpot): linear to about 0.35 V peak; below about -0.35 V the front end clips without a CLIP warning (the trace flattens). Damage limit unknown: stay under 1 V, divide larger signals (10:1).\n" \
    "Lcur is NOT ground: it is held at the meter's own level and pushed a generator by several volts. Leave it open, or couple through a capacitor.\n" \
    "Hpot/Lpot and the battery input shifted a 400 mV source by about 100 mV DC.\n" \
    "USB: the PC's ground is the meter's ground." }

static const hpage_t h_auto[] = { PG_KELVIN, PG_PINS,
    { PIC_NONE, "AUTO", "Finds out by itself whether the part is R, C or L and picks the range. For an exact type (or a secondary value of your choice) use R, C, L or Z. SETUP short: series / parallel model." },
    PG_CAL, PG_LCR_LIMITS };
static const hpage_t h_r[] = { PG_KELVIN, PG_PINS,
    { PIC_NONE, "Resistance", "Under 10 Ω: Kelvin clips and a short calibration. Very high values (MΩ): sockets, 100 Hz or 1 kHz, keep fingers off (they are a few MΩ and pick up mains). A resistor's colour bands: HOLD long > Colour codes." },
    PG_CAL, PG_LCR_LIMITS };
static const hpage_t h_c[] = { PG_KELVIN, PG_PINS,
    { PIC_NONE, "Capacitance", "Discharge first. Small C (pF-nF): sockets, 10-100 kHz, open calibration, parallel model. Large C (µF and up): Kelvin clips, 100 Hz-1 kHz, series model. Electrolytics: ECAP mode puts a small DC bias on them." },
    PG_CAL, PG_LCR_LIMITS };
static const hpage_t h_l[] = { PG_KELVIN, PG_PINS,
    { PIC_NONE, "Inductance", "Small L (µH): Kelvin clips, 100 kHz, short calibration, series model. Large L (mH-H): 100 Hz-1 kHz. Cores saturate: the reading can depend on LEVEL. Q and the resistance are on X/D/Q." },
    PG_CAL, PG_LCR_LIMITS };
static const hpage_t h_z[] = { PG_KELVIN, PG_PINS,
    { PIC_NONE, "Impedance", "|Z| and the phase angle at the chosen frequency, without a model: for speakers, transformers, filters, anything that is not a plain R, C or L. X/D/Q: the other values." },
    PG_CAL, PG_LCR_LIMITS };
static const hpage_t h_ecap[] = {
    { PIC_KELVIN, "Electrolytic capacitors", "Red clip on the + lead, black on -. The meter adds a DC bias (0.5 V) so the capacitor sees the right polarity. Discharge it first: a charged capacitor can damage the inputs." },
    { PIC_NONE, "Reading", "Capacitance and ESR at 100 Hz/120 Hz (as the datasheet) or 100 kHz (switching supplies). In circuit only when the board is off and discharged, and other parts in parallel add up." },
    PG_LCR_LIMITS };
static const hpage_t h_batt[] = {
    { PIC_BATT, "Battery: aviation plug", "The battery cable goes into the round aviation plug. Red clip on +, black on -. Voltage and internal resistance (1 kHz AC) are measured together." },
    { PIC_NONE, "Limits", "Up to 100 V DC, never AC (no mains, no transformers). Clip onto the terminals themselves, not onto screws or wires, or their resistance adds. The LCR clips are not used. Healthy values: HOLD long > Battery ESR." } };
static const hpage_t h_therm[] = {
    { PIC_THERM, "Thermistor", "The thermistor goes where a resistor would: Kelvin clips or the sockets. TYPE (SETUP selects it) chooses the sensor. CAL adds a known temperature as a point (up to 3) and makes it exact; DOWN on CAL clears them." },
    { PIC_NONE, "Limits", "Use 100 Hz or 1 kHz: higher frequencies read the leads' capacitance too. The clips and your fingers warm it up: let it settle. Long leads add resistance: Kelvin clips for low-Ω sensors (PT100)." } };
static const hpage_t h_gen[] = {
    { PIC_GENOUT, "Generator output", "The signal comes out of Hcur (about 100 Ω source, up to 0.6 V). Return: Lpot (black clip). FUNC switches it on. FREQ / LEVEL step, X/D/Q types an exact frequency." },
    { PIC_NONE, "Limits and side effects", "Into other equipment, use a series capacitor: the output may carry a DC level of the meter's own. The LCR drive path filters: the level falls off near 100 kHz. Small levels (1-5 mV) are a few DAC steps: noisier.\nUSB: the PC's ground is the meter's ground." } };
static const hpage_t h_scope[] = {
    { PIC_SOURCE, "Input: KELVIN", "Hpot (red) on the signal, Lpot (black) on its ground. Hcur and Lcur stay open (unless the generator is used: Hcur out). DC coupled, gain set automatically." },
    { PIC_BATSRC, "Input: BATTERY", "The battery plug as an AC-coupled input for small signals: about ±47 mV full scale. Red = signal, black = ground. IN chooses." },
    { PIC_NONE, "Readouts", "Vpp, Vrms (AC) and the frequency are averages over 0.5 s; the trace itself is live. The automatic scale stops at Settings > Scope min. scale, so noise alone does not fill the screen." },
    PG_SIG_LIMITS };
static const hpage_t h_logic[] = {
    { PIC_LOGIC, "Logic analyzer wiring", "CH1: Hpot on the signal, Lpot on its ground. CH2 (off until switched on): through 10 kΩ or more into Lcur. Hcur stays open, except for TEST." },
    { PIC_NONE, "Logic levels", "The input is linear to about 0.35 V peak (more only clips, which a threshold does not mind): bring 3.3 V or 5 V logic down with a divider, e.g. 10 k over 2.2 k (3.3 V gives 0.6 V). Thresholds follow the signal. I2C / SPI: CH1 data, CH2 clock (PINS swaps)." },
    { PIC_KELVIN, "TEST", "TEST sends \"Hello 123\" as UART on Hcur. Clip any part in normally (red and black): both channels then see it. A quick check of the wiring and the settings." },
    { PIC_NONE, "Display", "INV: the line's own logic is inverted (e.g. RS-232 levels); TTL needs none. CR, LF and CR+LF each start a new line. HOLD stops the capture and the decoding; released, both start over." },
    { PIC_NONE, "Logic probe", "HOLD long: Hold, Probe 1, Probe 2. A probed channel beeps as an old pen probe: high when it goes to 1, low when it goes to 0, a steady middle tone while it keeps changing (40 Hz and up). Its number is lit. Probe 2 switches CH2 on." },
    { PIC_NONE, "Limits and side effects", "CH2 (Lcur) is held at the meter's own level: it pushed a signal generator by several volts. Keep it off unless needed, always through a resistor.\n115200 Bd works at 500 kS/s (the default); I2C 100 kHz needs 1 MS/s. Input damage limit unknown: stay under 1 V." } };
static const hpage_t h_fft[] = {
    { PIC_SOURCE, "Spectrum input", "As the oscilloscope: Hpot (red) on the signal, Lpot (black) on its ground, or the battery plug for small AC signals (IN). The generator (Hcur) can feed a device under test for THD." },
    { PIC_NONE, "Scale and waterfall", "SCALE AUTO: the top follows the peak, never below Settings > Spectrum min. top. MAN: between MIN and MAX (changing either switches to MAN). Below the spectrum: the last 8 s, a row every 0.5 s, in the scale's colours." },
    PG_SIG_LIMITS };
static const hpage_t h_sweep[] = {
    { PIC_LOOP, "Frequency response", "Hcur drives the device's input, Hpot reads its output, Lpot (and Lcur) on its ground. Measure a straight wire Hcur-Hpot first and set it as 0 dB (REL): the meter's own filters drop out." },
    { PIC_NONE, "Limits", "Up to 100 kHz (the drive path's filters). Above half the sample rate the reading aliases. The device must not load the output much (about 100 Ω source)." },
    PG_SIG_LIMITS };
static const hpage_t h_lat[] = {
    { PIC_LOOP, "Latency: electric", "Hcur into the device, its output into Hpot, grounds to Lpot. The delay is found by correlating a pseudo-random sequence: 21-341 ms." },
    { PIC_SPEAKER, "Latency: acoustic", "With OUT = speaker the buzzer plays the sequence too: hold a microphone or the device's mic near it and bring its output to Hpot/Lpot. The air path (about 3 ms per metre) is included." },
    PG_SIG_LIMITS };
static const hpage_t h_dtmf[] = {
    { PIC_SOURCE, "Audio in", "Phone or radio audio onto Hpot (red) and Lpot (black), or the battery plug (IN: BAT, AC coupled). Line level (a few volts) needs a 10:1 divider. The bars show the 8 tones in dBV, on the same automatic scale as the spectrum (Settings > Spectrum min. top). A digit counts once until the tone stops for 50 ms." },
    PG_SIG_LIMITS };
static const hpage_t h_ir[] = {
    { PIC_IRRX, "IR receiver", "A receiver module (TSOP...) needs its own 3-5 V supply: its output through a divider onto Hpot, its ground onto Lpot. Or a bare photodiode across Hpot/Lpot (sees the carrier)." },
    { PIC_NONE, "Readout", "The last valid command stays on the screen (grey when a repeat or unknown frame followed). HOLD: the history. The bar shows the last frame's pulses." },
    PG_SIG_LIMITS };
static const hpage_t h_ham[] = {
    { PIC_SOURCE, "Radio audio", "Receiver speaker or line out onto Hpot (red) and Lpot (black); a 10:1 divider for line level. Or the battery plug (IN: BAT) for small signals. Tune the tone into the spectrum." },
    { PIC_NONE, "Modes", "X/D/Q: next mode (long: list). FUNC: automatic tone on/off. CW, RTTY, PSK, APRS, Hell, SSTV. SSTV fills the screen; FREQ chooses a mode for a manual start.\nRTTY POL NORM: mark is the higher tone (fldigi, USB); REV for LSB (mark 2125, space 2295 Hz)." },
    PG_SIG_LIMITS };

static const hpage_t h_timer[] = {
    { PIC_NONE, "Timer", "Up to 6 stages of their own length, run one after the other; REPEAT starts over after the last. Each stage ends with 3 beeps, the cycle with 3 long ones (also with the key beep muted).\nSTAGES sets how many, STAGE picks one, TIME changes it (X/D/Q types it in seconds). The stages are kept over power-off." },
    { PIC_NONE, "Running in the background", "FUNC (or HOLD) starts and pauses, REL resets. Switch to any other mode meanwhile: the timer keeps going, its time is shown in the top bar, and a message comes up when a stage ends. Auto power-off waits while it runs.\nMODE WATCH: a stopwatch, counting up." } };

static const struct { const hpage_t *p; uint8_t n; } k_help[ML_COUNT] = {
#define H(m, a) [m] = { a, sizeof a / sizeof *a }
    H(MODE_AUTO, h_auto), H(MODE_R, h_r), H(MODE_C, h_c), H(MODE_L, h_l), H(MODE_Z, h_z), H(MODE_ECAP, h_ecap),
    H(MODE_BATT, h_batt), H(MODE_THERM, h_therm), H(ML_GEN, h_gen), H(ML_SCOPE, h_scope), H(ML_FFT, h_fft),
    H(ML_SWEEP, h_sweep), H(ML_LAT, h_lat), H(ML_DTMF, h_dtmf), H(ML_IR, h_ir), H(ML_HAM, h_ham), H(ML_LOGIC, h_logic), H(ML_TIMER, h_timer),
#undef H
};

/* ---- pictures: the four LCR terminals along the top, things below ---- */
#define JY 40
static const int k_jx[4] = { 40, 110, 210, 280 };      /* Hcur Hpot Lpot Lcur */
static const char *const k_jn[4] = { "Hcur", "Hpot", "Lpot", "Lcur" };

static void jacks(unsigned used)
{
    gfx_rect(0, 26, GFX_W, 34, C_PANEL);
    for (int i = 0; i < 4; i++) {
        const bool u = used >> i & 1;
        const uint8_t c = !u ? C_DIM : i < 2 ? C_RED : C_WHITE;
        gfx_disc(k_jx[i], JY - 6, 6, c);
        gfx_textc(k_jx[i], JY + 2, k_jn[i], &font_8x16, u ? C_WHITE : C_DIM);
    }
}
static void wire(int x0, int y0, int x1, int y1, uint8_t c)
{
    gfx_line(x0, y0, x0, (y0 + y1) / 2, c);
    gfx_line(x0, (y0 + y1) / 2, x1, (y0 + y1) / 2, c);
    gfx_line(x1, (y0 + y1) / 2, x1, y1, c);
}
static void clip(int x, int y, bool red) { gfx_rect(x - 14, y, 28, 10, red ? C_RED : C_GREY); gfx_frame(x - 14, y, 28, 10, C_WHITE); }
static void part(int x, int y, const char *label)                   /* a box with leads, centre x, top y */
{
    gfx_rect(x - 22, y, 44, 14, C_GOLD);
    gfx_textc(x, y - 1, label, &font_8x16, C_BLACK);
}
static void box(int x, int y, int w, const char *label, uint8_t c)
{
    gfx_rect(x, y, w, 26, C_PANEL);
    gfx_frame(x, y, w, 26, c);
    gfx_textc(x + w / 2, y + 5, label, &font_8x16, C_WHITE);
}

static void draw_pic(int pic)
{
    const int by = 60;                      /* below the terminal strip */
    switch (pic) {
    case PIC_KELVIN: case PIC_THERM:
        jacks(15);
        wire(k_jx[0], by, 80, by + 14, C_RED); wire(k_jx[1], by, 80, by + 14, C_RED);
        wire(k_jx[2], by, 240, by + 14, C_GREY); wire(k_jx[3], by, 240, by + 14, C_GREY);
        clip(80, by + 14, true); clip(240, by + 14, false);
        gfx_line(80, by + 24, 80, by + 40, C_GREY); gfx_line(240, by + 24, 240, by + 40, C_GREY);
        gfx_line(80, by + 40, 138, by + 40, C_GREY); gfx_line(182, by + 40, 240, by + 40, C_GREY);
        part(160, by + 33, pic == PIC_THERM ? "NTC" : "part");
        gfx_textc(80, by + 44, "red", &font_8x16, C_RED); gfx_textc(240, by + 44, "black", &font_8x16, C_GREY);
        break;
    case PIC_PINS:
        gfx_rect(0, 26, GFX_W, 34, C_PANEL);
        gfx_disc(110, JY - 6, 6, C_RED); gfx_textc(110, JY + 2, "H / +", &font_8x16, C_WHITE);
        gfx_disc(210, JY - 6, 6, C_WHITE); gfx_textc(210, JY + 2, "L / -", &font_8x16, C_WHITE);
        gfx_disc(290, JY - 6, 6, C_DIM); gfx_textc(290, JY + 2, "GND", &font_8x16, C_DIM);
        gfx_line(110, by, 110, by + 30, C_GREY); gfx_line(210, by, 210, by + 30, C_GREY);
        gfx_line(110, by + 30, 138, by + 30, C_GREY); gfx_line(182, by + 30, 210, by + 30, C_GREY);
        part(160, by + 23, "part");
        break;
    case PIC_BATT: case PIC_BATSRC:
        gfx_rect(0, 26, GFX_W, 34, C_PANEL);
        gfx_disc(60, JY - 4, 10, C_GREY); gfx_disc(60, JY - 4, 6, C_PANEL);
        gfx_text(80, 32, "battery plug (round)", &font_8x16, C_WHITE);
        wire(52, by - 10, 120, by + 20, C_RED); wire(68, by - 10, 220, by + 20, C_GREY);
        clip(120, by + 20, true); clip(220, by + 20, false);
        if (pic == PIC_BATT) {
            gfx_rect(110, by + 38, 120, 18, C_GREEN); gfx_rect(230, by + 42, 5, 10, C_GREEN);
            gfx_textc(170, by + 39, "+ battery -", &font_8x16, C_BLACK);
            gfx_line(120, by + 30, 120, by + 38, C_RED); gfx_line(220, by + 30, 220, by + 38, C_GREY);
        } else {
            box(100, by + 36, 140, "signal   GND", C_CYAN);
            gfx_line(120, by + 30, 120, by + 36, C_RED); gfx_line(220, by + 30, 220, by + 36, C_GREY);
        }
        break;
    case PIC_SOURCE: case PIC_IRRX:
        jacks(6);
        box(80, by + 22, 160, pic == PIC_IRRX ? "OUT  IR rx  GND" : "signal   GND", C_CYAN);
        wire(k_jx[1], by, 112, by + 22, C_RED); wire(k_jx[2], by, 208, by + 22, C_GREY);
        gfx_textc(k_jx[0], by + 4, "open", &font_8x16, C_DIM); gfx_textc(k_jx[3], by + 4, "open", &font_8x16, C_DIM);
        break;
    case PIC_LOOP: case PIC_SPEAKER:
        jacks(pic == PIC_SPEAKER ? 6 : 15);
        box(70, by + 26, 180, pic == PIC_SPEAKER ? "mic  device  GND" : "IN  device OUT GND", C_CYAN);
        if (pic == PIC_LOOP) wire(k_jx[0], by, 96, by + 26, C_RED);
        else gfx_textc(k_jx[0], by + 30, "))) buzzer", &font_8x16, C_YELLOW);
        wire(k_jx[1], by, 160, by + 26, C_RED);
        wire(k_jx[2], by, 226, by + 26, C_GREY);
        if (pic == PIC_LOOP) wire(k_jx[3], by, 236, by + 26, C_GREY);
        break;
    case PIC_GENOUT:
        jacks(5);
        box(80, by + 22, 160, "IN   device   GND", C_CYAN);
        wire(k_jx[0], by, 110, by + 22, C_RED); wire(k_jx[2], by, 210, by + 22, C_GREY);
        break;
    case PIC_LOGIC:
        jacks(15);
        box(60, by + 30, 200, "CH1  GND  CH2", C_CYAN);
        wire(k_jx[1], by, 100, by + 30, C_RED);
        wire(k_jx[2], by, 160, by + 30, C_GREY);
        gfx_rect(k_jx[3] - 4, by + 4, 8, 18, C_GOLD); gfx_line(k_jx[3], by, k_jx[3], by + 4, C_GREY);
        gfx_textr(k_jx[3] - 8, by + 6, "10k+", &font_8x16, C_GOLD);
        wire(k_jx[3], by + 22, 222, by + 30, C_YELLOW);
        gfx_textc(k_jx[0], by + 4, "TEST", &font_8x16, C_DIM);
        break;
    default: break;
    }
}

/* ---- the screen ---- */
static int s_mode, s_page;
static const screen_t *s_back;

static void draw_help(void)
{
    const int np = k_help[s_mode].n;
    const hpage_t *p = &k_help[s_mode].p[s_page];
    gfx_clear(C_BLACK);
    gfx_rect(0, 0, GFX_W, 24, C_SEL);
    gfx_icon(4, -2, IC_HELP, C_WHITE);
    char t[48];
    snprintf(t, sizeof t, "%s", p->head);
    gfx_text(40, 4, t, &font_8x16, C_WHITE);
    snprintf(t, sizeof t, "%d/%d", s_page + 1, np);
    gfx_textr(314, 4, t, &font_8x16, C_GREY);
    draw_pic(p->pic);
    /* the text, wrapped at words; '\n' starts a new line */
    const int y0 = p->pic ? 122 : 30, cols = 39, maxl = (222 - y0) / 16;
    const char *s = p->text;
    for (int l = 0; *s && l < maxl; l++) {
        int len = 0, cut = -1;
        int ch = 0;                         /* characters, not bytes (UTF-8) */
        while (s[len] && s[len] != '\n' && ch < cols) { if (s[len] == ' ') cut = len; if ((s[len] & 0xC0) != 0x80) ch++; len++; }
        while ((s[len] & 0xC0) == 0x80) len++;
        if (s[len] && s[len] != '\n' && s[len] != ' ' && cut > 0) len = cut;
        snprintf(t, sizeof t, "%.*s", len, s);
        gfx_text(4, y0 + l * 16, t, &font_8x16, C_WHITE);
        s += len;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    gfx_rect(0, 224, GFX_W, 16, C_PANEL);
    gfx_textc(160, 224, np > 1 ? "< > pages     other keys: back" : "any key: back", &font_8x16, C_DIM);
}

static void key_help(const key_event_t *ev)
{
    if (ev->type != KEV_SHORT) return;
    const int np = k_help[s_mode].n;
    switch (ev->keys) {
    case KEY_LEFT: case KEY_UP: if (s_page > 0) s_page--; break;
    case KEY_RIGHT: case KEY_DOWN: if (s_page < np - 1) s_page++; break;
    default: ui_show(s_back); break;
    }
}

static void poll_help(void) { if (s_back->poll) s_back->poll(); else app_poll(); }
const screen_t scr_help = { draw_help, key_help, 500, poll_help, true };
const screen_t *help_under(void) { return s_back; }

void ui_help_open(void)
{
    const int m = ml_current();
    if (m < 0 || m >= ML_COUNT || !k_help[m].n) return;
    s_mode = m;
    s_page = 0;
    s_back = ui_current() == &scr_popup ? ui_under() : ui_current();
    ui_show(&scr_help);
}

int help_pages(int mode) { return mode >= 0 && mode < ML_COUNT ? k_help[mode].n : 0; }
