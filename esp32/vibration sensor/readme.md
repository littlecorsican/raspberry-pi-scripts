# vibration sensor


### useful links
https://www.lazada.com.my/products/i4623744322-s26021805676.html
https://www.lazada.com.my/products/i4289185182-s24222405388.html


### description


The ESP32 sleeps in deep sleep (~10 uA) and is woken by the vibration sensor
(ext0 wakeup). On wake it connects to WiFi, sends an HTTPS POST with a JSON
body to the Lambda Function URL (authenticated with the `x-api-key` header),
then goes back to sleep.
 
Wiring (digital vibration module, e.g. SW-420 / SW-18010P):
  Sensor VCC -> 3V3
  Sensor GND -> GND
  Sensor DO  -> GPIO 27   (must be an RTC-capable pin for deep sleep wakeup)
 
Every wakeup is a fresh boot, so all the work happens in setup(); loop() is unused.