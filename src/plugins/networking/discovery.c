//
// discovery.c - lightweight UDP broadcast discovery responder for grblHAL
//

#include "driver.h"

#if ETHERNET_ENABLE

#include "discovery.h"

#if DISCOVERY_ENABLE

#include <stdio.h>
#include <string.h>

#include "lwip/netif.h"
#include "lwip/udp.h"
#include "lwip/ip4_addr.h"

#define DISCOVERY_MAGIC "GRBLHAL?"

static struct udp_pcb *discovery_pcb = NULL;
static network_info_t cached_info;

static bool is_same_subnet (const struct netif *netif, const ip_addr_t *addr)
{
    if(!netif || !addr || !IP_IS_V4(addr))
        return false;

    return ip4_addr_netcmp(ip_2_ip4(addr), netif_ip4_addr(netif), netif_ip4_netmask(netif));
}

static void discovery_recv (void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    char req[16];
    u16_t req_len;

    if(p == NULL)
        return;

    req_len = pbuf_copy_partial(p, req, sizeof(req) - 1, 0);
    req[req_len] = '\0';
    pbuf_free(p);

    if(req_len < 8 || strncmp(req, DISCOVERY_MAGIC, 8) != 0)
        return;

    struct netif *netif = netif_default;
    if(!netif)
        return;

    char ip[IP4ADDR_STRLEN_MAX] = "";
    char mask[IP4ADDR_STRLEN_MAX] = "";
    char gw[IP4ADDR_STRLEN_MAX] = "";
    ip4addr_ntoa_r(netif_ip4_addr(netif), ip, sizeof(ip));
    ip4addr_ntoa_r(netif_ip4_netmask(netif), mask, sizeof(mask));
    ip4addr_ntoa_r(netif_ip4_gw(netif), gw, sizeof(gw));

    char reply[256];
    int len = snprintf(reply, sizeof(reply),
        "{\"type\":\"grblHAL\",\"ip\":\"%s\",\"mask\":\"%s\",\"gw\":\"%s\",\"mac\":\"%s\","
        "\"host\":\"%s\",\"dhcp\":%d,\"telnet\":%u,\"http\":%u,\"ws\":%u,\"ftp\":%u}",
        ip, mask, gw, cached_info.mac, cached_info.status.hostname,
        cached_info.status.ip_mode == IpMode_DHCP ? 1 : 0,
        cached_info.status.services.telnet ? cached_info.status.telnet_port : 0,
        cached_info.status.services.http ? cached_info.status.http_port : 0,
        cached_info.status.services.websocket ? cached_info.status.websocket_port : 0,
        cached_info.status.services.ftp ? cached_info.status.ftp_port : 0
    );

    if(len <= 0)
        return;

    if(len >= (int)sizeof(reply))
        len = (int)sizeof(reply) - 1;

    struct pbuf *resp = pbuf_alloc(PBUF_TRANSPORT, (u16_t)len, PBUF_RAM);
    if(!resp)
        return;

    memcpy(resp->payload, reply, (size_t)len);

    if(is_same_subnet(netif, addr))
        udp_sendto(pcb, resp, addr, port);
    else
        udp_sendto(pcb, resp, IP_ADDR_BROADCAST, port);

    pbuf_free(resp);
}

void discovery_stop (void)
{
    if(discovery_pcb) {
        udp_remove(discovery_pcb);
        discovery_pcb = NULL;
    }
}

bool discovery_init (network_info_t *network)
{
    if(!network)
        return false;

    cached_info = *network;

    if(discovery_pcb)
        return true;

    if((discovery_pcb = udp_new_ip_type(IPADDR_TYPE_V4)) == NULL)
        return false;

    if(udp_bind(discovery_pcb, IP_ANY_TYPE, NETWORK_DISCOVERY_PORT) != ERR_OK) {
        udp_remove(discovery_pcb);
        discovery_pcb = NULL;
        return false;
    }

    ip_set_option(discovery_pcb, SOF_BROADCAST);
    udp_recv(discovery_pcb, discovery_recv, NULL);

    return true;
}

#endif // DISCOVERY_ENABLE
#endif // ETHERNET_ENABLE
