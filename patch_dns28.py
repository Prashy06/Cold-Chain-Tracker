import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    # We want to print exactly what is happening in the callback if it fires
    target = '''    printf("MQTT: Manual DNS: async callback invoked, length=%lu\\r\\n", (unsigned long)length);'''
    replacement = '''    printf("MQTT: Manual DNS: async callback invoked, length=%lu\\r\\n", (unsigned long)length);'''

    content = content.replace(target, replacement)
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
