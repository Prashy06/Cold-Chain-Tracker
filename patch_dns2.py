import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    diagnostic_code = '''
    /* Diagnostic: Check HiveMQ hostname string */
    printf("MQTT [DIAGNOSTIC]: Configured Hostname: '%s'\\r\\n", MQTT_BROKER_HOST);
    printf("MQTT [DIAGNOSTIC]: Hostname Length: %u\\r\\n", (unsigned)strlen(MQTT_BROKER_HOST));
    
    /* Diagnostic: Resolve long hostname to test API length limits */
    sl_ip_address_t test_ip2 = {0};
    const char* long_host = "ec2-52-31-149-80.eu-west-1.compute.amazonaws.com"; // 48 chars
    printf("MQTT [DIAGNOSTIC]: Resolving %s...\\r\\n", long_host);
    sl_status_t test_status2 = sl_net_dns_resolve_hostname(long_host, 10000, SL_NET_DNS_TYPE_IPV4, &test_ip2);
    if (test_status2 == SL_STATUS_OK) {
        printf("MQTT [DIAGNOSTIC]: %s resolved to %u.%u.%u.%u\\r\\n", long_host,
               (unsigned)test_ip2.ip.v4.bytes[0], (unsigned)test_ip2.ip.v4.bytes[1],
               (unsigned)test_ip2.ip.v4.bytes[2], (unsigned)test_ip2.ip.v4.bytes[3]);
    } else {
        printf("MQTT [DIAGNOSTIC]: %s resolution failed (0x%lx)\\r\\n", long_host, (unsigned long)test_status2);
    }
    '''

    target = '/* Diagnostic: Test generic DNS resolution */'
    content = content.replace(target, diagnostic_code + '\n    ' + target)

    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
