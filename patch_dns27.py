import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''    struct sockaddr_in dns_server;
    dns_server.sin_family = AF_INET;
    dns_server.sin_port = htons(53);
    dns_server.sin_addr.s_addr = htonl(0x08080808); // 8.8.8.8'''

    replacement = '''    struct sockaddr_in dns_server;
    dns_server.sin_family = AF_INET;
    dns_server.sin_port = htons(53);
    dns_server.sin_addr.s_addr = htonl(0x08080808); // 8.8.8.8
    
    uint8_t* ip_ptr = (uint8_t*)&dns_server.sin_addr.s_addr;
    printf("MQTT: Manual DNS: sendto() destination configured as %d.%d.%d.%d:%d\\r\\n",
           ip_ptr[0], ip_ptr[1], ip_ptr[2], ip_ptr[3], ntohs(dns_server.sin_port));'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
