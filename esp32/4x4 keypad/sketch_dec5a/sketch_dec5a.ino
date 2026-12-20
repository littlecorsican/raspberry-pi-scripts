#include <BleKeyboard.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <Keypad.h>

// Bluetooth device name shown on your phone
BleKeyboard bleKeyboard("ESP32-T9-Keypad", "Espressif", 100);

const byte ROWS = 4;
const byte COLS = 4;

// Key IDs for S1 to S16
char keys[ROWS][COLS] = {
  {'1', '2', '3', '4'}, // S1, S2, S3, S4
  {'5', '6', '7', '8'}, // S5, S6, S7, S8
  {'9', 'A', 'B', 'C'}, // S9, S10, S11, S12
  {'D', 'E', 'F', 'G'}  // S13, S14, S15, S16
};

// Update these two arrays if your L2-L4 / C2-C4 pins differ
byte rowPins[ROWS] = {5, 6, 7, 10};  // R1, R2, R3, R4
byte colPins[COLS] = {4, 3, 1, 0};   // C1, C2, C3, C4

Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// Mode & T9 Multi-Tap State Variables
bool isNumberMode = false;
char lastKey = 0;
int tapIndex = 0;
unsigned long lastTapTime = 0;
const unsigned long TAP_TIMEOUT = 800; // 800ms window to cycle letters

// Power Bank Keep-Alive Variables
unsigned long lastPingTime = 0;
const unsigned long PING_INTERVAL = 12000; // Every 12 seconds
const int LED_PIN = 8; // Onboard LED on ESP32-C3 Super Mini

void keepPowerBankAwake() {
  if (millis() - lastPingTime >= PING_INTERVAL) {
    lastPingTime = millis();
    digitalWrite(LED_PIN, LOW); // LED ON (active low)
    
    unsigned long burstStart = millis();
    volatile float dummy = 1.0;
    while (millis() - burstStart < 120) {
      dummy = dummy * 1.0001 + 0.5;
    }
    
    digitalWrite(LED_PIN, HIGH); // LED OFF
  }
}

// Character groups for Alphabet Mode
const char* keyChars(char k) {
  switch (k) {
    case '1': return "abc";       // S1
    case '2': return "def";       // S2
    case '3': return "ghi";       // S3
    case '5': return "jkl";       // S5
    case '6': return "mno";       // S6
    case '7': return "pqr";       // S7
    case '9': return "stu";       // S9
    case 'A': return "vwx";       // S10
    case 'B': return "yz";        // S11
    case 'D': return ",.?!@#$%";  // S13
    default:  return "";
  }
}

// Single characters for Number Mode
char keyNum(char k) {
  switch (k) {
    case '1': return '1'; // S1
    case '2': return '2'; // S2
    case '3': return '3'; // S3
    case '5': return '4'; // S5
    case '6': return '5'; // S6
    case '7': return '6'; // S7
    case '9': return '7'; // S9
    case 'A': return '8'; // S10
    case 'B': return '9'; // S11
    case 'D': return '0'; // S13
    default:  return 0;
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("ESP32-T9-Keypad ready. Press any key...");
  
  bleKeyboard.begin();
  BLEDevice::setPower(ESP_PWR_LVL_P3); // Prevents RF voltage sag during pairing

  // Force encrypted "Just Works" bonding so Android accepts HID keystrokes
  BLESecurity *pSecurity = new BLESecurity();
  pSecurity->setAuthenticationMode(ESP_LE_AUTH_BOND);
  pSecurity->setCapability(ESP_IO_CAP_NONE);
  pSecurity->setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
}

void loop() {
  // Periodic pulse to prevent power bank auto-shutoff
  keepPowerBankAwake();

  char key = keypad.getKey();

  // Reset multi-tap state if timeout expires
  if (lastKey != 0 && (millis() - lastTapTime > TAP_TIMEOUT)) {
    lastKey = 0;
    tapIndex = 0;
  }

  if (key) {
    bool connected = bleKeyboard.isConnected();
    Serial.print("Button pushed [Raw ID: ");
    Serial.print(key);
    Serial.print("] | BLE: ");
    Serial.print(connected ? "Connected" : "Disconnected");
    Serial.print(" -> ");

    // 1. Functional Keys (Same in both modes)
    if (key == '4') { // S4: Backspace
      Serial.println("Action: BACKSPACE");
      if (connected) bleKeyboard.write(KEY_BACKSPACE);
      lastKey = 0;
      return;
    }
    if (key == '8') { // S8: Enter
      Serial.println("Action: ENTER");
      if (connected) bleKeyboard.write(KEY_RETURN);
      lastKey = 0;
      return;
    }
    if (key == 'C') { // S12: Spacebar
      Serial.println("Action: SPACE");
      if (connected) bleKeyboard.write(' ');
      lastKey = 0;
      return;
    }
    if (key == 'E') { // S14: Left Arrow
      Serial.println("Action: LEFT ARROW");
      if (connected) bleKeyboard.write(KEY_LEFT_ARROW);
      lastKey = 0;
      return;
    }
    if (key == 'F') { // S15: Right Arrow
      Serial.println("Action: RIGHT ARROW");
      if (connected) bleKeyboard.write(KEY_RIGHT_ARROW);
      lastKey = 0;
      return;
    }
    if (key == 'G') { // S16: Swap Alphabet / Number Mode
      isNumberMode = !isNumberMode;
      Serial.print("Switched Mode to: ");
      Serial.println(isNumberMode ? "NUMBER MODE" : "ALPHABET MODE");
      lastKey = 0;
      tapIndex = 0;
      return;
    }

    // 2. Number Mode
    if (isNumberMode) {
      char num = keyNum(key);
      if (num != 0) {
        Serial.print("Sent Number: ");
        Serial.println(num);
        if (connected) bleKeyboard.write(num);
      }
      lastKey = 0;
    } 
    // 3. Alphabet Mode (T9 Multi-Tap)
    else {
      const char* chars = keyChars(key);
      int len = strlen(chars);
      
      if (len > 0) {
        if (key == lastKey && (millis() - lastTapTime <= TAP_TIMEOUT)) {
          if (connected) bleKeyboard.write(KEY_BACKSPACE);
          tapIndex = (tapIndex + 1) % len;
          Serial.print("Cycled Letter: ");
        } else {
          tapIndex = 0;
          Serial.print("Sent Letter: ");
        }
        
        Serial.println(chars[tapIndex]);
        if (connected) bleKeyboard.write(chars[tapIndex]);
        lastKey = key;
        lastTapTime = millis();
      }
    }
  }
}
