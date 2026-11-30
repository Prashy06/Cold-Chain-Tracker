import re
with open('Sensor/temperature_manager.c', 'r') as f:
    text = f.read()

# Fix literal newlines in printf strings
# Match printf("... \n ...");
text = re.sub(r'printf\("([^"]*?)\n\s*"', r'printf("\1\\r\\n"', text)

# Let's just fix them all properly by replacing literal newlines inside quotes.
def replacer(match):
    s = match.group(0)
    # replace literal \n inside string with \r\n
    return s.replace('\n', '\\r\\n')

# Actually, the string was just broken across lines because PowerShell interpolated 
.
with open('Sensor/temperature_manager.c', 'w') as f:
    f.write(text)
