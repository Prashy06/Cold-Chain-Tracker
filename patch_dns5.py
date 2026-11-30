import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    replacement = '''      
      /* Diagnostic: Test a 32-character label to see if the NWP rejects it */
      sl_ip_address_t test_ip4 = {0};
      const char* label_host = "1af55bbf7c404fc9be608dd61df68466.com"; // 32-char label
      printf("MQTT [DIAGNOSTIC]: Resolving %s...\\r\\n", label_host);
      sl_status_t test_status4 = sl_net_dns_resolve_hostname(label_host, 10000, SL_NET_DNS_TYPE_IPV4, &test_ip4);
      if (test_status4 == SL_STATUS_OK) {
          printf("MQTT [DIAGNOSTIC]: %s resolved\\r\\n", label_host);
      } else {
          printf("MQTT [DIAGNOSTIC]: %s resolution failed (0x%lx)\\r\\n", label_host, (unsigned long)test_status4);
      }
      
      /* Diagnostic: Test HiveMQ without the 32-char prefix */
      sl_ip_address_t test_ip5 = {0};
      const char* short_hive = "hivemq.cloud";
      printf("MQTT [DIAGNOSTIC]: Resolving %s...\\r\\n", short_hive);
      sl_status_t test_status5 = sl_net_dns_resolve_hostname(short_hive, 10000, SL_NET_DNS_TYPE_IPV4, &test_ip5);
      if (test_status5 == SL_STATUS_OK) {
          printf("MQTT [DIAGNOSTIC]: %s resolved\\r\\n", short_hive);
      } else {
          printf("MQTT [DIAGNOSTIC]: %s resolution failed (0x%lx)\\r\\n", short_hive, (unsigned long)test_status5);
      }
      
      /* End Diagnostic */
      uint8_t dns_retries = 0;
      while (dns_retries < 3) {
          status = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
'''

    # Find where to inject this
    target = '''      uint8_t dns_retries = 0;
      while (dns_retries < 3) {
          status = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);'''
          
    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
