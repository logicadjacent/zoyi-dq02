#ifndef UI_H
#define UI_H
#include <stdint.h>
#include <stdbool.h>
#include "keys.h"
#include "gfx.h"
#include "settings.h"

/* A screen: draw into the framebuffer, handle a key event. poll runs every main loop pass. */
typedef struct {
    void (*draw)(void);
    void (*key)(const key_event_t *ev);
    uint16_t period_ms;             /* redraw period, 0 = only on demand */
    void (*poll)(void);             /* tools: their own engine; NULL = the measurement runs */
    bool dialog;                    /* FUNC = OK and SETUP = back (swapped with the setting) */
} screen_t;

extern const screen_t scr_main, scr_menu, scr_cal, scr_guide_r, scr_guide_b, scr_game, scr_popup;
extern const screen_t scr_gen, scr_scope, scr_fft, scr_sweep, scr_lat, scr_dtmf, scr_ir, scr_ham, scr_logic, scr_timer;
int timer_badge(int xr, int y);     /* the running timer on other screens: drawn right-aligned at xr, returns its left edge */
extern const screen_t scr_qr, scr_about, scr_text, scr_help;
void ui_help_open(void);                     /* help for the current mode (REL long press > Help) */
const screen_t *help_under(void);
void ui_show(const screen_t *s);
const screen_t *ui_current(void);
const screen_t *ui_under(void);    /* the screen below an open popup */
bool ui_tool_active(void);          /* a tool owns the hardware */
void ui_redraw(void);
void ui_poll(void);
void ui_key(const key_event_t *ev);
void ui_toast(const char *msg);     /* short message over the main screen */
void ui_mode_box(void);             /* brief box with the current mode and icon */
extern float g_ui_supply;           /* meter battery volts */

/* popup list over the current screen */
typedef struct { const char *name; uint8_t icon, color; } pop_item_t;
void ui_popup(const char *title, const pop_item_t *items, int n, int sel, void (*done)(int));
void popup_draw_over(void);

/* numeric editor overlay */
void ui_edit_number(const char *title, const char *unit, float value, float min, float max, bool signed_ok,
                    const screen_t *back, void (*done)(float));
void menu_open(void);
void menu_open_tool(int tool);      /* from a tool (SETUP long): leaving the menu goes back to it */
void ui_help_box(int y0, int h, const char *text, uint32_t t0);   /* wrapped, scrolls when long */
void cal_open(int kind, int load, float actual);
void game_start(void);
void ui_power_off(void);

/* modes: measurement modes first (MODE_x), then the tools */
enum { TOOL_GEN, TOOL_SCOPE, TOOL_FFT, TOOL_SWEEP, TOOL_LAT, TOOL_DTMF, TOOL_IR, TOOL_HAM, TOOL_LOGIC, TOOL_TIMER, TOOL_COUNT };
/* the mode list: MODE_x, then MODE_COUNT + TOOL_x */
/* (numbers are stored in the settings' hide mask: new ones go at the end; ml_order is the shown order) */
enum { ML_GEN = MODE_COUNT, ML_SCOPE, ML_FFT, ML_SWEEP, ML_LAT, ML_DTMF, ML_IR, ML_HAM, ML_LOGIC, ML_TIMER, ML_COUNT };
extern const uint8_t ml_order[ML_COUNT];
bool ml_visible(int i);             /* not hidden in the settings */
const char *ml_name(int i);
uint8_t ml_icon(int i), ml_color(int i);
int ml_current(void);               /* entry of the current screen */
void ml_enter(int i);
int ml_next_mode(int cur, int d);   /* next visible main mode (FUNC); the extras are only in the list */

/* arrows: logical meaning on screens with a row of settings, after the setting in g_set */
enum { NAV_NONE, NAV_PREV, NAV_NEXT, NAV_INC, NAV_DEC };
int ui_nav(uint16_t key);
void ui_show_qr(const char *title, const char *text);       /* back to the current screen */
void ui_show_text(const char *title, const char *text);     /* scrolling text page */
void tool_enter(int t);
void tool_leave(void);              /* stop the generator, give the hardware back to the meter */
#endif
