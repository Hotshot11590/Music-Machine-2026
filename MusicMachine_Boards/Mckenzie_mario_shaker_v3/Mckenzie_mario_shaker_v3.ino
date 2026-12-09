#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

// ===================================================================
//  SHAKER - Adafruit ESP32 Feather (HUZZAH32) + GY-521 (MPU-6050)
//  VERSION 3
//  v3: the same as v2, with the player name ROMEL. Upload this one: a board without v2/v3 leaves
//      every shake note on in the game
//  v2: each shake is a short note that turns itself off (v1 left the notes on in the game),
//      the red LED shows the Wi-Fi connection, and the laptop can ask the board how it is doing
//  v1: the Wi-Fi version in the class GitHub
// ===================================================================
//  What it does (sends one line over USB per shake, and a note to the Music Machine):
//    * Shake the breadboard                     -> "ONE"  (game lane "Shake")
//    * Shake while HOLDING the button down      -> "TWO"  (game lane "Hold")
//  The p5.js sketch listens for these lines and plays
//  Shaker_One_Note or Shaker_Two_Note on your computer.
//
//  Wiring:
//    MPU VCC -> 3V      MPU GND -> GND
//    MPU SCL -> SCL     MPU SDA -> SDA
//    Button: one leg -> GPIO 14, the diagonally opposite leg -> GND
//
//  Red LED (pin 13, on the board): blinking = looking for the Music Machine, on = connected.
//
//  No extra libraries needed (uses the built-in Wire library).
//  Board in Arduino IDE: "Adafruit ESP32 Feather"
// ===================================================================

#include <Wire.h>
#include <math.h>

uint8_t   MPU_ADDR   = 0x68;      // 0x69 if AD0 is high; found automatically
const int BUTTON_PIN = 14;        // the pin labeled "14" on the Feather
const int SDA_PIN    = 23;        // pin labeled "SDA" on the HUZZAH32 Feather
const int SCL_PIN    = 22;        // pin labeled "SCL" on the HUZZAH32 Feather

// ---------- Tuning ----------
// How hard you must shake (in g). Lower = more sensitive.
const float         SHAKE_MIN_G       = 1.0;
// The shortest time between two sounds. Raise it if one shake plays
// the sound several times; lower it for faster rattling.
// The two-note sound is longer, so it gets a longer wait.
const unsigned long COOLDOWN_ONE_MS   = 150;
const unsigned long COOLDOWN_TWO_MS   = 350;
const unsigned long DEBOUNCE_MS       = 30;

bool mpuOk = false;
unsigned long lastShakeMs = 0;
unsigned long lastRetryMs = 0;
float strengthNow = 0;   // how hard the board is shaking right now (g)
float strengthTop = 0;   // the hardest shake so far (g)

// Button debounce state (INPUT_PULLUP: HIGH = released, LOW = pressed)
int buttonReading = HIGH;
int buttonState   = HIGH;
unsigned long buttonChangedMs = 0;

// ---------- MPU-6050 helpers ----------
void writeReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

bool mpuPresent() {
  Wire.beginTransmission(MPU_ADDR);
  return Wire.endTransmission() == 0;
}

// Lists every I2C device it can hear, to help find wiring problems.
void scanI2C() {
  Serial.print("I2C scan found:");
  int found = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.print(" 0x");
      Serial.print(a, HEX);
      found++;
    }
  }
  Serial.println(found ? "" : " nothing (check VCC, GND, SDA, SCL)");
}

bool initMPU() {
  MPU_ADDR = 0x68;
  if (!mpuPresent()) {
    MPU_ADDR = 0x69;              // some boards ship with AD0 pulled high
    if (!mpuPresent()) {
      MPU_ADDR = 0x68;
      return false;
    }
  }
  writeReg(0x6B, 0x00);  // PWR_MGMT_1: wake the chip up (it starts asleep)
  delay(50);
  writeReg(0x1C, 0x10);  // ACCEL_CONFIG: +/-8 g range -> 4096 counts per g
  writeReg(0x1A, 0x03);  // CONFIG: ~44 Hz low-pass filter to calm noise
  return true;
}

// Reads acceleration in g. Returns false if the sensor didn't answer.
bool readAccel(float &ax, float &ay, float &az) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);  // ACCEL_XOUT_H, first of 6 acceleration bytes
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)MPU_ADDR, 6) != 6) return false;

  uint8_t b[6];
  for (int i = 0; i < 6; i++) b[i] = Wire.read();

  int16_t x = (int16_t)((b[0] << 8) | b[1]);
  int16_t y = (int16_t)((b[2] << 8) | b[3]);
  int16_t z = (int16_t)((b[4] << 8) | b[5]);

  ax = x / 4096.0;
  ay = y / 4096.0;
  az = z / 4096.0;
  return true;
}

// ---------- Setup ----------
void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  // Set the pins explicitly so this works even if a generic ESP32
  // board was picked in the Arduino IDE (that defaults SDA to 21).
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);   // slower = more forgiving of long jumper wires
  delay(100);

  mpuOk = initMPU();
  Serial.println(mpuOk ? "READY" : "ERROR MPU6050 not found - check wiring");
  if (!mpuOk) scanI2C();
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

// ---------- Main loop ----------
void loop() {
  unsigned long now = millis();

  // ---- Shake detection ----
  if (mpuOk) {
    float ax, ay, az;
    if (readAccel(ax, ay, az)) {
      // At rest the sensor reads 1 g (gravity). Shaking pushes the total
      // away from 1 g, so "strength" is how far it moved from resting.
      float magnitude = sqrt(ax * ax + ay * ay + az * az);
      float strength  = fabs(magnitude - 1.0);
      strengthNow = strength;
      if (strength > strengthTop) strengthTop = strength;

      bool held = (buttonState == LOW);  // button currently held down?
      unsigned long cooldown = held ? COOLDOWN_TWO_MS : COOLDOWN_ONE_MS;

      if (strength > SHAKE_MIN_G && now - lastShakeMs > cooldown) {
        lastShakeMs = now;
        Serial.println(held ? "TWO" : "ONE");
        mmShake(held ? 1 : 0);   // MM: lane 0 = Shake (ONE), lane 1 = Hold (TWO)
      }
    } else {
      mpuOk = false;  // lost the sensor (loose wire?)
      Serial.println("ERROR MPU6050 stopped responding - check wiring");
    }
  } else if (now - lastRetryMs > 2000) {
    // Keep trying every 2 s so you can fix a wire without re-uploading
    lastRetryMs = now;
    mpuOk = initMPU();
    Serial.println(mpuOk ? "READY" : "ERROR MPU6050 not found - check wiring");
    if (!mpuOk) scanI2C();
  }

  // ---- Button (debounced) ----
  int reading = digitalRead(BUTTON_PIN);
  if (reading != buttonReading) {
    buttonReading = reading;
    buttonChangedMs = now;
  }
  if (now - buttonChangedMs > DEBOUNCE_MS && reading != buttonState) {
    buttonState = reading;         // LOW = held, HIGH = released
  }

  mmUpdate();   // MM: ends notes, answers the laptop
  delay(5);  // ~200 readings per second
}

// ---------- MM: Music Machine notes ----------
// A shake is a short note: on with the shake, off NOTE_MS later.
const unsigned long NOTE_MS = 120;           // how long each shake note lasts in the game
const unsigned long REPEAT_OFF_MS = 40;      // send each note-off twice, in case Wi-Fi loses one
const int STATUS_PORT = 8002;                // a laptop can send "?" here to see how the board is doing

int playingLane = -1;
unsigned long noteOnAt = 0;
int repeatLane = -1;
unsigned long releasedAt = 0;
int shakes[2];
WiFiUDP statusUdp;
bool statusReady = false;

void mmShake(int lane) {
  if (playingLane >= 0) endNote();
  if (repeatLane == lane) repeatLane = -1;   // don't let a late repeat end the new note
  mmHit(lane, -1, 1.0);
  playingLane = lane;
  noteOnAt = millis();
  shakes[lane]++;
}

void endNote() {
  mmRelease(playingLane);
  repeatLane = playingLane;
  releasedAt = millis();
  playingLane = -1;
}

void mmUpdate() {
  unsigned long now = millis();
  if (playingLane >= 0 && now - noteOnAt >= NOTE_MS) endNote();
  if (repeatLane >= 0 && now - releasedAt >= REPEAT_OFF_MS) {
    mmRelease(repeatLane);
    repeatLane = -1;
  }
  answerStatus();
}

// Answers "?" with the sensor, the button and the shakes so far
void answerStatus() {
  if (WiFi.status() != WL_CONNECTED) {
    statusReady = false;
    return;
  }
  if (!statusReady) {
    statusUdp.begin(STATUS_PORT);
    statusReady = true;
  }
  if (statusUdp.parsePacket() <= 0) return;
  uint8_t in[16];
  statusUdp.read(in, sizeof(in));
  char text[200];
  int n = snprintf(text, sizeof(text),
                   "shaker v3 | sensor %s | shake %.2f g (top %.2f, needs %.2f) | button pin%d=%d | Shake notes=%d, Hold notes=%d\n",
                   mpuOk ? "ok" : "NOT FOUND", strengthNow, strengthTop, SHAKE_MIN_G,
                   BUTTON_PIN, (int)digitalRead(BUTTON_PIN), shakes[0], shakes[1]);
  statusUdp.beginPacket(statusUdp.remoteIP(), statusUdp.remotePort());
  statusUdp.write((const uint8_t*)text, n);
  statusUdp.endPacket();
}
