/*
  ota_flash_stm32.c - STM32H743 Dual-Bank Flash, IWDG, and App-jump HAL for OTA
*/

#if defined(OTA_ENABLE) || defined(OTA_BOOTLOADER)

#include "ota_config.h"
#include "ota_meta.h"
#include "stm32h7xx_hal.h"
#include <string.h>

static bool stm32_addr_to_sector (uint32_t addr, uint32_t *bank, uint32_t *sector)
{
    if (addr < OTA_FLASH_BASE || addr >= (OTA_FLASH_BASE + OTA_FLASH_TOTAL_SIZE))
        return false;

    uint32_t offset = addr - OTA_FLASH_BASE;
    uint32_t idx = offset / OTA_SECTOR_SIZE;

    if (idx < 8U) {
        *bank = FLASH_BANK_1;
        *sector = idx;
    } else {
        *bank = FLASH_BANK_2;
        *sector = idx - 8U;
    }
    return true;
}

static bool stm32_flash_read (uint32_t addr, uint8_t *buf, uint32_t len)
{
    if (!buf || len == 0U)
        return false;
    if (addr < OTA_FLASH_BASE || (addr + len) > (OTA_FLASH_BASE + OTA_FLASH_TOTAL_SIZE) || (addr + len) < addr)
        return false;

    memcpy(buf, (const void *)addr, len);
    return true;
}

static bool stm32_flash_write_flashword (uint32_t addr, const uint8_t data[OTA_FLASH_WORD_SIZE])
{
    if (!data || (addr % OTA_FLASH_WORD_SIZE) != 0U)
        return false;

#if !defined(OTA_BOOTLOADER)
    /* Application runtime strict guard: only allow Staging (Bank 2 S3-S6) or Metadata (Bank 1 S5) */
    bool in_staging = ota_is_staging_addr_valid(addr, OTA_FLASH_WORD_SIZE);
    bool in_meta = (addr >= OTA_META_ADDR) && ((addr + OTA_FLASH_WORD_SIZE) <= (OTA_META_ADDR + OTA_META_SIZE));
    if (!in_staging && !in_meta)
        return false;
#endif

    uint8_t aligned[OTA_FLASH_WORD_SIZE] __attribute__((aligned(32)));
    memcpy(aligned, data, OTA_FLASH_WORD_SIZE);

    if (HAL_FLASH_Unlock() != HAL_OK)
        return false;

    HAL_StatusTypeDef st = HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, addr, (uint32_t)aligned);
    HAL_FLASH_Lock();

#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    if (st == HAL_OK)
        SCB_InvalidateDCache_by_Addr((uint32_t *)addr, (int32_t)OTA_FLASH_WORD_SIZE);
#endif

    return st == HAL_OK;
}

static bool stm32_flash_erase_sector (uint32_t addr)
{
    uint32_t bank = 0, sector = 0;
    if (!stm32_addr_to_sector(addr, &bank, &sector))
        return false;

#if !defined(OTA_BOOTLOADER)
    /* Application runtime strict guard: never erase bootloader, active, backup, or NVS backup */
    bool in_staging = (addr >= OTA_STAGING_ADDR) && (addr < (OTA_STAGING_ADDR + OTA_SLOT_SIZE));
    bool in_meta = (addr >= OTA_META_ADDR) && (addr < (OTA_META_ADDR + OTA_META_SIZE));
    if (!in_staging && !in_meta)
        return false;
#endif

    FLASH_EraseInitTypeDef erase = {0};
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Banks = bank;
    erase.Sector = sector;
    erase.NbSectors = 1U;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;

    if (HAL_FLASH_Unlock() != HAL_OK)
        return false;

    uint32_t sector_err = 0;
    HAL_StatusTypeDef st = HAL_FLASHEx_Erase(&erase, &sector_err);
    HAL_FLASH_Lock();

#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    if (st == HAL_OK)
        SCB_InvalidateDCache_by_Addr((uint32_t *)(addr & ~(OTA_SECTOR_SIZE - 1U)), (int32_t)OTA_SECTOR_SIZE);
#endif

    return st == HAL_OK;
}

static void stm32_reboot (void)
{
    __DSB();
    NVIC_SystemReset();
    while (1) {}
}

#ifdef HAL_IWDG_MODULE_ENABLED
static IWDG_HandleTypeDef hiwdg_ota;
static bool iwdg_started = false;
#endif

static void stm32_enable_iwdg (uint32_t timeout_sec)
{
#ifdef HAL_IWDG_MODULE_ENABLED
    /* LSI is ~32 kHz on STM32H743; prescaler /256 -> 125 Hz tick */
    uint32_t reload = timeout_sec * 125U;
    if (reload == 0U) reload = 125U;
    if (reload > 0x0FFFU) reload = 0x0FFFU;

    hiwdg_ota.Instance = IWDG1;
    hiwdg_ota.Init.Prescaler = IWDG_PRESCALER_256;
    hiwdg_ota.Init.Window = 0x0FFFU;
    hiwdg_ota.Init.Reload = reload;
    if (HAL_IWDG_Init(&hiwdg_ota) == HAL_OK)
        iwdg_started = true;
#else
    (void)timeout_sec;
#endif
}

static void stm32_feed_iwdg (void)
{
#ifdef HAL_IWDG_MODULE_ENABLED
    /* Refresh IWDG1 directly so feeds work even when started by the bootloader */
    IWDG1->KR = 0xAAAAU;
#endif
}

static bool stm32_validate_app_vector (uint32_t app_addr)
{
    uint32_t sp = *(const volatile uint32_t *)app_addr;
    uint32_t reset_handler = *(const volatile uint32_t *)(app_addr + 4U);

    /* Stack pointer must point into STM32H743 DTCM (0x20000000-0x20020000) or D1 AXI SRAM (0x24000000-0x24080000) */
    bool sp_valid = ((sp >= 0x20000000UL) && (sp <= 0x20020000UL)) ||
                    ((sp >= 0x24000000UL) && (sp <= 0x24080000UL));
    /* Reset_Handler is always linked for OTA_ACTIVE_ADDR even when reading from OTA_STAGING_ADDR */
    bool pc_valid = ((reset_handler & 1UL) == 1UL) &&
                    (reset_handler >= OTA_ACTIVE_ADDR) &&
                    (reset_handler < (OTA_ACTIVE_ADDR + OTA_SLOT_SIZE));
    return sp_valid && pc_valid;
}

static const ota_flash_hal_t stm32_ota_flash_hal = {
    .read = stm32_flash_read,
    .write_flashword = stm32_flash_write_flashword,
    .erase_sector = stm32_flash_erase_sector,
    .reboot = stm32_reboot,
    .enable_iwdg = stm32_enable_iwdg,
    .feed_iwdg = stm32_feed_iwdg,
    .validate_app_vector = stm32_validate_app_vector
};

const ota_flash_hal_t *ota_platform_get_flash_hal (void)
{
    return &stm32_ota_flash_hal;
}

#endif /* OTA_ENABLE || OTA_BOOTLOADER */
