#include <stdio.h>

#include "cmsis_os2.h"

#include "sl_net.h"
#include "sl_net_wifi_types.h"
#include "sl_net_default_values.h"
#include "sl_wifi.h"

#include "wifi_manager.h"
#include "Network/mqtt_manager.h"
#include "sl_si91x_socket_utility.h"
#include "sl_si91x_core_utilities.h"
#include <errno.h>

static const sl_wifi_device_configuration_t client_configuration = {
    .boot_option = LOAD_NWP_FW,
    .mac_address = NULL,
    .band        = SL_SI91X_WIFI_BAND_2_4GHZ,
    .boot_config = {
        .oper_mode              = SL_SI91X_CLIENT_MODE,
        .coex_mode              = SL_SI91X_WLAN_ONLY_MODE,
        .feature_bit_map        = (SL_SI91X_FEAT_SECURITY_PSK | SL_SI91X_FEAT_AGGREGATION),
        .tcp_ip_feature_bit_map = (SL_SI91X_TCP_IP_FEAT_DHCPV4_CLIENT | SL_SI91X_TCP_IP_FEAT_DNS_CLIENT
                                   | SL_SI91X_TCP_IP_FEAT_SSL | SL_SI91X_TCP_IP_FEAT_EXTENSION_VALID),
        .custom_feature_bit_map     = SL_SI91X_CUSTOM_FEAT_EXTENTION_VALID,
        .ext_custom_feature_bit_map = (SL_SI91X_EXT_FEAT_SSL_VERSIONS_SUPPORT | SL_SI91X_EXT_FEAT_XTAL_CLK
                                       | SL_SI91X_EXT_FEAT_UART_SEL_FOR_DEBUG_PRINTS | MEMORY_CONFIG),
        .bt_feature_bit_map         = 0,
        .ext_tcp_ip_feature_bit_map = (SL_SI91X_EXT_TCP_IP_WINDOW_SCALING | SL_SI91X_EXT_TCP_IP_TOTAL_SELECTS(10)
                                       | SL_SI91X_EXT_TCP_IP_FEAT_SSL_THREE_SOCKETS
                                       | SL_SI91X_EXT_TCP_IP_FEAT_SSL_MEMORY_CLOUD | SL_SI91X_EXT_EMB_MQTT_ENABLE),
        .ble_feature_bit_map        = 0,
        .ble_ext_feature_bit_map    = 0,
        .config_feature_bit_map     = 0
    }
};

void wifi_manager_init(void)
{
    /* Nothing to initialize yet. */
}

bool wifi_manager_connect(void)
{
    sl_status_t status;
    sl_net_wifi_client_profile_t profile = { 0 };
    uint32_t tick_start = osKernelGetTickCount();

    printf("[MQTT_DIAG 02] START: Wi-Fi Prerequisite (tick=%lu)\r\n", (unsigned long)tick_start);
    printf("[MQTT_DIAG 02] Details: Initializing network client and establishing AP link...\r\n");

    /* On a warm restart (wakeup from deep sleep), sl_net_init returns
     * SL_STATUS_ALREADY_INITIALIZED. In that case we must deinit first so
     * the NWP reloads into a clean state before reconnecting. */
    status = sl_net_init(SL_NET_WIFI_CLIENT_INTERFACE, &client_configuration, NULL, NULL);
    if (status == SL_STATUS_ALREADY_INITIALIZED)
    {
        printf("Wi-Fi: already initialized, deiniting for clean restart\r\n");
        sl_net_deinit(SL_NET_WIFI_CLIENT_INTERFACE);

        status = sl_net_init(SL_NET_WIFI_CLIENT_INTERFACE, &client_configuration, NULL, NULL);

        /* Allow the NWP TCP/IP stack (including DNS client) to fully restart
         * after the deinit/init cycle before any DNS queries are attempted.
         * Without this delay, sl_net_dns_resolve_hostname() returns 0x7
         * (SL_STATUS_FAIL) because the DNS engine inside the NWP firmware
         * hasn't finished initialising. */
        if (status == SL_STATUS_OK) {
            printf("Wi-Fi: waiting 500 ms for NWP DNS stack to settle\r\n");
            osDelay(500);
        }
    }

    if (status != SL_STATUS_OK)
    {
        printf("[MQTT_DIAG 02] STATUS/ERROR: FAILED! func=sl_net_init, status=0x%04lX, errno=%d, fw_status=0x%04lX\r\n",
               (unsigned long)status, errno, (unsigned long)sl_si91x_get_saved_firmware_status());
        printf("[MQTT_DIAG 02] RESULT: Wi-Fi init failed (0x%lX)\r\n", (unsigned long)status);
        printf("[MQTT_DIAG 02] END: Wi-Fi Prerequisite FAILED (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
        mqtt_diag_record_wifi(false, false, "0.0.0.0", "0.0.0.0", "0.0.0.0");
        return false;
    }

    status = sl_net_up(SL_NET_WIFI_CLIENT_INTERFACE, SL_NET_DEFAULT_WIFI_CLIENT_PROFILE_ID);
    if (status != SL_STATUS_OK)
    {
        printf("[MQTT_DIAG 02] STATUS/ERROR: FAILED! func=sl_net_up, status=0x%04lX, errno=%d, fw_status=0x%04lX\r\n",
               (unsigned long)status, errno, (unsigned long)sl_si91x_get_saved_firmware_status());
        printf("[MQTT_DIAG 02] RESULT: Wi-Fi link up failed (0x%lX)\r\n", (unsigned long)status);
        printf("[MQTT_DIAG 02] END: Wi-Fi Prerequisite FAILED (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
        mqtt_diag_record_wifi(false, false, "0.0.0.0", "0.0.0.0", "0.0.0.0");
        return false;
    }

    status = sl_net_get_profile(SL_NET_WIFI_CLIENT_INTERFACE,
                                SL_NET_DEFAULT_WIFI_CLIENT_PROFILE_ID,
                                &profile);
    char ip_str[20] = "0.0.0.0";
    char gw_str[20] = "0.0.0.0";
    char mask_str[20] = "0.0.0.0";
    bool ip_ok = false;
    if (status == SL_STATUS_OK)
    {
        snprintf(ip_str, sizeof(ip_str), "%u.%u.%u.%u",
                 profile.ip.ip.v4.ip_address.bytes[0],
                 profile.ip.ip.v4.ip_address.bytes[1],
                 profile.ip.ip.v4.ip_address.bytes[2],
                 profile.ip.ip.v4.ip_address.bytes[3]);
        snprintf(gw_str, sizeof(gw_str), "%u.%u.%u.%u",
                 profile.ip.ip.v4.gateway.bytes[0],
                 profile.ip.ip.v4.gateway.bytes[1],
                 profile.ip.ip.v4.gateway.bytes[2],
                 profile.ip.ip.v4.gateway.bytes[3]);
        snprintf(mask_str, sizeof(mask_str), "%u.%u.%u.%u",
                 profile.ip.ip.v4.netmask.bytes[0],
                 profile.ip.ip.v4.netmask.bytes[1],
                 profile.ip.ip.v4.netmask.bytes[2],
                 profile.ip.ip.v4.netmask.bytes[3]);
        ip_ok = (profile.ip.ip.v4.ip_address.bytes[0] != 0);
        printf("IP Address: %s\r\n", ip_str);
    }
    printf("[MQTT_DIAG 02] RESULT: Wi-Fi connected, State=UP, IP=%s, Gateway=%s, Netmask=%s, DNS Server=DHCP assigned\r\n",
           ip_str, gw_str, mask_str);
    printf("[MQTT_DIAG 02] STATUS/ERROR: SUCCESS (status=0x0)\r\n");
    printf("[MQTT_DIAG 02] END: Wi-Fi Prerequisite Complete (tick=%lu)\r\n", (unsigned long)osKernelGetTickCount());
    mqtt_diag_record_wifi(true, ip_ok, ip_str, gw_str, mask_str);

    return true;
}

bool wifi_manager_disconnect(void)
{
    /* sl_wifi_disconnect() is synchronous: it returns SL_STATUS_OK only
     * after the NWP confirms the disconnect has completed. */
    sl_status_t status = sl_wifi_disconnect(SL_WIFI_CLIENT_INTERFACE);
    
    /* We MUST NOT call sl_net_deinit() here. 
     * Doing so would soft-reset the NWP into the ROM bootloader, leaving it 
     * running on the SOC PLL and preventing firmware-negotiated power save. */

    return (status == SL_STATUS_OK);
}
