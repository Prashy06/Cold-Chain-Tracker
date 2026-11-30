import serial
import time
import sys
import threading
import subprocess

print('Opening COM6...')
ser = serial.Serial('COM6', 115200, timeout=1)

start_time = time.time()
while time.time() - start_time < 90:
    line = ser.readline()
    if line:
        print(line.decode('utf-8', errors='ignore').strip())
        sys.stdout.flush()
