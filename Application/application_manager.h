#ifndef APPLICATION_MANAGER_H
#define APPLICATION_MANAGER_H

typedef enum
{
    APP_BOOT = 0,
    APP_CHECK_ENERGY,
    APP_READ_TEMPERATURE,
    APP_CONNECT_WIFI,
    APP_SEND_MQTT,
    APP_WAIT_MQTT_PUBLISH,
    APP_SAVE_CHECKPOINT,
    APP_SLEEP

} app_state_t;

void application_manager_init(void);
void application_manager_run(void);

#endif
