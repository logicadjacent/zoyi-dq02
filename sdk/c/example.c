/* example [port]: identify, read 5 values, save a screenshot.
 * Build: make (Linux, macOS), make windows (with mingw-w64). */
#define _POSIX_C_SOURCE 200809L
#include "zoyi.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
static void pause_ms(int ms) { Sleep((DWORD)ms); }
#else
#include <time.h>
static void pause_ms(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
#endif

static void recorded(const zoyi_reading_t *r, void *ctx)
{
    (void)ctx;
    printf("recorded #%d: %s %g %s\n", r->recorded, r->parameter, r->value, r->unit);
}

int main(int argc, char **argv)
{
    char ports[8][64];
    const int np = zoyi_list_ports(ports, 8, 1);
    for (int i = 0; i < np; i++) printf("meter port: %s\n", ports[i]);
    zoyi_t *m = zoyi_open(argc > 1 ? argv[1] : NULL);
    if (!m) { fprintf(stderr, "%s\n", zoyi_error(NULL)); return 1; }
    zoyi_on_record(m, recorded, NULL);
    char id[128];
    zoyi_identity(m, id, sizeof id);
    printf("%s, battery %.2f V\n", id, zoyi_battery(m));
    if (zoyi_set_mode(m, "R") || zoyi_set_frequency(m, 1000)) fprintf(stderr, "%s\n", zoyi_error(m));
    pause_ms(1500);                         /* a new setting: the meter starts measuring again */
    for (int i = 0; i < 5; i++) {
        zoyi_reading_t r;
        if (i) pause_ms(300);
        if (zoyi_read(m, &r) == 0) {
            if (r.valid) printf("%s %.6g %s   %s %.4g %s   %g Hz %.1f V\n", r.parameter, r.value, r.unit, r.secondary, r.second, r.second_unit, r.frequency, r.level);
            else printf("%s OL\n", r.parameter);
        } else fprintf(stderr, "%s\n", zoyi_error(m));
    }
    if (zoyi_set_frequency(m, 7) == 0) fprintf(stderr, "7 Hz should have been refused\n");
    else printf("refused as expected: %s\n", zoyi_error(m));
    static uint8_t rgb[320 * 240 * 3];
    int w, h;
    if (zoyi_screenshot(m, rgb, &w, &h) == 0 && zoyi_write_ppm("screen.ppm", rgb, w, h) == 0) printf("screen.ppm %dx%d\n", w, h);
    else fprintf(stderr, "%s\n", zoyi_error(m));
    char reply[256];
    const int n = zoyi_query(m, "APER?", reply, sizeof reply, 2000);
    printf("APER? -> %d line(s): %s\n", n, reply);
    zoyi_close(m);
    return 0;
}
