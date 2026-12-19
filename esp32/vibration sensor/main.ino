#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "driver/rtc_io.h"
#include "esp_sleep.h"

// ---------------------------------------------------------------------------
// Configuration (replace the placeholders)
// ---------------------------------------------------------------------------
const char* WIFI_SSID     = "<your_wifi_ssid>";
const char* WIFI_PASSWORD = "<your_wifi_password>";

const char* LAMBDA_URL = "https://<function-url-id>.lambda-url.<region>.on.aws/";
const char* API_KEY    = "65abbce2-c466-4c60-9e05-b28bf9d9ec9b";
const char* DEVICE_ID  = "esp32-vibration-1";

const gpio_num_t VIBRATION_PIN = GPIO_NUM_27;  // RTC-capable GPIO
const bool TRIGGER_ON_HIGH = true;             // set false if your module outputs LOW on vibration

const unsigned long WIFI_TIMEOUT_MS   = 15000;  // give up connecting after this
const unsigned long QUIET_MS          = 2000;   // sensor must be idle this long before re-arming
const unsigned long MAX_WAIT_IDLE_MS  = 30000;  // max time to wait for the sensor to go idle
const unsigned long STUCK_RETRY_S     = 30;     // if still active, re-check after this many seconds

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
bool sensorActive() {
  int level = digitalRead(VIBRATION_PIN);
  return TRIGGER_ON_HIGH ? (level == HIGH) : (level == LOW);
}

bool connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.printf("Connecting to WiFi '%s'", WIFI_SSID);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT_MS) {
    delay(250);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\nConnected, IP: %s\n", WiFi.localIP().toString().c_str());
    return true;
  }
  Serial.println("\nWiFi connection failed.");
  return false;
}

bool sendAlert() {
  WiFiClientSecure client;
  client.setInsecure();  // skips certificate validation; use client.setCACert(...) for production

  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(client, LAMBDA_URL)) {
    Serial.println("HTTP begin failed");
    return false;
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("x-api-key", API_KEY);

  String body = "{\"device\":\"" + String(DEVICE_ID) + "\","
                "\"event\":\"vibration_detected\","
                "\"rssi\":" + String(WiFi.RSSI()) + "}";

  int status = http.POST(body);
  if (status > 0) {
    Serial.printf("POST -> HTTP %d: %s\n", status, http.getString().c_str());
  } else {
    Serial.printf("POST failed: %s\n", http.errorToString(status).c_str());
  }
  http.end();

  return status >= 200 && status < 300;
}

// Wait until the sensor has been idle for QUIET_MS (or give up after MAX_WAIT_IDLE_MS).
// Returns true if the sensor is idle.
bool waitForIdle() {
  unsigned long start = millis();
  unsigned long idleSince = sensorActive() ? 0 : millis();

  while (millis() - start < MAX_WAIT_IDLE_MS) {
    if (sensorActive()) {
      idleSince = 0;
    } else {
      if (idleSince == 0) idleSince = millis();
      if (millis() - idleSince >= QUIET_MS) return true;
    }
    delay(20);
  }
  return false;
}

void goToSleep() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);

  if (sensorActive()) {
    // Still vibrating: waking on the pin would immediately retrigger, so sleep on a timer and re-check.
    Serial.printf("Sensor still active, sleeping %lu s before re-checking...\n", STUCK_RETRY_S);
    esp_sleep_enable_timer_wakeup(STUCK_RETRY_S * 1000000ULL);
  } else {
    Serial.println("Going to deep sleep, waiting for vibration...");
    esp_sleep_enable_ext0_wakeup(VIBRATION_PIN, TRIGGER_ON_HIGH ? 1 : 0);
    // Hold the line at its idle level while asleep to avoid false wakeups from a floating pin.
    if (TRIGGER_ON_HIGH) {
      rtc_gpio_pullup_dis(VIBRATION_PIN);
      rtc_gpio_pulldown_en(VIBRATION_PIN);
    } else {
      rtc_gpio_pulldown_dis(VIBRATION_PIN);
      rtc_gpio_pullup_en(VIBRATION_PIN);
    }
  }

  Serial.flush();
  esp_deep_sleep_start();
}

// ---------------------------------------------------------------------------
// Entry point: runs on every boot / wakeup
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(VIBRATION_PIN, INPUT);

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();

  if (cause == ESP_SLEEP_WAKEUP_EXT0) {
    Serial.println("Woke up: vibration detected, sending alert...");
    if (connectWiFi()) {
      sendAlert();
    }
    waitForIdle();  // let the vibration settle before re-arming
  } else if (cause == ESP_SLEEP_WAKEUP_TIMER) {
    Serial.println("Woke up: timer, re-checking sensor...");
    waitForIdle();
  } else {
    Serial.println("Power-on / reset, arming sensor.");
    waitForIdle();
  }

  goToSleep();
}

void loop() {
  // Never reached: the device goes back to deep sleep at the end of setup().
}
