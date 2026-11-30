import sys, re

def clean(filepath, bad_obj):
    with open(filepath, 'r') as f:
        content = f.read()

    lines = content.split('\n')
    new_lines = []
    for line in lines:
        if bad_obj in line and ('OBJS += ' not in line and 'C_DEPS += ' not in line and 'C_SRCS += ' not in line):
            if line.strip().endswith('.o \\') or line.strip().endswith('.d \\') or line.strip().endswith('.c \\') or line.strip().endswith('.o') or line.strip().endswith('.d') or line.strip().endswith('.c'):
                continue
        if bad_obj in line and line.strip().endswith(bad_obj + '.o \\'): continue
        if bad_obj in line and line.strip().endswith(bad_obj + '.o'): continue
        if bad_obj in line and line.strip().endswith(bad_obj + '.d \\'): continue
        if bad_obj in line and line.strip().endswith(bad_obj + '.d'): continue
        if bad_obj in line and line.strip().endswith(bad_obj + '.c \\'): continue
        if bad_obj in line and line.strip().endswith(bad_obj + '.c'): continue
        new_lines.append(line)
    
    content = '\n'.join(new_lines)
    
    # Remove the compilation rule block
    pattern = re.compile(r'^([^\n]*' + bad_obj + r'\.o:.*?)(?=^[^\s]|\Z)', re.MULTILINE | re.DOTALL)
    content = pattern.sub('', content)

    with open(filepath, 'w') as f:
        f.write(content)

clean('GNU ARM v12.2.1 - Default/wiseconnect3_sdk_3.5.2/components/device/silabs/si91x/mcu/drivers/service/clock_manager/src/subdir.mk', 'sli_si91x_clock_manager')
clean('GNU ARM v12.2.1 - Default/wiseconnect3_sdk_3.5.2/components/device/silabs/si91x/mcu/drivers/peripheral_drivers/src/subdir.mk', 'sl_si91x_m4_ps')
clean('GNU ARM v12.2.1 - Default/wiseconnect3_sdk_3.5.2/components/device/silabs/si91x/mcu/drivers/systemlevel/src/subdir.mk', 'rsi_power_save')
