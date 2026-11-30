import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''    // 5 & 6. UDP send
    int send_ret = sendto(sock, query, q_idx, 0, (struct sockaddr*)&dns_server, sizeof(dns_server));
    if (send_ret < 0) {
        printf("MQTT: ERROR: sendto() failed (errno=%d)\\r\\n", errno);
        close(sock);
        return false;
    }

    // 7. Wait for async callback instead of blocking recv
    printf("MQTT: Manual DNS: waiting for async UDP response...\\r\\n");
    int wait_cycles = 0;
    while (!manual_dns_received && wait_cycles < 500) { // 500 * 10ms = 5 seconds
        osDelay(10);
        wait_cycles++;
    }

    if (!manual_dns_received) {
        printf("MQTT: ERROR: Async UDP response timeout\\r\\n");
        close(sock);
        return false;
    }

    int r = manual_dns_rx_len;
    uint8_t* resp = manual_dns_rx_buf;'''

    replacement = '''    // 5 & 6. UDP send
    int send_ret = sendto(sock, query, q_idx, 0, (struct sockaddr*)&dns_server, sizeof(dns_server));
    if (send_ret < 0) {
        printf("MQTT: ERROR: sendto() failed (errno=%d)\\r\\n", errno);
        close(sock);
        return false;
    }

    // Diagnostic select() as requested by user
    printf("MQTT: Manual DNS: waiting for UDP response with select...\\r\\n");
    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(sock, &readfds);
    struct timeval tv = { .tv_sec = 2, .tv_usec = 0 }; // shorter timeout for diagnostic
    int sel_ret = select(sock + 1, &readfds, NULL, NULL, &tv);
    printf("MQTT: Manual DNS: select returned %d\\r\\n", sel_ret);
    if (sel_ret > 0 && FD_ISSET(sock, &readfds)) {
        printf("MQTT: Manual DNS: UDP socket readable\\r\\n");
    }

    // 7. Wait for async callback instead of blocking recv
    printf("MQTT: Manual DNS: waiting for async callback...\\r\\n");
    int wait_cycles = 0;
    while (!manual_dns_received && wait_cycles < 300) { // 3 seconds remaining
        osDelay(10);
        wait_cycles++;
    }

    if (!manual_dns_received) {
        printf("MQTT: ERROR: Async UDP response timeout\\r\\n");
        close(sock);
        return false;
    }
    
    printf("MQTT: Manual DNS: async receive complete, size=%d\\r\\n", manual_dns_rx_len);

    int r = manual_dns_rx_len;
    uint8_t* resp = manual_dns_rx_buf;'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
