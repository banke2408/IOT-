// Smart dustbin | Arduino Uno R3 (5 V) | Serial Monitor: 9600 baud
// Front HC-SR04: TRIG D2, ECHO D3. Lid HC-SR04: TRIG D4, ECHO D5.
// Both sensors: Uno 5V and GND. D6: active buzzer module IN (5V, GND).
// D7: 330 ohms -> green anode. D8: 330 ohms -> red anode. Cathodes to GND.
// D9: positional servo signal. Use separate 5 V for servo power, common GND.
// Test with the linkage disconnected first. Keep fingers clear of the lid.

#include <Arduino.h>
#include <Servo.h>

const byte FRONT_TRIG = 2, FRONT_ECHO = 3;
const byte LEVEL_TRIG = 4, LEVEL_ECHO = 5;
const byte BUZZER = 6, GREEN_LED = 7, RED_LED = 8, SERVO_PIN = 9;

// Adjust these values for your bin.
const float EMPTY_CM = 20.0;       // Closed sensor face to empty floor, in cm
const int OPEN_CM = 30;            // Approach distance
const int HOLD_CM = 35;            // Extra margin to prevent rapid closing
const unsigned long HOLD_MS = 3000;
const int CLOSED_ANGLE = 15;       // Servo shaft angles, not lid angles
const int OPEN_ANGLE = 95;         // Swap these two values for reverse travel
const byte BUZZER_ON = HIGH;       // Use LOW only for a low-trigger module
const int FULL_PERCENT = 80;       // 4 cm gap if EMPTY_CM is 20
const int RESET_PERCENT = 70;      // 6 cm gap if EMPTY_CM is 20

const int EMPTY_MM = int(EMPTY_CM * 10.0 + 0.5);
const unsigned long PING_MS = 75;   // Only one ultrasonic transmitter per turn
const unsigned long SETTLE_MS = 800;
const unsigned long FAULT_MS = 2000;
Servo lid;
int angle = CLOSED_ANGLE;
bool opening = false;
byte nearCount = 0;
unsigned long lastSeen, lastStep, closedAt, lastPing, lastPrint;
bool levelNext = false;
int frontMM = 0, gapMM = 0, fillPct = 0;
int samples[3];
byte sampleCount = 0;
bool full = false, levelFault = false, beeping = false;
unsigned long lastGroup, beepStart;

bool closed() {
  return !opening && angle == CLOSED_ANGLE;
}

bool canMeasure(unsigned long now) {
  return closed() && now - closedAt >= SETTLE_MS;
}

// Return millimetres. Zero means the echo is missing or outside usable range.
int pingMM(byte trig, byte echo) {
  digitalWrite(trig, LOW);
  delayMicroseconds(3);
  digitalWrite(trig, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig, LOW);
  unsigned long us = pulseIn(echo, HIGH, 12000UL);
  if (!us) return 0;
  int mm = (us * 10UL + 29UL) / 58UL;
  return (mm >= 20 && mm <= 2000) ? mm : 0;
}

void readFront() {
  frontMM = pingMM(FRONT_TRIG, FRONT_ECHO);
  unsigned long now = millis();
  bool near = frontMM > 0 && frontMM <= (opening ? HOLD_CM : OPEN_CM) * 10;
  if (near) {
    lastSeen = now;
    if (nearCount < 2) ++nearCount;
    // Confirm approach twice when closed. Reverse immediately while closing.
    if (nearCount >= 2 || angle != CLOSED_ANGLE) {
      opening = true;
      sampleCount = 0;
    }
  } else {
    nearCount = 0;
    if (opening && now - lastSeen >= HOLD_MS) opening = false;
  }
}

void moveLid(unsigned long now) {
  int target = opening ? OPEN_ANGLE : CLOSED_ANGLE;
  if (target == angle || now - lastStep < 20) return;
  lastStep = now;
  int delta = target - angle;
  angle += constrain(delta, -2, 2);
  lid.write(angle);
  if (closed()) {
    closedAt = now;
    lastGroup = now + SETTLE_MS;  // Start the fault timer after settling
    sampleCount = 0;
  }
}

int middleOfThree(int a, int b, int c) {
  return a + b + c - min(a, min(b, c)) - max(a, max(b, c));
}

void readLevel() {
  int mm = pingMM(LEVEL_TRIG, LEVEL_ECHO);
  unsigned long now = millis();
  if (mm > 0 && mm <= EMPTY_MM + 20) {
    samples[sampleCount++] = mm;
    if (sampleCount == 3) {
      sampleCount = 0;
      lastGroup = now;
      levelFault = false;
      gapMM = middleOfThree(samples[0], samples[1], samples[2]);
      long height = max(0, EMPTY_MM - gapMM);
      fillPct = (height * 100L + EMPTY_MM / 2) / EMPTY_MM;
      // Compare unrounded height to keep both thresholds precise.
      if (!full && height * 100L >= (long)FULL_PERCENT * EMPTY_MM) {
        full = true;
        beeping = true;
        beepStart = now;
      } else if (full && height * 100L <= (long)RESET_PERCENT * EMPTY_MM) {
        full = false;
        beeping = false;
      }
    }
  }
  if (now - lastGroup >= FAULT_MS) {
    sampleCount = 0;
    levelFault = true;  // A lost echo is never interpreted as a full bin.
    beeping = false;
    lastGroup = now;
  }
}

void indicators(unsigned long now) {
  bool blink = levelFault && (now / 350UL) % 2;
  bool ready = !levelFault && gapMM > 0;
  digitalWrite(GREEN_LED, blink || (ready && !full));
  digitalWrite(RED_LED, blink || (ready && full));
  unsigned long elapsed = now - beepStart;
  if (elapsed >= 900) beeping = false;
  bool sound = beeping && elapsed % 300UL < 150UL;
  digitalWrite(BUZZER, sound ? BUZZER_ON : !BUZZER_ON);
}

void report(unsigned long now) {
  if (now - lastPrint < 700) return;
  lastPrint = now;
  Serial.print(F("Front: "));
  if (frontMM) {
    Serial.print(frontMM / 10.0, 1);
    Serial.print(F(" cm"));
  } else Serial.print(F("--"));
  Serial.print(F(" | Lid: "));
  if (closed()) Serial.print(F("closed"));
  else if (!opening) Serial.print(F("closing"));
  else Serial.print(angle == OPEN_ANGLE ? F("open") : F("opening"));
  if (!canMeasure(now)) Serial.println(F(" | Level paused"));
  else if (levelFault) Serial.println(F(" | Check level sensor / clear sensor face"));
  else if (!gapMM) Serial.println(F(" | Measuring"));
  else {
    Serial.print(F(" | Gap: "));
    Serial.print(gapMM / 10.0, 1);
    Serial.print(F(" cm | Fill: "));
    Serial.print(fillPct);
    Serial.println(full ? F("% | FULL") : F("% | OK"));
  }
}

void setup() {
  Serial.begin(9600);
  pinMode(FRONT_TRIG, OUTPUT);
  pinMode(FRONT_ECHO, INPUT);
  pinMode(LEVEL_TRIG, OUTPUT);
  pinMode(LEVEL_ECHO, INPUT);
  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  digitalWrite(BUZZER, !BUZZER_ON);
  pinMode(BUZZER, OUTPUT);
  lid.write(CLOSED_ANGLE);
  lid.attach(SERVO_PIN);
  closedAt = millis();
  lastGroup = closedAt + SETTLE_MS;
  Serial.println(F("Smart dustbin ready | Keep the lid path clear"));
}

void loop() {
  unsigned long now = millis();
  if (now - lastPing >= PING_MS) {
    lastPing = now;
    if (levelNext && canMeasure(now)) {
      readLevel();
      levelNext = false;
    } else {
      readFront();
      levelNext = true;
    }
  }
  now = millis();
  moveLid(now);
  indicators(now);
  report(now);
}
