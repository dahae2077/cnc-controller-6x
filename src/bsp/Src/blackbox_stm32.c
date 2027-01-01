/*
  blackbox_stm32.c - STM32H743 blackbox preservation & $DIAG command handler
*/

#include "main.h"
#include "driver.h"
#include "blackbox_stm32.h"
#include "state_machine.h"
#include "gcode.h"
#include "protocol.h"

#include <stdio.h>
#include <string.h>

/* Reserved in DTCMRAM (NOLOAD) after _bootflag at 0x20000000. Preserved across SW/IWDG/Fault resets. */
#define BLACKBOX_DTCM_ADDR 0x20000100UL
_Static_assert(sizeof(blackbox_data_t) <= 4096U, "blackbox_data_t exceeds reserved 4KB DTCM slot");

static blackbox_data_t *const g_bb = (blackbox_data_t *)BLACKBOX_DTCM_ADDR;
static bool bb_initialized = false;

static uint32_t read_stm32_reset_flags(uint32_t *raw_out)
{
    uint32_t rsr = RCC->RSR;
    uint32_t flags = 0;

    if(raw_out)
        *raw_out = rsr;

#ifdef RCC_RSR_IWDG1RSTF
    if(rsr & RCC_RSR_IWDG1RSTF) flags |= BB_RST_IWDG;
#endif
#ifdef RCC_RSR_WWDG1RSTF
    if(rsr & RCC_RSR_WWDG1RSTF) flags |= BB_RST_WWDG;
#endif
#ifdef RCC_RSR_SFTRSTF
    if(rsr & RCC_RSR_SFTRSTF)   flags |= BB_RST_SW;
#endif
#ifdef RCC_RSR_PINRSTF
    if(rsr & RCC_RSR_PINRSTF)   flags |= BB_RST_PIN;
#endif
#ifdef RCC_RSR_BORRSTF
    if(rsr & RCC_RSR_BORRSTF)   flags |= BB_RST_BOR;
#endif
#ifdef RCC_RSR_PORRSTF
    if(rsr & RCC_RSR_PORRSTF)   flags |= BB_RST_POR;
#endif
#ifdef RCC_RSR_LPWR1RSTF
    if(rsr & RCC_RSR_LPWR1RSTF) flags |= BB_RST_LPWR;
#endif

    if(flags == 0)
        flags = BB_RST_UNKNOWN;

    /* Clear reset flags for next boot */
    RCC->RSR |= RCC_RSR_RMVF;

    return flags;
}

blackbox_data_t *blackbox_get(void)
{
    return bb_initialized ? g_bb : NULL;
}

void blackbox_event(bb_event_type_t type, int16_t code, uint32_t arg)
{
    if(bb_initialized)
        blackbox_log_event(g_bb, HAL_GetTick(), type, code, arg);
}

void blackbox_cmd(const char *line)
{
    if(bb_initialized && line)
        blackbox_log_cmd(g_bb, line);
}

void blackbox_stm32_init(void)
{
    uint32_t raw = 0;
    uint32_t flags = read_stm32_reset_flags(&raw);
    blackbox_init(g_bb, flags, raw);
    bb_initialized = true;
}

static bool is_valid_ram_ptr(uint32_t addr, uint32_t bytes)
{
    uint32_t end = addr + bytes;
    if(end < addr)
        return false;
    /* DTCMRAM: 0x20000000..0x20020000, RAM_D1: 0x24000000..0x24080000 */
    return (addr >= 0x20000000UL && end <= 0x20020000UL) ||
           (addr >= 0x24000000UL && end <= 0x24080000UL);
}

void blackbox_stm32_capture_fault(bb_fault_type_t type, const uint32_t *frame)
{
    uint32_t pc = 0, lr = 0, psr = 0;
    uint16_t words = 0;
    const uint32_t *stack = NULL;

    if(frame && is_valid_ram_ptr((uint32_t)(uintptr_t)frame, 8U * sizeof(uint32_t))) {
        lr  = frame[5];
        pc  = frame[6];
        psr = frame[7];
        stack = frame;
        words = BLACKBOX_FAULT_STACK_WORDS;
        while(words > 0U && !is_valid_ram_ptr((uint32_t)(uintptr_t)frame, (uint32_t)words * sizeof(uint32_t)))
            words--;
    }

    blackbox_record_fault(g_bb, type, HAL_GetTick(), pc, lr, psr,
                          SCB->CFSR, SCB->HFSR, SCB->BFAR, SCB->MMFAR,
                          stack, words);
}

__attribute__((weak)) void enet_diag_emit(void (*write_fn)(const char *)) { (void)write_fn; }
__attribute__((weak)) void telnetd_diag_emit(void (*write_fn)(const char *)) { (void)write_fn; }

static void diag_write_line(const char *s)
{
    hal.stream.write(s);
}

void blackbox_stm32_report(void)
{
    char line[192];
    char rst_str[40];
    uint32_t up = HAL_GetTick();

    blackbox_set_uptime(g_bb, up);
    blackbox_reset_flags_to_str(g_bb->last_reset_flags, rst_str, sizeof(rst_str));

#if defined(FLASH_OPTSR_BOR_LEV_Msk) && defined(FLASH_OPTSR_BOR_LEV_Pos)
    unsigned bor_lev = (unsigned)((FLASH->OPTSR_CUR & FLASH_OPTSR_BOR_LEV_Msk) >> FLASH_OPTSR_BOR_LEV_Pos);
#else
    unsigned bor_lev = 0U;
#endif

    snprintf(line, sizeof(line),
             "[DIAG:VER=%u|UP=%lu|BOOT=%lu|RST=%s|RAW=0x%08lX|IWDG=%lu|FAULT=%lu|PREV_UP=%lu|BOR=%u]" ASCII_EOL,
             (unsigned)g_bb->version,
             (unsigned long)up,
             (unsigned long)g_bb->boot_count,
             rst_str,
             (unsigned long)g_bb->raw_reset_reg,
             (unsigned long)g_bb->iwdg_reset_count,
             (unsigned long)g_bb->fault_count,
             (unsigned long)g_bb->prev_uptime_ms,
             bor_lev);
    hal.stream.write(line);

    if(g_bb->fault.valid) {
        snprintf(line, sizeof(line),
                 "[DIAG:FAULT=type:%u,up:%lu,pc:0x%08lX,lr:0x%08lX,psr:0x%08lX,cfsr:0x%08lX,hfsr:0x%08lX,bfar:0x%08lX,mmfar:0x%08lX]" ASCII_EOL,
                 (unsigned)g_bb->fault.fault_type,
                 (unsigned long)g_bb->fault.uptime_ms,
                 (unsigned long)g_bb->fault.pc,
                 (unsigned long)g_bb->fault.lr,
                 (unsigned long)g_bb->fault.psr,
                 (unsigned long)g_bb->fault.cfsr,
                 (unsigned long)g_bb->fault.hfsr,
                 (unsigned long)g_bb->fault.bfar,
                 (unsigned long)g_bb->fault.mmfar);
    } else {
        strcpy(line, "[DIAG:FAULT=none]" ASCII_EOL);
    }
    hal.stream.write(line);

    snprintf(line, sizeof(line),
             "[DIAG:STATE=state:%u,err:%u,alarm:%u,evt:%u,cmd:%u]" ASCII_EOL,
             (unsigned)state_get(),
             (unsigned)gc_state.last_error,
             (unsigned)sys.alarm,
             (unsigned)g_bb->evt_count,
             (unsigned)g_bb->cmd_count);
    hal.stream.write(line);

    enet_diag_emit(diag_write_line);
    telnetd_diag_emit(diag_write_line);

    /* Events oldest -> newest */
    if(g_bb->evt_count > 0) {
        uint16_t start = (g_bb->evt_count == BLACKBOX_EVENT_CAP) ? g_bb->evt_head : 0U;
        for(uint16_t i = 0; i < g_bb->evt_count; i++) {
            const bb_event_t *e = &g_bb->events[(start + i) % BLACKBOX_EVENT_CAP];
            snprintf(line, sizeof(line),
                     "[DIAG:EVT=%lu,%s,%d,0x%lX]" ASCII_EOL,
                     (unsigned long)e->uptime_ms,
                     blackbox_event_name(e->type),
                     (int)e->code,
                     (unsigned long)e->arg);
            hal.stream.write(line);
        }
    }

    /* Recent commands oldest -> newest */
    if(g_bb->cmd_count > 0) {
        uint16_t start = (g_bb->cmd_count == BLACKBOX_CMD_CAP) ? g_bb->cmd_head : 0U;
        for(uint16_t i = 0; i < g_bb->cmd_count; i++) {
            const char *c = g_bb->cmds[(start + i) % BLACKBOX_CMD_CAP];
            snprintf(line, sizeof(line), "[DIAG:CMD=%s]" ASCII_EOL, c);
            hal.stream.write(line);
        }
    }
}

static void emit_base64_lines(const uint8_t *data, size_t len)
{
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char line[84];
    size_t pos = 0;
    size_t i = 0;

    while(i < len) {
        size_t rem = len - i;
        uint32_t a = data[i++];
        uint32_t b = (i < len) ? data[i++] : 0U;
        uint32_t c = (i < len) ? data[i++] : 0U;

        uint32_t triple = (a << 16) | (b << 8) | c;
        line[pos++] = tbl[(triple >> 18) & 0x3FU];
        line[pos++] = tbl[(triple >> 12) & 0x3FU];
        line[pos++] = (rem >= 2U) ? tbl[(triple >> 6) & 0x3FU] : '=';
        line[pos++] = (rem >= 3U) ? tbl[triple & 0x3FU] : '=';

        if(pos >= 76U) {
            line[pos++] = '\r';
            line[pos++] = '\n';
            line[pos] = '\0';
            hal.stream.write(line);
            pos = 0;
        }
    }

    if(pos > 0) {
        line[pos++] = '\r';
        line[pos++] = '\n';
        line[pos] = '\0';
        hal.stream.write(line);
    }
}

static void blackbox_stm32_report_bin(void)
{
    char header[96];
    uint32_t up = HAL_GetTick();
    blackbox_set_uptime(g_bb, up);

    snprintf(header, sizeof(header),
             "[DIAGBIN:BEGIN ver=%u len=%u crc=0x%08lX]" ASCII_EOL,
             (unsigned)g_bb->version,
             (unsigned)sizeof(blackbox_data_t),
             (unsigned long)g_bb->crc32);
    hal.stream.write(header);

    emit_base64_lines((const uint8_t *)g_bb, sizeof(blackbox_data_t));
    hal.stream.write("[DIAGBIN:END]" ASCII_EOL);
}

static status_code_t diag_execute(sys_state_t state, char *args)
{
    (void)state;

    if(!args || *args == '\0') {
        blackbox_stm32_report();
        return Status_OK;
    }
    if(strcmp(args, "BIN") == 0 || strcmp(args, "bin") == 0) {
        blackbox_stm32_report_bin();
        return Status_OK;
    }
    if(strcmp(args, "CLR") == 0 || strcmp(args, "clr") == 0) {
        blackbox_clear(g_bb);
        blackbox_log_event(g_bb, HAL_GetTick(), BB_EVT_BOOT, 0, 0);
        return Status_OK;
    }

    return Status_InvalidStatement;
}

static const sys_command_t diag_command_list[] = {
    { "DIAG", diag_execute, { .allow_blocking = On, .noargs = Off }, { .str = " - output blackbox diagnostic snapshot (=BIN for raw binary, =CLR to clear)" } }
};

static sys_commands_t diag_commands = {
    .n_commands = sizeof(diag_command_list) / sizeof(sys_command_t),
    .commands = diag_command_list
};

void blackbox_stm32_register_commands(void)
{
    system_register_commands(&diag_commands);
}
