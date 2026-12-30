// Water leakage alarm for Arduino Uno. No extra libraries required.
// Sensor: S -> A0, + -> 5V, - -> GND. Keep the connector dry.
// D2 -> 220-330 ohms -> red LED long leg. Short leg -> GND.
// D3 -> 220-330 ohms -> green LED long leg. Short leg -> GND.
// 5V buzzer module: IN (or I/O or S) -> D4, VCC -> 5V, GND -> GND.

const byte SENSOR_PIN = A0;
const byte RED_LED = 2;
const byte GREEN_LED = 3;
const byte BUZZER_PIN = 4;

// Set these to the A0 readings you see in Serial Monitor at 9600 baud.
// Measure dry first, then bridge several tracks with drops of tap water.
const int DRY_READING = 0;
const int WET_READING = 200;

// If the buzzer sounds when dry and stops when wet, set ACTIVE_LOW to false.
// If yours is a passive module that just clicks, set PASSIVE_BUZZER to true.
const bool ACTIVE_LOW = true;
const bool PASSIVE_BUZZER = false;

// Two separate thresholds prevent flickering near the trigger point.
// For the example readings above, alarm at 100 and reset at 50.
static_assert(WET_READING > DRY_READING + 3, "Check sensor wiring and readings: wet must exceed dry.");
const int ALARM_AT = DRY_READING + (WET_READING - DRY_READING) / 2;
const int RESET_AT = DRY_READING + (WET_READING - DRY_READING) / 4;
const byte BUZZER_ON = ACTIVE_LOW ? LOW : HIGH;
const byte BUZZER_OFF = ACTIVE_LOW ? HIGH : LOW;

bool leaking = false;
byte confirmations = 0;

void setAlarm(bool wet) {
  digitalWrite(RED_LED, wet ? HIGH : LOW);
  digitalWrite(GREEN_LED, wet ? LOW : HIGH);

  if (PASSIVE_BUZZER) {
    if (wet) {
      tone(BUZZER_PIN, 2200);
    } else {
      noTone(BUZZER_PIN);
      digitalWrite(BUZZER_PIN, BUZZER_OFF);
    }
  } else {
    digitalWrite(BUZZER_PIN, wet ? BUZZER_ON : BUZZER_OFF);
  }
}

void setup() {
  digitalWrite(BUZZER_PIN, BUZZER_OFF);  // Set the idle level first.
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);
  Serial.begin(9600);
  Serial.print(F("Alarm at A0 >= "));
  Serial.print(ALARM_AT);
  Serial.print(F(" | Reset at A0 <= "));
  Serial.println(RESET_AT);
  // Use fixed calibration so water already present at startup is detected.
  setAlarm(false);
}

void loop() {
  // Average eight samples over about 16 ms.
  int total = 0;
  for (byte i = 0; i < 8; i++) {
    total += analogRead(SENSOR_PIN);
    delay(2);
  }
  int reading = total / 8;

  // Require 3 wet readings to sound and 5 dry readings to clear.
  bool needsChange = leaking ? (reading <= RESET_AT) : (reading >= ALARM_AT);
  if (needsChange) {
    confirmations++;
    if (confirmations >= (leaking ? 5 : 3)) {
      leaking = !leaking;
      confirmations = 0;
      setAlarm(leaking);
    }
  } else {
    confirmations = 0;
  }

  Serial.print(F("A0 = "));
  Serial.print(reading);
  Serial.println(leaking ? F("  |  LEAK") : F("  |  DRY"));
  delay(84);
}
