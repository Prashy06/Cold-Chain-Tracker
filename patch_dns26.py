import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''    // 1. Async UDP socket creation
    int sock = sli_si91x_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, manual_dns_rx_callback);
    if (sock < 0) {
        printf("MQTT: ERROR: sl_si91x_socket_async() failed (errno=%d)\\r\\n", errno);
        return false;
    }'''

    replacement = '''    // 1. Async UDP socket creation
    int sock = sli_si91x_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, manual_dns_rx_callback);
    if (sock < 0) {
        printf("MQTT: ERROR: sli_si91x_socket() failed with return value %d (errno=%d)\\r\\n", sock, errno);
        return false;
    } else {
        printf("MQTT: Manual DNS: sli_si91x_socket() succeeded with return value %d (fd=%d)\\r\\n", sock, sock);
    }'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
