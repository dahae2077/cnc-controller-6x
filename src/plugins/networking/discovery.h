//
// discovery.h - lightweight UDP broadcast discovery responder for grblHAL
//

#pragma once

#include "driver.h"

#if ETHERNET_ENABLE

#ifndef DISCOVERY_ENABLE
#define DISCOVERY_ENABLE 1
#endif

#ifndef NETWORK_DISCOVERY_PORT
#define NETWORK_DISCOVERY_PORT 50000
#endif

#if DISCOVERY_ENABLE

#include "networking/networking.h"

bool discovery_init (network_info_t *network);
void discovery_stop (void);

#endif // DISCOVERY_ENABLE
#endif // ETHERNET_ENABLE
