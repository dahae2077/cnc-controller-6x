/*
  ioports_io.c - digital/analog output & wait-on-input wrappers (extracted from ioports.c)

  Part of grblHAL
*/

#include "hal.h"
#include "ioports.h"

bool ioport_analog_out (uint8_t port, float value)
{
    return hal.port.analog_out && hal.port.analog_out(port, value);
}

bool ioport_digital_out (uint8_t port, uint32_t value)
{
    if(hal.port.digital_out)
        hal.port.digital_out(port, value != 0);

    return !!hal.port.digital_out;
}

int32_t ioport_wait_on_input (io_port_type_t type, uint8_t port, wait_mode_t wait_mode, float timeout)
{
    return hal.port.wait_on_input ? hal.port.wait_on_input(type, port, wait_mode, timeout) : -1;
}
