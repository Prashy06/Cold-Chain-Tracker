import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''        struct sockaddr_in from;
        memset(&from, 0, sizeof(from));
        socklen_t fromlen = sizeof(from);
        
        printf("MQTT: [Debug] Calling recvfrom() now...\\r\\n");
        int r = recvfrom(sock, resp, sizeof(resp), 0, (struct sockaddr*)&from, &fromlen);'''

    replacement = '''        printf("MQTT: [Debug] Calling recvfrom() now...\\r\\n");
        // Pass NULL for from/fromlen to prevent any potential driver crashes with sockaddr
        int r = recvfrom(sock, resp, sizeof(resp), 0, NULL, NULL);'''
        
    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
