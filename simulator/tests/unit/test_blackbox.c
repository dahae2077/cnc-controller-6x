#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "blackbox.h"

int main(void)
{
    blackbox_data_t bb;
    memset(&bb, 0xA5, sizeof(bb));

    /* 1. Uninitialized garbage must reset cleanly and validate CRC */
    blackbox_init(&bb, BB_RST_POR | BB_RST_PIN, 0x00020001UL);
    assert(blackbox_is_valid(&bb));
    assert(bb.boot_count == 1U);
    assert(bb.iwdg_reset_count == 0U);
    assert(bb.fault_count == 0U);
    assert(bb.evt_count == 1U);

    /* 2. Simulated warm reset (IWDG) must preserve counters, prev_uptime, and stack */
    uint32_t fake_stack[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x08021111UL, 0x08021234UL, 0x61000000UL };
    blackbox_set_uptime(&bb, 3614200UL);
    blackbox_record_fault(&bb, BB_FAULT_HARD, 3614200UL,
                          0x08021234UL, 0x08021111UL, 0x61000000UL,
                          0x00008200UL, 0x40000000UL, 0xDEADBEEFUL, 0x00000000UL,
                          fake_stack, 8U);
    blackbox_init(&bb, BB_RST_IWDG, 0x04000000UL);
    assert(blackbox_is_valid(&bb));
    assert(bb.boot_count == 2U);
    assert(bb.iwdg_reset_count == 1U);
    assert(bb.fault_count == 1U);
    assert(bb.prev_uptime_ms == 3614200UL);
    assert(bb.fault.valid == 1U);
    assert(bb.fault.pc == 0x08021234UL);
    assert(bb.fault.stack_words == 8U);
    assert(bb.fault.stack[6] == 0x08021234UL);

    /* 3. Event ring wraparound */
    for(uint32_t i = 0; i < BLACKBOX_EVENT_CAP + 10U; i++) {
        blackbox_log_event(&bb, 1000U + i, BB_EVT_MACRAW_ERR, (int16_t)i, 0x04U);
    }
    assert(bb.evt_count == BLACKBOX_EVENT_CAP);
    assert(blackbox_is_valid(&bb));

    /* 4. Command trail sanitization & wraparound */
    blackbox_log_cmd(&bb, "G0 X50+50\r\n");
    assert(bb.cmd_count == 1U);
    assert(strcmp(bb.cmds[0], "G0 X50+50..") == 0);
    for(uint32_t i = 0; i < BLACKBOX_CMD_CAP + 5U; i++) {
        blackbox_log_cmd(&bb, "G0 X10");
    }
    assert(bb.cmd_count == BLACKBOX_CMD_CAP);
    assert(blackbox_is_valid(&bb));

    /* 5. Reset flags formatting */
    char rst[40];
    blackbox_reset_flags_to_str(BB_RST_IWDG | BB_RST_SW, rst, sizeof(rst));
    assert(strcmp(rst, "IWDG,SW") == 0);

    /* 6. New network recovery/fail-safe event names & expanded buffer */
    assert(BLACKBOX_EVENT_CAP == 192U);
    assert(strcmp(blackbox_event_name(BB_EVT_TELNET_STALE_ABORT), "TEL_STALE") == 0);
    assert(strcmp(blackbox_event_name(BB_EVT_NET_FAILSAFE), "NET_FS") == 0);
    assert(strcmp(blackbox_event_name(BB_EVT_SHAR_RST), "SHAR_RST") == 0);
    assert(strcmp(blackbox_event_name(BB_EVT_SPI_ERR), "SPI_ERR") == 0);

    /* 7. Corruption detection */
    bb.boot_count ^= 1U;
    assert(!blackbox_is_valid(&bb));

    /* 8. Clear */
    blackbox_clear(&bb);
    assert(blackbox_is_valid(&bb));
    assert(bb.boot_count == 0U);
    assert(bb.evt_count == 0U);
    assert(bb.cmd_count == 0U);
    assert(bb.fault.valid == 0U);

    printf("test_blackbox: ALL PASS\n");
    return 0;
}
