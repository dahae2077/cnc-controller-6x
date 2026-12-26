/*
  settings_internal.h - internal declarations shared across settings modules
*/

#pragma once

#include <stdbool.h>
#include "grbl.h"

typedef struct {
    bool valid;
    float acceleration[N_AXIS];
#if ENABLE_JERK_ACCELERATION
    float jerk[N_AXIS];
#endif
} settings_override_backup_t;

extern settings_override_backup_t override_backup;
void settings_save_override_backup (void);
void settings_restore_override_backup (void);
