#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include "time.h"

// --- Pin Definitions (Adjust for your specific ESP32 board) ---
const int PIR_PIN = 13;       // Input from PIR sensor
const int MOSFET_PIN = 12;    // Output to MOSFET trigger module
const int RESET_BTN_PIN = 14; // Button connected between GPIO 14 and GND

// --- Global Objects & Variables ---
Preferences preferences;
WebServer server(80);

String saved_ssid = "";
String saved_pass = "";
String saved_start = "";
String saved_end = "";
String saved_tz = "";
int saved_interval = 30;

bool isSetupMode = false;
unsigned long mosfetTurnOffTime = 0;
bool mosfetActive = false;

// --- HTML Web Form ---
const char* setupHTML = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>ESP32 Schedule Setup</title>
  <style>
    body { font-family: Arial, sans-serif; margin: 20px; max-width: 400px; }
    input { width: 100%; padding: 8px; margin: 6px 0 16px 0; box-sizing: border-box; }
    button { background-color: #28a745; color: white; padding: 10px; border: none; width: 100%; cursor: pointer; }
    small { color: #555; display: block; margin-top: -12px; margin-bottom: 14px; }
  </style>
</head>
<body>
  <h2>Device Configuration</h2>
  <form action="/save" method="POST">
    <label>Wi-Fi SSID:</label>
    <input type="text" name="ssid" required>

    <label>Wi-Fi Password:</label>
    <input type="password" name="password" required>

    <label>Start Time (24h):</label>
    <input type="time" name="start_time" required>

    <label>End Time (24h):</label>
    <input type="time" name="end_time" required>

    <label>Timezone (POSIX format):</label>
    <input type="text" name="timezone" value="MYT-8" required>
    <small>Examples: MYT-8 (Malaysia/SG), EST5EDT (US East), GMT0BST (UK)</small>

    <label>Active Interval (Minutes):</label>
    <input type="number" name="active_interval" min="1" max="1440" value="5" required>

    <button type="submit">Save & Restart</button>
  </form>
</body>
</html>
)rawliteral";

// --- Helper Functions ---

void clearPreferencesAndRestart() {
  Serial.println("Reset button pressed! Wiping persistent memory...");
  preferences.begin("config", false);
  preferences.clear();
  preferences.end();
  delay(500);
  ESP.restart();
}

void checkResetButton() {
  // Button uses INTERNAL_PULLUP, so LOW means pressed
  if (digitalRead(RESET_BTN_PIN) == LOW) {
    delay(50); // Simple debounce
    if (digitalRead(RESET_BTN_PIN) == LOW) {
      clearPreferencesAndRestart();
    }
  }
}

int timeStringToMinutes(String timeStr) {
  int colonIndex = timeStr.indexOf(':');
  if (colonIndex == -1) return 0;
  int hours = timeStr.substring(0, colonIndex).toInt();
  int minutes = timeStr.substring(colonIndex + 1).toInt();
  return (hours * 60) + minutes;
}

void goToDeepSleepSeconds(uint64_t sleepSeconds) {
  Serial.printf("Entering Deep Sleep for %llu seconds...\n", sleepSeconds);
  Serial.flush();
  // Ensure MOSFET is off before sleeping
  digitalWrite(MOSFET_PIN, LOW);
  esp_sleep_enable_timer_wakeup(sleepSeconds * 1000000ULL);
  esp_deep_sleep_start();
}

// --- Web Server Handlers ---

void handleRoot() {
  server.send(200, "text/html", setupHTML);
}

void handleSave() {
  String ssid = server.arg("ssid");
  String pass = server.arg("password");
  String startT = server.arg("start_time");
  String endT = server.arg("end_time");
  String tz = server.arg("timezone");
  String intervalStr = server.arg("active_interval");

  // Server-side validation: reject if any field is empty
  ssid.trim(); pass.trim(); startT.trim(); endT.trim(); tz.trim(); intervalStr.trim();
  
  if (ssid.length() == 0 || pass.length() == 0 || startT.length() == 0 || 
      endT.length() == 0 || tz.length() == 0 || intervalStr.toInt() <= 0) {
    server.send(400, "text/html", "<h3>Validation Error: All fields are required and interval must be > 0.</h3><a href='/'>Go Back</a>");
    return;
  }

  // Save to persistent flash memory
  preferences.begin("config", false);
  preferences.putString("ssid", ssid);
  preferences.putString("pass", pass);
  preferences.putString("start", startT);
  preferences.putString("end", endT);
  preferences.putString("tz", tz);
  preferences.putInt("interval", intervalStr.toInt());
  preferences.end();

  server.send(200, "text/html", "<h3>Saved! Device is restarting...</h3>");
  delay(1500);
  ESP.restart();
}

// --- Main Setup & Loop ---

void setup() {
  Serial.begin(115200);
  pinMode(PIR_PIN, INPUT);
  pinMode(MOSFET_PIN, OUTPUT);
  digitalWrite(MOSFET_PIN, LOW);
  pinMode(RESET_BTN_PIN, INPUT_PULLUP);

  // Check if user is holding reset button on boot
  checkResetButton();

  // Load saved values
  preferences.begin("config", true);
  saved_ssid = preferences.getString("ssid", "");
  saved_pass = preferences.getString("pass", "");
  saved_start = preferences.getString("start", "");
  saved_end = preferences.getString("end", "");
  saved_tz = preferences.getString("tz", "");
  saved_interval = preferences.getInt("interval", 5);
  preferences.end();

  // 2) If SSID is not filled in, start open AP
  if (saved_ssid == "") {
    Serial.println("No SSID found. Starting Open Access Point...");
    isSetupMode = true;
    WiFi.softAP("ESP32-Setup"); // No password parameter = Open AP
    Serial.print("AP IP Address: ");
    Serial.println(WiFi.softAPIP()); // Usually 192.168.4.1

    server.on("/", HTTP_GET, handleRoot);
    server.on("/save", HTTP_POST, handleSave);
    server.begin();
    return;
  }

  // 5a) Connect to Wi-Fi
  Serial.printf("Connecting to %s ", saved_ssid.c_str());
  WiFi.begin(saved_ssid.c_str(), saved_pass.c_str());
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    checkResetButton(); // Allow reset even while trying to connect
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("\nWi-Fi failed. Sleeping 5 minutes before retry...");
    goToDeepSleepSeconds(300);
  }
  Serial.println("\nWi-Fi Connected!");

  // 5b) Sync time via NTP with POSIX timezone
  configTzTime(saved_tz.c_str(), "pool.ntp.org", "time.nist.gov");
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 10000)) {
    Serial.println("Failed to obtain NTP time. Sleeping 1 minute to retry...");
    goToDeepSleepSeconds(60);
  }

  // Disconnect Wi-Fi now to save power during active monitoring
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);

  // Convert current time, start_time, and end_time to minutes from midnight
  int currentMins = (timeinfo.tm_hour * 60) + timeinfo.tm_min;
  int currentSecs = timeinfo.tm_sec;
  int startMins = timeStringToMinutes(saved_start);
  int endMins = timeStringToMinutes(saved_end);

  Serial.printf("Current Time: %02d:%02d:%02d | Start: %s | End: %s\n", 
                timeinfo.tm_hour, timeinfo.tm_min, currentSecs, saved_start.c_str(), saved_end.c_str());

  // Determine if we are inside the active window (handles overnight schedules like 22:00 to 06:00 too)
  bool isActiveWindow = false;
  if (startMins < endMins) {
    // Same-day schedule (e.g., 08:00 to 17:00)
    isActiveWindow = (currentMins >= startMins && currentMins < endMins);
  } else {
    // Overnight schedule (e.g., 20:00 to 06:00)
    isActiveWindow = (currentMins >= startMins || currentMins < endMins);
  }

  // 5c) Outside active window -> Calculate time until start_time and Deep Sleep
  if (!isActiveWindow) {
    int minsUntilStart = startMins - currentMins;
    if (minsUntilStart <= 0) {
      minsUntilStart += 1440; // Add 24 hours (1440 mins) if start_time is tomorrow
    }
    uint64_t sleepSeconds = (minsUntilStart * 60ULL) - currentSecs;
    goToDeepSleepSeconds(sleepSeconds);
  }

  // 5d) Inside active window -> Stay active until end_time
  Serial.println("Inside active schedule! Monitoring PIR sensor...");
}

void loop() {
  // Always check the physical reset button
  checkResetButton();

  // If in AP setup mode, handle web requests
  if (isSetupMode) {
    server.handleClient();
    return;
  }

  // 5e) Monitor PIR sensor while in active window
  if (digitalRead(PIR_PIN) == HIGH) {
    if (!mosfetActive) {
      Serial.println("Motion detected! Turning MOSFET HIGH.");
      digitalWrite(MOSFET_PIN, HIGH);
      mosfetActive = true;
    }
    // Reset/extend the timer whenever motion is detected
    mosfetTurnOffTime = millis() + (saved_interval * 60000UL);
  }

  // Turn off MOSFET once active_interval has elapsed without new motion
  if (mosfetActive && millis() >= mosfetTurnOffTime) {
    Serial.println("Active interval ended. Turning MOSFET LOW.");
    digitalWrite(MOSFET_PIN, LOW);
    mosfetActive = false;
  }

  // Check if current time has reached or passed end_time
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 10)) {
    int currentMins = (timeinfo.tm_hour * 60) + timeinfo.tm_min;
    int startMins = timeStringToMinutes(saved_start);
    int endMins = timeStringToMinutes(saved_end);

    bool stillActive = (startMins < endMins) 
      ? (currentMins >= startMins && currentMins < endMins)
      : (currentMins >= startMins || currentMins < endMins);

    if (!stillActive) {
      Serial.println("End time reached!");
      int minsUntilStart = startMins - currentMins;
      if (minsUntilStart <= 0) minsUntilStart += 1440;
      uint64_t sleepSeconds = (minsUntilStart * 60ULL) - timeinfo.tm_sec;
      goToDeepSleepSeconds(sleepSeconds);
    }
  }

  delay(100); // Small delay to keep CPU cool and debounce PIR
}
