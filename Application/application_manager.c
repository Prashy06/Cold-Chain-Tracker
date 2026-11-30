#include <stdio.h>
#include <string.h>

#include "application_manager.h"
#include "Network/wifi_manager.h"
#include "Network/mqtt_manager.h"
#include "Power/power_manager.h"
#include "Power/sleep_config.h"
#include "Sensor/temperature_manager.h"
#include "Sensor/humidity_manager.h"
#include "Storage/checkpoint_manager.h"
#include "sl_si91x_mqtt_config.h"
#include "cmsis_os2.h"

#define POWER_LOW_THRESHOLD_V   2.8f
#define TEMP_ALERT_HIGH_C       8.0f
#define TEMP_ALERT_LOW_C        0.0f

static app_state_t current_state = APP_BOOT;
static checkpoint_data_t checkpoint_data;
static bool wifi_connected = false;
static bool checkpoint_loaded = false;
static uint32_t cycle_count = 0;

static void on_mqtt_command(const uint8_t *topic,
                            uint16_t topic_length,
                            const uint8_t *payload,
                            uint32_t payload_length)
{
    (void)topic;
    (void)topic_length;

    printf("Command received (%lu bytes): ", (unsigned long)payload_length);
    for (uint32_t i = 0; i < payload_length; i++)
    {
        printf("%c", payload[i]);
    }
    printf("\r\n");

    /* Placeholder for future mesh command dispatch. */
    checkpoint_data.last_command_code = payload_length;
}

static void publish_telemetry(void)
{
    char payload[96];
    int length;

    float current_humidity = humidity_manager_get_humidity();

    length = snprintf(payload,
                      sizeof(payload),
                      "{\"temperature\":%.2f, \"humidity\":%.1f}",
                      (double)checkpoint_data.last_temperature,
                      (double)current_humidity);
    if (length < 0)
    {
        return;
    }

    printf("MQTT Payload: %s\r\n", payload);

    mqtt_manager_publish(MQTT_TELEMETRY_TOPIC,
                         (const uint8_t *)payload,
                         (uint32_t)length,
                         false);
}

void application_manager_init(void)
{
    printf("[MARKER] Before Wi-Fi init\r\n");
    wifi_manager_init();
    printf("[MARKER] After Wi-Fi init\r\n");
    printf("[MARKER] Before temperature init\r\n");
    temperature_manager_init();
    printf("[MARKER] After temperature init\r\n");
    printf("[MARKER] Before humidity init\r\n");
    humidity_manager_init();
    printf("[MARKER] After humidity init\r\n");
    printf("[MARKER] Before power manager init\r\n");
    power_manager_init();
    printf("[MARKER] After power manager init\r\n");
    printf("[MARKER] Before NVM3/checkpoint init\r\n");
    checkpoint_manager_init();
    printf("[MARKER] After NVM3/checkpoint init\r\n");
    printf("[MARKER] Before MQTT init\r\n");
    mqtt_manager_init();
    printf("[MARKER] After MQTT init\r\n");

    sleep_config_init();

    mqtt_manager_set_command_handler(on_mqtt_command);

    current_state = APP_BOOT;
    wifi_connected = false;
    checkpoint_loaded = false;
    cycle_count = 0;
    printf("Application manager initialized\r\n");
}

void application_manager_run(void)
{
    switch (current_state)
    {
        case APP_BOOT:
        {
            printf("Sequence: BOOT\r\n");
            printf("[DST] Wake/reset detected\r\n");
            printf("[CYCLE] Starting cycle after wake\r\n");
            
            /* NVM3 init/load deferred to APP_CONNECT_WIFI (common-flash limitation) */
            /* "?"? COLD BOOT (power-on or manual reset) "?"? */
            if (!checkpoint_loaded)
            {
                memset(&checkpoint_data, 0, sizeof(checkpoint_data));
                checkpoint_data.node_id = (uint32_t)MQTT_NODE_ID;
            }
            cycle_count = checkpoint_data.cycle_count;

            printf("\r\n");
            printf("Cycle count: %lu\r\n", (unsigned long)cycle_count);
            printf("\r\n");

            current_state = APP_CHECK_ENERGY;
            break;
        }

        case APP_CHECK_ENERGY:
            printf("Sequence: energy check\r\n");
            checkpoint_data.last_voltage = 3.3f;  // TODO: replace with real ADC voltage read
            current_state = APP_CONNECT_WIFI;
            break;

        case APP_CONNECT_WIFI:
            if (!wifi_connected)
            {
                printf("Sequence: Wi-Fi init\r\n");
                printf("Before wifi_manager_connect()\r\n");
                bool result = wifi_manager_connect();
                printf("After wifi_manager_connect()\r\n");

                if (result)
                {
                    printf("wifi_manager_connect() returned TRUE\r\n");
                    wifi_connected = true;
                    printf("Wi-Fi connected\r\n");

                    if (!checkpoint_manager_is_ready())
                    {
                        printf("Checkpoint: retrying NVM3 init after Wi-Fi\r\n");
                        checkpoint_manager_init();
                    }
                    if (checkpoint_manager_is_ready() && (!checkpoint_loaded))
                    {
                        checkpoint_loaded = checkpoint_manager_load(&checkpoint_data);
                        if (!checkpoint_loaded)
                        {
                            memset(&checkpoint_data, 0, sizeof(checkpoint_data));
                            checkpoint_data.node_id = (uint32_t)MQTT_NODE_ID;
                        }
                        cycle_count = checkpoint_data.cycle_count;
                        printf("Cycle start (count %lu)\r\n", (unsigned long)cycle_count);
                    }
                }
                else
                {
                    printf("wifi_manager_connect() returned FALSE\r\n");
                    printf("Wi-Fi connect failed, will retry\r\n");
                    break; /* Remain in APP_CONNECT_WIFI */
                }
            }
            
            /* Only reach here if already connected or just successfully connected */
            printf("Changing state to APP_READ_TEMPERATURE\r\n");
            current_state = APP_READ_TEMPERATURE;
            break;

        case APP_SEND_MQTT:
            printf("Entering MQTT state\r\n");
            if (!wifi_connected)
            {
                printf("Not connected to Wi-Fi, returning to APP_CONNECT_WIFI\r\n");
                current_state = APP_CONNECT_WIFI;
                break;
            }

            printf("Checking MQTT state...\r\n");
            mqtt_state_t mqtt_state = mqtt_manager_get_state();

            if (mqtt_state == MQTT_STATE_CONNECTING)
            {
                break;
            }
            else if (mqtt_state != MQTT_STATE_CONNECTED)
            {
                static uint8_t mqtt_retry_count = 0;

                if (mqtt_retry_count >= 5)
                {
                    /* Give up after 5 attempts – skip upload this cycle */
                    printf("MQTT: max retries reached, skipping upload this cycle\r\n");
                    mqtt_diag_print_summary();
                    mqtt_retry_count = 0;
                    current_state = APP_SAVE_CHECKPOINT;
                    break;
                }

                if (mqtt_state == MQTT_STATE_ERROR)
                {
                    printf("MQTT: error state, waiting 3s before retry %u/5\r\n", mqtt_retry_count + 1);
                    osDelay(3000);
                    /* Reset to DISCONNECTED so connect() is attempted again */
                    mqtt_manager_disconnect();
                }

                printf("Sequence: MQTT connect [attempt %u/5]\r\n", mqtt_retry_count + 1);
                mqtt_manager_set_retry_count(mqtt_retry_count + 1);
                if (!mqtt_manager_connect())
                {
                    printf("MQTT connect attempt failed\r\n");
                    mqtt_retry_count++;
                }
                else
                {
                    mqtt_retry_count = 0;
                }
                printf("Returned from mqtt_manager_connect()\r\n");
                break;
            }

            /* Connected - proceed to publish */
            if (checkpoint_data.last_voltage < POWER_LOW_THRESHOLD_V)
            {
                printf("Energy too low (%.2f V), skipping transmission\r\n",
                       (double)checkpoint_data.last_voltage);
                mqtt_manager_disconnect();
                current_state = APP_SAVE_CHECKPOINT;
            }
            else
            {
                mqtt_manager_clear_published();
                publish_telemetry();
                current_state = APP_WAIT_MQTT_PUBLISH;
            }
            break;

        case APP_READ_TEMPERATURE:
            printf("Sequence: Sensor read\r\n");
            temperature_manager_update();
            checkpoint_data.last_temperature = temperature_manager_get_temperature();
            if ((checkpoint_data.last_temperature > TEMP_ALERT_HIGH_C)
                || (checkpoint_data.last_temperature < TEMP_ALERT_LOW_C))
            {
                printf("Temperature alert: %.2f C\r\n", (double)checkpoint_data.last_temperature);
            }
            
            humidity_manager_update();
            
            printf("Changing state to APP_SEND_MQTT\r\n");
            current_state = APP_SEND_MQTT;
            break;

        case APP_WAIT_MQTT_PUBLISH:
            if (mqtt_manager_has_published())
            {
                printf("Sequence: MQTT publish completed\r\n");
            }
            else
            {
                printf("MQTT publish failed or incomplete\r\n");
            }

            /* Print end-to-end diagnostic summary table */
            mqtt_diag_print_summary();

            /* Properly disconnect/close the MQTT connection and clean up its socket/TLS resources. */
            printf("Sequence: MQTT disconnect\r\n");
            mqtt_manager_disconnect();

            /* Proceed to checkpoint logic before disconnecting Wi-Fi. */
            current_state = APP_SAVE_CHECKPOINT;
            break;

        case APP_SAVE_CHECKPOINT:
            cycle_count = checkpoint_data.cycle_count + 1;
            checkpoint_data.cycle_count = cycle_count;
            checkpoint_data.last_state = (uint32_t)current_state;
            checkpoint_manager_save(&checkpoint_data);

            /* Disconnect Wi-Fi after NVM3 save completes */
            printf("Sequence: Wi-Fi disconnect\r\n");
            if (wifi_manager_disconnect())
            {
                printf("WiFi disconnected\r\n");
            }
            else
            {
                printf("WiFi disconnect failed\r\n");
            }
            wifi_connected = false;

            current_state = APP_SLEEP;
            break;

        case APP_SLEEP:
            power_manager_sleep_cycle();
            osDelay(5000); /* Prevent tight looping on sleep error */
            break;
    }
}
