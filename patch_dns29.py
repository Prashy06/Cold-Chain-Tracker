import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''    if (!manual_dns_received) {
        printf("MQTT: ERROR: Async UDP response timeout\\r\\n");
        close(sock);
        return false;
    }'''

    replacement = '''    if (!manual_dns_received) {
        printf("MQTT: ERROR: Async UDP response timeout for DNS (8.8.8.8:53)\\r\\n");
        close(sock);
        
        // Diagnostic: Test UDP against NTP (216.239.35.0:123) to see if async RX works at all
        printf("MQTT: [Diagnostic] Testing UDP async RX against NTP (216.239.35.0:123)...\\r\\n");
        int ntp_sock = sli_si91x_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, manual_dns_rx_callback);
        if (ntp_sock >= 0) {
            struct sockaddr_in ntp_server;
            ntp_server.sin_family = AF_INET;
            ntp_server.sin_port = htons(123);
            ntp_server.sin_addr.s_addr = htonl(0xD8EF2300); // 216.239.35.0
            
            uint8_t* ntp_ip_ptr = (uint8_t*)&ntp_server.sin_addr.s_addr;
            printf("MQTT: [Diagnostic] NTP sendto() destination configured as %d.%d.%d.%d:%d\\r\\n",
                   ntp_ip_ptr[0], ntp_ip_ptr[1], ntp_ip_ptr[2], ntp_ip_ptr[3], ntohs(ntp_server.sin_port));
            
            uint8_t ntp_query[48];
            memset(ntp_query, 0, 48);
            ntp_query[0] = 0x1B;
            
            manual_dns_received = false;
            manual_dns_rx_len = 0;
            
            int ntp_send = sendto(ntp_sock, ntp_query, 48, 0, (struct sockaddr*)&ntp_server, sizeof(ntp_server));
            if (ntp_send == 48) {
                printf("MQTT: [Diagnostic] NTP sendto() succeeded. Waiting for async callback...\\r\\n");
                int ntp_wait = 0;
                while (!manual_dns_received && ntp_wait < 300) {
                    osDelay(10);
                    ntp_wait++;
                }
                if (manual_dns_received) {
                    printf("MQTT: [Diagnostic] NTP async callback FIRED! Received %d bytes. This proves UDP 53 is blocked by network, but async RX works!\\r\\n", manual_dns_rx_len);
                } else {
                    printf("MQTT: [Diagnostic] NTP async callback TIMEOUT. Async RX might be failing universally, or UDP 123 is also blocked.\\r\\n");
                }
            } else {
                printf("MQTT: [Diagnostic] NTP sendto() failed\\r\\n");
            }
            close(ntp_sock);
        }
        
        return false;
    }'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
