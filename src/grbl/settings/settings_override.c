/*
  settings_override.c - temporary acceleration/jerk override helpers (extracted from settings.c)

  Part of grblHAL
*/

#include "hal.h"
#include "settings.h"
#include "settings_internal.h"
#include "state_machine.h"

settings_override_backup_t override_backup = { .valid = false };

void settings_save_override_backup (void)
{
    uint_fast8_t idx = N_AXIS;

    do {
        idx--;
        override_backup.acceleration[idx] = settings.axis[idx].acceleration;
#if ENABLE_JERK_ACCELERATION
        override_backup.jerk[idx] = settings.axis[idx].jerk;
#endif
    } while(idx);

    override_backup.valid = true;
}

void settings_restore_override_backup (void)
{
    uint_fast8_t idx = N_AXIS;

    if(override_backup.valid) do {
        idx--;
        settings.axis[idx].acceleration = override_backup.acceleration[idx];
#if ENABLE_JERK_ACCELERATION
        settings.axis[idx].jerk = override_backup.jerk[idx];
#endif
    } while(idx);
}

// Temporarily override acceleration, if 0 restore to setting value.
// Note: only allowed when current state is idle.
bool settings_override_acceleration (uint8_t axis, float acceleration)
{
    sys_state_t state = state_get();

    if(!(state == STATE_IDLE || (state & (STATE_HOMING|STATE_ALARM))))
        return false;

    if(acceleration <= 0.0f) {
        if(override_backup.valid)
            settings.axis[axis].acceleration = override_backup.acceleration[axis];
    } else {
        if(!override_backup.valid)
            settings_save_override_backup();
        settings.axis[axis].acceleration = acceleration * 60.0f * 60.0f;
    }

    return true;
}

#if ENABLE_JERK_ACCELERATION

// Temporarily override jerk, if 0 restore to setting value.
// Note: only allowed when current state is idle.
bool settings_override_jerk (uint8_t axis, float jerk)
{
    sys_state_t state = state_get();

    if(!(state == STATE_IDLE || (state & (STATE_HOMING|STATE_ALARM))))
        return false;

    if(jerk <= 0.0f) {
        if(override_backup.valid)
            settings.axis[axis].jerk = override_backup.jerk[axis];
    } else {
        if(!override_backup.valid)
            settings_save_override_backup();
        settings.axis[axis].jerk = jerk * 60.0f * 60.0f * 60.0f;
    }

    return true;
}

#endif // ENABLE_JERK_ACCELERATION
