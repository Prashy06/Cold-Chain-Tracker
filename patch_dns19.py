import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()
    
    content = content.replace('#include "sl_si91x_socket.h"', '''#include "sl_si91x_socket_types.h"
extern int sl_si91x_socket_async(int family, int type, int protocol, sl_si91x_socket_receive_data_callback_t callback);''')
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
