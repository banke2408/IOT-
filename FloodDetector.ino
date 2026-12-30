// Flood detector for a classic Arduino Uno R3 (5 V) and HC-SR04.
// For a classroom model. Keep all electronics dry. Do not rely on this
// prototype as your only warning of real flooding.
#include <Arduino.h>
#include <Wire.h>

// ---- EDIT THESE SETTINGS, then upload again ----
const int HEIGHT_CM  = 30;        // Sensor face to dry bottom, measured vertically
const int WARNING_CM = 10;        // Water depth that turns on yellow
const int FLOOD_CM   = 20;        // Water depth that turns on red
const int RESET_CM   = 2;         // Fall below each trip point by this much to reset
const bool USE_I2C   = true;      // false for a bare, parallel 16-pin 1602 LCD
const byte BUZZER_MODE = 0;       // 0 = active HIGH, 1 = active LOW, 2 = passive piezo
const byte LCD_ADDRESS = 0;       // 0 tries 0x27 and 0x3F. Or set your known address.

// D4 drives a module input or transistor. For a passive piezo use 330 ohms.
// Each LED has its own 330 ohm series resistor. All grounds are common.
const byte TRIG_PIN = 2, ECHO_PIN = 3, BUZZER_PIN = 4;
const byte GREEN_PIN = 5, YELLOW_PIN = 6, RED_PIN = 7;
// I2C: A4 SDA, A5 SCL. Parallel: RS, E, D4, D5, D6, D7 on Uno D8..D13.
const byte RS_PIN = 8, ENABLE_PIN = 9, DATA_PINS[] = {10, 11, 12, 13};

static_assert(HEIGHT_CM <= 400 && HEIGHT_CM >= FLOOD_CM + 5,
              "Allow at least 5 cm between flood level and sensor, height <= 400 cm.");
static_assert(RESET_CM > 0 && WARNING_CM > RESET_CM && FLOOD_CM > WARNING_CM + RESET_CM,
              "Check warning, flood and reset depths.");
static_assert(BUZZER_MODE <= 2, "Choose buzzer mode 0, 1 or 2.");

const byte STARTING = 0, NORMAL = 1, WARNING = 2, FLOOD = 3, FAULT = 4;
byte state = STARTING, lastLevel = STARTING;
unsigned long stateSince, lastPing, lastReport;
int gaps[3] = {0, 0, 0};  // Air gaps in mm. Zero means no usable reading.
byte nextSlot = 0, countRead = 0;
int gapMM = 0, waterMM = 0;
bool soundOn = false;
byte lcdAddr = 0;
bool lcdReady = false;

void beginScreen();
void showLines(const char *top, const char *bottom);

void buzzer(bool on) {
  if (on == soundOn) return;
  soundOn = on;
  if (BUZZER_MODE == 2) {
    if (on) tone(BUZZER_PIN, 2200);
    else noTone(BUZZER_PIN);
  } else {
    digitalWrite(BUZZER_PIN, (BUZZER_MODE == 1) ? !on : on);
  }
}

void lights(bool green, bool yellow, bool red) {
  digitalWrite(GREEN_PIN, green);
  digitalWrite(YELLOW_PIN, yellow);
  digitalWrite(RED_PIN, red);
}

void updateOutputs() {
  unsigned long elapsed = millis() - stateSince;
  if (state == FAULT) {
    bool flash = (elapsed % 1000UL) < 500;
    lights(flash, flash, flash);
    unsigned int phase = elapsed % 3000UL;
    // Do not silence an existing flood alarm on loss of echo.
    buzzer(lastLevel == FLOOD || phase < 120 || (phase >= 260 && phase < 380));
  } else {
    lights(state == NORMAL, state == WARNING, state == FLOOD);
    buzzer(state == FLOOD || (state == WARNING && elapsed % 3000UL < 180));
  }
}

int measureGapMM() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(3);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  unsigned long us = pulseIn(ECHO_PIN, HIGH, 26000UL);
  // HC-SR04: echo time in microseconds / 58 is approximate distance in cm.
  if (us == 0) return 0;
  return (us * 10UL + 29UL) / 58UL;
}

int filteredGap() {
  int a = gaps[0], b = gaps[1], c = gaps[2], t;
  if (a > b) { t = a; a = b; b = t; }
  if (b > c) { t = b; b = c; c = t; }
  if (a > b) { t = a; a = b; b = t; }
  // Median. With one invalid sample, use the nearer valid return.
  // With two or more invalid samples the median is zero (sensor fault).
  return b;
}

byte chooseLevel(int depthMM) {
  if (depthMM >= FLOOD_CM * 10) return FLOOD;
  if (lastLevel == FLOOD && depthMM > (FLOOD_CM - RESET_CM) * 10) return FLOOD;
  if (depthMM >= WARNING_CM * 10) return WARNING;
  if ((lastLevel == WARNING || lastLevel == FLOOD) &&
      depthMM > (WARNING_CM - RESET_CM) * 10) return WARNING;
  return NORMAL;
}

void reportLevel(int rawMM) {
  Serial.print(F("Raw gap (mm): "));
  Serial.print(rawMM);
  if (state == FAULT) {
    Serial.println(F(" | SENSOR FAULT - check water and sensor"));
    showLines("SENSOR FAULT", lastLevel == FLOOD ? "FLOOD! CHECK NOW" : "CHECK WATER NOW");
    return;
  }
  char top[17];
  snprintf(top, sizeof(top), "Water: %d.%d cm", waterMM / 10, waterMM % 10);
  const char *status = state == FLOOD ? "FLOOD ALERT!" :
                       state == WARNING ? "WARNING" : "NORMAL";
  Serial.print(F(" | Gap (mm): "));
  Serial.print(gapMM);
  Serial.print(F(" | "));
  Serial.print(top);
  Serial.print(F(" | "));
  Serial.println(status);
  showLines(top, status);
}

void sampleWater() {
  int rawMM = measureGapMM();
  // Reject out-of-range echoes and objects more than 3 cm below our bottom.
  bool valid = rawMM >= 20 && rawMM <= 4000 && rawMM <= HEIGHT_CM * 10 + 30;
  gaps[nextSlot] = valid ? rawMM : 0;
  nextSlot = (nextSlot + 1) % 3;
  if (countRead < 3) ++countRead;
  if (countRead < 3) return;
  byte previous = state;
  gapMM = filteredGap();
  if (gapMM == 0) {
    state = FAULT;
  } else {
    waterMM = HEIGHT_CM * 10 - gapMM;
    if (waterMM < 0) waterMM = 0;
    state = chooseLevel(waterMM);
    lastLevel = state;
  }
  if (state != previous) stateSince = millis();
  updateOutputs();
  if (state != previous || millis() - lastReport >= 450UL) {
    lastReport = millis();
    reportLevel(rawMM);
  }
}

void setup() {
  Serial.begin(9600);
  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);
  pinMode(ECHO_PIN, INPUT);
  pinMode(GREEN_PIN, OUTPUT);
  pinMode(YELLOW_PIN, OUTPUT);
  pinMode(RED_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, BUZZER_MODE == 1 ? HIGH : LOW);
  pinMode(BUZZER_PIN, OUTPUT);
  beginScreen();
  showLines("Flood detector", "Testing outputs");
  lights(true, false, false); delay(250);
  lights(false, true, false); delay(250);
  lights(false, false, true); buzzer(true); delay(150);
  buzzer(false); lights(false, false, false);
  showLines("Flood detector", "Measuring...");
  lastPing = millis() - 120UL;
}

void loop() {
  updateOutputs();
  if (millis() - lastPing >= 120UL) {
    lastPing = millis();
    sampleWater();
  }
}

// ---- 16x2 LCD driver. No extra display library needed. ----
// Common PCF8574 backpack: P0 RS, P1 RW, P2 E, P3 backlight, P4..7 data.
// In parallel mode tie RW to GND. See the wiring guide for contrast and power.
bool foundLCD(byte address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

void writeNibble(byte nibble, bool data) {
  if (!lcdReady) return;
  if (USE_I2C) {
    byte bits = ((nibble & 15) << 4) | 0x08 | (data ? 1 : 0);
    Wire.beginTransmission(lcdAddr);
    Wire.write(bits);
    Wire.write((byte)(bits | 0x04));
    Wire.write(bits);
    if (Wire.endTransmission() != 0) {
      lcdReady = false;
      Serial.println(F("LCD stopped. Check wiring and press RESET."));
    }
  } else {
    digitalWrite(RS_PIN, data);
    for (byte i = 0; i < 4; ++i) digitalWrite(DATA_PINS[i], (nibble >> i) & 1);
    delayMicroseconds(1);
    digitalWrite(ENABLE_PIN, HIGH);
    delayMicroseconds(1);
    digitalWrite(ENABLE_PIN, LOW);
  }
  delayMicroseconds(55);
}

void writeLCD(byte value, bool data) {
  writeNibble(value >> 4, data);
  writeNibble(value & 15, data);
}

void beginScreen() {
  if (USE_I2C) {
    Wire.begin();
    Wire.setWireTimeout(5000UL, true); // Arduino AVR Boards 1.8.7
    delay(60);
    if (LCD_ADDRESS != 0) {
      if (foundLCD(LCD_ADDRESS)) lcdAddr = LCD_ADDRESS;
    } else if (foundLCD(0x27)) lcdAddr = 0x27;
    else if (foundLCD(0x3F)) lcdAddr = 0x3F;
    if (lcdAddr == 0) {
      Serial.println(F("LCD not found. Check A4/A5, power and LCD_ADDRESS. Press RESET."));
      return; // Sensor, LEDs, buzzer and Serial still work.
    }
    Serial.print(F("LCD found at 0x"));
    Serial.println(lcdAddr, HEX);
  } else {
    pinMode(RS_PIN, OUTPUT);
    pinMode(ENABLE_PIN, OUTPUT);
    digitalWrite(ENABLE_PIN, LOW);
    for (byte i = 0; i < 4; ++i) pinMode(DATA_PINS[i], OUTPUT);
    delay(60);
  }
  lcdReady = true;
  writeNibble(3, false); delay(5);
  writeNibble(3, false); delayMicroseconds(200);
  writeNibble(3, false); delayMicroseconds(200);
  writeNibble(2, false);
  writeLCD(0x28, false);  // 4-bit interface, 2 lines
  writeLCD(0x08, false);  // Display off during setup
  writeLCD(0x01, false); delay(3);
  writeLCD(0x06, false);  // Advance cursor
  writeLCD(0x0C, false);  // Display on, cursor off
}

void showLines(const char *top, const char *bottom) {
  if (!lcdReady) return;
  for (byte row = 0; row < 2; ++row) {
    const char *p = row == 0 ? top : bottom;
    writeLCD(row == 0 ? 0x80 : 0xC0, false);
    for (byte col = 0; col < 16; ++col) writeLCD(*p ? *p++ : ' ', true);
  }
}
