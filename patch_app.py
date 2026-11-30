import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    target = '''                else
                {
                    printf("wifi_manager_connect() returned FALSE\\r\\n");
                    printf("Wi-Fi connect failed, will retry next cycle\\r\\n");
                }
            }
            printf("Changing state to APP_READ_TEMPERATURE\\r\\n");
            current_state = APP_READ_TEMPERATURE;
            break;'''

    replacement = '''                else
                {
                    printf("wifi_manager_connect() returned FALSE\\r\\n");
                    printf("Wi-Fi connect failed, will retry\\r\\n");
                    break; /* Remain in APP_CONNECT_WIFI */
                }
            }
            
            /* Only reach here if already connected or just successfully connected */
            printf("Changing state to APP_READ_TEMPERATURE\\r\\n");
            current_state = APP_READ_TEMPERATURE;
            break;'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Application/application_manager.c')
