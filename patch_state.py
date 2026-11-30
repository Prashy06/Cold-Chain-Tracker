import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    # 1. Update APP_CONNECT_WIFI to transition to APP_READ_TEMPERATURE
    content = content.replace('printf("Changing state to APP_SEND_MQTT\\r\\n");\n            current_state = APP_SEND_MQTT;', 'printf("Changing state to APP_READ_TEMPERATURE\\r\\n");\n            current_state = APP_READ_TEMPERATURE;')

    # 2. Update APP_READ_TEMPERATURE to transition to APP_SEND_MQTT and not publish
    old_read_temp = '''            humidity_manager_update();
            
            mqtt_manager_clear_published();
            publish_telemetry();
            current_state = APP_WAIT_MQTT_PUBLISH;
            break;'''
            
    new_read_temp = '''            humidity_manager_update();
            
            printf("Changing state to APP_SEND_MQTT\\r\\n");
            current_state = APP_SEND_MQTT;
            break;'''
    content = content.replace(old_read_temp, new_read_temp)

    # 3. Update APP_SEND_MQTT to publish
    old_send_mqtt = '''            /* Connected - proceed to DS18B20 read */
            if (checkpoint_data.last_voltage < POWER_LOW_THRESHOLD_V)
            {
                printf("Energy too low (%.2f V), skipping transmission\\r\\n",
                       (double)checkpoint_data.last_voltage);
                mqtt_manager_disconnect();
                current_state = APP_SAVE_CHECKPOINT;
            }
            else
            {
                current_state = APP_READ_TEMPERATURE;
            }'''
            
    new_send_mqtt = '''            /* Connected - proceed to publish */
            if (checkpoint_data.last_voltage < POWER_LOW_THRESHOLD_V)
            {
                printf("Energy too low (%.2f V), skipping transmission\\r\\n",
                       (double)checkpoint_data.last_voltage);
                mqtt_manager_disconnect();
                current_state = APP_SAVE_CHECKPOINT;
            }
            else
            {
                mqtt_manager_clear_published();
                publish_telemetry();
                current_state = APP_WAIT_MQTT_PUBLISH;
            }'''
    content = content.replace(old_send_mqtt, new_send_mqtt)

    with open(filepath, 'w') as f:
        f.write(content)

patch('Application/application_manager.c')
