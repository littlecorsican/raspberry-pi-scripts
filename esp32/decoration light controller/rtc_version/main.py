from machine import Pin, I2C, lightsleep
import time
import json
import os

# --- Hardcoded Settings ---
ACTIVE_DURATION_MINS = 8 * 60   # 8 hours active window (480 mins)
SAVED_INTERVAL_MINS = 30        # 30 minutes MOSFET ON time per PIR trigger

# --- Pin Definitions ---
SDA_PIN = 0
SCL_PIN = 1
RTC_PWR_PIN = 2
PIR_PIN = 14
MOSFET_PIN = 15
SET_BTN_PIN = 16
LED_PIN = 25                    # Built-in Pico LED for visual feedback

CONFIG_FILE = "config.json"
DS3231_ADDR = 0x68

# --- Hardware Setup ---
rtc_pwr = Pin(RTC_PWR_PIN, Pin.OUT, value=1)
pir = Pin(PIR_PIN, Pin.IN, Pin.PULL_DOWN)
mosfet = Pin(MOSFET_PIN, Pin.OUT, value=0)
set_btn = Pin(SET_BTN_PIN, Pin.IN, Pin.PULL_UP)
led = Pin(LED_PIN, Pin.OUT, value=0)

i2c = I2C(0, sda=Pin(SDA_PIN), scl=Pin(SCL_PIN), freq=400000)

# --- Helper Functions ---
def blink_led(times, delay_ms=150):
    for _ in range(times):
        led.value(1)
        time.sleep_ms(delay_ms)
        led.value(0)
        time.sleep_ms(delay_ms)

def bcd_to_dec(val):
    return ((val >> 4) * 10) + (val & 0x0F)

def get_rtc_time():
    rtc_pwr.value(1)
    time.sleep_ms(10)
    data = i2c.readfrom_mem(DS3231_ADDR, 0x00, 7)
    rtc_pwr.value(0)
    
    sec = bcd_to_dec(data[0] & 0x7F)
    minute = bcd_to_dec(data[1])
    hour = bcd_to_dec(data[2] & 0x3F)
    return hour, minute, sec

def save_current_time_as_start():
    hour, minute, sec = get_rtc_time()
    start_mins = (hour * 60) + minute
    config = {"start_mins": start_mins}
    with open(CONFIG_FILE, "w") as f:
        json.dump(config, f)
    
    end_mins = (start_mins + ACTIVE_DURATION_MINS) % 1440
    print(f"NEW SCHEDULE SAVED! Start: {hour:02d}:{minute:02d} | End: {end_mins//60:02d}:{end_mins%60:02d}")
    blink_led(3, 200)  # 3 blinks = confirmed!
    return start_mins

def load_start_mins():
    if CONFIG_FILE in os.listdir():
        try:
            with open(CONFIG_FILE, "r") as f:
                data = json.load(f)
                if "start_mins" in data:
                    return int(data["start_mins"])
        except Exception:
            pass
    return None

def check_set_button(current_start_mins):
    if set_btn.value() == 0:
        time.sleep_ms(50)  # Debounce
        if set_btn.value() == 0:
            new_start = save_current_time_as_start()
            # Wait for button release so it doesn't trigger twice
            while set_btn.value() == 0:
                time.sleep_ms(20)
            return new_start
    return current_start_mins

def is_within_8hr_window(curr_mins, start_mins):
    # Calculate how many minutes have passed since start_time (handles midnight wrap-around)
    elapsed_mins = (curr_mins - start_mins) % 1440
    return elapsed_mins < ACTIVE_DURATION_MINS

# --- Main Program ---
start_mins = load_start_mins()

# If never configured yet, wait for the user to press the button at the desired start time
while start_mins is None:
    print("Waiting for button press on GP16 to set start_time...")
    blink_led(1, 100)
    time.sleep_ms(900)
    start_mins = check_set_button(None)

active_interval_ms = SAVED_INTERVAL_MINS * 60 * 1000
mosfet_active = False
mosfet_off_time = 0

end_mins = (start_mins + ACTIVE_DURATION_MINS) % 1440
print(f"Loaded Schedule -> Start: {start_mins//60:02d}:{start_mins%60:02d} | End: {end_mins//60:02d}:{end_mins%60:02d}")

while True:
    # Check if user pressed button to set a new start_time
    start_mins = check_set_button(start_mins)
    
    hour, minute, sec = get_rtc_time()
    curr_mins = (hour * 60) + minute
    
    if not is_within_8hr_window(curr_mins, start_mins):
        # Outside the 8-hour active window -> Turn off MOSFET and sleep
        if mosfet_active:
            mosfet.value(0)
            mosfet_active = False
            
        mins_until_start = (start_mins - curr_mins) % 1440
        if mins_until_start == 0:
            mins_until_start = 1440
            
        sleep_seconds = (mins_until_start * 60) - sec
        print(f"[{hour:02d}:{minute:02d}:{sec:02d}] Off-hours. Sleeping ({sleep_seconds}s until start)...")
        
        # Sleep in 5-second chunks so pressing GP16 wakes/triggers quickly
        chunk_ms = min(sleep_seconds, 5) * 1000
        if chunk_ms > 0:
            lightsleep(chunk_ms)
        continue

    # --- Inside 8-Hour Active Window ---
    if pir.value() == 1:
        if not mosfet_active:
            print(f"[{hour:02d}:{minute:02d}:{sec:02d}] PIR triggered! MOSFET HIGH for 30 mins.")
            mosfet.value(1)
            mosfet_active = True
        # Reset/extend the 30-minute timer whenever motion is detected
        mosfet_off_time = time.ticks_add(time.ticks_ms(), active_interval_ms)

    if mosfet_active and time.ticks_diff(time.ticks_ms(), mosfet_off_time) >= 0:
        print(f"[{hour:02d}:{minute:02d}:{sec:02d}] 30 mins elapsed. MOSFET LOW.")
        mosfet.value(0)
        mosfet_active = False

    time.sleep_ms(100)
