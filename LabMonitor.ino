// Arduino Uno R3 classroom demonstrator. Never rely on this for safety.
// Install "hd44780" by Bill Perry, "DHT sensor library" by Adafruit,
// and "Adafruit Unified Sensor" using Arduino IDE Library Manager.
// LCD SDA=A4, SCL=A5. MQ-2 AO=A0 (leave DO disconnected).
// DHT11 DATA=D2. D6/D7 each drive a separate LED through 330 ohms.
// D8 drives an active-HIGH transistor stage, NOT the buzzer directly.
// Send T in Serial Monitor (9600 baud) to test the outputs for 3 seconds.
#include <Wire.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>
#include <DHT.h>

const byte DHT_PIN = 2, MQ_PIN = A0;
const byte GREEN_LED = 6, RED_LED = 7, BUZZER_DRIVER = 8;
const float TEMP_LIMIT_C = 33.0;  // Alarm ABOVE this temperature
const int MQ_LIMIT = 400;        // Example raw ADC reading, NOT ppm
const unsigned long STARTUP_MS = 120000UL; // Demo delay only, not conditioning

DHT dht(DHT_PIN, DHT11);
hd44780_I2Cexp lcd;  // Find the I2C address automatically
bool lcdOK, dhtOK = false, warming = true, testing = false;
bool sampled = false;
float tempC, humidity;
unsigned long started, lastDht, testStart, lastReport;

void setup() {
  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BUZZER_DRIVER, OUTPUT);
  digitalWrite(BUZZER_DRIVER, LOW);
  Serial.begin(9600);
  dht.begin();
  Wire.begin();
  lcdOK = (lcd.begin(16, 2) == 0);
  if (lcdOK) {
    lcd.backlight();
    lcd.print(F("Lab monitor"));
    lcd.setCursor(0, 1);
    lcd.print(F("Starting..."));
  } else {
    Serial.println(F("LCD error: check SDA=A4, SCL=A5, power and GND."));
  }
  Serial.println(F("Send T to test LED and buzzer for 3 seconds."));
  Serial.println(F("MQ-2 raw only. Gas alarm disabled for first 120 seconds."));
  started = lastDht = millis();
  lastReport = started - 500UL;
}

void loop() {
  unsigned long now = millis();
  while (Serial.available()) {
    int ch = Serial.read();
    if (ch == 'T' || ch == 't') {
      testing = true;
      testStart = now;
    }
  }
  if (testing && now - testStart >= 3000UL) testing = false;
  if (warming && now - started >= STARTUP_MS) warming = false;

  if (now - lastDht >= 2200UL) {
    lastDht = now;
    humidity = dht.readHumidity();
    tempC = dht.readTemperature();
    dhtOK = !isnan(humidity) && !isnan(tempC);
    sampled = true;
  }

  long sum = 0;
  for (byte i = 0; i < 8; i++) sum += analogRead(MQ_PIN);
  int mq = sum / 8;
  bool hot = dhtOK && tempC > TEMP_LIMIT_C;
  bool gas = !warming && mq >= MQ_LIMIT;
  bool fault = sampled && !dhtOK;
  bool alarm = hot || gas || testing;
  bool normal = dhtOK && !warming && !alarm;
  digitalWrite(GREEN_LED, normal ? HIGH : LOW);
  digitalWrite(RED_LED, (alarm || (fault && (now / 500UL) % 2)) ? HIGH : LOW);
  digitalWrite(BUZZER_DRIVER, alarm ? HIGH : LOW);

  if (now - lastReport >= 500UL) {
    lastReport = now;
    const char *state = "NORMAL";
    if (hot && gas) state = "HOT+GAS";
    else if (gas) state = "GAS HIGH";
    else if (hot) state = "HOT";
    else if (testing) state = "TEST";
    else if (fault) state = "DHT ERR";
    else if (warming) state = "WARMUP";

    char row1[17], row2[17];
    if (dhtOK) {
      // Keep one decimal place, even on AVR where printf lacks float support.
      char t[10];
      dtostrf(tempC, 4, 1, t);
      snprintf(row1, sizeof(row1), "T:%sC H:%3d%%  ", t, int(humidity + 0.5));
    } else {
      snprintf(row1, sizeof(row1), "%-16s", sampled ? "Check DHT11" : "Reading DHT11");
    }
    snprintf(row2, sizeof(row2), "MQ:%4d %-8s", mq, state);
    if (lcdOK) {
      lcd.setCursor(0, 0);
      lcd.print(row1);
      lcd.setCursor(0, 1);
      lcd.print(row2);
    }
    Serial.print(row1);
    Serial.print(F(" | "));
    Serial.print(row2);
    if (warming) {
      Serial.print(F(" | MQ startup, seconds left: "));
      Serial.print((STARTUP_MS - (now - started) + 999UL) / 1000UL);
    }
    Serial.println();
  }
  delay(25);
}
