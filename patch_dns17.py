import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''        printf("MQTT: [Debug] Calling recvfrom() now...\\r\\n");
        // Pass NULL for from/fromlen to prevent any potential driver crashes with sockaddr
        int r = recvfrom(sock, resp, sizeof(resp), 0, NULL, NULL);
        
        if (r < 0) {
            printf("MQTT: Manual DNS: recvfrom returned %d (errno=%d)\\r\\n", r, errno);'''

    replacement = '''        printf("MQTT: [Debug] Calling recv() now...\\r\\n");
        int r = recv(sock, resp, sizeof(resp), 0);
        
        if (r < 0) {
            printf("MQTT: Manual DNS: recv returned %d (errno=%d)\\r\\n", r, errno);'''
            
    content = content.replace(target, replacement)
    
    target2 = '''        } else {
            printf("MQTT: Manual DNS: recvfrom returned %d\\r\\n", r);
        }

        if (r == 0) {
            printf("MQTT: ERROR: recvfrom() returned 0 (connection closed)\\r\\n");'''

    replacement2 = '''        } else {
            printf("MQTT: Manual DNS: recv returned %d\\r\\n", r);
        }

        if (r == 0) {
            printf("MQTT: ERROR: recv() returned 0 (connection closed)\\r\\n");'''

    content = content.replace(target2, replacement2)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
