/* Our own non-volatile storage. The ONLY code in this firmware that writes flash.
 *
 * Pages (2 KB each), two copies per record:
 *   0x080FD000 settings A   0x080FD800 settings B
 *   0x080FE000 calibration A 0x080FE800 calibration B
 * Never touched: bootloader (<0x08006000), the app, the option bytes and the stock
 * settings/calibration record at 0x080FF000. */
#ifndef NVSTORE_H
#define NVSTORE_H
#include <stdint.h>
#include <stdbool.h>

#define NV_BASE  0x080FD000u
#define NV_END   0x080FF000u
#define NV_PAGE  0x800u
#define NV_MAX_PAYLOAD (NV_PAGE - 24u)

enum { NV_SETTINGS = 0, NV_CAL = 1, NV_RECORDS = 2 };

typedef enum { NV_OK = 0, NV_ERR_SIZE, NV_ERR_FOREIGN, NV_ERR_ERASE, NV_ERR_PROGRAM, NV_ERR_VERIFY } nv_status_t;

/* Address guard: true only for a whole page inside [NV_BASE, NV_END). */
bool nv_page_allowed(uint32_t addr);

/* Loads the newest valid copy. Returns the payload length copied, 0 if none. */
uint32_t nv_load(int rec, uint16_t version, void *dst, uint32_t max);
nv_status_t nv_save(int rec, uint16_t version, const void *src, uint32_t len);
uint32_t nv_seq(int rec);               /* sequence number of the newest copy, 0 = none */
nv_status_t nv_erase(int rec);          /* forget the record (both copies) */
const char *nv_strerror(nv_status_t s);
uint32_t nv_crc32(const void *data, uint32_t len, uint32_t crc);

/* Low-level page access: nvflash.c (meter) or test/ (host). */
const uint8_t *nvflash_ptr(uint32_t addr);
bool nvflash_erase_page(uint32_t addr);
bool nvflash_write(uint32_t addr, const uint32_t *words, uint32_t count);
#endif
