/*
  Water clarity demo | Arduino Uno R3, 5 V
  Install "hd44780" by Bill Perry in Library Manager.
  LCD: SDA=A4, SCL=A5. Sensor board: signal=A0. Common 5V and GND.
  Green LED: D6 -> 330 ohms -> long leg. Red: D7 -> 330 ohms -> long leg.
  Both short legs to GND. D8 controls one active-high buzzer driver.
  Do not drive an unknown buzzer or large siren directly from D8.

  Serial Monitor, 9600 baud. Send one letter at a time:
  C = record clear water; M = record milky water and save the pair.
  T = test green, then red and buzzer. Repeat C and M to recalibrate.
  The last 8 EEPROM bytes hold calibration after a successful M.
  This compares cloudiness only. It cannot establish drinking safety.
*/

#include <Wire.h>
#include <EEPROM.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>

const byte SENSOR = A0;
const byte GREEN_LED = 6, RED_LED = 7, BUZZER = 8;
const bool PASSIVE_BUZZER = false;  // true for a passive piezo transducer
const int MIN_GAP = 20;            // sample separation in Uno ADC counts

hd44780_I2Cexp lcd;  // detects the address of common I2C backpacks
bool hasLCD = false;
bool calibrated = false, cloudy = false;
bool firstSample = true;
int clearRef = -1, cloudyRef = -1;
byte changes = 0;

struct Calibration {
  uint16_t tag, clearADC, cloudyADC, check;
};
const uint16_t TAG = 0x5743;
const int ADDRESS = EEPROM.length() - sizeof(Calibration);

void buzzer(bool on) {
  if (PASSIVE_BUZZER) {
    if (on) tone(BUZZER, 2200);
    else noTone(BUZZER);
  } else {
    digitalWrite(BUZZER, on ? HIGH : LOW);
  }
}

void indicators(bool green, bool red, bool sound) {
  digitalWrite(GREEN_LED, green);
  digitalWrite(RED_LED, red);
  buzzer(sound);
}

void showRow(byte row, const char *text) {
  if (!hasLCD) return;
  lcd.setCursor(0, row);
  byte n = 0;
  while (n < 16 && text[n]) lcd.write(text[n++]);
  while (n++ < 16) lcd.write(' ');
}

void saveCalibration() {
  Calibration data = {TAG, (uint16_t)clearRef, (uint16_t)cloudyRef, 0};
  data.check = TAG ^ data.clearADC ^ data.cloudyADC;
  EEPROM.put(ADDRESS, data);
}

void loadCalibration() {
  Calibration data;
  EEPROM.get(ADDRESS, data);
  if (data.tag != TAG || data.clearADC > 1023 || data.cloudyADC > 1023) return;
  if (data.check != (TAG ^ data.clearADC ^ data.cloudyADC)) return;
  if (abs((int)data.clearADC - (int)data.cloudyADC) < MIN_GAP) return;
  clearRef = data.clearADC;
  cloudyRef = data.cloudyADC;
  calibrated = true;
  Serial.println(F("Loaded saved calibration."));
}

// Average 32 readings over about 160 ms to reduce noise.
int readSensor(int &spread) {
  long sum = 0;
  int lo = 1023, hi = 0;
  for (byte i = 0; i < 32; i++) {
    int v = analogRead(SENSOR);
    sum += v;
    if (v < lo) lo = v;
    if (v > hi) hi = v;
    delay(5);
  }
  spread = hi - lo;
  return (sum + 16) / 32;
}

void handleCommand(char c, int raw, int spread) {
  if (c == 'T' || c == 't') {
    Serial.println(F("Testing green, then red + buzzer."));
    showRow(1, "Test green");
    indicators(true, false, false);
    delay(650);
    showRow(1, "Test red + beep");
    indicators(false, true, true);
    delay(500);
    indicators(false, false, false);
    return;
  }
  if (c != 'C' && c != 'c' && c != 'M' && c != 'm') return;
  if (spread > 18) {
    Serial.println(F("Unstable. Remove bubbles, hold still and send again."));
    return;
  }
  if (c == 'C' || c == 'c') {
    clearRef = raw;
    calibrated = false;
    changes = 0;
    indicators(false, false, false);
    Serial.print(F("Clear reference = ")); Serial.println(clearRef);
    Serial.println(F("Now dip in cloudy water, wait and send M."));
  } else if (clearRef < 0 || calibrated) {
    Serial.println(F("Start with clear water. Send C first."));
  } else if (abs(raw - clearRef) < MIN_GAP) {
    Serial.println(F("Samples too similar. Check A0, add milk, stir and retry M."));
  } else {
    cloudyRef = raw;
    saveCalibration();
    calibrated = true;
    cloudy = true;  // we are still in the cloudy reference
    firstSample = false;
    changes = 0;
    Serial.print(F("Saved. Cloudy reference = ")); Serial.println(cloudyRef);
    Serial.print(F("Midpoint = ")); Serial.println((clearRef + cloudyRef) / 2);
  }
}

// Work with either signal direction. Switch only after three readings
// beyond a small buffer on either side of the midpoint.
void classify(int raw) {
  int midpoint = (clearRef + cloudyRef) / 2;
  int margin = abs(cloudyRef - clearRef) / 20;
  int offset = (cloudyRef > clearRef) ? raw - midpoint : midpoint - raw;
  if (firstSample) {
    cloudy = (offset >= 0);
    firstSample = false;
    return;
  }
  bool crossed = cloudy ? (offset < -margin) : (offset > margin);
  if (!crossed) changes = 0;
  else if (++changes >= 3) {
    cloudy = !cloudy;
    changes = 0;
  }
}

void setup() {
  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  indicators(false, false, false);
  Serial.begin(9600);
  hasLCD = (lcd.begin(16, 2) == 0);
  if (!hasLCD) Serial.println(F("LCD missing. Check 5V, GND, SDA=A4, SCL=A5."));
  Serial.println(F("Water clarity only. C = clear, M = milky, T = test."));
  loadCalibration();
  delay(500);
}

void loop() {
  int spread;
  int raw = readSensor(spread);
  if (Serial.available()) handleCommand(Serial.read(), raw, spread);
  char line[17];
  snprintf(line, sizeof(line), "Sensor %4d", raw);
  showRow(0, line);
  const char *status;
  if (!calibrated) {
    indicators(false, false, false);
    status = (clearRef < 0) ? "Clear: send C" : "Cloudy: send M";
  } else {
    classify(raw);
    // A short beep about once per second, only on a cloudy sample.
    indicators(!cloudy, cloudy, cloudy && (millis() % 1000UL < 300UL));
    status = cloudy ? "CLOUDY" : "CLEAR";
  }
  showRow(1, status);
  Serial.print(line); Serial.print(F("  ")); Serial.println(status);
  delay(85);
}
