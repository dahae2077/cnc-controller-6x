/*
  blackbox.h - Lightweight industrial flight-recorder & crash snapshot API

  Part of cnc-controller-6x (grblHAL fork)
*/

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define BLACKBOX_MAGIC          0xB1AC4B07UL
#define BLACKBOX_VERSION        2U
#define BLACKBOX_EVENT_CAP      192U
#define BLACKBOX_CMD_CAP        16U
#define BLACKBOX_CMD_LEN        64U
#define BLACKBOX_FAULT_STACK_WORDS 32U

/* Reset reason bitmask (hardware-agnostic) */
#define BB_RST_POR              (1U << 0)
#define BB_RST_BOR              (1U << 1)
#define BB_RST_PIN              (1U << 2)
#define BB_RST_SW               (1U << 3)
#define BB_RST_IWDG             (1U << 4)
#define BB_RST_WWDG             (1U << 5)
#define BB_RST_LPWR             (1U << 6)
#define BB_RST_UNKNOWN          (1U << 7)

typedef enum {
    BB_FAULT_NONE = 0,
    BB_FAULT_NMI = 1,
    BB_FAULT_HARD = 2,
    BB_FAULT_MEM = 3,
    BB_FAULT_BUS = 4,
    BB_FAULT_USAGE = 5
} bb_fault_type_t;

typedef enum {
    BB_EVT_BOOT = 1,
    BB_EVT_LINK_UP = 2,
    BB_EVT_LINK_DOWN = 3,
    BB_EVT_MACRAW_ERR = 4,
    BB_EVT_MACRAW_REOPEN_OK = 5,
    BB_EVT_MACRAW_REOPEN_FAIL = 6,
    BB_EVT_RX_DROP = 7,
    BB_EVT_TELNET_ACCEPT = 8,
    BB_EVT_TELNET_REJECT = 9,
    BB_EVT_TELNET_CLOSE = 10,
    BB_EVT_TELNET_ERR = 11,
    BB_EVT_JOG_WDG = 12,
    BB_EVT_ALARM = 13,
    BB_EVT_PARSE_ERR = 14,
    BB_EVT_TELNET_STALE_ABORT = 15,
    BB_EVT_NET_FAILSAFE = 16,
    BB_EVT_SHAR_RST = 17,
    BB_EVT_SPI_ERR = 18
} bb_event_type_t;

typedef struct {
    uint32_t uptime_ms;
    uint16_t type;
    int16_t  code;
    uint32_t arg;
} bb_event_t;

typedef struct {
    uint8_t  valid;
    uint8_t  fault_type;
    uint16_t stack_words;
    uint32_t uptime_ms;
    uint32_t pc;
    uint32_t lr;
    uint32_t psr;
    uint32_t cfsr;
    uint32_t hfsr;
    uint32_t bfar;
    uint32_t mmfar;
    uint32_t stack[BLACKBOX_FAULT_STACK_WORDS];
} bb_fault_info_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;

    uint32_t boot_count;
    uint32_t iwdg_reset_count;
    uint32_t fault_count;
    uint32_t last_reset_flags;
    uint32_t raw_reset_reg;
    uint32_t prev_uptime_ms;
    uint32_t current_uptime_ms;

    bb_fault_info_t fault;

    uint16_t evt_head;
    uint16_t evt_count;
    bb_event_t events[BLACKBOX_EVENT_CAP];

    uint16_t cmd_head;
    uint16_t cmd_count;
    char cmds[BLACKBOX_CMD_CAP][BLACKBOX_CMD_LEN];

    uint32_t crc32;
} blackbox_data_t;

void blackbox_init(blackbox_data_t *bb, uint32_t reset_flags, uint32_t raw_reg);
void blackbox_clear(blackbox_data_t *bb);
void blackbox_set_uptime(blackbox_data_t *bb, uint32_t uptime_ms);
void blackbox_log_event(blackbox_data_t *bb, uint32_t uptime_ms, bb_event_type_t type, int16_t code, uint32_t arg);
void blackbox_log_cmd(blackbox_data_t *bb, const char *line);
void blackbox_record_fault(blackbox_data_t *bb, bb_fault_type_t type, uint32_t uptime_ms,
                           uint32_t pc, uint32_t lr, uint32_t psr,
                           uint32_t cfsr, uint32_t hfsr, uint32_t bfar, uint32_t mmfar,
                           const uint32_t *stack, uint16_t stack_words);
uint32_t blackbox_compute_crc(const blackbox_data_t *bb);
bool blackbox_is_valid(const blackbox_data_t *bb);
void blackbox_reset_flags_to_str(uint32_t flags, char *out, size_t out_len);
const char *blackbox_event_name(uint16_t type);

/* Platform singleton helpers (implemented in BSP or stub) */
blackbox_data_t *blackbox_get(void);
void blackbox_event(bb_event_type_t type, int16_t code, uint32_t arg);
void blackbox_cmd(const char *line);
