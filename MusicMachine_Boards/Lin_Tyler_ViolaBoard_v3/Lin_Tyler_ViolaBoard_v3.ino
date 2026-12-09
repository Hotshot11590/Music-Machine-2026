#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

// Rainbow Road viola controller (Adafruit ESP32 Feather HUZZAH32)
// VERSION 3
// v3: a note only plays while a button is held AND the bow is moving, like the original Processing sketch
// v2: each button has its own lane: button 1 = Low, 2 = Mid, 3 = High (the game needs the 3-lane viola setting)
// v1: the version in the class GitHub, all 3 buttons on one lane
//
// Reads 3 buttons and an ultrasonic distance sensor (the "bow") and sends
// their state to the laptop over USB 100 times per second, as a line like:
//   S 12345 2048 100
//   S     = state
//   12345 = time since the board started (ms)
//   2048  = bow position, 0 (hand close) to 4095 (hand far)
//   100   = buttons 1, 2, 3 (1 = pressed)
// It also plays the Music Machine over Wi-Fi: buttons = which note, bow = when it sounds and how loud.
// The red light on the board is on while the bow counts as moving.

const int BUTTON_PINS[3] = {32, 33, 27};
const int TRIG_PIN = 14;   // sensor Trig
const int ECHO_PIN = A3;   // sensor Echo

const float MIN_CM = 5;             // closest hand position used
const float MAX_CM = 65;            // farthest hand position used
const float IGNORE_BEYOND_CM = 80;  // farther readings are the background, not the hand
const float JITTER_CM = 0.8;        // hand movements smaller than this are ignored
const unsigned long SEND_EVERY_MS = 10;
const unsigned long MEASURE_EVERY_MS = 30;
const unsigned long ECHO_TIMEOUT_US = 6000;  // stop waiting for an echo after about 1 m

// Bow rules, the same numbers as the Processing sketch. Speeds are in bow units per second (4095 = the whole bow).
const float STOP_SPEED = 350;              // slower than this counts as "bow not moving" (raise it if notes play without bowing)
const float FULL_SPEED = 6000;             // bow speed that gives full volume
const unsigned long BOW_HOLD_MS = 1000;    // the note keeps going this long after the bow stops, so you can turn the bow around
const unsigned long SPEED_WINDOW_MS = 60;  // bow speed is measured over this much time
const float QUIET_VOLUME = 0.63;           // volume of the slowest bowing (1.0 = full)
const int BOW_LED_PIN = 13;                // the board's red light

unsigned long lastSend = 0;
unsigned long lastMeasure = 0;
float readings[3] = {25, 25, 25};  // the last three distances (cm)
int nextReading = 0;
float handCm = 25;                 // filtered hand distance (cm)

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 3; i++) {
    pinMode(BUTTON_PINS[i], INPUT_PULLUP);  // HIGH = not pressed, LOW = pressed
  }
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BOW_LED_PIN, OUTPUT);
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

void loop() {
  unsigned long now = millis();

  if (now - lastMeasure >= MEASURE_EVERY_MS) {
    lastMeasure = now;
    float cm = measureCm();
    if (cm > 0 && cm < IGNORE_BEYOND_CM) {  // skip "no echo" and the background
      readings[nextReading] = cm;
      nextReading = (nextReading + 1) % 3;
      followHand(median3(readings[0], readings[1], readings[2]));
    }
  }

  if (now - lastSend >= SEND_EVERY_MS) {
    lastSend = now;
    sendState(now);
    moveBow(now, bowPosition());
  }

  mmButtons();   // MM
}

// Distance to the hand in cm, or -1 if no echo came back.
float measureCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);  // a 10-microsecond pulse starts a measurement
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  unsigned long us = pulseIn(ECHO_PIN, HIGH, ECHO_TIMEOUT_US);  // how long the echo took
  if (us == 0) return -1;
  return us * 0.0343 / 2;  // sound travels 0.0343 cm per microsecond, there and back
}

// The middle value of three readings, so one bad reading is ignored.
float median3(float a, float b, float c) {
  if (a > b) { float t = a; a = b; b = t; }
  if (b > c) { float t = b; b = c; c = t; }
  if (a > b) { float t = a; a = b; b = t; }
  return b;
}

// Dead zone: the hand position only moves once a reading is more than
// JITTER_CM away from it, so a still hand doesn't count as bowing.
void followHand(float cm) {
  if (cm > handCm + JITTER_CM) handCm = cm - JITTER_CM;
  if (cm < handCm - JITTER_CM) handCm = cm + JITTER_CM;
}

// Where the bow is: 0 (hand close) to 4095 (hand far).
int bowPosition() {
  float cm = constrain(handCm, MIN_CM, MAX_CM);
  return (int)((cm - MIN_CM) / (MAX_CM - MIN_CM) * 4095);
}

// Sends "S <time> <bow position> <buttons>".
void sendState(unsigned long now) {
  Serial.print("S ");
  Serial.print(now);
  Serial.print(' ');
  Serial.print(bowPosition());
  Serial.print(' ');
  for (int i = 0; i < 3; i++) {
    if (digitalRead(BUTTON_PINS[i]) == LOW) {
      Serial.print('1');
    } else {
      Serial.print('0');
    }
  }
  Serial.println();
}

// ---------------------------------------------------------------- bow
bool bowing = false;            // bow moving, or only just stopped
float bowSpeed = 0, bowTop = 0;

// Called 100 times per second. Works out the bow's speed and whether it is moving.
void moveBow(unsigned long now, float pos) {
  const int KEEP = 16;
  static unsigned long times[KEEP];   // recent positions, oldest first
  static float places[KEEP];
  static int count = 0;
  static float smoothPos = 0;
  static bool everMoved = false;
  static unsigned long lastMove = 0;

  if (count == 0) smoothPos = pos;
  smoothPos += 0.4 * (pos - smoothPos);   // smooth out the wobble

  while (count == KEEP || (count > 1 && now - times[0] > SPEED_WINDOW_MS)) {
    for (int i = 1; i < count; i++) {
      times[i - 1] = times[i];
      places[i - 1] = places[i];
    }
    count--;
  }
  times[count] = now;
  places[count] = smoothPos;
  count++;

  bowSpeed = now > times[0] ? fabs(smoothPos - places[0]) * 1000.0 / (now - times[0]) : 0;
  if (bowSpeed > bowTop) bowTop = bowSpeed;
  if (bowSpeed > STOP_SPEED) {
    lastMove = now;
    everMoved = true;
  }
  bowing = everMoved && now - lastMove <= BOW_HOLD_MS;
  digitalWrite(BOW_LED_PIN, bowing ? HIGH : LOW);
}

// Faster bow = louder note.
float bowVolume() {
  float level = constrain((bowSpeed - STOP_SPEED) / (FULL_SPEED - STOP_SPEED), 0.0f, 1.0f);
  return QUIET_VOLUME + (1 - QUIET_VOLUME) * sqrt(level);
}

// ---------------------------------------------------------------- MM: notes
// Each button is its own lane: button 1 (pin 32) = Low, button 2 (pin 33) = Mid, button 3 (pin 27) = High.
// A lane sounds while its button is held AND the bow is moving. Letting go, or stopping the bow, ends it.
const int LANE_NOTES[3] = {57, 62, 69};      // A3, D4, A4: the pitch when a note isn't on one of the song's notes
const unsigned long REPEAT_OFF_MS = 40;      // send each note-off twice, in case Wi-Fi loses one
const int STATUS_PORT = 8002;                // a laptop can send "?" here to see the buttons and the bow

bool held[3], sounding[3];
int presses[3], notes[3];
WiFiUDP statusUdp;
bool statusReady = false;

void mmButtons() {
  static unsigned long offAt[3];
  static bool repeatOff[3];
  for (int i = 0; i < 3; i++) {
    int edge = mmEdge(i, digitalRead(BUTTON_PINS[i]) == LOW);
    if (edge == 1) {
      held[i] = true;
      presses[i]++;
    } else if (edge == -1) {
      held[i] = false;
    }

    bool play = held[i] && bowing;
    if (play && !sounding[i]) {
      sounding[i] = true;
      repeatOff[i] = false;
      notes[i]++;
      mmHit(i, LANE_NOTES[i], bowVolume());
    } else if (!play && sounding[i]) {
      sounding[i] = false;
      mmRelease(i);
      offAt[i] = millis();
      repeatOff[i] = true;
    }
    if (repeatOff[i] && millis() - offAt[i] > REPEAT_OFF_MS) {
      repeatOff[i] = false;
      mmRelease(i);
    }
  }
  answerStatus();
}
// Answers "?" with the bow, and each button's pin (1 = at rest, 0 = pressed or stuck), presses and notes played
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
  char text[320];
  int n = snprintf(text, sizeof(text), "viola v3\nbow: hand %.1f cm, speed %.0f (top %.0f, needs %.0f), %s\n",
                   handCm, bowSpeed, bowTop, STOP_SPEED, bowing ? "MOVING" : "still");
  bowTop = 0;
  for (int i = 0; i < 3; i++) {
    n += snprintf(text + n, sizeof(text) - n, "button %d: pin%d=%d presses=%d notes=%d\n", i + 1, BUTTON_PINS[i], (int)digitalRead(BUTTON_PINS[i]), presses[i], notes[i]);
  }
  statusUdp.beginPacket(statusUdp.remoteIP(), statusUdp.remotePort());
  statusUdp.write((const uint8_t*)text, n);
  statusUdp.endPacket();
}
