import usb_hid
from adafruit_hid.mouse import Mouse
import time
import random
import board
import digitalio

# create mouse object
mouse = Mouse(usb_hid.devices)

# setup onboard LED for visual feedback
led = digitalio.DigitalInOut(board.LED)
led.direction = digitalio.Direction.OUTPUT

# wait for PC to recognize the HID device
time.sleep(2)
print("Random mouse mover started")

while True:
    # Blink LED when about to move
    led.value = True

    # generate movement random values -15 to 15 pixels
    x_move = random.randint(-15, 15)
    y_move = random.randint(-15, 15)

    # move the mouse
    mouse.move(x=x_move, y=y_move)
    print("moved mouse: x={}, y={}".format(x_move, y_move))

    # Turn off the LED
    led.value = False

    # wait 6 seconds
    time.sleep(6)
