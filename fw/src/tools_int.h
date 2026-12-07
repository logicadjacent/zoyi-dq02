/* Shared parts of the tool screens (ui_tools.c, ui_decode.c). */
#ifndef TOOLS_INT_H
#define TOOLS_INT_H
#include "ui.h"
#include <stddef.h>
typedef struct { const char *name; void (*get)(char *b, size_t n); void (*chg)(int d); } field_t;
extern int tl_input;                /* AN_IN_x */
extern bool tl_hold, tl_clip, tl_restart;
void tl_head(const char *title, int icon, uint8_t color, const char *right);
void tl_bar(const field_t *f, int n);           /* rows of three, two rows shown */
bool tl_keys(const key_event_t *ev, const field_t *f, int n);
void tl_g_in(char *b, size_t n);
void tl_c_in(int d);
bool tl_auto_gain(uint16_t mn, uint16_t mx);    /* true: the gain changed, drop this capture */
bool tl_auto_gain2(uint16_t mn, uint16_t mx, bool may_rise);   /* may_rise false: only down (clipping) */
bool tl_gain_low(uint16_t mn, uint16_t mx);     /* the signal would fit the next higher gain */
float tl_lsb(void);                             /* volts per ADC count on the current input */
void tl_hz(char *b, size_t n, float f);
void *tl_work(size_t *n);                       /* 20 KB shared by the tools */
/* decoders (ui_decode.c) */
void dec_enter(int tool);
void dec_leave(void);
void logic_enter(void);
void logic_leave(void);
#endif
