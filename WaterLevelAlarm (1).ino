// Water level alarm | Arduino Uno + HC-SR04 | Serial Monitor 9600
// Sensor faces DOWN. Rising water makes the measured air gap SMALLER.
// D4 red, D5 yellow, D6 green. Each LED needs its own 330 ohm resistor.
// D7: active-HIGH logic buzzer input or 5 V active piezo rated <= 10 mA.
// LCD: VCC -> 5V, GND -> GND, SDA -> A4, SCL -> A5.
// Displays level and the air gap to the water. No pump or relay.
#include <Arduino.h>
#include <Wire.h>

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

// ---- 16x2 LCD with a standard PCF8574 / PCF8574A I2C backpack ----
// P0=RS, P1=RW, P2=Enable, P3=backlight, P4..P7=LCD D4..D7.
// Use Wire directly so the sketch needs no separate LCD library.
byte lcdAddress = 0;
char lcdCache[2][17] = {};
uint16_t gapTenths = 0;

void lcdNibble(byte bits, bool data) {
  if (!lcdAddress) return;
  byte value = (bits & 0xF0) | 0x08 | (data ? 1 : 0);
  Wire.beginTransmission(lcdAddress);
  Wire.write(value);
  Wire.write((byte)(value | 0x04));  // Enable high
  Wire.write(value);                 // Enable low, latch the four bits
  if (Wire.endTransmission() != 0) {
    lcdAddress = 0;
    Serial.println(F("LCD disconnected. Check wiring and reset."));
  }
}

void lcdByte(byte value, bool data) {
  lcdNibble(value, data);
  lcdNibble((byte)(value << 4), data);
}

// Pad short lines and update only changed characters to prevent flicker.
void lcdLine(byte row, const char *text) {
  if (!lcdAddress) return;
  bool inRun = false;
  for (byte col = 0; col < 16; ++col) {
    char ch = *text ? *text++ : ' ';
    if (lcdCache[row][col] == ch) {
      inRun = false;
      continue;
    }
    if (!inRun) lcdByte((row ? 0xC0 : 0x80) + col, false);
    lcdByte(ch, true);
    lcdCache[row][col] = ch;
    inRun = true;
  }
}

void beginLCD() {
  Wire.begin();
  #if defined(ARDUINO_ARCH_AVR) || defined(WIRE_HAS_TIMEOUT)
    Wire.setWireTimeout(5000, true);  // Avoid hanging on a stuck I2C bus.
  #endif
  delay(50);
  const byte addresses[] = {0x27, 0x3F}; // Add a different address here if needed.
  for (byte addr : addresses) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      lcdAddress = addr;
      break;
    }
  }
  if (!lcdAddress) {
    Serial.println(F("No LCD at 0x27/0x3F. Check A4/A5 and power, then reset."));
    return;  // The LEDs and buzzer still work.
  }
  Serial.print(F("LCD address 0x"));
  Serial.println(lcdAddress, HEX);

  // HD44780 four-bit startup sequence.
  lcdNibble(0x30, false); delay(5);
  lcdNibble(0x30, false); delayMicroseconds(200);
  lcdNibble(0x30, false); delayMicroseconds(200);
  lcdNibble(0x20, false);
  lcdByte(0x28, false);  // Two rows, 5x8 characters
  lcdByte(0x08, false);  // Display off
  lcdByte(0x01, false);  // Clear once at startup
  delay(2);
  lcdByte(0x06, false);  // Move cursor right
  lcdByte(0x0C, false);  // Display on, cursor off
  lcdLine(0, "Water level");
  lcdLine(1, "Checking...");
}

void updateLCD() {
  if (!lcdAddress) return;
  if (misses >= 3) {
    lcdLine(0, "Sensor error");
    lcdLine(1, level == FULL ? "Last level: FULL" : "Check HC-SR04");
    return;
  }
  if (misses || level == UNKNOWN) return;
  if (level == FULL) lcdLine(0, "Level: FULL");
  else if (level == WARNING) lcdLine(0, "Level: WARNING");
  else lcdLine(0, "Level: NORMAL");

  char line[17];
  snprintf(line, sizeof(line), "Gap: %u.%u cm", gapTenths / 10U, gapTenths % 10U);
  lcdLine(1, line);
}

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
  gapTenths = (uint16_t)(cm * 10.0f + 0.5f);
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
  beginLCD();
  if (FULL_CM < 2.0f || WARNING_CM <= FULL_CM + MARGIN_CM ||
      WARNING_CM + MARGIN_CM >= 400.0f) {
    Serial.println(F("Correct FULL_CM and WARNING_CM, then upload again."));
    lcdLine(0, "Settings error");
    lcdLine(1, "Check gap limits");
    while (true) {
      bool flash = (millis() / 300UL) % 2;
      digitalWrite(RED, flash);
      digitalWrite(YELLOW, flash);
      digitalWrite(GREEN, flash);
    }
  }
}

void loop() {
  bool sampled = millis() - lastSample >= 120UL;
  if (sampled) {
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
  if (sampled) updateLCD();
}
