/*
  ota_sim_flash.c - Virtual 2 MB STM32H743 Dual-Bank Flash for PC simulation & fault injection
*/

#include "ota_sim_flash.h"
#include <string.h>

static ota_sim_flash_t *active_sim = NULL;

static bool sim_read (uint32_t addr, uint8_t *buf, uint32_t len)
{
    if (!active_sim || !buf || len == 0U)
        return false;
    if (addr < OTA_FLASH_BASE || (addr + len) > (OTA_FLASH_BASE + OTA_FLASH_TOTAL_SIZE) || (addr + len) < addr)
        return false;

    memcpy(buf, active_sim->memory + (addr - OTA_FLASH_BASE), len);
    return true;
}

static bool sim_write_flashword (uint32_t addr, const uint8_t data[OTA_FLASH_WORD_SIZE])
{
    if (!active_sim || !data || (addr % OTA_FLASH_WORD_SIZE) != 0U)
        return false;
    if (addr < OTA_FLASH_BASE || (addr + OTA_FLASH_WORD_SIZE) > (OTA_FLASH_BASE + OTA_FLASH_TOTAL_SIZE))
        return false;

    if (active_sim->app_mode_guards) {
        bool in_staging = ota_is_staging_addr_valid(addr, OTA_FLASH_WORD_SIZE);
        bool in_meta = (addr >= OTA_META_ADDR) && ((addr + OTA_FLASH_WORD_SIZE) <= (OTA_META_ADDR + OTA_META_SIZE));
        if (!in_staging && !in_meta)
            return false;
    }

    if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_APPLY_WRITE_HALF && !active_sim->fault_triggered) {
        if (addr >= OTA_ACTIVE_ADDR && addr < (OTA_ACTIVE_ADDR + OTA_SLOT_SIZE)) {
            uint32_t limit = active_sim->write_fail_after ? active_sim->write_fail_after : 16U;
            active_sim->apply_write_count++;
            if (active_sim->apply_write_count >= limit) {
                active_sim->fault_triggered = true;
                return false;
            }
        }
    }

    if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_BACKUP_WRITE_HALF && !active_sim->fault_triggered) {
        if (addr >= OTA_BACKUP_ADDR && addr < (OTA_BACKUP_ADDR + OTA_SLOT_SIZE)) {
            uint32_t limit = active_sim->write_fail_after ? active_sim->write_fail_after : 16U;
            active_sim->backup_write_count++;
            if (active_sim->backup_write_count >= limit) {
                active_sim->fault_triggered = true;
                return false;
            }
        }
    }

    /* NOR Flash AND semantics: bits can only transition 1 -> 0 without erase */
    uint8_t *dst = active_sim->memory + (addr - OTA_FLASH_BASE);
    for (uint32_t i = 0; i < OTA_FLASH_WORD_SIZE; i++)
        dst[i] &= data[i];

    return true;
}

static bool sim_erase_sector (uint32_t addr)
{
    if (!active_sim)
        return false;
    if (addr < OTA_FLASH_BASE || addr >= (OTA_FLASH_BASE + OTA_FLASH_TOTAL_SIZE))
        return false;

    if (active_sim->app_mode_guards) {
        bool in_staging = (addr >= OTA_STAGING_ADDR) && (addr < (OTA_STAGING_ADDR + OTA_SLOT_SIZE));
        bool in_meta = (addr >= OTA_META_ADDR) && (addr < (OTA_META_ADDR + OTA_META_SIZE));
        if (!in_staging && !in_meta)
            return false;
    }

    if (!active_sim->fault_triggered) {
        if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_BACKUP_ERASE &&
            addr >= OTA_BACKUP_ADDR && addr < (OTA_BACKUP_ADDR + OTA_SLOT_SIZE)) {
            active_sim->fault_triggered = true;
            return false;
        }
        if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_APPLY_ERASE &&
            addr >= OTA_ACTIVE_ADDR && addr < (OTA_ACTIVE_ADDR + OTA_SLOT_SIZE)) {
            active_sim->fault_triggered = true;
            return false;
        }
        if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_ROLLBACK_ERASE &&
            addr >= OTA_ACTIVE_ADDR && addr < (OTA_ACTIVE_ADDR + OTA_SLOT_SIZE)) {
            active_sim->fault_triggered = true;
            return false;
        }
        if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_NVS_BACKUP_ERASE &&
            addr >= OTA_NVS_BACKUP_ADDR && addr < (OTA_NVS_BACKUP_ADDR + OTA_NVS_SIZE)) {
            active_sim->fault_triggered = true;
            return false;
        }
        if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_NVS_RESTORE_ERASE &&
            addr >= OTA_NVS_PRIMARY_ADDR && addr < (OTA_NVS_PRIMARY_ADDR + OTA_NVS_SIZE)) {
            active_sim->fault_triggered = true;
            return false;
        }
        if (active_sim->fault == OTA_FAULT_POWERLOSS_ON_META_ERASE &&
            addr >= OTA_META_ADDR && addr < (OTA_META_ADDR + OTA_META_SIZE)) {
            active_sim->fault_triggered = true;
            return false;
        }
    }

    uint32_t sector_base = (addr - OTA_FLASH_BASE) & ~(OTA_SECTOR_SIZE - 1U);
    memset(active_sim->memory + sector_base, 0xFF, OTA_SECTOR_SIZE);
    return true;
}

static void sim_reboot (void)
{
    if (active_sim)
        active_sim->reboot_count++;
}

static void sim_enable_iwdg (uint32_t timeout_sec)
{
    if (active_sim) {
        active_sim->iwdg_enabled = true;
        active_sim->iwdg_timeout_sec = timeout_sec;
    }
}

static void sim_feed_iwdg (void)
{
    if (active_sim)
        active_sim->iwdg_feeds++;
}

static bool sim_validate_app_vector (uint32_t app_addr)
{
    if (!active_sim)
        return false;
    if (app_addr < OTA_FLASH_BASE || (app_addr + 8U) > (OTA_FLASH_BASE + OTA_FLASH_TOTAL_SIZE))
        return false;

    uint32_t sp = 0, entry = 0;
    memcpy(&sp, active_sim->memory + (app_addr - OTA_FLASH_BASE), 4U);
    memcpy(&entry, active_sim->memory + (app_addr - OTA_FLASH_BASE) + 4U, 4U);

    bool sp_valid = ((sp >= 0x20000000UL) && (sp <= 0x20020000UL)) ||
                    ((sp >= 0x24000000UL) && (sp <= 0x24080000UL));
    /* Reset_Handler is always linked for OTA_ACTIVE_ADDR even when reading from OTA_STAGING_ADDR */
    bool pc_valid = ((entry & 1UL) == 1UL) &&
                    (entry >= OTA_ACTIVE_ADDR) &&
                    (entry < (OTA_ACTIVE_ADDR + OTA_SLOT_SIZE));
    return sp_valid && pc_valid;
}

static const ota_flash_hal_t sim_flash_hal = {
    .read = sim_read,
    .write_flashword = sim_write_flashword,
    .erase_sector = sim_erase_sector,
    .reboot = sim_reboot,
    .enable_iwdg = sim_enable_iwdg,
    .feed_iwdg = sim_feed_iwdg,
    .validate_app_vector = sim_validate_app_vector
};

void ota_sim_flash_init (ota_sim_flash_t *sim)
{
    memset(sim, 0, sizeof(*sim));
    memset(sim->memory, 0xFF, sizeof(sim->memory));
    active_sim = sim;
}

const ota_flash_hal_t *ota_sim_flash_bind (ota_sim_flash_t *sim)
{
    active_sim = sim;
    return &sim_flash_hal;
}

void ota_sim_flash_write_raw (ota_sim_flash_t *sim, uint32_t addr, const uint8_t *data, uint32_t len)
{
    memcpy(sim->memory + (addr - OTA_FLASH_BASE), data, len);
}

void ota_sim_flash_make_dummy_app (ota_sim_flash_t *sim, uint32_t addr, uint32_t size, uint8_t tag)
{
    uint8_t *dst = sim->memory + (addr - OTA_FLASH_BASE);
    memset(dst, tag, size);
    /* Write valid STM32H743 vector table header: SP in D1 AXI SRAM, Reset_Handler in slot */
    uint32_t sp = 0x24070000UL;
    uint32_t entry = addr + 0x201UL;
    memcpy(dst, &sp, 4U);
    memcpy(dst + 4U, &entry, 4U);
}
