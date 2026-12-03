#ifndef USB_VCP_H
#define USB_VCP_H

#include <stdint.h>

void usb_vcp_init(void);
/* Returns a complete received line (without CR/LF) or NULL. */
char *usb_vcp_poll_line(void);
int usb_vcp_write(const char *s, uint32_t n);     /* 0: host not reading, rest dropped */
int usb_vcp_connected(void);

#endif
