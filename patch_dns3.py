import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    # Find the HiveMQ resolution loop
    target = '''    uint8_t dns_retries = 0;
    while (dns_retries < 3) {
        status = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
        if (status == SL_STATUS_OK) {
            break;
        }'''
        
    replacement = '''    /* Workaround for SDK buffer over-read bug: 
       sl_net_dns_resolve_hostname does a hard memcpy of 90 bytes. 
       We supply a zero-padded 90-byte buffer. */
    char safe_hostname[90] = {0};
    strncpy(safe_hostname, MQTT_BROKER_HOST, sizeof(safe_hostname) - 1);

    uint8_t dns_retries = 0;
    while (dns_retries < 3) {
        status = sl_net_dns_resolve_hostname(safe_hostname, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
        if (status == SL_STATUS_OK) {
            break;
        }'''
    
    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
