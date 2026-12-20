/*
  Maker Nano (ATmega328P) + Waterproof Ultrasonic SR04T/SR04M

  A0 : Trig
  A1 : Echo
  A2 : mode switch (INPUT_PULLUP, other leg to GND)
       open   = NORMAL   (near = loud/bright)
       closed = INVERTED (far  = loud/bright, no echo = max)
  A3 : PowerBank keep-alive driver (see wiring below)
  D8 : piezo buzzer
  LEDs: D2-D7, D9-D13 (11 LEDs)

  NORMAL:
    LEDs   : >400cm off ... <=50cm all 11 on
    Buzzer : silent >=400cm, ramps up to max at <=50cm
  INVERTED:
    LEDs   : <=50cm off ... >=400cm all 11 on
    Buzzer : same as NORMAL (not affected by switch)

  BUZZER DEBOUNCE:
    The buzzer only fires after REQUIRED_HITS consecutive loop
    iterations where the "buzz-active" condition is true.
    A single non-active reading resets the counter.

  POWERBANK KEEP-ALIVE (A3) -- SKIP WHEN ALREADY LOADED:
    Every 15s A3 drives a ~100-150mA load for 300ms so the bank
    sees current and won't auto-shut-off. The pulse is SKIPPED on
    any iteration where the *previous* iteration was already drawing
    meaningful current:
       - previous iteration had the buzzer beeping (lastBuzzGated), OR
       - previous iteration had >= KEEPALIVE_SKIP_LED_COUNT LEDs lit.

    On such an iteration the 15s timer is also reset, so no pulse
    slips out immediately after the active period ends. This is the
    "block during a beep" behavior: pulses are pushed back to a
    full 15s window measured from the last active iteration. Pulses
    and beeps can never physically overlap anyway (pulse is at the
    top of loop, beep later in the same iteration), but this rule
    prevents a pulse from landing in the middle of a beep *sequence*.

    WIRING (recommended, ~100-150mA per pulse):
      A3 ---[1k]--- B(2N2222)
                    C --- 47ohm 1W --- +5V
                    E --- GND
      (2N2222 pinout flat side toward you: E-B-C left to right.)

    Minimal alternative (only works on sensitive banks, ~20mA):
      A3 ---[150]--- LED --- GND

    Power budget: ~3mA average extra draw (150mA * 0.3s / 15s).

  TUNING KEEPALIVE_SKIP_LED_COUNT:
    Default 9 (~126mA at 14mA/LED) is comfortably above most bank
    thresholds. Raise to numLeds for max safety (only skip when all
    LEDs lit). Lower if your LEDs are brighter than 14mA.
    Caveat: in INVERTED mode a *near* object lights 0 LEDs and beeps
    the buzzer (~20mA). If your bank is strict about > 20mA, raise
    KEEPALIVE_SKIP_LED_COUNT or comment out the `lastBuzzGated` term.
*/

const uint8_t trigPin       = A0;
const uint8_t echoPin       = A1;
const uint8_t buzzerPin     = 8;
const uint8_t switchPin     = A2;
const uint8_t keepAlivePin  = A3;

const uint8_t ledPins[] = {2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13};
const uint8_t numLeds = sizeof(ledPins) / sizeof(ledPins[0]);

const int NEAR_CM = 50;    // full-scale end
const int FAR_CM  = 400;   // zero end (silent / all LEDs off here and beyond)

const unsigned int TONE_FREQ   = 2000;
const unsigned int BEEP_PERIOD = 200;

const uint8_t REQUIRED_HITS = 3;    // consecutive active readings before buzzing
uint8_t hitCount = 0;               // consecutive active readings so far

const unsigned long KEEPALIVE_MS          = 15000;  // pulse interval
const unsigned int  PULSE_MS              = 300;    // pulse length
const uint8_t       KEEPALIVE_SKIP_LED_COUNT = 9;   // >= this many LEDs = "active"
unsigned long lastKeepAliveMs             = 0;      // first pulse at t = 15s

// Cached state from the previous loop iteration, used by the keep-alive skip.
int  lastLedsOn    = 0;
bool lastBuzzGated = false;

void playTone(uint8_t pin, unsigned int freq, uint8_t dutyPercent, unsigned int durationMs) {
  if (freq == 0 || dutyPercent == 0 || durationMs == 0) return;
  unsigned long periodUs = 1000000UL / freq;
  unsigned long highUs   = periodUs * dutyPercent / 100;
  unsigned long lowUs    = periodUs - highUs;
  unsigned long start = millis();
  while (millis() - start < durationMs) {
    digitalWrite(pin, HIGH); delayMicroseconds(highUs);
    digitalWrite(pin, LOW);  delayMicroseconds(lowUs);
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("--- Maker Nano SR04 proximity alert v5 ---"));
  Serial.println(F("A0=Trig A1=Echo A2=ModeSwitch A3=KeepAlive D8=Buzzer"));
  Serial.println(F("Switch open=NORMAL  closed=INVERTED"));
  Serial.println(F("Buzzer requires 3 consecutive active readings"));
  Serial.println(F("Keep-alive: 300ms pulse every 15s, skipped when already active"));
  Serial.println();

  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(buzzerPin, OUTPUT);
  pinMode(switchPin, INPUT_PULLUP);
  pinMode(keepAlivePin, OUTPUT);
  digitalWrite(keepAlivePin, LOW);

  for (uint8_t i = 0; i < numLeds; i++) {
    pinMode(ledPins[i], OUTPUT);
    digitalWrite(ledPins[i], LOW);
  }
}

void loop() {
  // ---------- 0. Powerbank keep-alive (skip when already loaded) ----------
  bool kaFired   = false;
  bool kaSkipped = false;

  bool wasActive = lastBuzzGated || (lastLedsOn >= KEEPALIVE_SKIP_LED_COUNT);
  if (wasActive) {
    // Previous iteration was beeping or driving many LEDs -> board is
    // already drawing enough current, so the bank is happy.
    // Reset the timer so we don't fire a pulse right after activity ends,
    // and so we never slip a pulse between consecutive beeping iterations.
    lastKeepAliveMs = millis();
    kaSkipped = true;
  } else if (millis() - lastKeepAliveMs >= KEEPALIVE_MS) {
    digitalWrite(keepAlivePin, HIGH);
    delay(PULSE_MS);
    digitalWrite(keepAlivePin, LOW);
    lastKeepAliveMs = millis();
    kaFired = true;
  }

  // ---------- 1. Measure ----------
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  unsigned long duration = pulseIn(echoPin, HIGH, 30000UL);
  bool noEcho = (duration == 0);
  int distance = noEcho ? (FAR_CM + 100) : (int)(duration / 58);

  // ---------- 2. Read mode switch ----------
  bool inverted = (digitalRead(switchPin) == LOW);

  // ---------- 3. Levels ----------
  int ledLevel;
  if (inverted) {
    ledLevel = map(distance, NEAR_CM, FAR_CM, 0, 100);   // far = bright
  } else {
    ledLevel = map(distance, FAR_CM, NEAR_CM, 0, 100);   // near = bright
  }
  if (noEcho) ledLevel = inverted ? 100 : 0;
  ledLevel = constrain(ledLevel, 0, 100);

  int buzzLevel;
  if (noEcho) {
    buzzLevel = 0;
  } else {
    buzzLevel = map(distance, FAR_CM, NEAR_CM, 0, 100);  // 400cm -> 0, 50cm -> 100
    buzzLevel = constrain(buzzLevel, 0, 100);
  }

  // ---------- 3b. Buzzer debounce gate ----------
  bool buzzActive = (buzzLevel > 0);
  if (buzzActive) {
    if (hitCount < REQUIRED_HITS) hitCount++;
  } else {
    hitCount = 0;
  }
  bool buzzGated = (hitCount >= REQUIRED_HITS);

  // ---------- 4. LEDs ----------
  int ledsOn = (ledLevel * numLeds + 50) / 100;
  for (uint8_t i = 0; i < numLeds; i++)
    digitalWrite(ledPins[i], (i < ledsOn) ? HIGH : LOW);

  // ---------- 5. Buzzer ----------
  int dutyPct = 0, onTime = 0, offTime = 0;
  if (buzzGated) {
    dutyPct = map(buzzLevel, 1, 100, 10, 50);
    onTime  = map(buzzLevel, 1, 100, 40, (int)BEEP_PERIOD);
    offTime = BEEP_PERIOD - onTime;
    playTone(buzzerPin, TONE_FREQ, dutyPct, onTime);
    if (offTime > 0) delay(offTime);
  } else {
    digitalWrite(buzzerPin, LOW);
    delay(BEEP_PERIOD);
  }

  // ---------- 6. Serial ----------
  Serial.print(F("dist="));
  if (noEcho) Serial.print(F("--"));
  else        Serial.print(distance);
  Serial.print(F("cm  mode="));
  Serial.print(inverted ? F("INV") : F("NORM"));
  Serial.print(F("  ledLvl="));
  Serial.print(ledLevel);
  Serial.print(F("%  buzzLvl="));
  Serial.print(buzzLevel);
  Serial.print(F("%  hits="));
  Serial.print(hitCount);
  Serial.print(F("/"));
  Serial.print(REQUIRED_HITS);
  Serial.print(F("  buzz="));
  Serial.print(buzzGated ? F("ON") : F("--"));
  Serial.print(F("  leds="));
  Serial.print(ledsOn);
  Serial.print(F("/"));
  Serial.print(numLeds);
  Serial.print(F("  duty="));
  Serial.print(dutyPct);
  Serial.print(F("%  on="));
  Serial.print(onTime);
  Serial.print(F("ms  off="));
  Serial.print(offTime);
  Serial.print(F("ms  KA="));
  if (kaFired)        Serial.print(F("PULSE"));
  else if (kaSkipped) Serial.print(F("SKIP"));
  else                Serial.print(F("."));
  Serial.println();

  // ---------- 7. Cache state for next iteration ----------
  lastLedsOn    = ledsOn;
  lastBuzzGated = buzzGated;
}