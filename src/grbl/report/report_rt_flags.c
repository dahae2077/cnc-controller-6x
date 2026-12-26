/*
  report_rt_flags.c - realtime report flag helpers & PID log (extracted from report.c)

  Part of grblHAL
*/

#include "hal.h"
#include "report.h"
#include "settings.h"

FLASHMEM void report_pid_log (void)
{
#ifdef PID_LOG
    uint_fast16_t idx = 0;

    hal.stream.write("[PID:");
    hal.stream.write(ftoa(sys.pid_log.setpoint, N_DECIMAL_PIDVALUE));
    hal.stream.write(",");
    hal.stream.write(ftoa(sys.pid_log.t_sample, N_DECIMAL_PIDVALUE));
    hal.stream.write(",2|"); // 2 is number of values per sample!

    if(sys.pid_log.idx) do {
        hal.stream.write(ftoa(sys.pid_log.target[idx], N_DECIMAL_PIDVALUE));
        hal.stream.write(",");
        hal.stream.write(ftoa(sys.pid_log.actual[idx], N_DECIMAL_PIDVALUE));
        idx++;
        if(idx != sys.pid_log.idx)
            hal.stream.write(",");
    } while(idx != sys.pid_log.idx);

    hal.stream.write("]" ASCII_EOL);
    grbl.report.status_message(Status_OK);
#else
    grbl.report.status_message(Status_GcodeUnsupportedCommand);
#endif
}

FLASHMEM report_tracking_flags_t report_get_rt_flags_all (void)
{
    report_tracking_flags_t report;

    report.value = (uint32_t)Report_All;
    report.tool_offset = hal.stream.report.flags.tool_offset;
    report.m66result = sys.var5399 > -2;
    report.probe_id = !!hal.probe.select;

    return report;
}

/*! \brief Set(s) or clear all active realtime report addon flag(s) for the next report.

Fires the \ref grbl.on_rt_reports_added event.
\param report a #report_tracking_t enum containing the flag(s) to set or clear.
 */
ISR_CODE void report_add_realtime (report_tracking_t report)
{
    report_tracking_flags_t flags = { .value = (uint32_t)report };

    switch(report) {

        case Report_ClearAll:
            hal.stream.report.flags.value = 0;
            return;

        case Report_MPGMode:
            if(!hal.driver_cap.mpg_mode)
                return;
            break;

        case Report_LatheXMode:
            flags.wco = settings.status_report.work_coord_offset;
            break;

        case Report_ProbeId:
            if(hal.probe.select == NULL)
                return;
            break;

        case Report_CycleStart:
            if(!settings.status_report.pin_state)
                return;
            break;

        default:
            break;
    }

    hal.stream.report.flags.value |= flags.value;

    if(grbl.on_rt_reports_added && (flags.value || report == Report_ClearAll))
        grbl.on_rt_reports_added(flags);
}
