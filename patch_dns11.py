import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    new_dns = '''
#include "select.h"

static bool manual_dns_resolve(const char* hostname, sl_ip_address_t* out_ip) {
    printf("MQTT: manual_dns_resolve() start\\r\\n");
    
    // 1. UDP socket creation
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        printf("MQTT: ERROR: socket() failed (errno=%d)\\r\\n", errno);
        return false;
    }

    // 4. DNS server address construction
    struct sockaddr_in dns_server;
    dns_server.sin_family = AF_INET;
    dns_server.sin_port = htons(53);
    dns_server.sin_addr.s_addr = htonl(0x08080808); // 8.8.8.8

    // 3. DNS packet construction
    uint8_t query[256];
    memset(query, 0, sizeof(query));
    query[0] = 0xAA; query[1] = 0xAA;
    query[2] = 0x01; query[3] = 0x00;
    query[4] = 0x00; query[5] = 0x01;
    
    int q_idx = 12;
    const char* p = hostname;
    while (*p) {
        const char* dot = strchr(p, '.');
        if (!dot) dot = p + strlen(p);
        int len = dot - p;
        if (q_idx + len + 1 >= 250) {
            printf("MQTT: ERROR: hostname too long for query buffer\\r\\n");
            close(sock);
            return false;
        }
        query[q_idx++] = len;
        memcpy(&query[q_idx], p, len);
        q_idx += len;
        if (*dot == '.') p = dot + 1;
        else break;
    }
    query[q_idx++] = 0; 
    query[q_idx++] = 0x00; query[q_idx++] = 0x01; 
    query[q_idx++] = 0x00; query[q_idx++] = 0x01; 

    // 5 & 6. UDP send
    int send_ret = sendto(sock, query, q_idx, 0, (struct sockaddr*)&dns_server, sizeof(dns_server));
    if (send_ret < 0) {
        printf("MQTT: ERROR: sendto() failed (errno=%d)\\r\\n", errno);
        close(sock);
        return false;
    }

    // 7. Select setup
    printf("MQTT: Manual DNS: waiting for UDP response with select...\\r\\n");
    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(sock, &readfds);

    struct timeval tv;
    tv.tv_sec = 5;
    tv.tv_usec = 0;

    int sel_ret = select(sock + 1, &readfds, NULL, NULL, &tv);
    printf("MQTT: Manual DNS: select returned %d\\r\\n", sel_ret);

    if (sel_ret < 0) {
        printf("MQTT: ERROR: select failed (errno=%d)\\r\\n", errno);
        close(sock);
        return false;
    } else if (sel_ret == 0) {
        printf("MQTT: Manual DNS: UDP response timeout\\r\\n");
        close(sock);
        return false;
    }

    if (FD_ISSET(sock, &readfds)) {
        printf("MQTT: Manual DNS: UDP socket readable\\r\\n");
        
        uint8_t resp[512];
        struct sockaddr_in from;
        socklen_t fromlen = sizeof(from);
        
        int r = recvfrom(sock, resp, sizeof(resp), 0, (struct sockaddr*)&from, &fromlen);
        printf("MQTT: Manual DNS: recvfrom returned %d\\r\\n", r);

        if (r <= 0) {
            printf("MQTT: ERROR: recvfrom() failed after select (errno=%d)\\r\\n", errno);
            close(sock);
            return false;
        }

        // 10. DNS response parsing
        if (r >= 16 && resp[0] == 0xAA && resp[1] == 0xAA) {
            int ancount = (resp[6] << 8) | resp[7];
            if (ancount > 0) {
                int idx = 12;
                while (resp[idx] != 0 && idx < r) idx += resp[idx] + 1;
                idx += 5; 
                
                if (idx + 12 <= r) { 
                    idx += 2; 
                    idx += 2; 
                    idx += 2; 
                    idx += 4; 
                    int rdlen = (resp[idx] << 8) | resp[idx+1];
                    idx += 2;
                    if (rdlen == 4 && idx + 4 <= r) {
                        out_ip->type = SL_IPV4;
                        memcpy(out_ip->ip.v4.bytes, &resp[idx], 4);
                        printf("MQTT: Manual DNS: DNS response parsed successfully\\r\\n");
                        close(sock);
                        return true;
                    }
                }
            }
        }
        printf("MQTT: ERROR: DNS parsing failed or no answers\\r\\n");
    }
    
    close(sock);
    return false;
}
'''
    
    # We will replace the entire manual_dns_resolve block in mqtt_manager.c
    start_str = 'static bool manual_dns_resolve('
    end_str = 'bool mqtt_manager_connect(void)'
    
    start_idx = content.find(start_str)
    end_idx = content.find(end_str)
    
    if start_idx != -1 and end_idx != -1:
        content = content[:start_idx] + new_dns + '\\n' + content[end_idx:]
    else:
        print("Could not find bounds")
        sys.exit(1)
        
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
