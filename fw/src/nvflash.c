/* Flash access for nvstore. Only bank 2 is ever unlocked, so the bootloader and the
 * application (bank 1) stay hardware-locked; every address is checked again here. */
#include "nvstore.h"
#include "board.h"

const uint8_t *nvflash_ptr(uint32_t addr) { return (const uint8_t *)addr; }

static bool range_ok(uint32_t addr, uint32_t bytes)
{
    return addr >= NV_BASE && addr < NV_END && bytes <= NV_END - addr && (addr & 3) == 0;
}

bool nvflash_erase_page(uint32_t addr)
{
    if (!nv_page_allowed(addr) || !range_ok(addr, NV_PAGE)) return false;
    wdt_feed();
    flash_bank2_unlock();
    flash_status_type st = flash_sector_erase(addr);
    flash_bank2_lock();
    wdt_feed();
    return st == FLASH_OPERATE_DONE;
}

bool nvflash_write(uint32_t addr, const uint32_t *words, uint32_t count)
{
    if (!range_ok(addr, count * 4)) return false;
    bool ok = true;
    flash_bank2_unlock();
    for (uint32_t i = 0; ok && i < count; i++)
        ok = flash_word_program(addr + i * 4, words[i]) == FLASH_OPERATE_DONE
             && *(volatile uint32_t *)(addr + i * 4) == words[i];
    flash_bank2_lock();
    wdt_feed();
    return ok;
}
