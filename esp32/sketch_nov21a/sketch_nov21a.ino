/*
  Maker Nano (ATmega328P) + Waterproof Ultrasonic SR04T/SR04M

  A0 : Trig
  A1 : Echo
  A2 : mode switch (INPUT_PULLUP, other leg to GND)
       open   = NORMAL   (near = loud/bright)
       closed = INVERTED (far  = loud/bright, no echo = max)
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
      HIGH, LOW, HIGH           -> no buzz
      HIGH, HIGH, HIGH          -> buzz
      HIGH, HIGH, LOW, HIGH, HIGH, HIGH -> buzz (counter reset by LOW)
*/

const uint8_t trigPin   = A0;
const uint8_t echoPin   = A1;
const uint8_t buzzerPin = 8;
const uint8_t switchPin = A2;

const uint8_t ledPins[] = {2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13};
const uint8_t numLeds = sizeof(ledPins) / sizeof(ledPins[0]);

const int NEAR_CM = 50;    // full-scale end
const int FAR_CM  = 400;   // zero end (silent / all LEDs off here and beyond)

const unsigned int TONE_FREQ   = 2000;
const unsigned int BEEP_PERIOD = 200;

const uint8_t REQUIRED_HITS = 3;   // consecutive active readings before buzzing
uint8_t hitCount = 0;              // consecutive active readings so far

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
  Serial.println(F("--- Maker Nano SR04 proximity alert v3 ---"));
  Serial.println(F("A0=Trig A1=Echo A2=ModeSwitch D8=Buzzer"));
  Serial.println(F("Switch open=NORMAL  closed=INVERTED"));
  Serial.println(F("Buzzer requires 3 consecutive active readings"));
  Serial.println();

  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(buzzerPin, OUTPUT);
  pinMode(switchPin, INPUT_PULLUP);

  for (uint8_t i = 0; i < numLeds; i++) {
    pinMode(ledPins[i], OUTPUT);
    digitalWrite(ledPins[i], LOW);
  }
}

void loop() {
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

  // buzzer: always loudest up close, silent at/above FAR_CM
  int buzzLevel;
  if (noEcho) {
    buzzLevel = 0;
  } else {
    buzzLevel = map(distance, FAR_CM, NEAR_CM, 0, 100);  // 400cm -> 0, 50cm -> 100
    buzzLevel = constrain(buzzLevel, 0, 100);
  }

  // ---------- 3b. Buzzer debounce gate ----------
  // Count consecutive readings where the buzzer WOULD sound.
  // Any "inactive" reading (buzzLevel == 0, incl. no echo) resets the counter.
  bool buzzActive = (buzzLevel > 0);
  if (buzzActive) {
    if (hitCount < REQUIRED_HITS) hitCount++;
  } else {
    hitCount = 0;
  }
  bool buzzGated = (hitCount >= REQUIRED_HITS);

  // ---------- 4. LEDs (unchanged mapping) ----------
  int ledsOn = (ledLevel * numLeds + 50) / 100;   // rounded
  for (uint8_t i = 0; i < numLeds; i++)
    digitalWrite(ledPins[i], (i < ledsOn) ? HIGH : LOW);

  // ---------- 5. Buzzer (gated by hitCount) ----------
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
  Serial.println(F("ms"));
}