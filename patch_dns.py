import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    diagnostic_code = '''
    /* Diagnostic: Test generic DNS resolution */
    sl_ip_address_t test_ip = {0};
    printf("MQTT [DIAGNOSTIC]: Resolving google.com...\\r\\n");
    sl_status_t test_status = sl_net_dns_resolve_hostname("google.com", 10000, SL_NET_DNS_TYPE_IPV4, &test_ip);
    if (test_status == SL_STATUS_OK) {
        printf("MQTT [DIAGNOSTIC]: google.com resolved to %u.%u.%u.%u\\r\\n",
               (unsigned)test_ip.ip.v4.bytes[0], (unsigned)test_ip.ip.v4.bytes[1],
               (unsigned)test_ip.ip.v4.bytes[2], (unsigned)test_ip.ip.v4.bytes[3]);
    } else {
        printf("MQTT [DIAGNOSTIC]: google.com resolution failed (0x%lx)\\r\\n", (unsigned long)test_status);
    }
    '''

    # Insert diagnostic before resolving HiveMQ
    target = 'printf("MQTT: resolving hostname: %s\\r\\n", MQTT_BROKER_HOST);'
    content = content.replace(target, diagnostic_code + '\n    ' + target)

    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
