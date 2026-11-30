import re, sys

filepath = 'Network/mqtt_manager.c'
with open(filepath, 'r', encoding='utf-8') as f:
    content = f.read()

# ----------------------------------------------------------------
# NEW manual_dns_resolve() — replaces everything from the static
# globals through the closing brace of the function.
# ----------------------------------------------------------------
new_function = r'''// ---------------------------------------------------------------------------
// manual_dns_resolve()
//
// Uses a standard synchronous BSD socket() so the NWP assigns a real
// firmware socket ID.  After sendto(), we poll the socket's rx_data_queue
// directly — the same logic used internally by
// sli_si91x_process_socket_data_events() — with a finite timeout.
//
// This avoids:
//   * recv()/recvfrom()  → deadlock on WAIT_FOR_EVER semaphore
//   * sli_si91x_socket(callback) → id stays -1, NWP RX packets never routed
//   * select()           → rejected by NWP for async sockets
//
// Queue-poll safety:
//   The rx_data_queue is populated by the sli_si91x_async_rx_event_handler
//   thread (higher priority) and consumed here (lower priority cold_chain
//   thread).  sli_si91x_remove_from_queue() uses a mutex internally, so
//   concurrent access is safe.  We free each buffer with
//   sli_si91x_host_free_buffer() exactly as the SDK event handler does.
// ---------------------------------------------------------------------------
static bool manual_dns_resolve(const char* hostname, sl_ip_address_t* out_ip) {
    printf("MQTT: manual_dns_resolve() start\r\n");

    // 1. Synchronous BSD socket() — sends SLI_WLAN_REQ_SOCKET_CREATE to NWP
    //    and stores the NWP firmware socket ID in si91x_socket->id so that
    //    incoming UDP packets are correctly routed to rx_data_queue.
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        printf("MQTT: ERROR: socket() failed (errno=%d)\r\n", errno);
        return false;
    }
    printf("MQTT: Manual DNS: socket() succeeded (fd=%d)\r\n", sock);

    // 2. Destination address: Google Public DNS 8.8.8.8:53
    struct sockaddr_in dns_server;
    dns_server.sin_family = AF_INET;
    dns_server.sin_port   = htons(53);
    uint8_t dns_ip[4]     = {8, 8, 8, 8};
    memcpy(&dns_server.sin_addr.s_addr, dns_ip, 4);
    {
        uint8_t *p = (uint8_t *)&dns_server.sin_addr.s_addr;
        printf("MQTT: Manual DNS: destination %d.%d.%d.%d:%d\r\n",
               p[0], p[1], p[2], p[3], ntohs(dns_server.sin_port));
    }

    // 3. Build DNS query
    uint8_t query[256];
    memset(query, 0, sizeof(query));
    query[0] = 0xAA; query[1] = 0xAA;   // Transaction ID
    query[2] = 0x01; query[3] = 0x00;   // Flags: Standard query, RD=1
    query[4] = 0x00; query[5] = 0x01;   // QDCOUNT = 1

    int q_idx = 12;
    const char *p = hostname;
    while (*p) {
        const char *dot = strchr(p, '.');
        if (!dot) dot = p + strlen(p);
        int len = (int)(dot - p);
        if (q_idx + len + 1 >= 250) {
            printf("MQTT: ERROR: hostname too long\r\n");
            close(sock);
            return false;
        }
        query[q_idx++] = (uint8_t)len;
        memcpy(&query[q_idx], p, len);
        q_idx += len;
        if (*dot == '.') p = dot + 1;
        else break;
    }
    query[q_idx++] = 0x00;               // Root label
    query[q_idx++] = 0x00; query[q_idx++] = 0x01;  // QTYPE  = A
    query[q_idx++] = 0x00; query[q_idx++] = 0x01;  // QCLASS = IN
    printf("MQTT: Manual DNS: query built, %d bytes\r\n", q_idx);

    // 4. sendto()
    int send_ret = sendto(sock, query, q_idx, 0,
                          (struct sockaddr *)&dns_server, sizeof(dns_server));
    if (send_ret < 0) {
        printf("MQTT: ERROR: sendto() failed (ret=%d errno=%d)\r\n",
               send_ret, errno);
        close(sock);
        return false;
    }
    printf("MQTT: Manual DNS: sendto() succeeded (ret=%d)\r\n", send_ret);

    // 5. Poll rx_data_queue with bounded timeout (5 s = 500 x 10 ms)
    //    Mirrors sli_si91x_process_socket_data_events() exactly:
    //      remove buffer → get packet pointer → read metadata → copy payload
    printf("MQTT: Manual DNS: polling rx_data_queue for response...\r\n");

    static uint8_t dns_rx_buf[512];
    int r = 0;
    bool got_response = false;

    sli_si91x_socket_t *si91x_sock = sli_get_si91x_socket(sock);
    if (si91x_sock == NULL) {
        printf("MQTT: ERROR: sli_get_si91x_socket() returned NULL\r\n");
        close(sock);
        return false;
    }

    for (int cycle = 0; cycle < 500 && !got_response; cycle++) {
        sl_wifi_buffer_t *buffer = NULL;
        if (sli_si91x_remove_from_queue(&si91x_sock->rx_data_queue, &buffer) == SL_STATUS_OK) {
            sl_wifi_system_packet_t *packet =
                (sl_wifi_system_packet_t *)sl_si91x_host_get_buffer_data(buffer, 0, NULL);
            sl_si91x_socket_metadata_t *meta =
                (sl_si91x_socket_metadata_t *)packet->data;
            uint32_t payload_len = meta->length;
            uint8_t *payload     = &packet->data[meta->offset];

            if (payload_len > sizeof(dns_rx_buf)) {
                payload_len = sizeof(dns_rx_buf);
            }
            memcpy(dns_rx_buf, payload, payload_len);
            r = (int)payload_len;
            got_response = true;
            printf("MQTT: Manual DNS: received %d bytes from rx_data_queue\r\n", r);

            sli_si91x_host_free_buffer(buffer);
        } else {
            osDelay(10);
        }
    }

    close(sock);

    if (!got_response) {
        printf("MQTT: ERROR: DNS response timeout (5 s, no data in rx_data_queue)\r\n");
        return false;
    }

    // 6. Parse DNS response (unchanged parser)
    uint8_t *resp = dns_rx_buf;
    printf("MQTT: [Debug] Parsing %d byte DNS response...\r\n", r);
    if (r >= 12) {
        int qdcount = (resp[4] << 8) | resp[5];
        int ancount = (resp[6] << 8) | resp[7];

        printf("MQTT: [Debug] DNS ID=0x%02X%02X, Flags=0x%02X%02X, QD=%d, AN=%d\r\n",
               resp[0], resp[1], resp[2], resp[3], qdcount, ancount);

        if (resp[0] != 0xAA || resp[1] != 0xAA) {
            printf("MQTT: ERROR: Invalid DNS transaction ID\r\n");
        } else if (ancount > 0) {
            int idx = 12;

            // Skip Questions
            for (int i = 0; i < qdcount && idx < r; i++) {
                bool was_ptr = false;
                while (idx < r && resp[idx] != 0) {
                    if ((resp[idx] & 0xC0) == 0xC0) {
                        idx += 2;
                        was_ptr = true;
                        break;
                    } else {
                        idx += resp[idx] + 1;
                    }
                }
                if (!was_ptr && idx < r && resp[idx] == 0) idx++;
                idx += 4; // Skip QTYPE/QCLASS
            }

            // Parse Answers
            for (int i = 0; i < ancount && idx < r; i++) {
                bool was_ptr = false;
                while (idx < r && resp[idx] != 0) {
                    if ((resp[idx] & 0xC0) == 0xC0) {
                        idx += 2;
                        was_ptr = true;
                        break;
                    } else {
                        idx += resp[idx] + 1;
                    }
                }
                if (!was_ptr && idx < r && resp[idx] == 0) idx++;

                if (idx + 10 <= r) {
                    int type  = (resp[idx] << 8) | resp[idx + 1];
                    int class = (resp[idx + 2] << 8) | resp[idx + 3];
                    int rdlen = (resp[idx + 8] << 8) | resp[idx + 9];
                    idx += 10;

                    if (type == 1 && class == 1 && rdlen == 4 && idx + 4 <= r) {
                        out_ip->type = SL_IPV4;
                        memcpy(out_ip->ip.v4.bytes, &resp[idx], 4);
                        printf("MQTT: Manual DNS: resolved %s -> %d.%d.%d.%d\r\n",
                               hostname,
                               out_ip->ip.v4.bytes[0], out_ip->ip.v4.bytes[1],
                               out_ip->ip.v4.bytes[2], out_ip->ip.v4.bytes[3]);
                        return true;
                    } else {
                        idx += rdlen;
                    }
                } else {
                    printf("MQTT: ERROR: Answer section truncated\r\n");
                    break;
                }
            }
            printf("MQTT: ERROR: No A records found in Answer section\r\n");
        } else {
            printf("MQTT: ERROR: DNS Answer count is 0\r\n");
        }
    } else {
        printf("MQTT: ERROR: DNS packet too small (<12 bytes)\r\n");
    }
    return false;
}
'''

# ---- find the block to replace ----
# Everything from the static volatile globals through the closing brace
# of manual_dns_resolve (the last line before the next function)
start_marker = "static volatile bool manual_dns_received = false;"

# Find the start
start_pos = content.find(start_marker)
if start_pos == -1:
    print("ERROR: start_marker not found", file=sys.stderr)
    sys.exit(1)

# Find "}" that closes manual_dns_resolve — the function ends with:
# "    return false;\n}\n\n" and nothing follows before the next function
# We look for the pattern '}\n\n' after the sendto block
end_marker = "\n    return false;\n}\n"
end_pos = content.find(end_marker, start_pos)
if end_pos == -1:
    print("ERROR: end_marker not found", file=sys.stderr)
    sys.exit(1)
end_pos += len(end_marker)

content = content[:start_pos] + new_function + content[end_pos:]

with open(filepath, 'w', encoding='utf-8') as f:
    f.write(content)
print("OK")
