/*
  MQ-2 gas alarm demo | Arduino Uno | No extra libraries
  MQ-2: VCC to 5V, GND to GND, AO to A0. Leave DO unconnected.
  D2 -> 330 ohm resistor -> red LED anode (+). Cathode (-) to GND.
  D3 -> 330 ohm resistor -> green LED anode (+). Cathode (-) to GND.
  D4 -> low-current 5V active piezo buzzer (+). Buzzer (-) to GND.
  Use a suitable driver if the buzzer current exceeds 20 mA or is unknown.

  Open Serial Monitor at 9600 baud. Send T to test the red LED and
  buzzer for 2 seconds, even during startup. This does not test the sensor.
  Do not release fuel gas to test it.

  The startup delay is for demonstration only. A new MQ-2 may need
  at least 48 hours of conditioning (see the manufacturer's datasheet).
  Use stable clean-air readings to choose demo thresholds. Raw values
  are not ppm. This project cannot establish whether the air is safe.
*/

const byte MQ2_PIN = A0;
const byte RED_LED = 2;
const byte GREEN_LED = 3;
const byte BUZZER = 4;

const bool ACTIVE_BUZZER = true;  // Change to false for a passive piezo.
const int ALARM_ON = 400;         // Example raw ADC readings (0 to 1023)
const int ALARM_OFF = 350;        // Keep below ALARM_ON to stop flickering.
const unsigned long STARTUP_MS = 30000UL;
const unsigned long TEST_MS = 2000UL;

bool starting = true;
bool alarmOn = false;
bool testing = false;
unsigned long startTime;
unsigned long testStart;
unsigned long lastReport;

void setBuzzer(bool on) {
  static bool wasOn = false;
  if (on == wasOn) return;
  wasOn = on;
  if (ACTIVE_BUZZER) {
    digitalWrite(BUZZER, on ? HIGH : LOW);
  } else if (on) {
    tone(BUZZER, 2000);
  } else {
    noTone(BUZZER);
  }
}

void setup() {
  pinMode(MQ2_PIN, INPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);
  Serial.begin(9600);
  Serial.println(F("MQ-2 demo | Send T to test red LED and buzzer for 2 s"));
  Serial.print(F("Alarm ON at "));
  Serial.print(ALARM_ON);
  Serial.print(F(" | OFF at "));
  Serial.println(ALARM_OFF);
  startTime = millis();
}

void loop() {
  const unsigned long now = millis();
  if (Serial.available() > 0) {
    const int c = Serial.read();
    if (c == 'T' || c == 't') {
      testing = true;
      testStart = now;
    }
  }
  if (testing && now - testStart >= TEST_MS) testing = false;
  if (starting && now - startTime >= STARTUP_MS) starting = false;

  // Average eight readings. The largest possible sum is 8184 on the Uno.
  int sum = 0;
  for (byte i = 0; i < 8; i++) sum += analogRead(MQ2_PIN);
  const int value = sum / 8;
  const bool lowSignal = value <= 1;

  // Keep the previous state between the two thresholds.
  // An unusually low input cannot clear an existing alarm.
  if (!starting && !lowSignal) {
    if (value >= ALARM_ON) alarmOn = true;
    if (value <= ALARM_OFF) alarmOn = false;
  }

  const bool sound = alarmOn || testing;
  const bool blink = (now / 500UL) % 2 == 0;
  if (sound) {
    digitalWrite(RED_LED, HIGH);
    digitalWrite(GREEN_LED, LOW);
  } else if (starting) {
    digitalWrite(RED_LED, blink);
    digitalWrite(GREEN_LED, blink);
  } else if (lowSignal) {
    digitalWrite(RED_LED, blink);
    digitalWrite(GREEN_LED, LOW);
  } else {
    digitalWrite(RED_LED, LOW);
    digitalWrite(GREEN_LED, HIGH);
  }
  setBuzzer(sound);

  if (now - lastReport >= 500UL) {
    lastReport = now;
    Serial.print(F("A0 = "));
    Serial.print(value);
    Serial.print(F(" | "));
    if (alarmOn) Serial.print(F("ALARM"));
    else if (testing) Serial.print(F("OUTPUT TEST"));
    else if (starting) {
      Serial.print(F("STARTUP - monitoring begins in "));
      Serial.print((STARTUP_MS - (now - startTime) + 999UL) / 1000UL);
      Serial.print(F(" s"));
    } else if (!lowSignal) Serial.print(F("Below alarm threshold"));
    if (!starting && lowSignal) Serial.print(F(" CHECK MQ-2 POWER AND AO WIRE"));
    Serial.println();
  }
  delay(50);
}
