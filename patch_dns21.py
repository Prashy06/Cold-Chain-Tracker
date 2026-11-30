import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()
    
    target = '''#include "sl_si91x_socket_types.h"
extern int sl_si91x_socket_async(int family, int type, int protocol, sl_si91x_socket_receive_data_callback_t callback);'''

    replacement = '''#include "sl_si91x_socket_utility.h"'''
    
    content = content.replace(target, replacement)
    content = content.replace('sl_si91x_socket_async', 'sli_si91x_socket')
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
