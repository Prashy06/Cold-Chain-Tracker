import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''            int ntp_send = sendto(ntp_sock, ntp_query, 48, 0, (struct sockaddr*)&ntp_server, sizeof(ntp_server));
            if (ntp_send == 48) {
                printf("MQTT: [Diagnostic] NTP sendto() result: success (sent 48 bytes)\\r\\n");'''

    replacement = '''            int ntp_send = sendto(ntp_sock, ntp_query, 48, 0, (struct sockaddr*)&ntp_server, sizeof(ntp_server));
            sl_status_t ntp_fw_status = sl_si91x_get_saved_firmware_status();
            if (ntp_send == 48) {
                printf("MQTT: [Diagnostic] NTP sendto() succeeded with return value 48\\r\\n");'''

    content = content.replace(target, replacement)

    target2 = '''            } else {
                printf("MQTT: [Diagnostic] NTP sendto() result: failed (errno=%d)\\r\\n", errno);
            }'''
    replacement2 = '''            } else {
                printf("MQTT: [Diagnostic] NTP sendto() FAILED: return=%d errno=%d fw_status=0x%lx\\r\\n",
                       ntp_send, errno, (unsigned long)ntp_fw_status);
            }'''
    content = content.replace(target2, replacement2)

    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
