import sys, re

def clean(filepath, bad_obj):
    with open(filepath, 'r') as f:
        content = f.read()

    # Remove bad_obj from OBJS += \ and C_DEPS += \
    content = re.sub(r'^\s*([^\n]*' + bad_obj + r'\.o\s*\\\n)', '', content, flags=re.MULTILINE)
    content = re.sub(r'^\s*([^\n]*' + bad_obj + r'\.d\s*\\\n)', '', content, flags=re.MULTILINE)

    # Remove the compilation rule block
    # Matches the rule target, followed by its commands, up until the next rule (which starts at beginning of line)
    pattern = re.compile(r'^([^\n]*' + bad_obj + r'\.o:.*?)(?=^[^\s]|\Z)', re.MULTILINE | re.DOTALL)
    content = pattern.sub('', content)

    with open(filepath, 'w') as f:
        f.write(content)

clean('GNU ARM v12.2.1 - Default/wiseconnect3_sdk_3.5.2/components/device/silabs/si91x/mcu/drivers/service/clock_manager/src/subdir.mk', 'sli_si91x_clock_manager')
clean('GNU ARM v12.2.1 - Default/wiseconnect3_sdk_3.5.2/components/device/silabs/si91x/mcu/drivers/peripheral_drivers/src/subdir.mk', 'sl_si91x_m4_ps')
clean('GNU ARM v12.2.1 - Default/wiseconnect3_sdk_3.5.2/components/device/silabs/si91x/mcu/drivers/systemlevel/src/subdir.mk', 'rsi_power_save')
