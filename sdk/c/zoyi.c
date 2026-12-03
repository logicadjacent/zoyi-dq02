/* See zoyi.h. Windows: link with -lsetupapi. */
#include "zoyi.h"
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <devguid.h>
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#endif

struct zoyi {
#ifdef _WIN32
    HANDLE h;
#else
    int fd;
#endif
    char buf[8192];
    size_t nbuf;
    unsigned tok;
    char err[160];
    void (*on_record)(const zoyi_reading_t *r, void *ctx);
    void *ctx;
};

static char s_open_err[160];

static int fail(zoyi_t *m, int code, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m ? m->err : s_open_err, sizeof s_open_err, fmt, ap);
    va_end(ap);
    return code;
}

const char *zoyi_error(const zoyi_t *m) { return m ? m->err : s_open_err; }

/* ---------------- platform ---------------- */
#ifdef _WIN32
static long long now_ms(void) { return (long long)GetTickCount64(); }

int zoyi_list_ports(char names[][64], int max, int meter_only)
{
    int n = 0;
    HDEVINFO set = SetupDiGetClassDevsA(&GUID_DEVCLASS_PORTS, NULL, NULL, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return 0;
    SP_DEVINFO_DATA d;
    d.cbSize = sizeof d;
    for (DWORD i = 0; n < max && SetupDiEnumDeviceInfo(set, i, &d); i++) {
        char hw[512] = "", port[64] = "";
        SetupDiGetDeviceRegistryPropertyA(set, &d, SPDRP_HARDWAREID, NULL, (BYTE *)hw, sizeof hw - 1, NULL);
        for (char *p = hw; *p; p++) *p = (char)toupper((unsigned char)*p);
        const int mine = strstr(hw, "VID_2E3C&PID_5740") != NULL;
        if (meter_only && !mine) continue;
        HKEY k = SetupDiOpenDevRegKey(set, &d, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (k == INVALID_HANDLE_VALUE) continue;
        DWORD sz = sizeof port - 1, type;
        if (RegQueryValueExA(k, "PortName", NULL, &type, (BYTE *)port, &sz) == ERROR_SUCCESS && !strncmp(port, "COM", 3)) {
            if (mine && n > 0) { memmove(names[1], names[0], (size_t)n * 64); snprintf(names[0], 64, "%s", port); }
            else snprintf(names[n], 64, "%s", port);
            n++;
        }
        RegCloseKey(k);
    }
    SetupDiDestroyDeviceInfoList(set);
    return n;
}

static int port_open(zoyi_t *m, const char *name)
{
    char path[80];
    snprintf(path, sizeof path, "\\\\.\\%s", name);
    m->h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (m->h == INVALID_HANDLE_VALUE) return fail(m, ZOYI_EOPEN, "%s: cannot open (error %lu)", name, GetLastError());
    DCB dcb;
    memset(&dcb, 0, sizeof dcb);
    dcb.DCBlength = sizeof dcb;
    GetCommState(m->h, &dcb);
    dcb.BaudRate = CBR_115200; dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE; dcb.fDtrControl = DTR_CONTROL_ENABLE; dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fOutxCtsFlow = dcb.fOutxDsrFlow = dcb.fOutX = dcb.fInX = FALSE;
    SetCommState(m->h, &dcb);
    COMMTIMEOUTS t = { MAXDWORD, MAXDWORD, 50, 0, 2000 };     /* a read returns at the first byte, or after 50 ms */
    SetCommTimeouts(m->h, &t);
    return 0;
}

static void port_close(zoyi_t *m) { CloseHandle(m->h); }

static int port_write(zoyi_t *m, const char *s, size_t n)
{
    DWORD w;
    return WriteFile(m->h, s, (DWORD)n, &w, NULL) && w == n ? 0 : fail(m, ZOYI_EIO, "write failed");
}

static int port_read(zoyi_t *m, char *b, size_t n, int ms)
{
    (void)ms;
    DWORD r = 0;
    if (!ReadFile(m->h, b, (DWORD)n, &r, NULL)) return fail(m, ZOYI_EIO, "read failed");
    return (int)r;
}
#else
static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int read_hex(const char *path)
{
    FILE *f = fopen(path, "r");
    unsigned v = 0;
    if (!f) return -1;
    if (fscanf(f, "%x", &v) != 1) v = 0;
    fclose(f);
    return (int)v;
}

int zoyi_list_ports(char names[][64], int max, int meter_only)
{
    int n = 0;
#ifdef __APPLE__
    /* no USB ids without IOKit: the CDC ports are cu.usbmodem* */
    DIR *d = opendir("/dev");
    struct dirent *e;
    while (d && (e = readdir(d)) && n < max)
        if (!strncmp(e->d_name, "cu.usbmodem", 11) || (!meter_only && !strncmp(e->d_name, "cu.", 3))) snprintf(names[n++], 64, "/dev/%s", e->d_name);
    if (d) closedir(d);
#else
    DIR *d = opendir("/sys/class/tty");
    struct dirent *e;
    while (d && (e = readdir(d)) && n < max) {
        if (strncmp(e->d_name, "ttyACM", 6) && strncmp(e->d_name, "ttyUSB", 6) && (meter_only || strncmp(e->d_name, "ttyS", 4))) continue;
        char p[300], real[4096];
        snprintf(p, sizeof p, "/sys/class/tty/%.200s/device", e->d_name);
        int mine = 0;
        if (realpath(p, real)) {
            char *s = strrchr(real, '/');         /* the interface; its parent is the USB device */
            if (s) *s = 0;
            char v[4200];
            snprintf(v, sizeof v, "%s/idVendor", real);
            const int vid = read_hex(v);
            snprintf(v, sizeof v, "%s/idProduct", real);
            mine = vid == ZOYI_VID && read_hex(v) == ZOYI_PID;
        }
        if (meter_only && !mine) continue;
        if (mine && n > 0) { memmove(names[1], names[0], (size_t)n * 64); snprintf(names[0], 64, "/dev/%.50s", e->d_name); }
        else snprintf(names[n], 64, "/dev/%.50s", e->d_name);
        n++;
    }
    if (d) closedir(d);
#endif
    return n;
}

static int port_open(zoyi_t *m, const char *name)
{
    m->fd = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (m->fd < 0) return fail(m, ZOYI_EOPEN, "%s: %s", name, strerror(errno));
    struct termios t;
    if (tcgetattr(m->fd, &t) == 0) {
        cfmakeraw(&t);
        cfsetispeed(&t, B115200);
        cfsetospeed(&t, B115200);
        t.c_cflag |= CLOCAL | CREAD;
        tcsetattr(m->fd, TCSANOW, &t);
    }
    return 0;
}

static void port_close(zoyi_t *m) { close(m->fd); }

static int port_write(zoyi_t *m, const char *s, size_t n)
{
    while (n) {
        ssize_t k = write(m->fd, s, n);
        if (k < 0 && (errno == EAGAIN || errno == EINTR)) { struct pollfd p = { m->fd, POLLOUT, 0 }; poll(&p, 1, 100); continue; }
        if (k <= 0) return fail(m, ZOYI_EIO, "write: %s", strerror(errno));
        s += k; n -= (size_t)k;
    }
    return 0;
}

static int port_read(zoyi_t *m, char *b, size_t n, int ms)
{
    struct pollfd p = { m->fd, POLLIN, 0 };
    if (poll(&p, 1, ms) <= 0) return 0;
    ssize_t k = read(m->fd, b, n);
    if (k < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
    if (k <= 0) return fail(m, ZOYI_EIO, "read: %s", k ? strerror(errno) : "disconnected");
    return (int)k;
}
#endif

/* ---------------- lines and queries ---------------- */
/* next line (without CR/LF) into out; 1 = a line, 0 = timeout, < 0 error */
static int get_line(zoyi_t *m, char *out, size_t n, long long deadline)
{
    for (;;) {
        char *e = memchr(m->buf, '\n', m->nbuf);
        if (e) {
            size_t len = (size_t)(e - m->buf), k = len;
            if (k && m->buf[k - 1] == '\r') k--;
            if (k >= n) k = n - 1;
            memcpy(out, m->buf, k);
            out[k] = 0;
            memmove(m->buf, e + 1, m->nbuf - len - 1);
            m->nbuf -= len + 1;
            return 1;
        }
        if (m->nbuf == sizeof m->buf) m->nbuf = 0;      /* a line longer than the buffer: drop it */
        const long long left = deadline - now_ms();
        if (left <= 0) return 0;
        int k = port_read(m, m->buf + m->nbuf, sizeof m->buf - m->nbuf, (int)(left > 50 ? 50 : left));
        if (k < 0) return k;
        m->nbuf += (size_t)k;
    }
}

int zoyi_query(zoyi_t *m, const char *cmd, char *reply, size_t n, int timeout_ms)
{
    if (!m || !cmd) return ZOYI_EARG;
    char tok[32], line[2048];
    snprintf(tok, sizeof tok, "SYNC c%u", ++m->tok);
    size_t len = strlen(cmd);
    char *out = malloc(len + 48);
    if (!out) return ZOYI_EIO;
    snprintf(out, len + 48, "%s\r\n%s\r\n", cmd, tok);
    int r = port_write(m, out, strlen(out));
    free(out);
    if (r) return r;
    if (reply && n) reply[0] = 0;
    size_t used = 0;
    int lines = 0;
    const long long deadline = now_ms() + (timeout_ms > 0 ? timeout_ms : 3000);
    for (;;) {
        r = get_line(m, line, sizeof line, deadline);
        if (r < 0) return r;
        if (r == 0) return fail(m, ZOYI_ETIMEOUT, "%s: no answer", cmd);
        if (!strcmp(line, tok)) return lines;
        if (!line[0] || line[0] == '@') continue;           /* screen protocol */
        if (!strncmp(line, "RECORD,", 7)) {                  /* recorded on the meter */
            zoyi_reading_t rd;
            if (m->on_record && zoyi_parse_reading(line, &rd) == 0) m->on_record(&rd, m->ctx);
            continue;
        }
        lines++;
        if (reply && n) {
            const size_t k = strlen(line);
            if (used && used + 1 < n) reply[used++] = '\n';
            const size_t c = used + k < n - 1 ? k : (used < n - 1 ? n - 1 - used : 0);
            memcpy(reply + used, line, c);
            used += c;
            reply[used] = 0;
        }
    }
}

int zoyi_command(zoyi_t *m, const char *fmt, ...)
{
    char cmd[512], q[600], rep[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof cmd, fmt, ap);
    va_end(ap);
    snprintf(q, sizeof q, "*CLS;%s;SYST:ERR?", cmd);
    int r = zoyi_query(m, q, rep, sizeof rep, 3000);
    if (r < 0) return r;
    const char *last = strrchr(rep, '\n');
    last = last ? last + 1 : rep;
    if (strncmp(last, "0,", 2) || strstr(rep, "ERR")) return fail(m, ZOYI_EREPLY, "%s: %s", cmd, rep);
    return 0;
}

static int ask(zoyi_t *m, const char *cmd, char *buf, size_t n)
{
    char rep[2048];
    int r = zoyi_query(m, cmd, rep, sizeof rep, 3000);
    if (r < 0) return r;
    if (r == 0) return fail(m, ZOYI_EREPLY, "%s: empty reply", cmd);
    const char *last = strrchr(rep, '\n');
    snprintf(buf, n, "%s", last ? last + 1 : rep);
    return 0;
}

zoyi_t *zoyi_open(const char *port)
{
    char found[8][64];
    if (!port) {
        if (zoyi_list_ports(found, 8, 1) < 1) { fail(NULL, ZOYI_ENOTFOUND, "meter not found (USB id 2E3C:5740)"); return NULL; }
        port = found[0];
    }
    zoyi_t *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    if (port_open(m, port)) { snprintf(s_open_err, sizeof s_open_err, "%s", m->err); free(m); return NULL; }
    port_write(m, "\r\nMIRROR OFF\r\nSTREAM OFF\r\n", 26);
    char id[128];
    if (ask(m, "*IDN?", id, sizeof id) || !strstr(id, ",ZT-DQ02,")) {
        snprintf(s_open_err, sizeof s_open_err, "%.50s: no ZT-DQ02 answers (%.70s)", port, m->err);
        port_close(m);
        free(m);
        return NULL;
    }
    return m;
}

void zoyi_close(zoyi_t *m)
{
    if (!m) return;
    port_close(m);
    free(m);
}

void zoyi_on_record(zoyi_t *m, void (*cb)(const zoyi_reading_t *r, void *ctx), void *ctx) { m->on_record = cb; m->ctx = ctx; }

/* ---------------- readings ---------------- */
static const char *unit_of(const char *p)
{
    if (!strcmp(p, "C")) return "F";
    if (!strcmp(p, "L")) return "H";
    if (!strcmp(p, "V")) return "V";
    if (!strcmp(p, "P")) return "°";
    if (!strcmp(p, "T")) return "°C";
    if (!strcmp(p, "D") || !strcmp(p, "Q")) return "";
    return "Ω";
}

int zoyi_parse_reading(const char *line, zoyi_reading_t *r)
{
    char tmp[512], *f[24];
    int n = 0;
    memset(r, 0, sizeof *r);
    snprintf(tmp, sizeof tmp, "%s", line);
    for (char *p = tmp; n < 24; ) {
        f[n++] = p;
        p = strchr(p, ',');
        if (!p) break;
        *p++ = 0;
    }
    int o = 0;
    if (n > 0 && !strcmp(f[0], "RECORD")) { if (n < 3) return ZOYI_EREPLY; r->recorded = atoi(f[1]); o = 3; }
    if (n - o != 17) return ZOYI_EREPLY;
    char **x = f + o;
    r->value = strtod(x[0], NULL);
    r->second = strtod(x[1], NULL);
    r->valid = fabs(r->value) < 9e36;
    if (!r->valid) r->value = NAN;
    if (!(fabs(r->second) < 9e36)) r->second = NAN;
    snprintf(r->function, sizeof r->function, "%s", x[2]);
    snprintf(r->parameter, sizeof r->parameter, "%s", x[3]);
    snprintf(r->secondary, sizeof r->secondary, "%s", x[4]);
    snprintf(r->circuit, sizeof r->circuit, "%s", x[6]);
    snprintf(r->speed, sizeof r->speed, "%s", x[7]);
    snprintf(r->range, sizeof r->range, "%s", x[8]);
    r->frequency = strtod(x[9], NULL);
    r->level = strtod(x[10], NULL) / 1000;
    r->bias = strtod(x[11], NULL) / 1000;
    snprintf(r->unit, sizeof r->unit, "%s", unit_of(r->parameter));
    snprintf(r->second_unit, sizeof r->second_unit, "%s", unit_of(r->secondary));
    return 0;
}

int zoyi_read(zoyi_t *m, zoyi_reading_t *r)
{
    char l[512];
    int e = ask(m, "FETC?", l, sizeof l);
    if (e) return e;
    return zoyi_parse_reading(l, r) ? fail(m, ZOYI_EREPLY, "not a reading: %s", l) : 0;
}

int zoyi_identity(zoyi_t *m, char *buf, size_t n) { return ask(m, "*IDN?", buf, n); }
int zoyi_mode(zoyi_t *m, char *buf, size_t n) { return ask(m, "MODE?", buf, n); }
int zoyi_set_mode(zoyi_t *m, const char *mode) { return zoyi_command(m, "MODE %s", mode); }
int zoyi_key(zoyi_t *m, const char *key, int long_press) { return zoyi_command(m, "KEY %s%s", key, long_press ? " LONG" : ""); }
int zoyi_set_frequency(zoyi_t *m, double hz) { return zoyi_command(m, "FREQ %g", hz); }
int zoyi_set_level(zoyi_t *m, double v) { return zoyi_command(m, "VOLT %g", v); }
int zoyi_set_speed(zoyi_t *m, const char *s) { return zoyi_command(m, "APER %s", s); }

double zoyi_battery(zoyi_t *m)
{
    char b[32];
    return ask(m, "SYST:BATT?", b, sizeof b) ? NAN : strtod(b, NULL);
}

int zoyi_decoder_text(zoyi_t *m, char *buf, size_t n)
{
    char rep[1400];
    int r = zoyi_query(m, "DEC:TEXT?", rep, sizeof rep, 3000);
    if (r < 0) return r;
    size_t k = 0;
    for (const char *p = r ? rep : ""; *p && k + 1 < n; p++) {
        if (p[0] == '\\' && p[1] == 'n') { buf[k++] = '\n'; p++; }
        else if (p[0] == '\\' && p[1] == '\\') { buf[k++] = '\\'; p++; }
        else buf[k++] = *p;
    }
    if (n) buf[k] = 0;
    return 0;
}

/* ---------------- screen ---------------- */
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

int zoyi_screenshot(zoyi_t *m, uint8_t *rgb, int *w, int *h)
{
    /* palette and run-length pixels: about 20 KB of text */
    const size_t cap = 400000;
    char *t = malloc(cap);
    if (!t) return ZOYI_EIO;
    int r = zoyi_query(m, "SCREEN?", t, cap, 15000);
    if (r < 0) { free(t); return r; }
    int W, H, n;
    char *p = strstr(t, "SCREEN ");
    if (!p || sscanf(p, "SCREEN %d %d %d", &W, &H, &n) != 3 || W != 320 || H != 240 || n < 1 || n > 256) { free(t); return fail(m, ZOYI_EREPLY, "bad screen header"); }
    p = strstr(p, "PAL");
    if (!p) { free(t); return fail(m, ZOYI_EREPLY, "no palette"); }
    p += 3;
    uint8_t pal[256][3];
    for (int i = 0; i < n; i++) {
        unsigned c;
        int used;
        if (sscanf(p, " %4x%n", &c, &used) != 1) { free(t); return fail(m, ZOYI_EREPLY, "bad palette"); }
        p += used;
        pal[i][0] = (uint8_t)((c >> 11) * 255 / 31); pal[i][1] = (uint8_t)((c >> 5 & 63) * 255 / 63); pal[i][2] = (uint8_t)((c & 31) * 255 / 31);
    }
    long px = 0;
    const long total = (long)W * H;
    while (*p && px < total) {
        while (*p == '\n' || *p == ' ' || *p == '\r') p++;
        if (!strncmp(p, "END", 3)) break;
        const int a = hexv(p[0]), b = hexv(p[1]), c = hexv(p[2]), d = hexv(p[3]);
        if (a < 0 || b < 0 || c < 0 || d < 0) break;
        int cnt = a << 4 | b;
        const int idx = c << 4 | d;
        for (; cnt > 0 && px < total; cnt--, px++) {
            const uint8_t *q = idx < n ? pal[idx] : (const uint8_t *)"\xff\x00\xff";
            memcpy(rgb + px * 3, q, 3);
        }
        p += 4;
    }
    free(t);
    if (px != total) return fail(m, ZOYI_EREPLY, "screen: %ld of %ld pixels", px, total);
    *w = W; *h = H;
    return 0;
}

int zoyi_write_ppm(const char *path, const uint8_t *rgb, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) return ZOYI_EIO;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    const size_t k = fwrite(rgb, 3, (size_t)w * h, f);
    fclose(f);
    return k == (size_t)w * h ? 0 : ZOYI_EIO;
}
