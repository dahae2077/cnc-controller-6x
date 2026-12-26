/*
  gcode_utils.c - G-code scaling and profile helpers (extracted from gcode.c)

  Part of grblHAL
*/

#include "hal.h"
#include "gcode.h"

float *gc_get_scaling (void)
{
    return gc_state.modal.scale_factor.ijk.values;
}

axes_signals_t gc_get_g51_state (void)
{
    uint_fast8_t idx = N_AXIS;
    axes_signals_t scaled = {0};

    do {
        scaled.value <<= 1;
        if(gc_state.modal.scale_factor.ijk.values[--idx] != 1.0f)
            scaled.value |= 0x01;
    } while(idx);

    return scaled;
}
