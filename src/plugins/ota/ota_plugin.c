/*
  ota_plugin.c - GrblHAL integration plugin for Fail-Safe OTA
*/

#if OTA_ENABLE

#include "ota_plugin.h"
#include "ota_protocol.h"
#include "hal.h"
#include "protocol.h"
#include "state_machine.h"
#include "spindle_control.h"
#include "report.h"
#include "task.h"
#include <string.h>

_Static_assert(OTA_EFFECTIVE_LINE_BUFFER_SIZE == LINE_BUFFER_SIZE,
               "OTA_EFFECTIVE_LINE_BUFFER_SIZE must match grblHAL LINE_BUFFER_SIZE");
_Static_assert(OTA_MAX_CHUNK_BYTES >= OTA_FLASH_WORD_SIZE && (OTA_MAX_CHUNK_BYTES % OTA_FLASH_WORD_SIZE) == 0UL,
               "OTA_MAX_CHUNK_BYTES must be a positive multiple of OTA_FLASH_WORD_SIZE");
_Static_assert(OTA_DATA_MAX_LINE_LEN(OTA_MAX_CHUNK_BYTES) <= (LINE_BUFFER_SIZE - 1U),
               "Worst-case $OTA:DATA line must fit within grblHAL LINE_BUFFER_SIZE - 1");

static ota_proto_ctx_t ota_ctx;
static on_report_options_ptr on_report_options;
static on_execute_realtime_ptr on_execute_realtime;

static void ota_write_str (const char *s)
{
    if (hal.stream.write)
        hal.stream.write(s);
}

static bool ota_is_machine_idle (void)
{
    sys_state_t st = state_get();
    return (st == STATE_IDLE);
}

static bool ota_is_spindle_off (void)
{
    if (spindle_is_on())
        return false;
    if (hal.coolant.get_state && hal.coolant.get_state().value)
        return false;
    return true;
}

static void ota_on_report_options (bool newopt)
{
    if (on_report_options)
        on_report_options(newopt);

    if (!newopt) {
        char buf[160];
        ota_proto_format_identity(buf, sizeof(buf));
        ota_write_str(buf);
        ota_write_str(ASCII_EOL);
    }
}

static void ota_execute_reboot (void *data)
{
    (void)data;
    spindle_all_off(true);
    if (hal.coolant.set_state)
        hal.coolant.set_state((coolant_state_t){0});
    if (hal.stepper.go_idle)
        hal.stepper.go_idle(true);
    if (ota_ctx.flash && ota_ctx.flash->reboot)
        ota_ctx.flash->reboot();
    else if (hal.reboot)
        hal.reboot();
}

static void ota_on_execute_realtime (sys_state_t state)
{
    if (on_execute_realtime)
        on_execute_realtime(state);

    /* Keep watchdog fed during TRIAL_BOOT while the firmware is responsive */
    if (ota_ctx.meta.state == OTA_STATE_TRIAL_BOOT && ota_ctx.flash && ota_ctx.flash->feed_iwdg)
        ota_ctx.flash->feed_iwdg();

    if (ota_ctx.pending_reboot) {
        ota_ctx.pending_reboot = false;
        hal.delay_ms(100, NULL);
        ota_execute_reboot(NULL);
    }
}

bool ota_plugin_is_motion_locked (void)
{
    return ota_proto_is_motion_locked(&ota_ctx);
}

bool ota_plugin_handle_raw_line (const char *line)
{
    if (!line || strncmp(line, "$OTA:", 5) != 0)
        return false;

    ota_proto_error_t err = ota_proto_handle_line(&ota_ctx, line);
    if (err != OTA_PROTO_OK) {
        grbl.report.status_message(Status_InvalidStatement);
    } else if (ota_ctx.pending_reboot) {
        /* Let ota_on_execute_realtime() flush TCP/UART TX before resetting */
        ota_ctx.pending_reboot = false;
        task_add_delayed(ota_execute_reboot, NULL, 150);
    }

    return true;
}

void ota_plugin_poll (void)
{
    if (ota_ctx.meta.state == OTA_STATE_TRIAL_BOOT && ota_ctx.flash && ota_ctx.flash->feed_iwdg)
        ota_ctx.flash->feed_iwdg();
}

void ota_init (void)
{
    const ota_flash_hal_t *flash = ota_platform_get_flash_hal();
    ota_proto_callbacks_t cb = {
        .write_str = ota_write_str,
        .is_machine_idle = ota_is_machine_idle,
        .is_spindle_off = ota_is_spindle_off
    };

    ota_proto_init(&ota_ctx, flash, &cb);

    on_report_options = grbl.on_report_options;
    grbl.on_report_options = ota_on_report_options;

    on_execute_realtime = grbl.on_execute_realtime;
    grbl.on_execute_realtime = ota_on_execute_realtime;
}

#endif /* OTA_ENABLE */
