import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    # Fix unused parameters
    target = '''static void manual_dns_rx_callback(uint32_t sock_id, uint8_t *buffer, uint32_t length, const sl_si91x_socket_metadata_t *metadata) {
    printf("MQTT: Manual DNS: async callback invoked, length=%lu\\r\\n", (unsigned long)length);'''
    
    replacement = '''static void manual_dns_rx_callback(uint32_t sock_id, uint8_t *buffer, uint32_t length, const sl_si91x_socket_metadata_t *metadata) {
    (void)sock_id;
    (void)metadata;
    printf("MQTT: Manual DNS: async callback invoked, length=%lu\\r\\n", (unsigned long)length);'''
    
    content = content.replace(target, replacement)
    
    # Fix typo
    content = content.replace('\\nbool mqtt_manager_connect', '\nbool mqtt_manager_connect')
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
