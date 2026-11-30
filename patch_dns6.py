import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    # We will add a manual DNS resolver to mqtt_manager.c
    manual_dns = '''
#include "socket.h"

static bool manual_dns_resolve(const char* hostname, sl_ip_address_t* out_ip) {
    printf("MQTT: Attempting manual UDP DNS resolution to 8.8.8.8 for %s\\r\\n", hostname);
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) return false;

    struct sockaddr_in dns_server;
    dns_server.sin_family = AF_INET;
    dns_server.sin_port = htons(53);
    dns_server.sin_addr.s_addr = htonl(0x08080808); // 8.8.8.8

    // Build DNS query
    uint8_t query[256];
    memset(query, 0, sizeof(query));
    // Header
    query[0] = 0xAA; query[1] = 0xAA; // ID
    query[2] = 0x01; query[3] = 0x00; // Standard query
    query[4] = 0x00; query[5] = 0x01; // 1 Question
    // Questions (6-11 are 0)
    
    int q_idx = 12;
    const char* p = hostname;
    while (*p) {
        const char* dot = strchr(p, '.');
        if (!dot) dot = p + strlen(p);
        int len = dot - p;
        query[q_idx++] = len;
        memcpy(&query[q_idx], p, len);
        q_idx += len;
        if (*dot == '.') p = dot + 1;
        else break;
    }
    query[q_idx++] = 0; // End of name
    query[q_idx++] = 0x00; query[q_idx++] = 0x01; // Type A
    query[q_idx++] = 0x00; query[q_idx++] = 0x01; // Class IN

    // Send
    struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    if (sendto(sock, query, q_idx, 0, (struct sockaddr*)&dns_server, sizeof(dns_server)) < 0) {
        close(sock);
        return false;
    }

    // Receive
    uint8_t resp[512];
    struct sockaddr_in from;
    socklen_t fromlen = sizeof(from);
    int r = recvfrom(sock, resp, sizeof(resp), 0, (struct sockaddr*)&from, &fromlen);
    close(sock);

    if (r >= 16 && resp[0] == 0xAA && resp[1] == 0xAA) {
        int ancount = (resp[6] << 8) | resp[7];
        if (ancount > 0) {
            // Skip question
            int idx = 12;
            while (resp[idx] != 0 && idx < r) idx += resp[idx] + 1;
            idx += 5; // skip null, type, class
            
            // Parse first answer
            if (idx + 12 <= r) { // Ensure enough bytes for Answer header
                idx += 2; // Name pointer
                idx += 2; // Type
                idx += 2; // Class
                idx += 4; // TTL
                int rdlen = (resp[idx] << 8) | resp[idx+1];
                idx += 2;
                if (rdlen == 4 && idx + 4 <= r) {
                    out_ip->type = SL_IPV4;
                    memcpy(out_ip->ip.v4.bytes, &resp[idx], 4);
                    return true;
                }
            }
        }
    }
    return false;
}
'''
    
    # Insert manual DNS before mqtt_manager_connect
    content = content.replace('bool mqtt_manager_connect(void)', manual_dns + '\nbool mqtt_manager_connect(void)')

    # Find the DNS loop
    target = '''      char safe_hostname[90] = {0};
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
      printf("MQTT: Resolving HiveMQ via sl_net_dns_resolve_hostname...\\r\\n");
      status = sl_net_dns_resolve_hostname(MQTT_BROKER_HOST, 10000, SL_NET_DNS_TYPE_IPV4, &ip_address);
      if (status != SL_STATUS_OK) {
          printf("MQTT: NWP DNS failed (0x%lx) for 32-char label. Falling back to manual UDP DNS.\\r\\n", (unsigned long)status);
          if (manual_dns_resolve(MQTT_BROKER_HOST, &ip_address)) {
              printf("MQTT: Manual UDP DNS succeeded! IP = %u.%u.%u.%u\\r\\n",
                     (unsigned)ip_address.ip.v4.bytes[0], (unsigned)ip_address.ip.v4.bytes[1],
                     (unsigned)ip_address.ip.v4.bytes[2], (unsigned)ip_address.ip.v4.bytes[3]);
              status = SL_STATUS_OK;
          } else {
              printf("MQTT: Manual UDP DNS also failed.\\r\\n");
          }
      }'''
      
    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
