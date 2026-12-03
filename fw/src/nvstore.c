#include "nvstore.h"
#include <string.h>

#define NV_MAGIC 0x5A51444Fu     /* "ODQZ" */

typedef struct {
    uint32_t magic, seq, len, crc;      /* crc over rec/version + payload */
    uint16_t rec, version;
    uint32_t commit;                    /* written last */
} nv_hdr_t;

_Static_assert(sizeof(nv_hdr_t) == 24, "header size");

#define NV_COMMIT 0xC0717ED1u

uint32_t nv_crc32(const void *data, uint32_t len, uint32_t crc)
{
    const uint8_t *p = data;
    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1));
    }
    return ~crc;
}

bool nv_page_allowed(uint32_t addr)
{
    return addr >= NV_BASE && addr <= NV_END - NV_PAGE && (addr & (NV_PAGE - 1)) == 0;
}

static uint32_t slot_addr(int rec, int slot) { return NV_BASE + (uint32_t)(rec * 2 + slot) * NV_PAGE; }

static bool slot_valid(int rec, int slot, nv_hdr_t *h)
{
    const uint8_t *p = nvflash_ptr(slot_addr(rec, slot));
    memcpy(h, p, sizeof *h);
    if (h->magic != NV_MAGIC || h->commit != NV_COMMIT || h->rec != rec || h->len > NV_MAX_PAYLOAD) return false;
    uint32_t crc = nv_crc32(&h->rec, 4, 0);
    return nv_crc32(p + sizeof *h, h->len, crc) == h->crc;
}

/* Blank, or written by us earlier: anything else is foreign data we must not destroy. */
static bool page_ours(uint32_t addr)
{
    const uint8_t *p = nvflash_ptr(addr);
    uint32_t m;
    memcpy(&m, p, 4);
    if (m == NV_MAGIC) return true;
    for (uint32_t i = 0; i < NV_PAGE; i++) if (p[i] != 0xFF) return false;
    return true;
}

static int newest(int rec, nv_hdr_t *out)
{
    int best = -1;
    for (int s = 0; s < 2; s++) {
        nv_hdr_t h;
        if (slot_valid(rec, s, &h) && (best < 0 || (int32_t)(h.seq - out->seq) > 0)) { best = s; *out = h; }
    }
    return best;
}

uint32_t nv_load(int rec, uint16_t version, void *dst, uint32_t max)
{
    nv_hdr_t h;
    if (rec < 0 || rec >= NV_RECORDS) return 0;
    int s = newest(rec, &h);
    if (s < 0 || h.version != version || h.len > max) return 0;
    memcpy(dst, nvflash_ptr(slot_addr(rec, s)) + sizeof h, h.len);
    return h.len;
}

uint32_t nv_seq(int rec)
{
    nv_hdr_t h;
    return newest(rec, &h) < 0 ? 0 : h.seq;
}

nv_status_t nv_save(int rec, uint16_t version, const void *src, uint32_t len)
{
    if (rec < 0 || rec >= NV_RECORDS || len > NV_MAX_PAYLOAD) return NV_ERR_SIZE;
    nv_hdr_t cur;
    int s = newest(rec, &cur);
    int dst = s < 0 ? 0 : 1 - s;                /* the newest copy is never erased */
    uint32_t addr = slot_addr(rec, dst);
    if (!nv_page_allowed(addr) || !page_ours(addr)) return NV_ERR_FOREIGN;

    nv_hdr_t h = { NV_MAGIC, s < 0 ? 1 : cur.seq + 1, len, 0, (uint16_t)rec, version, 0xFFFFFFFFu };
    h.crc = nv_crc32(src, len, nv_crc32(&h.rec, 4, 0));

    if (!nvflash_erase_page(addr)) return NV_ERR_ERASE;
    uint32_t w[5];
    memcpy(w, &h, sizeof w);
    if (!nvflash_write(addr, w, 5)) return NV_ERR_PROGRAM;
    for (uint32_t off = 0; off < len; off += 4) {
        uint32_t v = 0xFFFFFFFFu;
        memcpy(&v, (const uint8_t *)src + off, len - off < 4 ? len - off : 4);
        if (!nvflash_write(addr + sizeof h + off, &v, 1)) return NV_ERR_PROGRAM;
    }
    uint32_t c = NV_COMMIT;
    if (!nvflash_write(addr + 20, &c, 1)) return NV_ERR_PROGRAM;
    return slot_valid(rec, dst, &h) ? NV_OK : NV_ERR_VERIFY;
}

nv_status_t nv_erase(int rec)
{
    if (rec < 0 || rec >= NV_RECORDS) return NV_ERR_SIZE;
    for (int s = 0; s < 2; s++) {
        uint32_t a = slot_addr(rec, s);
        if (!nv_page_allowed(a) || !page_ours(a)) return NV_ERR_FOREIGN;
        if (!nvflash_erase_page(a)) return NV_ERR_ERASE;
    }
    return NV_OK;
}

const char *nv_strerror(nv_status_t s)
{
    static const char *const t[] = { "ok", "bad size", "page not ours", "erase failed", "program failed", "verify failed" };
    return (unsigned)s < 6 ? t[s] : "?";
}
