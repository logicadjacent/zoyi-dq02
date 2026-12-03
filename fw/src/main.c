/* ZT-DQ02 open firmware. Keys, screens and commands: fw/README.md, docs/scpi.md */
#include "board.h"
#include "lcd.h"
#include "gfx.h"
#include "keys.h"
#include "usb_vcp.h"
#include "analog.h"
#include "meas.h"
#include "cs1237.h"
#include "settings.h"
#include "calib.h"
#include "app.h"
#include "ui.h"
#include "scpi.h"
#include "timer.h"
#include <string.h>

void scpi_out(const char *s) { usb_vcp_write(s, strlen(s)); }
bool gfx_mirror_write(const char *s, uint32_t n) { return usb_vcp_write(s, n); }

static void halt_off(void)
{
    for (;;) {                      /* on USB power the latch may not cut the supply */
        wdt_feed();
        if (keys_raw() & KEY_POWER) NVIC_SystemReset();
    }
}

/* Low battery and auto power-off; called once per second. */
static void housekeeping(uint32_t last_key)
{
    static int low;
    const uint32_t now = millis();
    if (g_ui_supply > 2.0f && g_ui_supply <= 3.2f) {
        buzzer_beep(60);
        if (++low >= 10) { ui_power_off(); halt_off(); }
    } else low = 0;

    if (g_set.apo_min && !app_calibrating && !ui_tool_active() && !timer_active()) {
        const uint32_t lim = g_set.apo_min * 60000u, act = app_activity();
        const uint32_t idle_k = now - last_key, idle_a = now - act;
        const uint32_t idle = idle_k < idle_a ? idle_k : idle_a;
        if (idle + 10000u > lim) buzzer_beep(40);
        if (idle > lim) { ui_power_off(); halt_off(); }
    }
}

uint32_t g_reset_flags;
diag_noinit_t g_last;               /* the previous run's record */

int main(void)
{
    g_reset_flags = CRM->ctrlsts;
    CRM->ctrlsts_bit.rstfc = 1;
    if (g_noinit.magic != DIAG_MAGIC) { memset(&g_noinit, 0, sizeof g_noinit); g_noinit.magic = DIAG_MAGIC; }
    g_last = g_noinit;
    g_noinit.kind = 0; g_noinit.isr = 0; g_noinit.ms = 0; g_noinit.screen = 0;
    board_init();
    wdt_start();
    g_uid = board_uid_hash();
    settings_load();
    calib_load_flash();
    buzzer_set_volume(g_set.volume);
    lcd_init();
    usb_vcp_init();
    cs1237_init();
    meas_init();
    app_init();
    ui_show(&scr_main);
    ui_poll();
    backlight_set(g_set.brightness);
    buzzer_beep(50);

    uint32_t t0 = millis();
    while (keys_raw() && millis() - t0 < 5000) wdt_feed();      /* the power key */
    key_event_t ev;
    while (keys_get_event(&ev)) { }

    uint32_t last_key = millis(), last_adc = 0, last_sec = 0;
    for (;;) {
        wdt_feed();
        g_noinit.ms = millis();
        g_noinit.screen = (uint32_t)ml_current();
        while (keys_get_event(&ev)) {
            last_key = millis();
            ui_key(&ev);
            if (ev.keys == KEY_POWER && (ev.type == KEV_SHORT || ev.type == KEV_LONG)) halt_off();
        }
        char *line = usb_vcp_poll_line();
        if (line) { last_key = millis(); scpi_line(line); }
        scpi_poll();
        timer_poll();
        ui_poll();
        const uint32_t now = millis();
        if (now - last_adc >= 100) { last_adc = now; g_ui_supply = an_meter_battery(); }
        if (now - last_sec >= 1000) { last_sec = now; housekeeping(last_key); }
    }
}
