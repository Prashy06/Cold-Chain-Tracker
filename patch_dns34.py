import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''        printf("MQTT: ERROR: Async UDP response timeout for DNS (8.8.8.8:53)\\r\\n");
        // close(sock); // omitted for diagnostic to prevent hang/reuse'''
        
    replacement = '''        printf("MQTT: ERROR: Async UDP response timeout for DNS (8.8.8.8:53)\\r\\n");
        // close(sock); // omitted for diagnostic to prevent hang/reuse
        printf("MQTT: [Diagnostic] DNS cleanup result: skipped (socket left open to prevent driver hang and ID reuse)\\r\\n");'''

    content = content.replace(target, replacement)
    
    target2 = '''            // close(ntp_sock); // omitted for diagnostic to prevent hang
            printf("MQTT: [Diagnostic] NTP socket close result: success\\r\\n");'''
            
    replacement2 = '''            // close(ntp_sock); // omitted for diagnostic to prevent hang
            printf("MQTT: [Diagnostic] NTP socket close result: skipped\\r\\n");'''

    content = content.replace(target2, replacement2)

    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
