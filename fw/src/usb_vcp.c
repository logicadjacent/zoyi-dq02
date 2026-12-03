/* USB CDC virtual COM port (Artery usbd middleware; same VID/PID as stock: 2E3C:5740). */
#include "usb_vcp.h"
#include "board.h"
#include "usbd_core.h"
#include "usbd_int.h"
#include "cdc_class.h"
#include "cdc_desc.h"

usbd_core_type usb_core_dev;

static uint8_t s_rx[64];
static char s_line[192];
static uint16_t s_len;

void usb_vcp_init(void)
{
    crm_periph_clock_enable(CRM_USB_PERIPH_CLOCK, TRUE);
    crm_periph_reset(CRM_USB_PERIPH_RESET, TRUE);   /* start from a clean USB block */
    crm_periph_reset(CRM_USB_PERIPH_RESET, FALSE);
    nvic_irq_enable(USBFS_L_CAN1_RX0_IRQn, 1, 0);
    usbd_core_init(&usb_core_dev, USB, &cdc_class_handler, &cdc_desc_handler, 0);
    usbd_connect(&usb_core_dev);
}

int usb_vcp_connected(void)
{
    return usbd_connect_state_get(&usb_core_dev) == USB_CONN_STATE_CONFIGURED;
}

char *usb_vcp_poll_line(void)
{
    static uint16_t pending, pos;
    if (pos >= pending) {
        pending = usb_vcp_get_rxdata(&usb_core_dev, s_rx);
        pos = 0;
    }
    while (pos < pending) {
        char c = (char)s_rx[pos++];
        if (c == '\r' || c == '\n') {
            if (!s_len) continue;
            s_line[s_len] = 0;
            s_len = 0;
            return s_line;
        }
        if (s_len < sizeof s_line - 1) s_line[s_len++] = c;
    }
    return 0;
}

int usb_vcp_write(const char *s, uint32_t n)
{
    if (!usb_vcp_connected()) return 0;
    for (uint32_t off = 0; off < n;) {
        /* Never end on a full 64-byte packet: the host only hands data over after a short one,
         * so such a reply would sit there until the next output. */
        const uint32_t left = n - off;
        uint32_t chunk = left > 64 ? 64 : left == 64 ? 63 : left;
        uint32_t t0 = millis();
        while (usb_vcp_send_data(&usb_core_dev, (uint8_t *)s + off, (uint16_t)chunk) != SUCCESS) {
            wdt_feed();
            if (millis() - t0 > 50) return 0;   /* host not reading; drop */
        }
        off += chunk;
    }
    return 1;
}

void usb_delay_ms(uint32_t ms) { delay_ms(ms); }
void usb_delay_us(uint32_t us) { delay_us(us); }
