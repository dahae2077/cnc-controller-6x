//
// telnetd.c - lwIP "raw" telnet daemon
//
// v2.6 / 2026-03-30 / Io Engineering / Terje
//

/*

Copyright (c) 2018-2026, Terje Io
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice, this
list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

* Neither the name of the copyright holder nor the names of its contributors may
be used to endorse or promote products derived from this software without
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

*/

#include "driver.h"

#if TELNET_ENABLE

#include <assert.h>
#include <string.h>

#include "telnetd.h"
#include "networking.h"
#include "protocol.h"
#include "state_machine.h"
#include "blackbox.h"

#ifndef TELNETD_TCP_PRIO
#define TELNETD_TCP_PRIO TCP_PRIO_MIN
#endif

#ifndef TELNETD_POLL_INTERVAL
#define TELNETD_POLL_INTERVAL 2
#endif

#ifndef TELNETD_JOG_RX_TIMEOUT_MS
#define TELNETD_JOG_RX_TIMEOUT_MS 1500U
#endif

#ifndef TELNETD_STALE_TAKEOVER_MS
#define TELNETD_STALE_TAKEOVER_MS 10000U
#endif

#ifndef TELNETD_APP_RX_TIMEOUT_MS
#define TELNETD_APP_RX_TIMEOUT_MS 0U
#endif

/* Optional IPv4 CIDR allowlist (host byte order, disabled when MASK == 0).
   Example: TELNETD_ALLOW_IP=0xC0A80100U (192.168.1.0), TELNETD_ALLOW_MASK=0xFFFFFF00U (/24) */
#ifndef TELNETD_ALLOW_IP
#define TELNETD_ALLOW_IP 0U
#endif

#ifndef TELNETD_ALLOW_MASK
#define TELNETD_ALLOW_MASK 0U
#endif

typedef struct {
    struct pbuf *p;
    struct pbuf *q;
    uint_fast16_t len;
    void *payload;
} packet_chain_t;

typedef struct
{
    const io_stream_t *stream;
    uint32_t timeout;
    uint32_t timeoutMax;
    struct tcp_pcb *pcb;
    packet_chain_t packet;
    stream_rx_buffer_t rxbuf;
    stream_tx_buffer_t txbuf;
    TickType_t lastSendTime;
    uint32_t lastRxTime;
    err_t lastErr;
    uint8_t errorCount;
} sessiondata_t;

PROGMEM static const sessiondata_t defaultSettings =
{
    .timeout = 0,
    .timeoutMax = SOCKET_TIMEOUT,
    .pcb = NULL,
    .packet = {0},
    .rxbuf = {0},
    .txbuf = {0},
    .lastSendTime = 0,
    .lastRxTime = 0,
    .errorCount = 0,
    .lastErr = ERR_OK
};

static on_network_event_ptr on_network_event;
static tcp_server_t telnet_server;
static sessiondata_t streamSession;
static uint_fast16_t tx_pending_len = 0;
static uint8_t tx_pending_buf[TX_BUFFER_SIZE];
static SemaphoreHandle_t rx_mux;
static enqueue_realtime_command_ptr enqueue_realtime_command = protocol_enqueue_realtime_command;

static void telnet_stream_handler (sessiondata_t *session);

//
// streamGetC - returns -1 if no data available
//
static int32_t streamGetC (void)
{
    int32_t data;

    if(streamSession.rxbuf.tail == streamSession.rxbuf.head)
        return SERIAL_NO_DATA; // no data available else EOF

    data = streamSession.rxbuf.data[streamSession.rxbuf.tail];                          // Get next character
    streamSession.rxbuf.tail = BUFNEXT(streamSession.rxbuf.tail, streamSession.rxbuf);  // and update pointer

    return data;
}

static inline uint16_t streamRxCount (void)
{
    uint_fast16_t head = streamSession.rxbuf.head, tail = streamSession.rxbuf.tail;

    return BUFCOUNT(head, tail, RX_BUFFER_SIZE);
}

FLASHMEM static uint16_t streamRxFree (void)
{
    return (RX_BUFFER_SIZE - 1) - streamRxCount();
}

FLASHMEM static void streamRxFlush (void)
{
    streamSession.rxbuf.tail = streamSession.rxbuf.head;
}

FLASHMEM static void streamRxCancel (void)
{
    streamSession.rxbuf.data[streamSession.rxbuf.head] = ASCII_CAN;
    streamSession.rxbuf.tail = streamSession.rxbuf.head;
    streamSession.rxbuf.head = BUFNEXT(streamSession.rxbuf.head, streamSession.rxbuf);
}

FLASHMEM static bool streamSuspendInput (bool suspend)
{
    return stream_rx_suspend(&streamSession.rxbuf, suspend);
}

static bool streamRxPutC (char c)
{
    bool mpg, overflow = false;

    // discard input if MPG has taken over...
    if(!(mpg = hal.stream.state.is_mpg)) {
        if(xSemaphoreTake(rx_mux, portMAX_DELAY) == pdTRUE) {
            if(!enqueue_realtime_command(c)) {                              // If not a real time command attempt to buffer it
                uint_fast16_t next_head = BUFNEXT(streamSession.rxbuf.head, streamSession.rxbuf);
                if((overflow = next_head == streamSession.rxbuf.tail))      // If buffer full
                    streamSession.rxbuf.overflow = true;                    // flag overflow
                else {
                    streamSession.rxbuf.data[streamSession.rxbuf.head] = c; // Add data to buffer and
                    streamSession.rxbuf.head = next_head;                   // update pointer
                }
            }
            xSemaphoreGive(rx_mux);
        }
    }

    return mpg || !overflow;
}

static bool streamPutC (const uint8_t c)
{
    uint_fast16_t next_head = BUFNEXT(streamSession.txbuf.head, streamSession.txbuf);

    while(streamSession.txbuf.tail == next_head) {  // Buffer full, block until space is available...
        if(!hal.stream_blocking_callback())
            return false;
    }

    streamSession.txbuf.data[streamSession.txbuf.head] = c; // Add data to buffer
    streamSession.txbuf.head = next_head;                   // and update head pointer

    return true;
}

static void streamWriteS (const char *data)
{
    char c, *ptr = (char *)data;

    while((c = *ptr++) != '\0')
        streamPutC((uint8_t)c);
}

static void streamWrite (const uint8_t *data, uint16_t length)
{
    uint8_t *ptr = (uint8_t *)data;

    while(length--)
        streamPutC(*ptr++);
}

FLASHMEM static uint16_t streamTxCount (void) {

    uint_fast16_t head = streamSession.txbuf.head, tail = streamSession.txbuf.tail;

    return BUFCOUNT(head, tail, TX_BUFFER_SIZE);
}

static int16_t streamTxGetC (void)
{
    int16_t data;

    if(streamSession.txbuf.tail == streamSession.txbuf.head)
        return SERIAL_NO_DATA; // no data available else EOF

    data = streamSession.txbuf.data[streamSession.txbuf.tail];                          // Get next character
    streamSession.txbuf.tail = BUFNEXT(streamSession.txbuf.tail, streamSession.txbuf);  // and update pointer

    return data;
}

FLASHMEM static void streamTxFlush (void)
{
    streamSession.txbuf.tail = streamSession.txbuf.head;
}

FLASHMEM static bool streamEnqueueRtCommand (uint8_t c)
{
    return enqueue_realtime_command(c);
}

FLASHMEM static enqueue_realtime_command_ptr streamSetRtHandler (enqueue_realtime_command_ptr handler)
{
    enqueue_realtime_command_ptr prev = enqueue_realtime_command;

    if(handler)
        enqueue_realtime_command = handler;

    return prev;
}

FLASHMEM static void streamClose (sessiondata_t *session)
{
    streamRxFlush();
    streamTxFlush();
    tx_pending_len = 0;

    // Switch I/O stream back to default
    if(session->stream) {
        stream_disconnect(session->stream);
        session->stream = NULL;
    }
}

//
// TCP handlers
//

FLASHMEM static void telnet_state_free (sessiondata_t *session)
{
    SYS_ARCH_DECL_PROTECT(lev);
    SYS_ARCH_PROTECT(lev);

    if(session->packet.p) {
        pbuf_free(session->packet.p);
        session->packet.p = NULL;
    }

    SYS_ARCH_UNPROTECT(lev);
}

FLASHMEM static void telnet_abort_session (sessiondata_t *session)
{
    if(session->pcb != NULL) {
        struct tcp_pcb *pcb = session->pcb;
        session->pcb = NULL;
        tcp_arg(pcb, NULL);
        tcp_recv(pcb, NULL);
        tcp_sent(pcb, NULL);
        tcp_err(pcb, NULL);
        tcp_poll(pcb, NULL, 1);
        tcp_abort(pcb);
    }

    telnet_state_free(session);
    session->timeout = 0;
    session->lastSendTime = 0;
    streamClose(session);
}

FLASHMEM static err_t telnet_close_retry_poll (void *arg, struct tcp_pcb *pcb)
{
    LWIP_UNUSED_ARG(arg);

    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 1);

    if(tcp_close(pcb) != ERR_OK) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }

    return ERR_OK;
}

FLASHMEM static void telnet_err (void *arg, err_t err)
{
    sessiondata_t *session = arg;

    if(session == NULL)
        return;

    telnet_state_free(session);

    telnet_server.link_lost = false;

    session->errorCount++;
    session->lastErr = err;
    session->pcb = NULL;
    session->timeout = 0;
    session->lastSendTime = 0;
    blackbox_event(BB_EVT_TELNET_ERR, (int16_t)err, session->errorCount);

    streamClose(session);
}

FLASHMEM static err_t telnet_poll (void *arg, struct tcp_pcb *pcb)
{
    sessiondata_t *session = arg;

    if(!session) {
        tcp_arg(pcb, NULL);
        tcp_poll(pcb, NULL, 1);
        if(tcp_close(pcb) != ERR_OK) {
            tcp_abort(pcb);
            return ERR_ABRT;
        }
    } else {
        session->timeout++;
        if(session->timeoutMax && session->timeout > session->timeoutMax) {
            telnet_abort_session(session);
            return ERR_ABRT;
        }
    }

    return ERR_OK;
}

FLASHMEM static void telnet_close_conn (sessiondata_t *session, struct tcp_pcb *pcb)
{
    telnet_state_free(session);

    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 1);

    if (tcp_close(pcb) != ERR_OK)
        tcp_poll(pcb, telnet_close_retry_poll, TELNETD_POLL_INTERVAL);

    session->pcb = NULL;
    session->timeout = 0;
    session->lastSendTime = 0;
    blackbox_event(BB_EVT_TELNET_CLOSE, 0, 0);

    // Switch I/O stream back to default
    streamClose(session);
}

//
// Queue incoming packet for processing
//
FLASHMEM static err_t telnet_recv (void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    sessiondata_t *session = arg;

    if(err != ERR_OK || p == NULL || session == NULL) {

        if (p != NULL) {
            tcp_recved(pcb, p->tot_len);
            pbuf_free(p);
        }

        if(session)
            telnet_close_conn(session, pcb);
        else
            tcp_abort(pcb);

    } else if(session->packet.p == NULL) {

        session->lastRxTime = hal.get_elapsed_ticks();

        struct pbuf *q = p;
        uint8_t *payload = q->payload;
        uint_fast16_t len = q->len, taken = 0;

        while(q) {

            if(!streamRxPutC(*payload++)) {
                payload--;
                break;
            }

            len--;
            taken++;
            if(len == 0 && (q = q->next)) {
                len = q->len;
                payload = q->payload;
            }
        }

        if(taken)
            tcp_recved(session->pcb, taken);

        if(q == NULL) {
            pbuf_free(p);
            session->packet.p = NULL;
            telnet_stream_handler(session);
        } else {
            session->packet.p = p;
            session->packet.q = q;
            session->packet.len = q->len - (payload - (uint8_t *)q->payload);
            session->packet.payload = payload;
        }
    } else {
        /*
         * Backpressure path: do not drop incoming pbuf silently (prevents PBUF_POOL exhaustion)
         * and immediately extract safety real-time commands before asking lwIP to retry.
         */
        struct pbuf *q = p;
        while(q) {
            uint8_t *payload = q->payload;
            for(uint_fast16_t i = 0; i < q->len; i++) {
                uint8_t c = payload[i];
                if(c == CMD_RESET || c == CMD_FEED_HOLD || c == CMD_JOG_CANCEL || c == CMD_SAFETY_DOOR || c == CMD_STOP || c == CMD_SOFT_ESTOP)
                    enqueue_realtime_command((char)c);
            }
            q = q->next;
        }
        return ERR_MEM;
    }

    return ERR_OK;
}

FLASHMEM static err_t telnet_sent (void *arg, struct tcp_pcb *pcb, u16_t ui16len)
{
    sessiondata_t *session = arg;

    session->timeout = 0;

    telnet_stream_handler(session);

    return ERR_OK;
}

FLASHMEM static err_t telnet_accept (void *arg, struct tcp_pcb *pcb, err_t err)
{
    PROGMEM static const io_stream_t telnet_stream = {
        .type = StreamType_Telnet,
        .is_connected = stream_connected,
        .read = streamGetC,
        .write = streamWriteS,
        .write_n = streamWrite,
        .write_char = streamPutC,
        .enqueue_rt_command = streamEnqueueRtCommand,
        .get_rx_buffer_free = streamRxFree,
        .get_tx_buffer_count = streamTxCount,
        .reset_write_buffer = streamTxFlush,
        .reset_read_buffer = streamRxFlush,
        .cancel_read_buffer = streamRxCancel,
        .suspend_read = streamSuspendInput,
        .set_enqueue_rt_handler = streamSetRtHandler
    };

    if((err != ERR_OK) || (pcb == NULL))
        return ERR_VAL;

#if TELNETD_ALLOW_MASK != 0U
    {
        uint32_t remote_ip = lwip_ntohl(ip_2_ip4(&pcb->remote_ip)->addr);
        if((remote_ip & TELNETD_ALLOW_MASK) != (TELNETD_ALLOW_IP & TELNETD_ALLOW_MASK)) {
            blackbox_event(BB_EVT_TELNET_REJECT, 2, remote_ip);
            tcp_abort(pcb);
            return ERR_ABRT;
        }
    }
#endif

    sessiondata_t *session = arg;

    if(telnet_server.link_lost) {
        // Clear stale link-lost flag and drop any leftover session PCB.
        telnet_server.link_lost = false;
        if(session->pcb) {
            blackbox_event(BB_EVT_TELNET_STALE_ABORT, 3, 0);
            telnet_abort_session(session);
        }
    }

    if(session->pcb) {
        uint32_t idle_ms = (uint32_t)(hal.get_elapsed_ticks() - session->lastRxTime);
        bool keepalive_probing = false;
#if LWIP_TCP_KEEPALIVE
        keepalive_probing = (session->pcb->keep_cnt_sent > 0);
#endif
        if(keepalive_probing || idle_ms >= TELNETD_STALE_TAKEOVER_MS) {
            // Take over half-open/stale session left behind by PC sleep or silent drop.
            blackbox_event(BB_EVT_TELNET_STALE_ABORT, keepalive_probing ? 1 : 0, idle_ms);
            telnet_abort_session(session);
        } else {
            blackbox_event(BB_EVT_TELNET_REJECT, 0, idle_ms);
            return ERR_CONN; // Active healthy session, refuse connection
        }
    }

    streamClose(session);

    memcpy(session, &defaultSettings, sizeof(sessiondata_t));

    session->pcb = pcb;
    session->lastRxTime = hal.get_elapsed_ticks();

    tcp_accepted(pcb);
    tcp_setprio(pcb, TELNETD_TCP_PRIO);
    tcp_recv(pcb, telnet_recv);
    tcp_err(pcb, telnet_err);
    tcp_poll(pcb, telnet_poll, TELNETD_POLL_INTERVAL);
    tcp_sent(pcb, telnet_sent);
    tcp_arg(pcb, &streamSession);
#if LWIP_SO_REUSE
    ip_set_option(pcb, SOF_REUSEADDR);
#endif
#if LWIP_TCP_KEEPALIVE
    pcb->keep_idle = TCP_KEEPIDLE_DEFAULT;
    pcb->keep_intvl = TCP_KEEPINTVL_DEFAULT;
    pcb->keep_cnt = TCP_KEEPCNT_DEFAULT;
    ip_set_option(pcb, SOF_KEEPALIVE);
#endif

    // Switch I/O stream to Telnet connection
    if(stream_connect(&telnet_stream)) {
        session->stream = &telnet_stream;
        blackbox_event(BB_EVT_TELNET_ACCEPT, 0, 0);
    }
    // else abort connection?

    return ERR_OK;
}

FLASHMEM void telnet_stream_handler (sessiondata_t *session)
{
    uint_fast16_t len;

    if(session->pcb == NULL)
        return;

    uint32_t idle_ms = (uint32_t)(hal.get_elapsed_ticks() - session->lastRxTime);

#if LWIP_TCP_KEEPALIVE
    if(session->pcb->keep_cnt > 0 && session->pcb->keep_cnt_sent >= session->pcb->keep_cnt) {
        blackbox_event(BB_EVT_TELNET_STALE_ABORT, 2, idle_ms);
        telnet_abort_session(session);
        return;
    }
#endif

#if TELNETD_APP_RX_TIMEOUT_MS
    if(idle_ms >= TELNETD_APP_RX_TIMEOUT_MS) {
        blackbox_event(BB_EVT_TELNET_STALE_ABORT, 4, idle_ms);
        telnet_abort_session(session);
        return;
    }
#endif

#if TELNETD_JOG_RX_TIMEOUT_MS
    // Safety dead-man watchdog: cancel active jog if no RX activity (heartbeat/? poll/command) arrives
    if((state_get() & STATE_JOG) && idle_ms >= TELNETD_JOG_RX_TIMEOUT_MS) {
        blackbox_event(BB_EVT_JOG_WDG, 0, idle_ms);
        protocol_cancel_jog();
        session->lastRxTime = hal.get_elapsed_ticks();
    }
#endif

    // 1. Process pending input packet

    if(session->packet.p) {

        struct pbuf *q = session->packet.q;
        uint8_t *payload = session->packet.payload;
        uint_fast16_t taken = 0;

        len = session->packet.len;

        while(q) {

            if(!streamRxPutC(*payload++)) {
                payload--;
                break;
            }

            len--;
            taken++;
            if(len == 0 && (q = q->next)) {
                len = q->len;
                payload = q->payload;
            }
        }

        if(taken)
            tcp_recved(session->pcb, taken);

        if(q == NULL) {
            pbuf_free(session->packet.p);
            session->packet.p = NULL;
        } else {
            session->packet.q = q;
            session->packet.len = q->len - (payload - (uint8_t *)q->payload);
            session->packet.payload = payload;
        }
    }

    // 2. Process output stream

    if(tx_pending_len == 0 && (len = streamTxCount())) {

        int16_t c;

        while(len) {
            if((c = (uint8_t)streamTxGetC()) == SERIAL_NO_DATA)
                break;
            tx_pending_buf[tx_pending_len++] = (uint8_t)c;
            len--;
        }
    }

    if(tx_pending_len) {

        err_t err;

        len = tx_pending_len;

        do {
            if((err = tcp_write(session->pcb, tx_pending_buf, (u16_t)len, TCP_WRITE_FLAG_COPY)) == ERR_MEM)
                len = tcp_sndqueuelen(session->pcb) >= TCP_SND_QUEUELEN ? 1 : len / 2;
        } while(err == ERR_MEM && len > 1);

        if(err == ERR_OK) {
            if(tx_pending_len != len)
                memmove(tx_pending_buf, &tx_pending_buf[len], tx_pending_len - len);
            tx_pending_len -= len;
            tcp_output(session->pcb);
            session->lastSendTime = xTaskGetTickCount();
        }
    }
}

FLASHMEM void telnetd_poll (void)
{
    telnet_stream_handler(&streamSession);
}

FLASHMEM void telnetd_diag_emit (void (*write_fn)(const char *))
{
    char dbg[128];
    uint32_t idle_ms = streamSession.pcb ? (uint32_t)(hal.get_elapsed_ticks() - streamSession.lastRxTime) : 0U;
    uint32_t kc = 0U;
#if LWIP_TCP_KEEPALIVE
    if(streamSession.pcb)
        kc = streamSession.pcb->keep_cnt_sent;
#endif
    snprintf(dbg, sizeof(dbg),
             "[DIAG:TEL=con:%u,ll:%u,err:%lu,le:%d,idle:%lu,kc:%lu]" ASCII_EOL,
             streamSession.pcb ? 1U : 0U,
             telnet_server.link_lost ? 1U : 0U,
             (unsigned long)streamSession.errorCount,
             (int)streamSession.lastErr,
             (unsigned long)idle_ms,
             (unsigned long)kc);
    write_fn(dbg);
}

FLASHMEM void telnetd_close_connections (void)
{
    telnet_abort_session(&streamSession);
}

FLASHMEM void telnetd_stop (void)
{
    if(telnet_server.pcb != NULL) {
        telnet_abort_session(&streamSession);
        tcp_close(telnet_server.pcb);
        telnet_server.pcb = NULL;
    }
}

FLASHMEM bool telnetd_ensure_listening (uint16_t port)
{
    if(telnet_server.pcb != NULL && telnet_server.pcb->state == LISTEN)
        return true;

    if(telnet_server.pcb != NULL) {
        tcp_close(telnet_server.pcb);
        telnet_server.pcb = NULL;
    }

    struct tcp_pcb *pcb = tcp_new();
    if(pcb == NULL)
        return false;

#if LWIP_SO_REUSE
    ip_set_option(pcb, SOF_REUSEADDR);
#endif

    err_t err = tcp_bind(pcb, IP_ADDR_ANY, port);
    if(err != ERR_OK) {
        tcp_abort(pcb);
        return false;
    }

    struct tcp_pcb *lpcb = tcp_listen(pcb);
    if(lpcb == NULL) {
        tcp_close(pcb);
        return false;
    }

    telnet_server.port = port;
    telnet_server.pcb = lpcb;
    tcp_arg(telnet_server.pcb, &streamSession);
    tcp_accept(telnet_server.pcb, telnet_accept);

    return true;
}

FLASHMEM static void onNetworkEvent (const char *interface, network_status_t status)
{
    if(!status.flags.link_up) {
        telnet_server.link_lost = true;
        if(streamSession.pcb)
            telnet_abort_session(&streamSession);
    } else if(status.changed.link_up) {
        // Link Down -> Link Up: clear stale session state and guarantee listener is active.
        telnet_server.link_lost = false;
        if(streamSession.pcb)
            telnet_abort_session(&streamSession);
        if(telnet_server.port)
            telnetd_ensure_listening(telnet_server.port);
    }

    if(on_network_event)
        on_network_event(interface, status);
}

FLASHMEM bool telnetd_init (uint16_t port)
{
    if(rx_mux == NULL && (rx_mux = xSemaphoreCreateMutex()) == NULL)
        return false;

    if(on_network_event == NULL) {
        on_network_event = networking.event;
        networking.event = onNetworkEvent;
    }

    return telnetd_ensure_listening(port);
}

#endif //  TELNET_ENABLE
