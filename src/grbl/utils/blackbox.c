/*
  blackbox.c - Lightweight industrial flight-recorder & crash snapshot core

  Hardware-independent so it can be unit-tested on PC and linked in firmware.
*/

#include "blackbox.h"

#include <string.h>

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    crc = ~crc;
    for(size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for(uint32_t b = 0; b < 8U; b++) {
            uint32_t mask = -(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
    }
    return ~crc;
}

uint32_t blackbox_compute_crc(const blackbox_data_t *bb)
{
    if(!bb)
        return 0;
    return crc32_update(0, (const uint8_t *)bb, offsetof(blackbox_data_t, crc32));
}

bool blackbox_is_valid(const blackbox_data_t *bb)
{
    if(!bb)
        return false;
    return bb->magic == BLACKBOX_MAGIC &&
           bb->version == BLACKBOX_VERSION &&
           bb->crc32 == blackbox_compute_crc(bb);
}

static inline void bb_commit(blackbox_data_t *bb)
{
    bb->crc32 = blackbox_compute_crc(bb);
}

void blackbox_clear(blackbox_data_t *bb)
{
    if(!bb)
        return;
    memset(bb, 0, sizeof(*bb));
    bb->magic = BLACKBOX_MAGIC;
    bb->version = BLACKBOX_VERSION;
    bb_commit(bb);
}

void blackbox_init(blackbox_data_t *bb, uint32_t reset_flags, uint32_t raw_reg)
{
    if(!bb)
        return;

    if(!blackbox_is_valid(bb)) {
        blackbox_clear(bb);
    } else {
        bb->prev_uptime_ms = bb->current_uptime_ms;
    }

    bb->current_uptime_ms = 0;
    bb->boot_count++;
    bb->last_reset_flags = reset_flags;
    bb->raw_reset_reg = raw_reg;

    if(reset_flags & BB_RST_IWDG)
        bb->iwdg_reset_count++;

    bb_commit(bb);
    blackbox_log_event(bb, 0, BB_EVT_BOOT, (int16_t)(reset_flags & 0xFFFFU), raw_reg);
}

void blackbox_set_uptime(blackbox_data_t *bb, uint32_t uptime_ms)
{
    if(!bb)
        return;
    bb->current_uptime_ms = uptime_ms;
    bb_commit(bb);
}

void blackbox_log_event(blackbox_data_t *bb, uint32_t uptime_ms, bb_event_type_t type, int16_t code, uint32_t arg)
{
    if(!bb || bb->magic != BLACKBOX_MAGIC)
        return;

    bb_event_t *e = &bb->events[bb->evt_head];
    e->uptime_ms = uptime_ms;
    e->type = (uint16_t)type;
    e->code = code;
    e->arg = arg;

    bb->evt_head = (uint16_t)((bb->evt_head + 1U) % BLACKBOX_EVENT_CAP);
    if(bb->evt_count < BLACKBOX_EVENT_CAP)
        bb->evt_count++;

    bb->current_uptime_ms = uptime_ms;
    bb_commit(bb);
}

void blackbox_log_cmd(blackbox_data_t *bb, const char *line)
{
    if(!bb || !line || !*line || bb->magic != BLACKBOX_MAGIC)
        return;

    char *dst = bb->cmds[bb->cmd_head];
    size_t i = 0;
    while(i < (BLACKBOX_CMD_LEN - 1U) && line[i] != '\0') {
        char c = line[i];
        /* Keep printable ASCII only to guarantee safe single-line $DIAG output */
        dst[i] = (c >= 0x20 && c <= 0x7E) ? c : '.';
        i++;
    }
    dst[i] = '\0';

    bb->cmd_head = (uint16_t)((bb->cmd_head + 1U) % BLACKBOX_CMD_CAP);
    if(bb->cmd_count < BLACKBOX_CMD_CAP)
        bb->cmd_count++;

    bb_commit(bb);
}

void blackbox_record_fault(blackbox_data_t *bb, bb_fault_type_t type, uint32_t uptime_ms,
                           uint32_t pc, uint32_t lr, uint32_t psr,
                           uint32_t cfsr, uint32_t hfsr, uint32_t bfar, uint32_t mmfar,
                           const uint32_t *stack, uint16_t stack_words)
{
    if(!bb)
        return;

    if(bb->magic != BLACKBOX_MAGIC || bb->version != BLACKBOX_VERSION)
        blackbox_clear(bb);

    bb->fault_count++;
    bb->current_uptime_ms = uptime_ms;
    bb->fault.valid = 1U;
    bb->fault.fault_type = (uint8_t)type;
    bb->fault.uptime_ms = uptime_ms;
    bb->fault.pc = pc;
    bb->fault.lr = lr;
    bb->fault.psr = psr;
    bb->fault.cfsr = cfsr;
    bb->fault.hfsr = hfsr;
    bb->fault.bfar = bfar;
    bb->fault.mmfar = mmfar;

    uint16_t n = (stack && stack_words > 0U)
        ? (stack_words > BLACKBOX_FAULT_STACK_WORDS ? BLACKBOX_FAULT_STACK_WORDS : stack_words)
        : 0U;
    bb->fault.stack_words = n;
    for(uint16_t i = 0; i < BLACKBOX_FAULT_STACK_WORDS; i++)
        bb->fault.stack[i] = (i < n) ? stack[i] : 0U;

    bb_commit(bb);
}

void blackbox_reset_flags_to_str(uint32_t flags, char *out, size_t out_len)
{
    static const struct {
        uint32_t bit;
        const char *name;
    } map[] = {
        { BB_RST_IWDG, "IWDG" },
        { BB_RST_WWDG, "WWDG" },
        { BB_RST_SW,   "SW"   },
        { BB_RST_PIN,  "PIN"  },
        { BB_RST_BOR,  "BOR"  },
        { BB_RST_POR,  "POR"  },
        { BB_RST_LPWR, "LPWR" },
    };

    if(!out || out_len == 0)
        return;

    out[0] = '\0';
    size_t pos = 0;

    for(size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if(!(flags & map[i].bit))
            continue;
        size_t nlen = strlen(map[i].name);
        size_t need = (pos ? 1U : 0U) + nlen + 1U;
        if(pos + need > out_len)
            break;
        if(pos)
            out[pos++] = ',';
        memcpy(out + pos, map[i].name, nlen);
        pos += nlen;
        out[pos] = '\0';
    }

    if(pos == 0) {
        const char *unk = "UNK";
        if(out_len >= 4)
            strcpy(out, unk);
    }
}

const char *blackbox_event_name(uint16_t type)
{
    switch((bb_event_type_t)type) {
        case BB_EVT_BOOT:               return "BOOT";
        case BB_EVT_LINK_UP:            return "LINK_UP";
        case BB_EVT_LINK_DOWN:          return "LINK_DOWN";
        case BB_EVT_MACRAW_ERR:         return "MACRAW_ERR";
        case BB_EVT_MACRAW_REOPEN_OK:   return "REOPEN_OK";
        case BB_EVT_MACRAW_REOPEN_FAIL: return "REOPEN_FAIL";
        case BB_EVT_RX_DROP:            return "RX_DROP";
        case BB_EVT_TELNET_ACCEPT:      return "TEL_ACC";
        case BB_EVT_TELNET_REJECT:      return "TEL_REJ";
        case BB_EVT_TELNET_CLOSE:       return "TEL_CLS";
        case BB_EVT_TELNET_ERR:         return "TEL_ERR";
        case BB_EVT_JOG_WDG:            return "JOG_WDG";
        case BB_EVT_ALARM:              return "ALARM";
        case BB_EVT_PARSE_ERR:          return "PARSE_ERR";
        case BB_EVT_TELNET_STALE_ABORT: return "TEL_STALE";
        case BB_EVT_NET_FAILSAFE:       return "NET_FS";
        case BB_EVT_SHAR_RST:           return "SHAR_RST";
        case BB_EVT_SPI_ERR:            return "SPI_ERR";
        default:                        return "EVT";
    }
}

/* Weak fallback; STM32 BSP overrides these with .dtcmdata (NOLOAD) storage */
__attribute__((weak)) blackbox_data_t *blackbox_get(void) { return NULL; }
__attribute__((weak)) void blackbox_event(bb_event_type_t type, int16_t code, uint32_t arg) { (void)type; (void)code; (void)arg; }
__attribute__((weak)) void blackbox_cmd(const char *line) { (void)line; }
