import serial
import time

ser = serial.Serial('COM3', 9600)  # Укажите ваш порт
with open('arduino_log.txt', 'a') as f:
    while True:
        if ser.in_waiting:
            line = ser.readline().decode('utf-8').strip()
            f.write(f"{time.time()}: {line}\n")
            f.flush()