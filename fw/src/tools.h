/* Serial access to the tools (scpi.c). */
#ifndef TOOLS_H
#define TOOLS_H
#include <stddef.h>
#include <stdbool.h>
void tools_gen(bool on, float f, float level);
void tools_input(int in);
float tools_lsb(void);
float tools_fs(void);
float tools_gen_freq(void);
int tools_sweep(int i, float *f, float *db);
void tools_status(char *b, size_t n);
void ui_mode_popup(void);
/* decoders (ui_decode.c) */
int dec_ham_mode(void);
void dec_set_ham_mode(int m);
char dec_dtmf_now(void);
void dec_status(char *b, size_t n);
void logic_status(char *b, size_t n);
int logic_set(const char *what, const char *val);
float dec_ham_tone(void);
void dec_set_ham_tone(float f);         /* 0: automatic */
#endif
