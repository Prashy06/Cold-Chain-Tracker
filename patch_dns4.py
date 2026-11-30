import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    # Remove the safe_hostname workaround and add the direct test
    target = '''      /* Workaround for SDK buffer over-read bug: 
         sl_net_dns_resolve_hostname does a hard memcpy of 90 bytes. 
         We supply a zero-padded 90-byte buffer. */
      char safe_hostname[90] = {0};
      strncpy(safe_hostname, MQTT_BROKER_HOST, sizeof(safe_hostname) - 1);
  
      uint8_t dns_retries = 0;
      while (dns_retries < 3) {
          status = sl_net_dns_resolve_hostname(safe_hostname, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
          if (status == SL_STATUS_OK) {
              break;
          }
          dns_retries++;
          printf("MQTT: DNS retry %u/3 failed (0x%lx). Waiting 2s...\\r\\n", dns_retries, (unsigned long)status);
          osDelay(2000); /* Wait 2 seconds before retrying */
      }'''

    replacement = '''      
      /* Diagnostic: Test generic DNS API on HiveMQ directly */
      sl_ip_address_t test_ip3 = {0};
      printf("MQTT [DIAGNOSTIC]: Resolving MQTT_BROKER_HOST directly...\\r\\n");
      sl_status_t test_status3 = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &test_ip3);
      if (test_status3 == SL_STATUS_OK) {
          printf("MQTT [DIAGNOSTIC]: MQTT_BROKER_HOST resolved to %u.%u.%u.%u\\r\\n",
                 (unsigned)test_ip3.ip.v4.bytes[0], (unsigned)test_ip3.ip.v4.bytes[1],
                 (unsigned)test_ip3.ip.v4.bytes[2], (unsigned)test_ip3.ip.v4.bytes[3]);
      } else {
          printf("MQTT [DIAGNOSTIC]: MQTT_BROKER_HOST resolution failed (0x%lx)\\r\\n", (unsigned long)test_status3);
      }
      
      uint8_t dns_retries = 0;
      while (dns_retries < 3) {
          status = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
          if (status == SL_STATUS_OK) {
              break;
          }
          dns_retries++;
          printf("MQTT: DNS retry %u/3 failed (0x%lx). Waiting 2s...\\r\\n", dns_retries, (unsigned long)status);
          osDelay(2000);
      }'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
