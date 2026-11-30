import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    new_dns = '''
#include "socket.h"

static bool manual_dns_resolve(const char* hostname, sl_ip_address_t* out_ip) {
    printf("MQTT: manual_dns_resolve() start\\r\\n");
    
    // 1. UDP socket creation
    printf("MQTT: [1] Creating UDP socket...\\r\\n");
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        printf("MQTT: ERROR: socket() failed\\r\\n");
        return false;
    }
    printf("MQTT: [1] Socket created successfully (fd=%d)\\r\\n", sock);

    // 2. socket configuration
    printf("MQTT: [2] Configuring SO_RCVTIMEO...\\r\\n");
    sl_si91x_time_value tv = { .tv_sec = 5, .tv_usec = 0 };
    int sockopt_ret = setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (sockopt_ret < 0) {
        printf("MQTT: ERROR: setsockopt(SO_RCVTIMEO) failed (ret=%d)\\r\\n", sockopt_ret);
        close(sock);
        return false;
    }
    printf("MQTT: [2] SO_RCVTIMEO configured to 5 seconds\\r\\n");

    // 4. DNS server address construction
    printf("MQTT: [4] Constructing 8.8.8.8 sockaddr...\\r\\n");
    struct sockaddr_in dns_server;
    dns_server.sin_family = AF_INET;
    dns_server.sin_port = htons(53);
    dns_server.sin_addr.s_addr = htonl(0x08080808); // 8.8.8.8

    // 3. DNS packet construction
    printf("MQTT: [3] Constructing DNS packet for %s...\\r\\n", hostname);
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
    printf("MQTT: [3] Packet constructed, length=%d\\r\\n", q_idx);

    // 5 & 6. UDP send
    printf("MQTT: [5] Calling sendto()...\\r\\n");
    int send_ret = sendto(sock, query, q_idx, 0, (struct sockaddr*)&dns_server, sizeof(dns_server));
    printf("MQTT: [6] sendto() returned %d\\r\\n", send_ret);
    if (send_ret < 0) {
        printf("MQTT: ERROR: sendto() failed\\r\\n");
        close(sock);
        return false;
    }

    // 7 & 8. UDP receive
    printf("MQTT: [7] Setup recvfrom() buffer...\\r\\n");
    uint8_t resp[512];
    struct sockaddr_in from;
    socklen_t fromlen = sizeof(from);
    
    printf("MQTT: [8] Calling recvfrom() (waiting up to 5s)...\\r\\n");
    int r = recvfrom(sock, resp, sizeof(resp), 0, (struct sockaddr*)&from, &fromlen);
    printf("MQTT: [9] recvfrom() returned %d\\r\\n", r);

    // 11. Socket close
    printf("MQTT: [11] Closing socket...\\r\\n");
    close(sock);

    if (r <= 0) {
        printf("MQTT: ERROR: recvfrom() timeout or error\\r\\n");
        return false;
    }

    // 10. DNS response parsing
    printf("MQTT: [10] Parsing DNS response...\\r\\n");
    if (r >= 16 && resp[0] == 0xAA && resp[1] == 0xAA) {
        int ancount = (resp[6] << 8) | resp[7];
        printf("MQTT: [10] Answer count = %d\\r\\n", ancount);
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
                    printf("MQTT: [10] Parsed IPv4 successfully\\r\\n");
                    return true;
                }
            }
        }
    }
    printf("MQTT: ERROR: DNS parsing failed or no answers\\r\\n");
    return false;
}
'''
    
    start_str = '#include "socket.h"'
    end_str = 'bool mqtt_manager_connect(void)'
    
    start_idx = content.find(start_str)
    end_idx = content.find(end_str)
    
    if start_idx != -1 and end_idx != -1:
        content = content[:start_idx] + new_dns + '\n' + content[end_idx:]
    else:
        print("Could not find bounds")
        sys.exit(1)
        
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
