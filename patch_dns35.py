import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''            struct sockaddr_in ntp_server;
            ntp_server.sin_family = AF_INET;
            ntp_server.sin_port = htons(123);
            ntp_server.sin_addr.s_addr = htonl(0xD8EF2300); // 216.239.35.0
            
            uint8_t* ntp_ip_ptr = (uint8_t*)&ntp_server.sin_addr.s_addr;
            printf("MQTT: [Diagnostic] NTP destination IP and port configured as %d.%d.%d.%d:%d\\r\\n",
                   ntp_ip_ptr[0], ntp_ip_ptr[1], ntp_ip_ptr[2], ntp_ip_ptr[3], ntohs(ntp_server.sin_port));'''

    replacement = '''            struct sockaddr_in ntp_server;
            ntp_server.sin_family = AF_INET;
            ntp_server.sin_port = htons(123);
            uint8_t target_ip[4] = {216, 239, 35, 0};
            memcpy(&ntp_server.sin_addr.s_addr, target_ip, 4);
            
            uint8_t* ntp_ip_ptr = (uint8_t*)&ntp_server.sin_addr.s_addr;
            printf("MQTT: [Diagnostic] NTP destination IP and port configured as %d.%d.%d.%d:%d\\r\\n",
                   ntp_ip_ptr[0], ntp_ip_ptr[1], ntp_ip_ptr[2], ntp_ip_ptr[3], ntohs(ntp_server.sin_port));'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
