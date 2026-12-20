# ESP32-C3 Super Mini Bluetooth T9 Keypad — Build & Setup Reference

## 1. Hardware & Wiring Map
* **Microcontroller:** nologo ESP32-C3 Super Mini
* **Keypad:** 16-Key 4x4 Matrix Membrane Keypad (10-hole header with `NC` on both outer ends)

### Pinout Table (Front of Keypad, Left to Right)
Skip **Hole 1 (`NC`)** and **Hole 10 (`NC`)**. Connect the inner 8 holes to strapping-free GPIOs on the ESP32-C3:

| Keypad Hole | Keypad Label | Matrix Function | ESP32-C3 GPIO | Code Array |
| :--- | :--- | :--- | :--- | :--- |
| **Hole 1** | `NC` | No Connection | *Leave empty* | — |
| **Hole 2** | `C1` | Column 1 (`1, 4, 7, *`) | **GPIO 5** | `colPins` |
| **Hole 3** | `C2` | Column 2 (`2, 5, 8, 0`) | **GPIO 6** | `colPins` |
| **Hole 4** | `C3` | Column 3 (`3, 6, 9, #`) | **GPIO 7** | `colPins` |
| **Hole 5** | `C4` | Column 4 (`A, B, C, D`) | **GPIO 10** | `colPins` |
| **Hole 6** | `L1` | Row 1 (`1, 2, 3, A`) | **GPIO 0** | `rowPins` |
| **Hole 7** | `L2` | Row 2 (`4, 5, 6, B`) | **GPIO 1** | `rowPins` |
| **Hole 8** | `L3` | Row 3 (`7, 8, 9, C`) | **GPIO 3** | `rowPins` |
| **Hole 9** | `L4` | Row 4 (`*, 0, #, D`) | **GPIO 4** | `rowPins` |
| **Hole 10** | `NC` | No Connection | *Leave empty* | — |

> **Note:** Avoid GPIO 2, 8, and 9 for keypad wiring—they are boot strapping pins, and GPIO 8 is wired to the onboard blue LED.

---

## 2. Critical Arduino IDE & Library Setup (Avoids Pairing Failures)
To prevent the *"Incorrect PIN or passkey, couldn't pair"* error on Android/iOS, **do not use ESP32 Board Core 3.x** with the standard Bluedroid `ESP32-BLE-Keyboard` library:

1. **ESP32 Board Package Version:**
   * Open **Tools → Board → Boards Manager**, search for **`esp32`** (by Espressif Systems), and install version **`2.0.17`**.
2. **Board Settings:**
   * **Board:** `ESP32C3 Dev Module`
   * **USB CDC On Boot:** `Enabled` *(required to see Serial Monitor output over USB)*
3. **Libraries Required:**
   * **`Keypad`** (by Mark Stanley, Alexander Brevig) — install via Library Manager.
   * **`ESP32 BLE Keyboard`** (by T-vK) — install via Library Manager/ZIP.
   * **Important check in `BleKeyboard.cpp`:** Ensure `#define USE_NIMBLE` stays commented out in `BleKeyboard.h`, and ensure `BleKeyboard.cpp` uses `std::string` (`hid->manufacturer()->setValue(deviceManufacturer);`) rather than `String(...)`.

---

## 3. Final Production Code
This sketch includes:
* **T9 Multi-Tap Alphabet Mode** (800 ms cycle window) & **Number Mode**
* **Shared Function Keys:** Backspace (`S4`), Enter (`S8`), Spacebar (`S12`), Left/Right Arrows (`S14`/`S15`), and Mode Swap (`S16`)
* **Serial Monitor Debugging** (115200 baud)
* **Power Bank Keep-Alive Pulse** (brief 120 ms CPU + onboard LED burst every 12 seconds to prevent auto-shutoff)

```cpp
#include <BleKeyboard.h>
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

// Strapping-free GPIO pins on ESP32-C3 Super Mini
byte rowPins[ROWS] = {0, 1, 3, 4};   // L1, L2, L3, L4 (Holes 6, 7, 8, 9)
byte colPins[COLS] = {5, 6, 7, 10};  // C1, C2, C3, C4 (Holes 2, 3, 4, 5)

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
const int LED_PIN = 8; // Onboard blue LED on ESP32-C3 Super Mini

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
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH); // Start with LED off
  
  delay(1000);
  Serial.println("ESP32-T9-Keypad ready. Press any key...");
  bleKeyboard.begin();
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
```

---

## 4. Keymap Cheat Sheet (`S1–S16`)

| Grid Position | Physical Label | Code ID | Alphabet Mode | Number Mode |
| :--- | :--- | :--- | :--- | :--- |
| **Row 1, Col 1** (`S1`) | `1` | `'1'` | `a b c` | `1` |
| **Row 1, Col 2** (`S2`) | `2` | `'2'` | `d e f` | `2` |
| **Row 1, Col 3** (`S3`) | `3` | `'3'` | `g h i` | `3` |
| **Row 1, Col 4** (`S4`) | `A` | `'4'` | **Backspace** | **Backspace** |
| **Row 2, Col 1** (`S5`) | `4` | `'5'` | `j k l` | `4` |
| **Row 2, Col 2** (`S6`) | `5` | `'6'` | `m n o` | `5` |
| **Row 2, Col 3** (`S7`) | `6` | `'7'` | `p q r` | `6` |
| **Row 2, Col 4** (`S8`) | `B` | `'8'` | **Enter** | **Enter** |
| **Row 3, Col 1** (`S9`) | `7` | `'9'` | `s t u` | `7` |
| **Row 3, Col 2** (`S10`) | `8` | `'A'` | `v w x` | `8` |
| **Row 3, Col 3** (`S11`) | `9` | `'B'` | `y z` | `9` |
| **Row 3, Col 4** (`S12`) | `C` | `'C'` | **Spacebar** | **Spacebar** |
| **Row 4, Col 1** (`S13`) | `*` | `'D'` | `, . ? ! @ # $ %` | `0` |
| **Row 4, Col 2** (`S14`) | `0` | `'E'` | **Left Arrow** | **Left Arrow** |
| **Row 4, Col 3** (`S15`) | `#` | `'F'` | **Right Arrow** | **Right Arrow** |
| **Row 4, Col 4** (`S16`) | `D` | `'G'` | **Swap Mode** | **Swap Mode** |

---

## 5. Quick Troubleshooting Checklist for Future Builds
* **Phone says *"Incorrect PIN or passkey"*:** Confirm ESP32 board core is **`2.0.17`** (not `3.x`), toggle phone Bluetooth OFF/ON to clear cached bond keys, and press `RST` on the ESP32-C3.
* **Serial Monitor shows no output:** Set **Tools → USB CDC On Boot → Enabled** before uploading.
* **Keys type wrong letters/rows:** Swap `rowPins` and `colPins` in code if `C1–C4` and `L1–L4` were wired in reverse order.
* **Power bank still shuts off:** Add a **47 Ω–100 Ω resistor** between a spare GPIO (e.g., `GPIO 20`) and `GND`, and pulse that pin `HIGH` inside `keepPowerBankAwake()`.
