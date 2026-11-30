import sys

def patch(filepath):
    with open(filepath, 'r', encoding='utf-8') as f:
        content = f.read()

    target = '''        printf("MQTT: ERROR: Async UDP response timeout for DNS (8.8.8.8:53)\\r\\n");
        // close(sock); // omitted for diagnostic to prevent hang/reuse
        printf("MQTT: [Diagnostic] DNS cleanup result: skipped (socket left open to prevent driver hang and ID reuse)\\r\\n");
        
        // Diagnostic: Test UDP against NTP (216.239.35.0:123) to see if async RX works at all
        printf("MQTT: [Diagnostic] NTP test starting...\\r\\n");
        int ntp_sock = sli_si91x_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, manual_dns_rx_callback);
        if (ntp_sock >= 0) {
            printf("MQTT: [Diagnostic] NTP socket creation result: success (fd=%d)\\r\\n", ntp_sock);
            struct sockaddr_in ntp_server;
            ntp_server.sin_family = AF_INET;
            ntp_server.sin_port = htons(123);
            uint8_t target_ip[4] = {216, 239, 35, 0};
            memcpy(&ntp_server.sin_addr.s_addr, target_ip, 4);
            
            uint8_t* ntp_ip_ptr = (uint8_t*)&ntp_server.sin_addr.s_addr;
            printf("MQTT: [Diagnostic] NTP destination IP and port configured as %d.%d.%d.%d:%d\\r\\n",
                   ntp_ip_ptr[0], ntp_ip_ptr[1], ntp_ip_ptr[2], ntp_ip_ptr[3], ntohs(ntp_server.sin_port));
            
            uint8_t ntp_query[48];
            memset(ntp_query, 0, 48);
            ntp_query[0] = 0x1B;
            
            manual_dns_received = false;
            manual_dns_rx_len = 0;
            
            int ntp_send = sendto(ntp_sock, ntp_query, 48, 0, (struct sockaddr*)&ntp_server, sizeof(ntp_server));
            sl_status_t ntp_fw_status = sl_si91x_get_saved_firmware_status();
            if (ntp_send == 48) {
                printf("MQTT: [Diagnostic] NTP sendto() succeeded with return value 48\\r\\n");
                printf("MQTT: [Diagnostic] waiting for NTP async callback...\\r\\n");
                int ntp_wait = 0;
                while (!manual_dns_received && ntp_wait < 300) {
                    osDelay(10);
                    ntp_wait++;
                }
                if (manual_dns_received) {
                    printf("MQTT: [Diagnostic] NTP callback length received: %d bytes\\r\\n", manual_dns_rx_len);
                } else {
                    printf("MQTT: [Diagnostic] NTP timeout occurred. Callback not received.\\r\\n");
                }
            } else {
                printf("MQTT: [Diagnostic] NTP sendto() FAILED: return=%d errno=%d fw_status=0x%lx\\r\\n",
                       ntp_send, errno, (unsigned long)ntp_fw_status);
            }
            // close(ntp_sock); // omitted for diagnostic to prevent hang
            printf("MQTT: [Diagnostic] NTP socket close result: skipped\\r\\n");
        } else {
            printf("MQTT: [Diagnostic] NTP socket creation result: failed (errno=%d)\\r\\n", errno);
        }
        
        return false;'''

    replacement = '''        printf("MQTT: ERROR: Async UDP response timeout for DNS (8.8.8.8:53)\\r\\n");
        // IMPORTANT: sock is NOT closed here. sli_si91x_shutdown() sends SLI_WLAN_REQ_SOCKET_CLOSE
        // with WAIT_FOR_EVER on async sockets; the NWP never responds, permanently hanging the host.
        // The DNS socket (fd=sock) is still alive in UDP_UNCONNECTED_READY state on the NWP.
        // We REUSE it for the NTP test to avoid creating a second socket (which would consume
        // a second NWP firmware socket slot and cause the second sendto() to fail).
        printf("MQTT: [Diagnostic] DNS socket fd=%d kept open (NWP socket slot preserved)\\r\\n", sock);
        
        // Diagnostic NTP test: reuse the SAME socket (sock) already in UDP_UNCONNECTED_READY.
        // sendto() on a UDP_UNCONNECTED_READY socket skips sli_create_and_send_socket_request()
        // entirely and goes straight to sli_si91x_send_socket_data_command().
        printf("MQTT: [Diagnostic] NTP test starting (reusing fd=%d)...\\r\\n", sock);
        struct sockaddr_in ntp_server;
        ntp_server.sin_family = AF_INET;
        ntp_server.sin_port = htons(123);
        uint8_t ntp_target_ip[4] = {216, 239, 35, 0};
        memcpy(&ntp_server.sin_addr.s_addr, ntp_target_ip, 4);
        uint8_t* ntp_ip_ptr = (uint8_t*)&ntp_server.sin_addr.s_addr;
        printf("MQTT: [Diagnostic] NTP destination IP and port configured as %d.%d.%d.%d:%d\\r\\n",
               ntp_ip_ptr[0], ntp_ip_ptr[1], ntp_ip_ptr[2], ntp_ip_ptr[3], ntohs(ntp_server.sin_port));
        uint8_t ntp_query[48];
        memset(ntp_query, 0, 48);
        ntp_query[0] = 0x1B; // NTP client request, version 3
        manual_dns_received = false;
        manual_dns_rx_len = 0;
        int ntp_send = sendto(sock, ntp_query, 48, 0, (struct sockaddr*)&ntp_server, sizeof(ntp_server));
        sl_status_t ntp_fw_status = sl_si91x_get_saved_firmware_status();
        if (ntp_send == 48) {
            printf("MQTT: [Diagnostic] NTP sendto() succeeded with return value 48\\r\\n");
            printf("MQTT: [Diagnostic] waiting for NTP async callback...\\r\\n");
            int ntp_wait = 0;
            while (!manual_dns_received && ntp_wait < 300) {
                osDelay(10);
                ntp_wait++;
            }
            if (manual_dns_received) {
                printf("MQTT: [Diagnostic] NTP callback length received: %d bytes. ASYNC RX WORKS. DNS/UDP-53 is blocked by network.\\r\\n", manual_dns_rx_len);
            } else {
                printf("MQTT: [Diagnostic] NTP timeout occurred. ASYNC RX PIPELINE APPEARS BROKEN (both UDP/53 and UDP/123 failed).\\r\\n");
            }
        } else {
            printf("MQTT: [Diagnostic] NTP sendto() FAILED: return=%d errno=%d fw_status=0x%lx\\r\\n",
                   ntp_send, errno, (unsigned long)ntp_fw_status);
        }
        // Socket left open: no safe way to close async UDP sockets in this SDK version.
        printf("MQTT: [Diagnostic] NTP test complete. Socket fd=%d left open (not closeable).\\r\\n", sock);
        
        return false;'''

    new_content = content.replace(target, replacement)
    if new_content == content:
        print("ERROR: target string not found in file", file=sys.stderr)
        sys.exit(1)

    with open(filepath, 'w', encoding='utf-8') as f:
        f.write(new_content)
    print("OK")

patch('Network/mqtt_manager.c')
