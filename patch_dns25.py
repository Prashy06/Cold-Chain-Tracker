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
    }'''

    replacement = '''    // 5 & 6. UDP send
    int send_ret = sendto(sock, query, q_idx, 0, (struct sockaddr*)&dns_server, sizeof(dns_server));
    if (send_ret < 0) {
        printf("MQTT: ERROR: sendto() failed with return value %d (errno=%d)\\r\\n", send_ret, errno);
        close(sock);
        return false;
    } else {
        printf("MQTT: Manual DNS: sendto() succeeded with return value %d (sent %d bytes)\\r\\n", send_ret, q_idx);
    }'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
