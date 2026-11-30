import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    safe_close = '''static void safe_close_async_udp(int sock) {
    sli_si91x_socket_t *s = sli_get_si91x_socket(sock);
    if (s != NULL) {
        s->state = INITIALIZED; // Bypass NWP SLI_WLAN_REQ_SOCKET_CLOSE command which hangs on async UDP sockets
    }
    close(sock); // This will now just free the host resources instantly
}

static bool manual_dns_resolve(const char* hostname, sl_ip_address_t* out_ip) {'''

    content = content.replace('static bool manual_dns_resolve(const char* hostname, sl_ip_address_t* out_ip) {', safe_close)
    
    # Replace all instances of close(sock) inside manual_dns_resolve with safe_close_async_udp(sock)
    # (And same for close(ntp_sock))
    
    # We will do this carefully by replacing close(sock) and close(ntp_sock) directly
    content = content.replace('close(sock);', 'safe_close_async_udp(sock);')
    content = content.replace('close(ntp_sock);', 'safe_close_async_udp(ntp_sock);')

    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
