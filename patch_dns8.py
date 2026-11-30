import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    start_str = '/* Diagnostic: Check HiveMQ hostname string */'
    end_str = 'Step 3: Create a TCP socket.'
    
    start_idx = content.find(start_str)
    
    # We want to replace everything up to the comment starting with "/* ... Step 3"
    # Let's find the start of the comment before Step 3
    end_idx = content.find(end_str)
    while end_idx > 0 and content[end_idx] != '/':
        end_idx -= 1
        
    if start_idx == -1 or end_idx == -1:
        print('Could not find bounds')
        sys.exit(1)

    replacement = '''/* DNS Resolution block */
    printf("MQTT: Resolving HiveMQ via sl_net_dns_resolve_hostname...\\r\\n");
    sl_ip_address_t ip_address = {0};
    status = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
    if (status != SL_STATUS_OK) {
        printf("MQTT: NWP DNS failed (0x%lx). Falling back to manual UDP DNS...\\r\\n", (unsigned long)status);
        if (manual_dns_resolve(MQTT_BROKER_HOST, &ip_address)) {
            printf("MQTT: Manual UDP DNS succeeded! IP = %u.%u.%u.%u\\r\\n",
                   (unsigned)ip_address.ip.v4.bytes[0], (unsigned)ip_address.ip.v4.bytes[1],
                   (unsigned)ip_address.ip.v4.bytes[2], (unsigned)ip_address.ip.v4.bytes[3]);
            status = SL_STATUS_OK;
        } else {
            printf("MQTT: Manual UDP DNS also failed.\\r\\n");
            mqtt_state = MQTT_STATE_ERROR;
            return false;
        }
    } else {
        printf("MQTT: NWP DNS succeeded! IP = %u.%u.%u.%u\\r\\n",
               (unsigned)ip_address.ip.v4.bytes[0], (unsigned)ip_address.ip.v4.bytes[1],
               (unsigned)ip_address.ip.v4.bytes[2], (unsigned)ip_address.ip.v4.bytes[3]);
    }
    
    '''
    
    content = content[:start_idx] + replacement + content[end_idx:]
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
