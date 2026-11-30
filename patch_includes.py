filepath = "Network/mqtt_manager.c"
with open(filepath, "r", encoding="utf-8") as f:
    content = f.read()

# Add the three missing headers after the existing socket includes block
target = '#include "sl_si91x_socket_utility.h"'
replacement = '#include "sl_si91x_socket_utility.h"\n#include "sl_rsi_utility.h"\n#include "sl_si91x_host_interface.h"'

if replacement not in content:
    content = content.replace(target, replacement, 1)

with open(filepath, "w", encoding="utf-8") as f:
    f.write(content)
print("OK")
