/**
 * Copyright (c) 2022 WIZnet Co.,Ltd
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/**
 * ----------------------------------------------------------------------------------------------------
 * Includes
 * ----------------------------------------------------------------------------------------------------
 */

#include "driver.h"

#if ETHERNET_ENABLE && _WIZCHIP_ >= 5000 && _WIZCHIP_ < 6000

#include <stdio.h>
#include <string.h>

#include "w5x00_lwip.h"

#include "socket.h"

#include "netif/etharp.h"

/**
 * ----------------------------------------------------------------------------------------------------
 * Macros
 * ----------------------------------------------------------------------------------------------------
 */

/**
 * ----------------------------------------------------------------------------------------------------
 * Variables
 * ----------------------------------------------------------------------------------------------------
 */
uint8_t mac[6] = {0x00, 0x08, 0xDC, 0x12, 0x34, 0x56};

static uint8_t tx_frame[1542];
//static const uint32_t ethernet_polynomial_le = 0xedb88320U;

/**
 * ----------------------------------------------------------------------------------------------------
 * Functions
 * ----------------------------------------------------------------------------------------------------
 */
#ifndef W5X00_SEND_TIMEOUT_MS
#define W5X00_SEND_TIMEOUT_MS 100
#endif

int32_t send_lwip(uint8_t sn, uint8_t *buf, uint16_t len)
{
    uint16_t freesize = 0;
    uint32_t start_tick;

    if (getSn_SR(sn) != SOCK_MACRAW)
        return -1;

    freesize = getSn_TxMAX(sn);
    if (len > freesize)
        len = freesize; // check size not to exceed MAX size.

    wiz_send_data(sn, buf, len);
    setSn_CR(sn, Sn_CR_SEND);

    start_tick = hal.get_elapsed_ticks();
    while (getSn_CR(sn))
    {
        if ((uint32_t)(hal.get_elapsed_ticks() - start_tick) >= W5X00_SEND_TIMEOUT_MS)
            return -1;
    }

    start_tick = hal.get_elapsed_ticks();
    while (1)
    {
        uint8_t IRtemp = getSn_IR(sn);
        if (IRtemp & Sn_IR_SENDOK)
        {
            setSn_IR(sn, Sn_IR_SENDOK);
            // printf("Packet sent ok\n");
            break;
        }
        else if (IRtemp & Sn_IR_TIMEOUT)
        {
            setSn_IR(sn, Sn_IR_TIMEOUT);
            // printf("Socket is closed\n");
            //  There was a timeout
            return -1;
        }
        else if (getSn_SR(sn) != SOCK_MACRAW ||
                 (uint32_t)(hal.get_elapsed_ticks() - start_tick) >= W5X00_SEND_TIMEOUT_MS)
        {
            return -1;
        }
    }

    return (int32_t)len;
}

static void wait_sn_cr_clear(uint8_t sn)
{
    uint32_t start_tick = hal.get_elapsed_ticks();
    while (getSn_CR(sn))
    {
        if ((uint32_t)(hal.get_elapsed_ticks() - start_tick) >= W5X00_SEND_TIMEOUT_MS)
            break;
    }
}

int32_t recv_lwip(uint8_t sn, uint8_t *buf, uint16_t len)
{
    uint8_t head[2];
    uint16_t rsr;
    uint16_t pack_len;

    if (getSn_SR(sn) != SOCK_MACRAW)
        return 0;

    rsr = getSn_RX_RSR(sn);
    if (rsr < 2)
        return 0;

    wiz_recv_data(sn, head, 2);
    setSn_CR(sn, Sn_CR_RECV);
    wait_sn_cr_clear(sn);

    // byte size of data packet (2-byte length header included)
    pack_len = ((uint16_t)head[0] << 8) | head[1];
    if (pack_len < 2)
    {
        rsr = getSn_RX_RSR(sn);
        if (rsr > 0)
        {
            wiz_recv_ignore(sn, rsr);
            setSn_CR(sn, Sn_CR_RECV);
            wait_sn_cr_clear(sn);
        }
        return -1;
    }

    pack_len -= 2;
    if (pack_len == 0)
        return -1;

    rsr = getSn_RX_RSR(sn);
    if (pack_len > rsr)
    {
        // Corrupt header or incomplete frame - flush remaining bytes to recover RX ring
        if (rsr > 0)
        {
            wiz_recv_ignore(sn, rsr);
            setSn_CR(sn, Sn_CR_RECV);
            wait_sn_cr_clear(sn);
        }
        return -1;
    }

    if (pack_len > len)
    {
        // Packet is bigger than buffer - drop the packet
        wiz_recv_ignore(sn, pack_len);
        setSn_CR(sn, Sn_CR_RECV);
        wait_sn_cr_clear(sn);
        return -1;
    }

    wiz_recv_data(sn, buf, pack_len); // data copy
    setSn_CR(sn, Sn_CR_RECV);
    wait_sn_cr_clear(sn);

    return (int32_t)pack_len;
}

err_t netif_output(struct netif *netif, struct pbuf *p)
{
//    uint32_t send_len = 0;
    uint32_t tot_len = 0;

    for (struct pbuf *q = p; q != NULL; q = q->next)
    {
        if (tot_len + q->len > sizeof(tx_frame))
            return ERR_BUF;

        memcpy(tx_frame + tot_len, q->payload, q->len);

        tot_len += q->len;

        if (q->len == q->tot_len)
        {
            break;
        }
    }

    if (tot_len < 60) {
        // pad
        memset(tx_frame + tot_len, 0, 60 - tot_len);
        tot_len = 60;
    }

    return (send_lwip(0, tx_frame, tot_len) < 0) ? ERR_IF : ERR_OK;
}
/*
void netif_link_callback(struct netif *netif)
{
    printf("netif link status changed %s\n", netif_is_link_up(netif) ? "up" : "down");
}

void netif_status_callback(struct netif *netif)
{
    printf("netif status changed %s\n", ip4addr_ntoa(netif_ip4_addr(netif)));
}
*/
err_t netif_initialize(struct netif *netif)
{
    netif->linkoutput = netif_output;
    netif->output = etharp_output;
    netif->mtu = ETHERNET_MTU;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_IGMP | NETIF_FLAG_MLD6;
    SMEMCPY(netif->hwaddr, mac, sizeof(netif->hwaddr));
    netif->hwaddr_len = sizeof(netif->hwaddr);
    return ERR_OK;
}
/*
static uint32_t ethernet_frame_crc(const uint8_t *data, int length)
{
    uint32_t crc = 0xffffffff; // Initial value.

    while (--length >= 0)
    {
        uint8_t current_octet = *data++;

        for (int bit = 8; --bit >= 0; current_octet >>= 1)
        {
            if ((crc ^ current_octet) & 1)
            {
                crc >>= 1;
                crc ^= ethernet_polynomial_le;
            }
            else
                crc >>= 1;
        }
    }

    return ~crc;
}
*/
#endif // ETHERNET_ENABLE && _WIZCHIP_ >= 5000 &&  _WIZCHIP_ < 6000
