#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    MQTT_STATE_DISCONNECTED = 0,
    MQTT_STATE_CONNECTING,
    MQTT_STATE_CONNECTED,
    MQTT_STATE_ERROR

} mqtt_state_t;

typedef void (*mqtt_command_handler_t)(const uint8_t *topic,
                                       uint16_t topic_length,
                                       const uint8_t *payload,
                                       uint32_t payload_length);

void mqtt_manager_init(void);
bool mqtt_manager_connect(void);
void mqtt_manager_disconnect(void);
bool mqtt_manager_publish(const char *topic,
                          const uint8_t *payload,
                          uint32_t payload_length,
                          bool retained);
void mqtt_manager_set_command_handler(mqtt_command_handler_t handler);
mqtt_state_t mqtt_manager_get_state(void);
bool mqtt_manager_has_published(void);
void mqtt_manager_clear_published(void);

/* MQTT End-to-End Diagnostic Helpers */
void mqtt_manager_set_retry_count(uint8_t count);
void mqtt_diag_record_wifi(bool wifi_ok, bool ip_ok, const char *ip, const char *gw, const char *mask);
void mqtt_diag_print_summary(void);

#endif /* MQTT_MANAGER_H */
