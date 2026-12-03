/* Serial command interface (docs/scpi.md). Transport-independent. */
#ifndef SCPI_H
#define SCPI_H
#include <stdint.h>
void scpi_line(char *line);             /* executes one line; may contain several commands separated by ';' */
void scpi_poll(void);                   /* streaming */
extern uint32_t g_uid;
/* provided by main.c / host */
void scpi_out(const char *s);
#endif
