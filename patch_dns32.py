import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''static void safe_close_async_udp(int sock) {
    sli_si91x_socket_t *s = sli_get_si91x_socket(sock);
    if (s != NULL) {
        s->state = INITIALIZED; // Bypass NWP SLI_WLAN_REQ_SOCKET_CLOSE command which hangs on async UDP sockets
    }
    safe_close_async_udp(sock); // This will now just free the host resources instantly
}'''

    replacement = '''static void safe_close_async_udp(int sock) {
    sli_si91x_socket_t *s = sli_get_si91x_socket(sock);
    if (s != NULL) {
        s->state = INITIALIZED; // Bypass NWP SLI_WLAN_REQ_SOCKET_CLOSE command which hangs on async UDP sockets
    }
    close(sock); // This will now just free the host resources instantly
}'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
