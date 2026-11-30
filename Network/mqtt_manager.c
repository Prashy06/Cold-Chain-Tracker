#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

#include "sl_net.h"
#include "sl_net_dns.h"
#include "sl_constants.h"
#include "sl_si91x_mqtt_config.h"
#include "isrgrootx1.h"

// Socket includes
#include "socket.h"
#include "sl_si91x_socket_utility.h"
#include "sl_rsi_utility.h"
#include "sl_si91x_host_interface.h"
#include "sl_si91x_socket_constants.h"
#include "sl_si91x_core_utilities.h"
#include "sl_additional_status.h"

#include "mqtt_manager.h"
#include "cmsis_os2.h"
#include "FreeRTOS.h"
#include "event_groups.h"

/* ---------------------------------------------------------------------------
 * Diagnostic Result Types and Summary Tracking Structure
 * --------------------------------------------------------------------------- */
typedef enum {
    DIAG_NA = 0,
    DIAG_PASS,
    DIAG_FAIL
} diag_result_t;

typedef struct {
    diag_result_t mqtt_init;
    diag_result_t dns;
    diag_result_t dns_fallback;
    diag_result_t udp_rx_callback;
    diag_result_t tcp_socket;
    diag_result_t tcp_connect;
    diag_result_t tls_config;
    diag_result_t tls_handshake;
    diag_result_t mqtt_connect;
    diag_result_t connack;
    diag_result_t mqtt_publish;
    diag_result_t mqtt_disconnect;

    char last_mqtt_success[64];
    char last_mqtt_failure[64];
    char failed_function[64];
    int failed_return_code;
    int failed_errno;
    sl_status_t failed_fw_status;
    char failed_mqtt_state[32];
    int failed_sock_fd;
    int32_t failed_nwp_sock_id;
    int failed_sock_state;
} mqtt_diag_summary_t;

static mqtt_diag_summary_t s_diag = {
    .mqtt_init        = DIAG_NA,
    .dns              = DIAG_NA,
    .dns_fallback     = DIAG_NA,
    .udp_rx_callback  = DIAG_NA,
    .tcp_socket       = DIAG_NA,
    .tcp_connect      = DIAG_NA,
    .tls_config       = DIAG_NA,
    .tls_handshake    = DIAG_NA,
    .mqtt_connect     = DIAG_NA,
    .connack          = DIAG_NA,
    .mqtt_publish     = DIAG_NA,
    .mqtt_disconnect  = DIAG_NA,
    .last_mqtt_success = "NONE",
    .last_mqtt_failure = "NONE",
    .failed_function   = "NONE",
    .failed_return_code = 0,
    .failed_errno       = 0,
    .failed_fw_status   = SL_STATUS_OK,
    .failed_mqtt_state  = "NONE",
    .failed_sock_fd     = -1,
    .failed_nwp_sock_id = -1,
    .failed_sock_state  = -1
};

static uint8_t s_mqtt_retry_count = 0;
static bool publish_completed = false;
static mqtt_state_t mqtt_state = MQTT_STATE_DISCONNECTED;
static int mqtt_sock = -1;
static mqtt_command_handler_t command_handler = NULL;

void mqtt_manager_set_retry_count(uint8_t count)
{
    s_mqtt_retry_count = count;
}

void mqtt_diag_record_wifi(bool wifi_ok, bool ip_ok, const char *ip, const char *gw, const char *mask)
{
    (void)wifi_ok;
    (void)ip_ok;
    (void)ip;
    (void)gw;
    (void)mask;
}

static const char *pass_fail_str(diag_result_t res)
{
    switch (res) {
        case DIAG_PASS: return "PASS";
        case DIAG_FAIL: return "FAIL";
        case DIAG_NA:   return "N/A";
        default:        return "UNKNOWN";
    }
}

static const char *mqtt_state_to_str(mqtt_state_t state)
{
    switch (state) {
        case MQTT_STATE_DISCONNECTED: return "DISCONNECTED";
        case MQTT_STATE_CONNECTING:   return "CONNECTING";
        case MQTT_STATE_CONNECTED:    return "CONNECTED";
        case MQTT_STATE_ERROR:        return "ERROR";
        default:                      return "UNKNOWN";
    }
}

/* ---------------------------------------------------------------------------
 * MQTT 8 — State Machine Transition Tracker
 * --------------------------------------------------------------------------- */
static void set_mqtt_state(mqtt_state_t new_state, const char *reason)
{
    mqtt_state_t old_state = mqtt_state;
    mqtt_state = new_state;
    printf("[MqttState] %s -> %s\r\n", mqtt_state_to_str(old_state), mqtt_state_to_str(new_state));
    printf("Reason: %s\r\n", (reason != NULL) ? reason : "unspecified");
}

/* ---------------------------------------------------------------------------
 * UNIVERSAL MQTT ERROR DIAGNOSTIC
 * --------------------------------------------------------------------------- */
static void print_mqtt_error(const char *function, int ret, int err, int sock_fd, uint8_t retry_count)
{
    sl_status_t fw_status = sl_si91x_get_saved_firmware_status();
    sli_si91x_socket_t *si_sock = (sock_fd >= 0) ? sli_get_si91x_socket(sock_fd) : NULL;
    int32_t nwp_id = si_sock ? si_sock->id : -1;
    int sock_state = si_sock ? (int)si_sock->state : -1;

    printf("\r\n[MqttError]\r\n");
    printf("Function:        %s\r\n", function);
    printf("Return:          %d\r\n", ret);
    printf("Return HEX:      0x%X\r\n", (unsigned)ret);
    printf("errno:           %d\r\n", err);
    printf("Firmware status: 0x%04lX\r\n", (unsigned long)fw_status);
    printf("MQTT state:      %s\r\n", mqtt_state_to_str(mqtt_state));
    printf("Socket FD:       %d\r\n", sock_fd);
    printf("NWP socket ID:   %ld\r\n", (long)nwp_id);
    printf("Socket state:    %d\r\n", sock_state);
    printf("Retry count:     %u\r\n\r\n", (unsigned)retry_count);

    strncpy(s_diag.last_mqtt_failure, function, sizeof(s_diag.last_mqtt_failure) - 1);
    s_diag.last_mqtt_failure[sizeof(s_diag.last_mqtt_failure) - 1] = '\0';
    strncpy(s_diag.failed_function, function, sizeof(s_diag.failed_function) - 1);
    s_diag.failed_function[sizeof(s_diag.failed_function) - 1] = '\0';
    s_diag.failed_return_code = ret;
    s_diag.failed_errno = err;
    s_diag.failed_fw_status = fw_status;
    strncpy(s_diag.failed_mqtt_state, mqtt_state_to_str(mqtt_state), sizeof(s_diag.failed_mqtt_state) - 1);
    s_diag.failed_mqtt_state[sizeof(s_diag.failed_mqtt_state) - 1] = '\0';
    s_diag.failed_sock_fd = sock_fd;
    s_diag.failed_nwp_sock_id = nwp_id;
    s_diag.failed_sock_state = sock_state;
}

/* ---------------------------------------------------------------------------
 * FINAL MQTT-ONLY SUMMARY
 * --------------------------------------------------------------------------- */
void mqtt_diag_print_summary(void)
{
    printf("\r\n============================================================\r\n");
    printf("MQTT DIAGNOSTIC SUMMARY\r\n");
    printf("=======================\r\n\r\n");
    printf("MQTT INIT        : %s\r\n", pass_fail_str(s_diag.mqtt_init));
    printf("DNS              : %s\r\n", pass_fail_str(s_diag.dns));
    printf("DNS FALLBACK     : %s\r\n", pass_fail_str(s_diag.dns_fallback));
    printf("UDP RX CALLBACK  : %s\r\n", pass_fail_str(s_diag.udp_rx_callback));
    printf("TCP SOCKET       : %s\r\n", pass_fail_str(s_diag.tcp_socket));
    printf("TCP CONNECT      : %s\r\n", pass_fail_str(s_diag.tcp_connect));
    printf("TLS CONFIG       : %s\r\n", pass_fail_str(s_diag.tls_config));
    printf("TLS HANDSHAKE    : %s\r\n", pass_fail_str(s_diag.tls_handshake));
    printf("MQTT CONNECT     : %s\r\n", pass_fail_str(s_diag.mqtt_connect));
    printf("CONNACK          : %s\r\n", pass_fail_str(s_diag.connack));
    printf("MQTT PUBLISH     : %s\r\n", pass_fail_str(s_diag.mqtt_publish));
    printf("MQTT DISCONNECT  : %s\r\n", pass_fail_str(s_diag.mqtt_disconnect));
    printf("===========================\r\n\r\n");
    printf("LAST MQTT SUCCESS: %s\r\n", s_diag.last_mqtt_success);
    printf("LAST MQTT FAILURE: %s\r\n", s_diag.last_mqtt_failure);
    printf("FAILED FUNCTION:   %s\r\n", s_diag.failed_function);
    printf("RETURN CODE:       %d\r\n", s_diag.failed_return_code);
    printf("ERRNO:             %d\r\n", s_diag.failed_errno);
    printf("FIRMWARE STATUS:   0x%04lX\r\n", (unsigned long)s_diag.failed_fw_status);
    printf("MQTT STATE:        %s\r\n", s_diag.failed_mqtt_state);
    printf("SOCKET FD:         %d\r\n", s_diag.failed_sock_fd);
    printf("NWP SOCKET ID:     %ld\r\n", (long)s_diag.failed_nwp_sock_id);
    printf("SOCKET STATE:      %d\r\n", s_diag.failed_sock_state);
    printf("=============\r\n\r\n");
}

/* ---------------------------------------------------------------------------
 * Async UDP DNS Callback & Buffers
 * --------------------------------------------------------------------------- */
#define DNS_RX_BUF_SIZE 512
#define DNS_RX_DONE_BIT ((EventBits_t)(1U << 0))

static StaticEventGroup_t   s_dns_eg_storage;
static EventGroupHandle_t   s_dns_event_group  = NULL;
static uint8_t              s_dns_rx_buf[DNS_RX_BUF_SIZE];
static volatile uint32_t    s_dns_rx_len       = 0;

/* ---------------------------------------------------------------------------
 * MQTT 1 — Initialization
 * --------------------------------------------------------------------------- */
void mqtt_manager_init(void)
{
    uint32_t tick_start = (uint32_t)osKernelGetTickCount();
    printf("[MQTT 1: Init] START (tick=%lu)\r\n", (unsigned long)tick_start);
    printf("[MQTT 1: Init] Calling mqtt_manager_init(). Current MQTT state: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);

    set_mqtt_state(MQTT_STATE_DISCONNECTED, "mqtt_manager_init called");
    printf("[MQTT 1: Init] Initial MQTT state set to: %s\r\n", mqtt_state_to_str(mqtt_state));

    printf("[MQTT 1: Init] Socket descriptor before reset: %d\r\n", mqtt_sock);
    mqtt_sock = -1;
    printf("[MQTT 1: Init] Socket descriptor after reset: %d\r\n", mqtt_sock);

    publish_completed = false;
    printf("[MQTT 1: Init] publish_completed reset to false\r\n");

    memset(s_dns_rx_buf, 0, sizeof(s_dns_rx_buf));
    s_dns_rx_len = 0;
    printf("[MQTT 1: Init] Buffer initialization: DNS RX buffer cleared (size=%d bytes, ptr=%p)\r\n",
           DNS_RX_BUF_SIZE, (void *)s_dns_rx_buf);

    if (s_dns_event_group == NULL) {
        s_dns_event_group = xEventGroupCreateStatic(&s_dns_eg_storage);
        printf("[MQTT 1: Init] Event group creation: handle=%p, storage=%p, status=CREATED\r\n",
               (void *)s_dns_event_group, (void *)&s_dns_eg_storage);
    } else {
        printf("[MQTT 1: Init] Event group creation: handle=%p, storage=%p, status=ALREADY_INITIALIZED\r\n",
               (void *)s_dns_event_group, (void *)&s_dns_eg_storage);
    }

    printf("[MQTT 1: Init] Client structure initialization:\r\n");
    printf("  -> Client ID:  \"%s\"\r\n", MQTT_CLIENT_ID);
    printf("  -> Username:   \"%s\"\r\n", MQTT_USERNAME);
    printf("  -> Broker:     \"%s:%d\"\r\n", MQTT_BROKER_HOST, MQTT_BROKER_PORT);
    printf("  -> TLS Port:   %d\r\n", MQTT_BROKER_PORT);

    s_diag.mqtt_init = DIAG_PASS;
    strncpy(s_diag.last_mqtt_success, "MQTT Initialization", sizeof(s_diag.last_mqtt_success) - 1);
    s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';

    printf("[MQTT 1: Init] Return status: SUCCESS (0x0)\r\n");
    printf("[MQTT 1: Init] State after init: %s (tick=%lu)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned long)osKernelGetTickCount());
    printf("[MQTT 1: Init] END (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
}

bool mqtt_manager_is_connected(void)
{
    return (mqtt_state == MQTT_STATE_CONNECTED);
}

bool mqtt_manager_has_published(void)
{
    return publish_completed;
}

void mqtt_manager_clear_published(void)
{
    publish_completed = false;
}

mqtt_state_t mqtt_manager_get_state(void)
{
    return mqtt_state;
}

void mqtt_manager_set_command_handler(mqtt_command_handler_t handler)
{
    command_handler = handler;
}

/* ---------------------------------------------------------------------------
 * MQTT 9 — MQTT Disconnect
 * --------------------------------------------------------------------------- */
void mqtt_manager_disconnect(void)
{
    uint32_t tick_start = (uint32_t)osKernelGetTickCount();
    printf("[MQTT 9: Disconnect] START (tick=%lu)\r\n", (unsigned long)tick_start);
    printf("[MQTT State Check] State before disconnect: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);
    printf("[MQTT 9: Disconnect] socket FD: %d\r\n", mqtt_sock);

    if (mqtt_sock >= 0 && mqtt_state == MQTT_STATE_CONNECTED) {
        uint8_t disc_pkt[2] = { 0xE0, 0x00 };
        printf("[MQTT 9: Disconnect] Generating MQTT DISCONNECT packet: 0xE0 0x00 (2 bytes)\r\n");
        int disc_send = send(mqtt_sock, disc_pkt, 2, 0);
        printf("[MQTT 9: Disconnect] send(DISCONNECT) result: returned=%d bytes, errno=%d\r\n",
               disc_send, errno);
    } else {
        printf("[MQTT 9: Disconnect] MQTT DISCONNECT packet omitted (socket=%d, state=%s)\r\n",
               mqtt_sock, mqtt_state_to_str(mqtt_state));
    }

    printf("[MQTT 9: Disconnect] socket close START: host_fd=%d\r\n", mqtt_sock);
    int close_ret = 0;
    if (mqtt_sock >= 0) {
        close_ret = close(mqtt_sock);
        mqtt_sock = -1;
    }
    printf("[MQTT 9: Disconnect] socket close RESULT: ret=%d, host_fd=-1, errno=%d\r\n",
           close_ret, errno);

    set_mqtt_state(MQTT_STATE_DISCONNECTED, "mqtt_manager_disconnect completed");
    s_diag.mqtt_disconnect = DIAG_PASS;
    strncpy(s_diag.last_mqtt_success, "MQTT Disconnect", sizeof(s_diag.last_mqtt_success) - 1);
    s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';

    printf("[MQTT 9: Disconnect] final MQTT state: %s\r\n", mqtt_state_to_str(mqtt_state));
    printf("[MQTT State Check] State after disconnect: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);
    printf("[MQTT 9: Disconnect] END (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
}

/* ---------------------------------------------------------------------------
 * MQTT 5 — MQTT CONNECT Packet Construction & MQTT 6 Transmission
 * --------------------------------------------------------------------------- */
static int send_mqtt_connect(int sock)
{
    uint32_t tick_start = (uint32_t)osKernelGetTickCount();
    printf("[MQTT 5: CONNECT Packet] START: Constructing MQTT CONNECT packet (tick=%lu)\r\n",
           (unsigned long)tick_start);

    uint8_t pkt[256];
    int idx = 0;

    /* Fixed header: CONNECT packet type (0x10) */
    pkt[idx++] = 0x10;

    /* Unique client ID per wake: prevents duplicate-session rejection */
    char unique_id[32];
    uint32_t tick = (uint32_t)osKernelGetTickCount() & 0xFFFFF;
    snprintf(unique_id, sizeof(unique_id), "%s_%05lX", MQTT_CLIENT_ID, (unsigned long)tick);
    int clen = (int)strlen(unique_id);

#if MQTT_SEND_CREDENTIALS
    int ulen = (int)strlen(MQTT_USERNAME);
    int plen = (int)strlen(MQTT_PASSWORD);
    /* remaining = variable header(10) + ClientID(2+clen) + User(2+ulen) + Pass(2+plen) */
    int remaining_len = 10 + (2 + clen) + (2 + ulen) + (2 + plen);
    uint8_t connect_flags = 0xC2; /* Username | Password | CleanSession */
#else
    /* remaining = variable header(10) + ClientID(2+clen) only */
    int remaining_len = 10 + (2 + clen);
    uint8_t connect_flags = 0x02; /* CleanSession only */
#endif

    /* Encode remaining length (Variable Byte Integer) */
    int rem_copy = remaining_len;
    do {
        uint8_t encoded_byte = (uint8_t)(rem_copy % 128);
        rem_copy /= 128;
        if (rem_copy > 0) encoded_byte |= 128;
        pkt[idx++] = encoded_byte;
    } while (rem_copy > 0);

    /* Variable header: protocol name "MQTT", level 4, flags, keep-alive 60s */
    pkt[idx++] = 0x00; pkt[idx++] = 0x04;
    pkt[idx++] = 'M'; pkt[idx++] = 'Q'; pkt[idx++] = 'T'; pkt[idx++] = 'T';
    pkt[idx++] = 0x04;           /* MQTT 3.1.1 */
    pkt[idx++] = connect_flags;
    pkt[idx++] = 0x00; pkt[idx++] = 0x3C; /* Keep-alive = 60 s */

    /* Payload: Client ID */
    pkt[idx++] = (uint8_t)((clen >> 8) & 0xFF);
    pkt[idx++] = (uint8_t)(clen & 0xFF);
    memcpy(&pkt[idx], unique_id, clen); idx += clen;

#if MQTT_SEND_CREDENTIALS
    /* Payload: Username */
    pkt[idx++] = (uint8_t)((ulen >> 8) & 0xFF);
    pkt[idx++] = (uint8_t)(ulen & 0xFF);
    memcpy(&pkt[idx], MQTT_USERNAME, ulen); idx += ulen;

    /* Payload: Password */
    pkt[idx++] = (uint8_t)((plen >> 8) & 0xFF);
    pkt[idx++] = (uint8_t)(plen & 0xFF);
    memcpy(&pkt[idx], MQTT_PASSWORD, plen); idx += plen;
#endif

    printf("[MQTT 5: CONNECT Packet] MQTT protocol version: 3.1.1 (level 4)\r\n");
    printf("[MQTT 5: CONNECT Packet] CONNECT flags: 0x%02X\r\n", connect_flags);
    printf("[MQTT 5: CONNECT Packet] clean-session setting: %s\r\n", (connect_flags & 0x02) ? "ENABLED (1)" : "DISABLED (0)");
    printf("[MQTT 5: CONNECT Packet] keepalive: 60 s\r\n");
    printf("[MQTT 5: CONNECT Packet] client ID: \"%s\", length=%d bytes\r\n", unique_id, clen);
    printf("[MQTT 5: CONNECT Packet] username: %s\r\n", (connect_flags & 0x80) ? "PRESENT (length configured)" : "NOT PRESENT");
    printf("[MQTT 5: CONNECT Packet] password: %s\r\n", (connect_flags & 0x40) ? "PRESENT ([REDACTED])" : "NOT PRESENT");
    printf("[MQTT 5: CONNECT Packet] variable header length: 10 bytes\r\n");
    printf("[MQTT 5: CONNECT Packet] payload length: %d bytes\r\n", remaining_len - 10);
    printf("[MQTT 5: CONNECT Packet] total packet length: %d bytes\r\n", idx);
    printf("[MQTT 5: CONNECT Packet] packet construction result: SUCCESS\r\n");
    printf("[MQTT 5: CONNECT Packet] first packet bytes in HEX: ");
    int hex_limit = (idx > 16) ? 16 : idx;
    for (int i = 0; i < hex_limit; i++) {
        printf("0x%02X ", pkt[i]);
    }
    printf("\r\n");
    printf("[MQTT 5: CONNECT Packet] END (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());

    /* ── MQTT 6: Transmission ── */
    printf("[MQTT 6: CONNECT Tx] send START: requested=%d bytes (tick=%lu)\r\n",
           idx, (unsigned long)osKernelGetTickCount());
    int send_ret = send(sock, pkt, idx, 0);
    sl_status_t fw_status = sl_si91x_get_saved_firmware_status();
    printf("[MQTT 6: CONNECT Tx] send RESULT: requested=%d, returned=%d bytes, errno=%d, firmware status=0x%04lX (tick=%lu)\r\n",
           idx, send_ret, errno, (unsigned long)fw_status, (unsigned long)osKernelGetTickCount());

    if (send_ret < 0) {
        print_mqtt_error("send(CONNECT)", send_ret, errno, sock, s_mqtt_retry_count);
        return send_ret;
    }
    if (send_ret < idx) {
        printf("[MQTT 6: CONNECT Tx] partial send: sent=%d, remaining=%d bytes\r\n",
               send_ret, idx - send_ret);
    }
    printf("[MQTT 6: CONNECT Tx] remaining bytes: %d, retry if any: 0\r\n", (send_ret == idx) ? 0 : (idx - send_ret));
    return send_ret;
}

/* ---------------------------------------------------------------------------
 * MQTT 2 — DNS RX Callback & Manual UDP DNS Fallback
 * --------------------------------------------------------------------------- */
static void dns_rx_callback(uint32_t socket,
                             uint8_t *buffer,
                             uint32_t length,
                             const sl_si91x_socket_metadata_t *metadata)
{
    uint32_t tick_cb = (uint32_t)osKernelGetTickCount();
    printf("\r\n[MQTT 2: DNS Fallback] RX event: socket ID %lu, length=%lu bytes (tick=%lu)\r\n",
           (unsigned long)socket, (unsigned long)length, (unsigned long)tick_cb);
    printf("[MQTT 2: DNS Fallback] received socket ID: %lu, meta_socket_id=%u, meta_dest_port=%u\r\n",
           (unsigned long)socket,
           metadata ? (unsigned)metadata->socket_id : 0u,
           metadata ? (unsigned)metadata->dest_port : 0u);

    sli_si91x_socket_t *lookup_sock = sli_get_si91x_socket((int)socket);
    printf("[MQTT 2: DNS Fallback] socket lookup result: host_fd=%d, struct_ptr=%p, cb=%p\r\n",
           (int)socket, (void *)lookup_sock,
           (void *)(lookup_sock ? lookup_sock->recv_data_callback : NULL));

    printf("[MQTT 2: DNS Fallback] rx_data_queue removal: packet delivered from queue to callback\r\n");
    printf("[MQTT 2: DNS Fallback] callback invocation START (len=%lu)\r\n", (unsigned long)length);

    uint32_t copy_len = (length > DNS_RX_BUF_SIZE) ? DNS_RX_BUF_SIZE : length;
    memcpy(s_dns_rx_buf, buffer, copy_len);
    s_dns_rx_len = copy_len;
    printf("[MQTT 2: DNS Fallback] %lu bytes copied to s_dns_rx_buf\r\n", (unsigned long)copy_len);

    printf("[MQTT 2: DNS Fallback] EventGroup signal START: setting bit 0x%02X\r\n", (unsigned)DNS_RX_DONE_BIT);
    if (xPortIsInsideInterrupt()) {
        BaseType_t higher_priority_woken = pdFALSE;
        xEventGroupSetBitsFromISR(s_dns_event_group, DNS_RX_DONE_BIT,
                                  &higher_priority_woken);
        portYIELD_FROM_ISR(higher_priority_woken);
    } else {
        xEventGroupSetBits(s_dns_event_group, DNS_RX_DONE_BIT);
    }
    printf("[MQTT 2: DNS Fallback] EventGroup signal RESULT: bit set\r\n");
    printf("[MQTT 2: DNS Fallback] callback return (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
}

static bool manual_dns_resolve(const char *hostname, sl_ip_address_t *out_ip)
{
    uint32_t tick_start = (uint32_t)osKernelGetTickCount();
    printf("[MQTT 2: DNS Fallback] START: Manual UDP DNS Query (tick=%lu)\r\n", (unsigned long)tick_start);
    printf("[MQTT State Check] Current state before manual DNS: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);
    printf("[MQTT 2: DNS Fallback] exact HiveMQ hostname: \"%s\"\r\n", hostname);
    printf("[MQTT 2: DNS Fallback] hostname length: %u bytes\r\n", (unsigned)strlen(hostname));
    printf("[MQTT 2: DNS Fallback] destination IP/port: 8.8.8.8:53\r\n");

    if (s_dns_event_group == NULL) {
        s_dns_event_group = xEventGroupCreateStatic(&s_dns_eg_storage);
    }
    xEventGroupClearBits(s_dns_event_group, DNS_RX_DONE_BIT);
    s_dns_rx_len = 0;

    /* UDP socket creation START / RESULT */
    printf("[MQTT 2: DNS Fallback] UDP socket creation START: family=AF_INET(2), type=SOCK_DGRAM(2), proto=IPPROTO_UDP(17), cb=%p\r\n",
           (void *)dns_rx_callback);
    int sock = sli_si91x_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, dns_rx_callback);
    printf("[MQTT 2: DNS Fallback] UDP socket creation RESULT: host_fd=%d, errno=%d (tick=%lu)\r\n",
           sock, errno, (unsigned long)osKernelGetTickCount());

    if (sock < 0) {
        print_mqtt_error("sli_si91x_socket(UDP)", sock, errno, -1, s_mqtt_retry_count);
        s_diag.dns_fallback = DIAG_FAIL;
        return false;
    }

    sli_si91x_socket_t *si_sock = sli_get_si91x_socket(sock);
    printf("[MQTT 2: DNS Fallback] host FD: %d\r\n", sock);
    printf("[MQTT 2: DNS Fallback] host socket structure: %p\r\n", (void *)si_sock);
    printf("[MQTT 2: DNS Fallback] callback pointer: %p\r\n", (void *)(si_sock ? si_sock->recv_data_callback : NULL));
    printf("[MQTT 2: DNS Fallback] initial socket state: %d\r\n", (int)(si_sock ? si_sock->state : -1));
    printf("[MQTT 2: DNS Fallback] NWP socket ID: %ld\r\n", (long)(si_sock ? si_sock->id : -1));
    printf("[MQTT 2: DNS Fallback] local port: %u\r\n", (unsigned)(si_sock ? si_sock->local_address.sin6_port : 0));
    printf("[MQTT 2: DNS Fallback] destination IP/port: 8.8.8.8:53\r\n");

    /* Destination address */
    struct sockaddr_in dns_server;
    memset(&dns_server, 0, sizeof(dns_server));
    dns_server.sin_family = AF_INET;
    dns_server.sin_port   = htons(53);
    uint8_t dns_ip[4]     = {8, 8, 8, 8};
    memcpy(&dns_server.sin_addr.s_addr, dns_ip, 4);

    /* DNS packet creation */
    printf("[MQTT 2: DNS Fallback] DNS packet creation START\r\n");
    uint8_t query[256];
    memset(query, 0, sizeof(query));
    query[0] = 0xAA; query[1] = 0xAA;   // TxID = 0xAAAA
    query[2] = 0x01; query[3] = 0x00;   // Flags: standard query, RD=1
    query[4] = 0x00; query[5] = 0x01;   // QDCOUNT = 1

    int q_idx = 12;
    const char *lp = hostname;
    while (*lp) {
        const char *dot = strchr(lp, '.');
        if (!dot) dot = lp + strlen(lp);
        int label_len = (int)(dot - lp);
        if (q_idx + label_len + 1 >= (int)sizeof(query) - 5) {
            printf("[MQTT 2: DNS Fallback] ERROR: Hostname too long for buffer\r\n");
            print_mqtt_error("manual_dns_resolve(hostname_too_long)", -1, ENAMETOOLONG, sock, s_mqtt_retry_count);
            s_diag.dns_fallback = DIAG_FAIL;
            close(sock);
            return false;
        }
        query[q_idx++] = (uint8_t)label_len;
        memcpy(&query[q_idx], lp, (size_t)label_len);
        q_idx += label_len;
        if (*dot == '.') lp = dot + 1;
        else break;
    }
    query[q_idx++] = 0x00;
    query[q_idx++] = 0x00; query[q_idx++] = 0x01;  // QTYPE  = A
    query[q_idx++] = 0x00; query[q_idx++] = 0x01;  // QCLASS = IN

    printf("[MQTT 2: DNS Fallback] DNS packet creation RESULT: TxID=0xAAAA, QDCOUNT=1, packet length=%d bytes\r\n", q_idx);

    /* sendto START / RESULT */
    printf("[MQTT 2: DNS Fallback] sendto START: requested=%d bytes to 8.8.8.8:53 (tick=%lu)\r\n",
           q_idx, (unsigned long)osKernelGetTickCount());
    int send_ret = sendto(sock, query, (size_t)q_idx, 0,
                          (struct sockaddr *)&dns_server,
                          (socklen_t)sizeof(dns_server));
    printf("[MQTT 2: DNS Fallback] sendto RESULT: bytes requested=%d, bytes sent=%d, errno=%d (tick=%lu)\r\n",
           q_idx, send_ret, errno, (unsigned long)osKernelGetTickCount());

    if (send_ret < 0) {
        print_mqtt_error("sendto(8.8.8.8:53)", send_ret, errno, sock, s_mqtt_retry_count);
        s_diag.dns_fallback = DIAG_FAIL;
        close(sock);
        return false;
    }

    printf("[MQTT 2: DNS Fallback] NWP socket ID after sendto: %ld\r\n", (long)(si_sock ? si_sock->id : -1));
    printf("[MQTT 2: DNS Fallback] socket state after sendto: %d\r\n", (int)(si_sock ? si_sock->state : -1));
    printf("[MQTT 2: DNS Fallback] local port after sendto: %u\r\n", (unsigned)(si_sock ? si_sock->local_address.sin6_port : 0));

    /* RX wait START */
    printf("[MQTT 2: DNS Fallback] RX wait START: waiting up to 5000 ms for EventGroup signal (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());
    EventBits_t bits = 0;
    for (int interval = 0; interval < 10; interval++) {
        bits = xEventGroupWaitBits(s_dns_event_group,
                                   DNS_RX_DONE_BIT,
                                   pdTRUE,   /* clear on exit */
                                   pdFALSE,  /* any bit */
                                   pdMS_TO_TICKS(500));
        if (bits & DNS_RX_DONE_BIT) {
            break;
        }
        printf("[MQTT 2: DNS Fallback] Timeout/poll interval %d ms: waiting... rx_queue_has_data=%lu, sock_id=%ld, sock_state=%d\r\n",
               (interval + 1) * 500,
               (unsigned long)(si_sock ? sli_si91x_host_queue_status(&si_sock->rx_data_queue) : 0),
               (long)(si_sock ? si_sock->id : -1),
               (int)(si_sock ? si_sock->state : -1));
    }

    close(sock);

    printf("[MQTT 2: DNS Fallback] EventGroup wait result: 0x%08lX (tick=%lu)\r\n",
           (unsigned long)bits, (unsigned long)osKernelGetTickCount());

    if (!(bits & DNS_RX_DONE_BIT)) {
        printf("[MQTT 2: DNS Fallback] EventGroup wait timed out: no RX callback fired within 5000 ms\r\n");
        print_mqtt_error("manual_dns_resolve(wait_timeout)", -1, ETIMEDOUT, sock, s_mqtt_retry_count);
        s_diag.dns_fallback = DIAG_FAIL;
        s_diag.udp_rx_callback = DIAG_FAIL;
        return false;
    }

    s_diag.udp_rx_callback = DIAG_PASS;
    uint32_t r = s_dns_rx_len;
    printf("[MQTT 2: DNS Fallback] received DNS packet length: %lu bytes\r\n", (unsigned long)r);

    if (r < 12) {
        print_mqtt_error("manual_dns_resolve(packet_too_small)", -1, 0, sock, s_mqtt_retry_count);
        s_diag.dns_fallback = DIAG_FAIL;
        return false;
    }

    uint8_t *resp = s_dns_rx_buf;
    uint16_t resp_txid = (uint16_t)((resp[0] << 8) | resp[1]);
    int qdcount = (resp[4] << 8) | resp[5];
    int ancount = (resp[6] << 8) | resp[7];
    printf("[MQTT 2: DNS Fallback] DNS transaction ID: 0x%04X (expected 0xAAAA)\r\n", resp_txid);
    printf("[MQTT 2: DNS Fallback] answer count: %d, QDCOUNT=%d\r\n", ancount, qdcount);

    if (resp_txid != 0xAAAA) {
        printf("[MQTT 2: DNS Fallback] ERROR: Transaction ID mismatch\r\n");
        print_mqtt_error("manual_dns_resolve(txid_mismatch)", -1, 0, sock, s_mqtt_retry_count);
        s_diag.dns_fallback = DIAG_FAIL;
        return false;
    }
    if (ancount <= 0) {
        printf("[MQTT 2: DNS Fallback] ERROR: Answer count is 0\r\n");
        print_mqtt_error("manual_dns_resolve(zero_answers)", -1, 0, sock, s_mqtt_retry_count);
        s_diag.dns_fallback = DIAG_FAIL;
        return false;
    }

    int idx = 12;
    for (int i = 0; i < qdcount && idx < (int)r; i++) {
        bool was_ptr = false;
        while (idx < (int)r && resp[idx] != 0) {
            if ((resp[idx] & 0xC0) == 0xC0) { idx += 2; was_ptr = true; break; }
            idx += resp[idx] + 1;
        }
        if (!was_ptr && idx < (int)r && resp[idx] == 0) idx++;
        idx += 4;
    }

    for (int i = 0; i < ancount && idx < (int)r; i++) {
        bool was_ptr = false;
        while (idx < (int)r && resp[idx] != 0) {
            if ((resp[idx] & 0xC0) == 0xC0) { idx += 2; was_ptr = true; break; }
            idx += resp[idx] + 1;
        }
        if (!was_ptr && idx < (int)r && resp[idx] == 0) idx++;

        if (idx + 10 > (int)r) break;

        int rr_type  = (resp[idx]     << 8) | resp[idx + 1];
        int rr_class = (resp[idx + 2] << 8) | resp[idx + 3];
        int rdlen    = (resp[idx + 8] << 8) | resp[idx + 9];
        idx += 10;

        printf("[MQTT 2: DNS Fallback] Record %d: record type=%d (1=A), class=%d, rdlen=%d\r\n",
               i + 1, rr_type, rr_class, rdlen);

        if (rr_type == 1 && rr_class == 1 && rdlen == 4 && idx + 4 <= (int)r) {
            out_ip->type = SL_IPV4;
            memcpy(out_ip->ip.v4.bytes, &resp[idx], 4);
            printf("[MQTT 2: DNS Fallback] resolved IP: %u.%u.%u.%u\r\n",
                   out_ip->ip.v4.bytes[0], out_ip->ip.v4.bytes[1],
                   out_ip->ip.v4.bytes[2], out_ip->ip.v4.bytes[3]);
            printf("[MQTT 2: DNS Fallback] final DNS result: SUCCESS (tick=%lu)\r\n",
                   (unsigned long)osKernelGetTickCount());
            s_diag.dns_fallback = DIAG_PASS;
            strncpy(s_diag.last_mqtt_success, "Manual DNS Fallback", sizeof(s_diag.last_mqtt_success) - 1);
            s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';
            return true;
        }
        idx += rdlen;
    }

    printf("[MQTT 2: DNS Fallback] final DNS result: FAILED (no A record found)\r\n");
    print_mqtt_error("manual_dns_resolve(no_A_record)", -1, 0, sock, s_mqtt_retry_count);
    s_diag.dns_fallback = DIAG_FAIL;
    return false;
}

/* ---------------------------------------------------------------------------
 * mqtt_manager_connect
 * Orchestrates MQTT 2 (DNS), MQTT 3 (TCP), MQTT 4 (TLS), MQTT 6 (CONNACK)
 * --------------------------------------------------------------------------- */
bool mqtt_manager_connect(void)
{
    printf("[MQTT State Check] Current state before connect: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);

    if (mqtt_state == MQTT_STATE_CONNECTING) {
        printf("[MQTT State Check] Connection attempt already in progress\r\n");
        return false;
    }
    else if (mqtt_state == MQTT_STATE_CONNECTED) {
        printf("[MQTT State Check] Already connected to MQTT broker\r\n");
        return true;
    }
    else if (mqtt_state == MQTT_STATE_ERROR) {
        printf("[MQTT State Check] Cannot connect while in ERROR state without disconnect\r\n");
        return false;
    }

    set_mqtt_state(MQTT_STATE_CONNECTING, "Starting MQTT connection pipeline");
    printf("[MQTT State Check] Current state after transition: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);

    /* ── MQTT 2 — DNS ── */
    printf("[MQTT 2: DNS] START: Resolving MQTT broker hostname (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());
    printf("[MQTT 2: DNS] exact HiveMQ hostname: \"%s\"\r\n", MQTT_BROKER_HOST);
    printf("[MQTT 2: DNS] hostname length: %u bytes\r\n", (unsigned)strlen(MQTT_BROKER_HOST));

    sl_ip_address_t ip_address = {0};
    printf("[MQTT 2: DNS] standard sl_net_dns_resolve_hostname() START (timeout=10000 ms) (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());
    sl_status_t status = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
    printf("[MQTT 2: DNS] standard sl_net_dns_resolve_hostname() RESULT: status=0x%04lX (%ld) (tick=%lu)\r\n",
           (unsigned long)status, (long)status, (unsigned long)osKernelGetTickCount());

    if (status == SL_STATUS_OK) {
        s_diag.dns = DIAG_PASS;
        s_diag.dns_fallback = DIAG_NA;
        s_diag.udp_rx_callback = DIAG_NA;
        strncpy(s_diag.last_mqtt_success, "Standard DNS Resolution", sizeof(s_diag.last_mqtt_success) - 1);
        s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';
        printf("[MQTT 2: DNS] resolved IP: %u.%u.%u.%u\r\n",
               ip_address.ip.v4.bytes[0], ip_address.ip.v4.bytes[1],
               ip_address.ip.v4.bytes[2], ip_address.ip.v4.bytes[3]);
        printf("[MQTT 2: DNS] RESULT: SUCCESS (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
    } else {
        s_diag.dns = DIAG_FAIL;
        print_mqtt_error("sl_net_dns_resolve_hostname", (int)status, errno, -1, s_mqtt_retry_count);
        printf("[MQTT 2: DNS] returned status/error: 0x%04lX (%ld)\r\n", (unsigned long)status, (long)status);
        printf("[MQTT 2: DNS] Standard DNS failed. Triggering manual DNS fallback...\r\n");

        if (manual_dns_resolve(MQTT_BROKER_HOST, &ip_address)) {
            status = SL_STATUS_OK;
            printf("[MQTT 2: DNS] Manual DNS fallback succeeded! Resolved IP = %u.%u.%u.%u\r\n",
                   ip_address.ip.v4.bytes[0], ip_address.ip.v4.bytes[1],
                   ip_address.ip.v4.bytes[2], ip_address.ip.v4.bytes[3]);
        } else {
            printf("[MQTT 2: DNS] Manual DNS fallback also failed\r\n");
            set_mqtt_state(MQTT_STATE_ERROR, "Both standard DNS and manual DNS fallback failed");
            mqtt_diag_print_summary();
            return false;
        }
    }

    /* ── MQTT 3 — TCP Socket ── */
    printf("[MQTT 3: TCP Socket] START: Creating TCP socket (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());
    printf("[MQTT 3: TCP Socket] socket() START: family=AF_INET(2), type=SOCK_STREAM(1), protocol=IPPROTO_TCP(6)\r\n");
    mqtt_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    printf("[MQTT 3: TCP Socket] socket() RESULT: host_fd=%d, errno=%d (tick=%lu)\r\n",
           mqtt_sock, errno, (unsigned long)osKernelGetTickCount());

    if (mqtt_sock < 0) {
        print_mqtt_error("socket(TCP)", mqtt_sock, errno, -1, s_mqtt_retry_count);
        s_diag.tcp_socket = DIAG_FAIL;
        set_mqtt_state(MQTT_STATE_ERROR, "socket() call failed");
        mqtt_diag_print_summary();
        return false;
    }
    s_diag.tcp_socket = DIAG_PASS;
    strncpy(s_diag.last_mqtt_success, "TCP Socket Created", sizeof(s_diag.last_mqtt_success) - 1);
    s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';

    sli_si91x_socket_t *si_sock = sli_get_si91x_socket(mqtt_sock);
    printf("[MQTT 3: TCP Socket] socket FD: %d\r\n", mqtt_sock);
    printf("[MQTT 3: TCP Socket] host socket ID: %d\r\n", mqtt_sock);
    printf("[MQTT 3: TCP Socket] NWP socket ID: %ld\r\n", (long)(si_sock ? si_sock->id : -1));
    printf("[MQTT 3: TCP Socket] socket state: %d\r\n", (int)(si_sock ? si_sock->state : -1));
    printf("[MQTT 3: TCP Socket] socket type: SOCK_STREAM (1)\r\n");
    printf("[MQTT 3: TCP Socket] socket protocol: IPPROTO_TCP (6)\r\n");
    printf("[MQTT 3: TCP Socket] destination IP: %u.%u.%u.%u\r\n",
           ip_address.ip.v4.bytes[0], ip_address.ip.v4.bytes[1],
           ip_address.ip.v4.bytes[2], ip_address.ip.v4.bytes[3]);
    printf("[MQTT 3: TCP Socket] destination port: %d (8883)\r\n", MQTT_BROKER_PORT);

    /* ── MQTT 4 — TLS ── */
    printf("[MQTT 4: TLS] START: Configuring TLS operations (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());

    /* 1. CA Credential Registration */
    printf("[MQTT 4: TLS] CA credential registration START (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());
    printf("[MQTT 4: TLS] credential ID/slot: 0 (SL_NET_TLS_SERVER_CREDENTIAL_ID(0))\r\n");
    printf("[MQTT 4: TLS] certificate length: %u bytes\r\n", (unsigned)(sizeof(isrg_root_x1) - 1u));
    status = sl_net_set_credential(
        SL_NET_TLS_SERVER_CREDENTIAL_ID(0),
        SL_NET_SIGNING_CERTIFICATE,
        isrg_root_x1,
        sizeof(isrg_root_x1) - 1u
    );
    printf("[MQTT 4: TLS] credential result: status=0x%04lX (%ld) (tick=%lu)\r\n",
           (unsigned long)status, (long)status, (unsigned long)osKernelGetTickCount());

    if (status != SL_STATUS_OK) {
        print_mqtt_error("sl_net_set_credential", (int)status, errno, mqtt_sock, s_mqtt_retry_count);
        s_diag.tls_config = DIAG_FAIL;
        close(mqtt_sock);
        mqtt_sock = -1;
        set_mqtt_state(MQTT_STATE_ERROR, "CA credential registration failed");
        mqtt_diag_print_summary();
        return false;
    }
    printf("[MQTT 4: TLS] CA credential registered successfully in NWP credential store\r\n");

    /* 2. TCP_ULP Configuration */
    const char *tls_1_2 = TLS_1_2;
    printf("[MQTT 4: TLS] TCP_ULP configuration START: option=TCP_ULP, value=\"%s\", len=%u\r\n",
           tls_1_2, (unsigned)sizeof(TLS_1_2));
    int ulp_ret = setsockopt(mqtt_sock, SOL_SOCKET, TCP_ULP, tls_1_2, sizeof(TLS_1_2));
    printf("[MQTT 4: TLS] TCP_ULP configuration RESULT: ret=%d, errno=%d (tick=%lu)\r\n",
           ulp_ret, errno, (unsigned long)osKernelGetTickCount());

    if (ulp_ret < 0) {
        print_mqtt_error("setsockopt(TCP_ULP)", ulp_ret, errno, mqtt_sock, s_mqtt_retry_count);
        s_diag.tls_config = DIAG_FAIL;
        close(mqtt_sock);
        mqtt_sock = -1;
        set_mqtt_state(MQTT_STATE_ERROR, "setsockopt TCP_ULP failed");
        mqtt_diag_print_summary();
        return false;
    }
    printf("[MQTT 4: TLS] TLS 1.2 configuration: ENABLED on socket %d\r\n", mqtt_sock);
    s_diag.tls_config = DIAG_PASS;
    strncpy(s_diag.last_mqtt_success, "TLS Configuration (ULP)", sizeof(s_diag.last_mqtt_success) - 1);
    s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';

    /* 3. SNI Configuration */
    const char *sni_host = MQTT_BROKER_HOST;
    uint16_t    sni_len  = (uint16_t)strlen(sni_host);
    uint8_t sni_buf[4 + 64];
    sl_si91x_socket_type_length_value_t *sni =
        (sl_si91x_socket_type_length_value_t *)sni_buf;
    sni->type   = SL_SI91X_TLS_EXTENSION_SNI_TYPE;
    sni->length = sni_len;
    memcpy(sni->value, sni_host, sni_len);
    printf("[MQTT 4: TLS] SNI configuration START: option=SL_SO_TLS_SNI(0x1028), SNI hostname=\"%s\", len=%u\r\n",
           sni_host, (unsigned)sni_len);
    int sni_ret = setsockopt(mqtt_sock, SOL_SOCKET, SL_SO_TLS_SNI,
                            sni_buf, (socklen_t)(4u + sni_len));
    printf("[MQTT 4: TLS] SNI configuration RESULT: ret=%d, errno=%d\r\n", sni_ret, errno);

    /* 4. Timeout Configuration */
    sl_si91x_time_value tv = { .tv_sec = 15, .tv_usec = 0 };
    printf("[MQTT 4: TLS] TLS timeout configuration START: SO_RCVTIMEO tv_sec=15, tv_usec=0\r\n");
    int to_ret = setsockopt(mqtt_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    printf("[MQTT 4: TLS] TLS timeout configuration RESULT: ret=%d, errno=%d\r\n", to_ret, errno);

    /* 5. Connect & Handshake */
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons(MQTT_BROKER_PORT);
    memcpy(&server_addr.sin_addr.s_addr, ip_address.ip.v4.bytes, 4);

    printf("[MQTT 3: TCP Socket] connect() START: dest=%s:%d (%u.%u.%u.%u:%d) (tick=%lu)\r\n",
           MQTT_BROKER_HOST, MQTT_BROKER_PORT,
           ip_address.ip.v4.bytes[0], ip_address.ip.v4.bytes[1],
           ip_address.ip.v4.bytes[2], ip_address.ip.v4.bytes[3], MQTT_BROKER_PORT,
           (unsigned long)osKernelGetTickCount());
    printf("[MQTT 4: TLS] TLS connect/handshake START (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());

    int conn_ret = connect(mqtt_sock, (struct sockaddr *)&server_addr, sizeof(server_addr));
    sl_status_t fw_status = sl_si91x_get_saved_firmware_status();

    printf("[MQTT 3: TCP Socket] connect() RESULT: ret=%d, errno=%d, firmware status=0x%04lX (tick=%lu)\r\n",
           conn_ret, errno, (unsigned long)fw_status, (unsigned long)osKernelGetTickCount());
    printf("[MQTT 4: TLS] handshake RESULT: ret=%d, errno=%d, firmware status=0x%04lX (tick=%lu)\r\n",
           conn_ret, errno, (unsigned long)fw_status, (unsigned long)osKernelGetTickCount());

    if (conn_ret < 0) {
        print_mqtt_error("connect(TCP/TLS)", conn_ret, errno, mqtt_sock, s_mqtt_retry_count);
        s_diag.tcp_connect = DIAG_FAIL;
        s_diag.tls_handshake = DIAG_FAIL;
        close(mqtt_sock);
        mqtt_sock = -1;
        set_mqtt_state(MQTT_STATE_ERROR, "TCP/TLS connect failed");
        mqtt_diag_print_summary();
        return false;
    }

    s_diag.tcp_connect = DIAG_PASS;
    s_diag.tls_handshake = DIAG_PASS;
    strncpy(s_diag.last_mqtt_success, "TLS Handshake Established", sizeof(s_diag.last_mqtt_success) - 1);
    s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';

    si_sock = sli_get_si91x_socket(mqtt_sock);
    printf("[MQTT 3: TCP Socket] final socket state: %d\r\n", (int)(si_sock ? si_sock->state : -1));
    printf("[MQTT 4: TLS] final TLS state: ESTABLISHED\r\n");

    /* ── MQTT 6: Transmission & CONNACK Reception ── */
    printf("[MQTT 6: CONNECT Tx/Rx] START: Sending CONNECT packet (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());
    int send_ret = send_mqtt_connect(mqtt_sock);
    if (send_ret < 0) {
        print_mqtt_error("send_mqtt_connect", send_ret, errno, mqtt_sock, s_mqtt_retry_count);
        s_diag.mqtt_connect = DIAG_FAIL;
        close(mqtt_sock);
        mqtt_sock = -1;
        set_mqtt_state(MQTT_STATE_ERROR, "Failed to send MQTT CONNECT packet");
        mqtt_diag_print_summary();
        return false;
    }
    s_diag.mqtt_connect = DIAG_PASS;
    strncpy(s_diag.last_mqtt_success, "MQTT CONNECT Sent", sizeof(s_diag.last_mqtt_success) - 1);
    s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';

    printf("[MQTT 6: CONNECT Rx] Waiting for CONNACK (up to 4 bytes) (tick=%lu)...\r\n",
           (unsigned long)osKernelGetTickCount());
    uint8_t resp[4];
    int total_read = 0;
    while (total_read < 4) {
        printf("[MQTT 6: CONNECT Rx] recv START: requested=%d bytes, accumulated=%d/4 (tick=%lu)\r\n",
               4 - total_read, total_read, (unsigned long)osKernelGetTickCount());
        int r = recv(mqtt_sock, resp + total_read, 4 - total_read, 0);
        fw_status = sl_si91x_get_saved_firmware_status();
        printf("[MQTT 6: CONNECT Rx] recv RESULT: returned=%d bytes, errno=%d, firmware status=0x%04lX (tick=%lu)\r\n",
               r, errno, (unsigned long)fw_status, (unsigned long)osKernelGetTickCount());

        if (r > 0) {
            total_read += r;
            printf("[MQTT 6: CONNECT Rx] accumulated bytes: %d/4\r\n", total_read);
        } else if (r == 0) {
            printf("[MQTT 6: CONNECT Rx] Connection closed by broker (r=0)\r\n");
            break;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == 11 || 
                fw_status == SL_STATUS_SI91X_NO_DATA_RECEIVED_OR_RECEIVE_TIMEOUT || 
                fw_status == SL_STATUS_TIMEOUT || errno == 0) {
                printf("[MQTT 6: CONNECT Rx] CONNACK receive timeout (errno=%d, fw_status=0x%04lX)\r\n",
                       errno, (unsigned long)fw_status);
            } else if (errno == EINTR) {
                printf("[MQTT 6: CONNECT Rx] recv interrupted (EINTR), retrying...\r\n");
                continue;
            } else {
                print_mqtt_error("recv(CONNACK)", r, errno, mqtt_sock, s_mqtt_retry_count);
            }
            break;
        }
    }

    if (total_read == 4) {
        printf("[MQTT 6: CONNECT Rx] received bytes in HEX: 0x%02X 0x%02X 0x%02X 0x%02X\r\n",
               resp[0], resp[1], resp[2], resp[3]);
        printf("[MQTT 6: CONNECT Rx] packet type: 0x%02X (%s)\r\n",
               resp[0], (resp[0] == 0x20) ? "CONNACK" : "UNEXPECTED");
        printf("[MQTT 6: CONNECT Rx] remaining length: %d\r\n", resp[1]);
        printf("[MQTT 6: CONNECT Rx] CONNACK flags: 0x%02X (Session Present: %s)\r\n",
               resp[2], (resp[2] & 0x01) ? "YES" : "NO");
        printf("[MQTT 6: CONNECT Rx] return code: %d (0x%02X)\r\n", resp[3], resp[3]);

        if (resp[0] == 0x20 && resp[1] == 0x02) {
            if (resp[3] == 0x00) {
                printf("[MQTT 6: CONNECT Rx] interpretation of code 0: 0x00 Connection Accepted\r\n");
                s_diag.connack = DIAG_PASS;
                strncpy(s_diag.last_mqtt_success, "CONNACK Accepted (0x00)", sizeof(s_diag.last_mqtt_success) - 1);
                s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';
                set_mqtt_state(MQTT_STATE_CONNECTED, "CONNACK accepted (return code 0x00)");
                printf("[MQTT State Check] Current state after connect: %s (retry_count=%u)\r\n",
                       mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);
                return true;
            } else {
                switch (resp[3]) {
                    case 1: printf("[MQTT 6: CONNECT Rx] interpretation of code 1: 0x01 Connection Refused: Unacceptable Protocol Version\r\n"); break;
                    case 2: printf("[MQTT 6: CONNECT Rx] interpretation of code 2: 0x02 Connection Refused: Identifier Rejected\r\n"); break;
                    case 3: printf("[MQTT 6: CONNECT Rx] interpretation of code 3: 0x03 Connection Refused: Server Unavailable\r\n"); break;
                    case 4: printf("[MQTT 6: CONNECT Rx] interpretation of code 4: 0x04 Connection Refused: Bad User Name or Password\r\n"); break;
                    case 5: printf("[MQTT 6: CONNECT Rx] interpretation of code 5: 0x05 Connection Refused: Not Authorized\r\n"); break;
                    default: printf("[MQTT 6: CONNECT Rx] interpretation of code %d: 0x%02X Unknown Reason\r\n", resp[3], resp[3]); break;
                }
                print_mqtt_error("CONNACK_refused", resp[3], 0, mqtt_sock, s_mqtt_retry_count);
                s_diag.connack = DIAG_FAIL;
            }
        } else {
            printf("[MQTT 6: CONNECT Rx] Unexpected packet received instead of CONNACK: 0x%02X\r\n", resp[0]);
            print_mqtt_error("CONNACK_invalid_packet", resp[0], 0, mqtt_sock, s_mqtt_retry_count);
            s_diag.connack = DIAG_FAIL;
        }
    } else {
        printf("[MQTT 6: CONNECT Rx] Incomplete CONNACK received: %d bytes (expected 4)\r\n", total_read);
        print_mqtt_error("recv(CONNACK_incomplete)", total_read, errno, mqtt_sock, s_mqtt_retry_count);
        s_diag.connack = DIAG_FAIL;
    }

    close(mqtt_sock);
    mqtt_sock = -1;
    set_mqtt_state(MQTT_STATE_ERROR, "CONNACK failed or refused");
    mqtt_diag_print_summary();
    return false;
}

/* ---------------------------------------------------------------------------
 * MQTT 7 — MQTT PUBLISH
 * --------------------------------------------------------------------------- */
bool mqtt_manager_publish(const char *topic, const uint8_t *payload, uint32_t length, bool retain)
{
    (void)retain;
    uint32_t tick_start = (uint32_t)osKernelGetTickCount();
    printf("[MQTT 7: PUBLISH] START (tick=%lu)\r\n", (unsigned long)tick_start);
    printf("[MQTT State Check] State before publish: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);
    printf("[MQTT 7: PUBLISH] topic: \"%s\"\r\n", topic);
    printf("[MQTT 7: PUBLISH] topic length: %u bytes\r\n", (unsigned)strlen(topic));
    printf("[MQTT 7: PUBLISH] payload: \"%.*s\"\r\n", (int)length, (const char *)payload);
    printf("[MQTT 7: PUBLISH] payload length: %lu bytes\r\n", (unsigned long)length);
    printf("[MQTT 7: PUBLISH] QoS: 0 (At most once delivery - QoS 0: no PUBACK is expected)\r\n");

    if (mqtt_sock < 0 || mqtt_state != MQTT_STATE_CONNECTED) {
        printf("[MQTT 7: PUBLISH] Cannot publish: socket=%d, state=%s\r\n",
               mqtt_sock, mqtt_state_to_str(mqtt_state));
        print_mqtt_error("mqtt_manager_publish(not_connected)", -1, ENOTCONN, mqtt_sock, s_mqtt_retry_count);
        s_diag.mqtt_publish = DIAG_FAIL;
        printf("[MQTT 7: PUBLISH] final result: FAILED (not connected) (tick=%lu)\r\n",
               (unsigned long)osKernelGetTickCount());
        return false;
    }

    uint8_t pkt[256];
    int idx = 0;
    pkt[idx++] = 0x30; // Publish QoS 0
    int rem_len_idx = idx++;

    int tlen = (int)strlen(topic);
    pkt[idx++] = (uint8_t)((tlen >> 8) & 0xFF);
    pkt[idx++] = (uint8_t)(tlen & 0xFF);
    memcpy(&pkt[idx], topic, tlen);
    idx += tlen;

    memcpy(&pkt[idx], payload, length);
    idx += length;

    pkt[rem_len_idx] = (uint8_t)(idx - 2);

    printf("[MQTT 7: PUBLISH] packet length: %d bytes\r\n", idx);
    printf("[MQTT 7: PUBLISH] packet bytes in HEX (%d bytes total): ", idx);
    int pub_hex_limit = (idx > 32) ? 32 : idx;
    for (int i = 0; i < pub_hex_limit; i++) {
        printf("0x%02X ", pkt[i]);
    }
    if (idx > 32) printf("... [truncated]");
    printf("\r\n");

    printf("[MQTT 7: PUBLISH] send START: requested=%d bytes (tick=%lu)\r\n",
           idx, (unsigned long)osKernelGetTickCount());
    int send_ret = send(mqtt_sock, pkt, idx, 0);
    sl_status_t fw_status = sl_si91x_get_saved_firmware_status();
    printf("[MQTT 7: PUBLISH] send RESULT: requested=%d, returned=%d bytes, errno=%d, firmware status=0x%04lX (tick=%lu)\r\n",
           idx, send_ret, errno, (unsigned long)fw_status, (unsigned long)osKernelGetTickCount());

    if (send_ret < 0) {
        print_mqtt_error("send(PUBLISH)", send_ret, errno, mqtt_sock, s_mqtt_retry_count);
        s_diag.mqtt_publish = DIAG_FAIL;
        printf("[MQTT 7: PUBLISH] final result: FAILED (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
        return false;
    }

    if (send_ret < idx) {
        printf("[MQTT 7: PUBLISH] partial send: sent=%d, remaining=%d bytes\r\n",
               send_ret, idx - send_ret);
    }

    s_diag.mqtt_publish = DIAG_PASS;
    publish_completed = true;
    strncpy(s_diag.last_mqtt_success, "MQTT PUBLISH Succeeded", sizeof(s_diag.last_mqtt_success) - 1);
    s_diag.last_mqtt_success[sizeof(s_diag.last_mqtt_success) - 1] = '\0';

    printf("[MQTT 7: PUBLISH] final result: SUCCESS (QoS 0 transmitted, no PUBACK expected) (tick=%lu)\r\n",
           (unsigned long)osKernelGetTickCount());
    printf("[MQTT State Check] State after publish: %s (retry_count=%u)\r\n",
           mqtt_state_to_str(mqtt_state), (unsigned)s_mqtt_retry_count);
    printf("[MQTT 7: PUBLISH] END (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
    return true;
}
