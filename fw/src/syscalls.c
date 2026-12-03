/* Minimal newlib hooks: stdout/stderr go to the debug UART (USART1, PA9, 115200). */
#include "at32f403a_407.h"
#include <sys/stat.h>

int _write(int fd, const char *buf, int len)
{
    (void)fd;
    for (int i = 0; i < len; i++) {
        while (usart_flag_get(USART1, USART_TDBE_FLAG) == RESET) { }
        usart_data_transmit(USART1, (uint8_t)buf[i]);
    }
    return len;
}

int _isatty(int fd) { (void)fd; return 1; }
int _close(int fd) { (void)fd; return -1; }
int _fstat(int fd, struct stat *st) { (void)fd; st->st_mode = S_IFCHR; return 0; }
int _lseek(int fd, int off, int whence) { (void)fd; (void)off; (void)whence; return 0; }
int _read(int fd, char *buf, int len) { (void)fd; (void)buf; (void)len; return 0; }
int _getpid(void) { return 1; }
int _kill(int pid, int sig) { (void)pid; (void)sig; return -1; }
