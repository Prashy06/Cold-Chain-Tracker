import sys

def patch(filepath):
    with open(filepath, 'r') as f:
        content = f.read()

    # Add cmsis_os2.h
    if 'cmsis_os2.h' not in content:
        content = content.replace('#include <stdio.h>', '#include <stdio.h>\n#include "cmsis_os2.h"')

    # Replace the delay loop with osDelay
    old_delay = '''        // Wait for conversion (750ms for 12-bit)
        for (int i = 0; i < 750; i++) {
            delay_us(1000); 
        }'''
    new_delay = '''        // Wait for conversion (750ms for 12-bit)
        osDelay(800); // 800ms yield to RTOS instead of blocking'''
    
    content = content.replace(old_delay, new_delay)
    
    # Handle the 85C ignore logic
    old_calc = '''            int16_t raw_temp = (msb << 8) | lsb;
            current_temperature = (float)raw_temp / 16.0f;
            printf("DS18B20 Temp: %.2f C\\r\\n", (double)current_temperature);'''
            
    new_calc = '''            int16_t raw_temp = (msb << 8) | lsb;
            float temp_c = (float)raw_temp / 16.0f;
            if (temp_c == 85.0f) {
                printf("DS18B20 Temp: 85.00 C (Power-on default ignored)\\r\\n");
                // Do not update current_temperature
            } else {
                current_temperature = temp_c;
                printf("DS18B20 Temp: %.2f C\\r\\n", (double)current_temperature);
            }'''
            
    content = content.replace(old_calc, new_calc)

    with open(filepath, 'w') as f:
        f.write(content)

patch('Sensor/temperature_manager.c')
