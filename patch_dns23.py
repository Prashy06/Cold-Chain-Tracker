import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    if '#include "select.h"' not in content:
        content = content.replace('#include "socket.h"', '#include "socket.h"\\n#include "select.h"')
    
    with open(filepath, 'w') as f:
        f.write(content)

patch('Network/mqtt_manager.c')
