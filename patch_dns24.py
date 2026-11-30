import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''    // Diagnostic select() as requested by user
    printf("MQTT: Manual DNS: waiting for UDP response with select...\\r\\n");
    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(sock, &readfds);
    struct timeval tv = { .tv_sec = 2, .tv_usec = 0 }; // shorter timeout for diagnostic
    int sel_ret = select(sock + 1, &readfds, NULL, NULL, &tv);
    printf("MQTT: Manual DNS: select returned %d\\r\\n", sel_ret);
    if (sel_ret > 0 && FD_ISSET(sock, &readfds)) {
        printf("MQTT: Manual DNS: UDP socket readable\\r\\n");
    }'''

    replacement = '''    // Removed select() because it is not supported/appropriate for asynchronous callback-driven sockets'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
