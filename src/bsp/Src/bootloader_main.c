/*
  bootloader_main.c - Immutable 128 KB Fail-Safe OTA Bootloader for STM32H743
*/

#if defined(OTA_BOOTLOADER)

#include "stm32h7xx_hal.h"
#include "ota_config.h"
#include "ota_meta.h"
#include "ota_plugin.h"

typedef void (*app_entry_t)(void);

static void jump_to_app (uint32_t app_addr)
{
    uint32_t sp = *(const volatile uint32_t *)app_addr;
    uint32_t entry = *(const volatile uint32_t *)(app_addr + 4U);

    __disable_irq();

    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;

    for (uint32_t i = 0; i < 8U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }

#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    SCB_CleanInvalidateDCache();
#endif
#if defined(__ICACHE_PRESENT) && (__ICACHE_PRESENT == 1U)
    SCB_InvalidateICache();
#endif

    HAL_DeInit();
    HAL_RCC_DeInit();

    SCB->VTOR = app_addr;
    __DSB();
    __ISB();

    __set_CONTROL(0U);
    __set_MSP(sp);
    __enable_irq();
    ((app_entry_t)entry)();

    while (1) {}
}

int main (void)
{
    HAL_Init();

    const ota_flash_hal_t *flash = ota_platform_get_flash_hal();
    ota_meta_t meta;

    if (flash && flash->enable_iwdg)
        flash->enable_iwdg(8U);

    if (ota_bootloader_process(flash, &meta) == OTA_BOOT_JUMP_APP)
        jump_to_app(OTA_ACTIVE_ADDR);

    /* No valid application found: safe halt (SWD recovery) */
    while (1) {
        if (flash && flash->feed_iwdg)
            flash->feed_iwdg();
    }
}

void SysTick_Handler (void)
{
    HAL_IncTick();
}

void Error_Handler (void)
{
    __disable_irq();
    while (1) {}
}

#endif /* OTA_BOOTLOADER */
