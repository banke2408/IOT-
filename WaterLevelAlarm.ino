// Water level alarm | Arduino Uno + HC-SR04 | Serial Monitor 9600
// Sensor faces DOWN. Rising water makes the measured air gap SMALLER.
// D4 red, D5 yellow, D6 green. Each LED needs its own 330 ohm resistor.
// D7: active-HIGH logic buzzer input or 5 V active piezo rated <= 10 mA.
// No pump or relay. No extra libraries.
#include <Arduino.h>

// Change these two gaps to suit your tank.
const float FULL_CM = 5.0f;      // Red and continuous alarm at or below this gap
const float WARNING_CM = 10.0f;  // Yellow and one beep on the way up
const bool PASSIVE_PIEZO = false; // true for a passive piezo disc
const float MARGIN_CM = 0.5f;    // Reduces flicker and repeated beeps from ripples
const unsigned long BEEP_MS = 250;
const byte TRIG = 2, ECHO = 3, RED = 4, YELLOW = 5, GREEN = 6, BUZZER = 7;
const byte UNKNOWN = 0, NORMAL = 1, WARNING = 2, FULL = 3;

byte level = UNKNOWN, candidate = UNKNOWN, matches = 0, misses = 0;
bool shortBeep = false, soundOn = false;
unsigned long lastSample = 0, beepStart = 0;

void buzzer(bool on) {
  if (soundOn == on) return;
  soundOn = on;
  if (PASSIVE_PIEZO) {
    if (on) tone(BUZZER, 2200);
    else noTone(BUZZER);
  } else {
    digitalWrite(BUZZER, on ? HIGH : LOW);
  }
}

float readGapCm() {
  digitalWrite(TRIG, LOW);
  delayMicroseconds(3);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  return pulseIn(ECHO, HIGH, 25000UL) / 58.0f;
}

void measure() {
  float cm = readGapCm();
  if (cm < 2.0f || cm > 400.0f) {
    if (misses < 3) ++misses;
    matches = 0;
    Serial.println(F("Check sensor, wiring and distance"));
    return; // Keep the last known full alarm on if the echo disappears.
  }
  misses = 0;
  byte next = NORMAL;
  if (cm <= FULL_CM || (level == FULL && cm <= FULL_CM + MARGIN_CM)) {
    next = FULL;
  } else if (cm <= WARNING_CM ||
             (level == WARNING && cm <= WARNING_CM + MARGIN_CM)) {
    next = WARNING;
  }

  // Require two consecutive readings before changing the LED.
  if (next != candidate) {
    candidate = next;
    matches = 1;
  } else if (matches < 2) {
    ++matches;
  }
  if (matches == 2 && next != level) {
    // Beep once when rising into yellow, or if first powered up in yellow.
    // Falling from red to yellow is silent.
    shortBeep = (next == WARNING && (level == NORMAL || level == UNKNOWN));
    beepStart = millis();
    level = next;
  }
  Serial.print(F("Air gap cm = "));
  Serial.print(cm, 1);
  if (level == FULL) Serial.println(F(" | RED - FULL"));
  else if (level == WARNING) Serial.println(F(" | YELLOW - WARNING"));
  else if (level == NORMAL) Serial.println(F(" | GREEN - NORMAL"));
  else Serial.println(F(" | Checking..."));
}

void setup() {
  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);
  pinMode(RED, OUTPUT);
  pinMode(YELLOW, OUTPUT);
  pinMode(GREEN, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);
  Serial.begin(9600);
  if (FULL_CM < 2.0f || WARNING_CM <= FULL_CM + MARGIN_CM ||
      WARNING_CM + MARGIN_CM >= 400.0f) {
    Serial.println(F("Correct FULL_CM and WARNING_CM, then upload again."));
    while (true) {
      bool flash = (millis() / 300UL) % 2;
      digitalWrite(RED, flash);
      digitalWrite(YELLOW, flash);
      digitalWrite(GREEN, flash);
    }
  }
}

void loop() {
  if (millis() - lastSample >= 120UL) {
    lastSample = millis();
    measure();
  }
  unsigned long now = millis();
  if (shortBeep && now - beepStart >= BEEP_MS) shortBeep = false;
  buzzer(level == FULL || shortBeep);

  // If there is no usable echo, flash all three LEDs together.
  if (misses >= 3) {
    bool flash = (now / 300UL) % 2;
    digitalWrite(RED, flash);
    digitalWrite(YELLOW, flash);
    digitalWrite(GREEN, flash);
  } else {
    digitalWrite(RED, level == FULL);
    digitalWrite(YELLOW, level == WARNING);
    digitalWrite(GREEN, level == NORMAL);
  }
}
