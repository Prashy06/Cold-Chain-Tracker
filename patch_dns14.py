import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()
    
    content = content.replace('\\nbool mqtt_manager_connect', '\nbool mqtt_manager_connect')
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
