// GUITAR BOARD - VERSION 4
// v4: shows the player's name in the game (Marcus Gates)
// v3: 3 lanes along the ThinPot (low, mid, high), and it finds the game's laptop by itself
// v2: a press or a strum plays a note by itself    v1: needed both at once
//
// Music Machine board: HUZZAH32 + ThinPot + MPU6050
// Pressing the ThinPot plays a note. Strumming (moving the board) plays a note too.
// On instruments with several lanes, where you press picks the lane.
// Don't touch the ThinPot while the board starts up: it measures what "not pressed" looks like.
// Talks to the game with OSC messages over UDP. No OSC library needed.

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

// ---------------------------------------------------------------- CHANGE THESE TWO
// Which instrument this board is, and how many lanes it has in the game:
//   "violin" 4    "viola" 1    "theremin" 1    "player9" 3 (this is the GUITAR column)
//   "shaker" 2    "bass" 3     "drums" 4       "lights" 2      "piano" 7
#define INSTRUMENT "player9"  // the guitar. Keep "player9": the game finds its column by this id
#define PLAYER "Marcus Gates" // the name shown on the big screen
const int LANES = 3;          // low, mid, high. They come out backwards? Set FLIP_LANES to true.
const bool FLIP_LANES = false;

// ---------------------------------------------------------------- tuning
// Open the Serial Monitor (115200) to see live "pot" and "motion" numbers, then adjust.
const int   TOUCH_CHANGE = 150;      // how far the ThinPot must move from its resting value to count as a press
const bool  STRUM_PLAYS  = true;     // false = only pressing the ThinPot plays notes
const float HIT_MOTION   = 4.0;      // motion above this is a strum (lower = more sensitive)
const float REST_MOTION  = 2.0;      // motion below this ends the strum, ready for the next one
const float FULL_MOTION  = 15.0;     // motion that counts as the loudest strum
const int   LANE_MARGIN  = 100;      // how far past the line between two lanes a sliding finger must go (0 to 4095 scale)
const int   SLIDE_READS  = 4;        // readings in a row in the new lane before a slide plays it
const int   STEADY       = 80;       // a reading that jumps more than this is a finger landing or lifting, not a slide
const float PRESS_VELOCITY = 0.8;    // how loud a press is, 0 to 1
const unsigned long MIN_HIT_GAP_MS = 120;  // shortest time between two notes
const unsigned long REST_MS        = 60;   // has to be still this long before a strum ends
// ---------------------------------------------------------------- wifi
const char* WIFI_SSID = "MusicMachine";
const char* WIFI_PASS = "rainbowroad";
// No address needed: it calls to everyone on the Wi-Fi until the game answers, then sends straight to that laptop.
const int SERVER_PORT = 8000;

const int THINPOT_PIN = A2;  // GPIO 34 (ADC1 - safe to use with Wi-Fi)
const int LED_PIN = 13;      // Onboard red LED on HUZZAH32

Adafruit_MPU6050 mpu;
WiFiUDP udp;
IPAddress serverIP;          // the laptop that answered
bool gameAnswered = false;

// ---------------------------------------------------------------- OSC messages
uint8_t packet[128];
int packetLen = 0;

// OSC text: the characters, then 1-4 zeros so the length is a multiple of 4
void addText(const char* s) {
  int n = strlen(s);
  memcpy(packet + packetLen, s, n);
  packetLen += n;
  do { packet[packetLen++] = 0; } while (packetLen % 4 != 0);
}

void addInt(int32_t v) {
  uint32_t u = (uint32_t)v;
  packet[packetLen++] = u >> 24;
  packet[packetLen++] = u >> 16;
  packet[packetLen++] = u >> 8;
  packet[packetLen++] = u;
}

void addFloat(float f) {
  int32_t v;
  memcpy(&v, &f, 4);
  addInt(v);
}

void sendPacket() {
  udp.beginPacket(gameAnswered ? serverIP : WiFi.broadcastIP(), SERVER_PORT);
  udp.write(packet, packetLen);
  udp.endPacket();
}

// "I'm here". The game drops a board it hasn't heard from for about 2 seconds.
void sendHello() {
  packetLen = 0;
  addText("/mm/" INSTRUMENT "/hello");
  addText(",ss");
  addText(PLAYER);
  addText("board");
  sendPacket();
}

void sendHit(int lane, float velocity) {
  packetLen = 0;
  addText("/mm/" INSTRUMENT "/hit");
  addText(",iif");
  addInt(lane);
  addInt(-1);  // no particular pitch, just the lane
  addFloat(velocity);
  sendPacket();
}

void sendRelease(int lane) {
  packetLen = 0;
  addText("/mm/" INSTRUMENT "/release");
  addText(",i");
  addInt(lane);
  sendPacket();
}

// ---------------------------------------------------------------- state
unsigned long lastHello = 0, lastReply = 0, lastHit = 0, lastMoving = 0, lastPrint = 0, lastBlink = 0;
int playingLane = -1;      // lane being played now, -1 = none
bool touching = false;     // finger on the ThinPot
int touchCount = 0;        // readings in a row that disagree with "touching"
int touchLane = 0;         // lane under the finger
int slideCount = 0;        // steady readings in a row in another lane
int potBefore = 0;         // the reading before this one
bool strumReady = true;    // still since the last strum
int potRest = 0, touchLevel = TOUCH_CHANGE;  // measured at startup
int potNow = 0, potMin = 4095, potMax = 0, hits = 0;
float motionNow = 0, motionMax = 0;

int readPot() {
  int sum = 0;
  for (int i = 0; i < 4; i++) sum += analogRead(THINPOT_PIN);
  return sum / 4;
}

// Which lane a ThinPot reading is in. With a finger already down, it must clearly cross the line to change lanes.
int laneAt(int pot, int current) {
  if (FLIP_LANES) pot = 4095 - pot;
  int lane = constrain(pot * LANES / 4096, 0, LANES - 1);
  if (current >= 0 && lane != current) {
    int line = (lane > current ? current + 1 : current) * 4096 / LANES;
    if (abs(pot - line) < LANE_MARGIN) lane = current;
  }
  return lane;
}

// Learn what the ThinPot reads with no finger on it
void measureRest() {
  long sum = 0;
  int lo = 4095, hi = 0;
  for (int i = 0; i < 50; i++) {
    int v = readPot();
    sum += v;
    lo = min(lo, v);
    hi = max(hi, v);
    delay(10);
  }
  potRest = sum / 50;
  touchLevel = max(TOUCH_CHANGE, min(2 * (hi - lo), 1000));
  Serial.print("ThinPot at rest: ");
  Serial.print(potRest);
  Serial.print("  a press is a change of ");
  Serial.println(touchLevel);
  if (hi - lo > 500) Serial.println("The ThinPot is jumping around untouched: add a 10k resistor from its signal pin to ground");
}

// A laptop on the same Wi-Fi can send "?" to this board to see what its sensors read
void sendStatus() {
  char text[128];
  int n = snprintf(text, sizeof(text), "pot %d (rest %d, press at +-%d, min %d, max %d)  motion %.1f (max %.1f)  hits %d",
                   potNow, potRest, touchLevel, potMin, potMax, motionNow, motionMax, hits);
  udp.beginPacket(udp.remoteIP(), udp.remotePort());
  udp.write((const uint8_t*)text, n);
  udp.endPacket();
  potMin = 4095;
  potMax = 0;
  motionMax = 0;
}

void playNote(int lane, float velocity) {
  if (playingLane >= 0) sendRelease(playingLane);
  sendHit(lane, velocity);
  playingLane = lane;
  lastHit = millis();
  hits++;
  Serial.print("HIT lane ");
  Serial.println(lane);
}
// The game answers every hello with /mm/welcome, or /mm/unknown if INSTRUMENT is wrong
void readReplies() {
  while (udp.parsePacket() > 0) {
    char reply[64];
    int n = udp.read((uint8_t*)reply, sizeof(reply) - 1);
    if (n <= 0) continue;
    reply[n] = 0;
    if (reply[0] == '?') {
      sendStatus();
    } else if (strcmp(reply, "/mm/welcome") == 0) {
      if (!gameAnswered) Serial.println("CONNECTED to the Music Machine as " INSTRUMENT);
      serverIP = udp.remoteIP();
      gameAnswered = true;
      lastReply = millis();
    } else if (strcmp(reply, "/mm/unknown") == 0) {
      Serial.println("The game doesn't know the instrument \"" INSTRUMENT "\" - fix INSTRUMENT");
    }
  }
  if (gameAnswered && millis() - lastReply > 3000) {
    gameAnswered = false;
    Serial.println("Lost the Music Machine, still trying...");
  }
}

void connectWifi() {
  Serial.print("Joining " );
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // otherwise notes can arrive late
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {  // fast blink = joining Wi-Fi
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
    delay(150);
  }
  Serial.print("On Wi-Fi, my IP is ");
  Serial.println(WiFi.localIP());
  udp.begin(SERVER_PORT);  // the game's answers come back here
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  Serial.begin(115200);

  Wire.begin(23, 22);
  if (!mpu.begin(0x68, &Wire)) {
    Serial.println("MPU6050 not found - check its wiring");
    while (1) {  // very rapid blink = MPU6050 wiring error
      digitalWrite(LED_PIN, !digitalRead(LED_PIN));
      delay(50);
    }
  }
  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  measureRest();
  connectWifi();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    gameAnswered = false;
    playingLane = -1;
    udp.stop();
    connectWifi();
  }
  unsigned long now = millis();

  if (now - lastHello >= 500) {
    lastHello = now;
    sendHello();
  }
  readReplies();

  // LED: solid = connected to the game (winks off on every note), slow blink = the game isn't answering
  if (gameAnswered) {
    digitalWrite(LED_PIN, hits > 0 && now - lastHit < 80 ? LOW : HIGH);
  } else if (now - lastBlink >= 500) {
    lastBlink = now;
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
  }

  // Finger: needs 2 readings in a row, so one noisy reading isn't a press
  potNow = readPot();
  potMin = min(potMin, potNow);
  potMax = max(potMax, potNow);
  bool pressed = false;
  bool fingerSeen = abs(potNow - potRest) > touchLevel;
  if (fingerSeen != touching) {
    if (++touchCount >= 2) {
      touching = !touching;
      touchCount = 0;
      pressed = touching;
    }
  } else {
    touchCount = 0;
  }
  int lane = laneAt(potNow, touching && !pressed ? touchLane : -1);
  // A lifted finger makes the reading fall through the other lanes, so a slide needs a few steady readings.
  if (touching && !pressed && fingerSeen && lane != touchLane && abs(potNow - potBefore) < STEADY) slideCount++;
  else slideCount = 0;
  potBefore = potNow;
  bool slid = slideCount >= SLIDE_READS;

  // How hard the board is moving: 0 when still, whichever way up it is
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);
  float accel = sqrt(a.acceleration.x * a.acceleration.x + a.acceleration.y * a.acceleration.y + a.acceleration.z * a.acceleration.z);
  float turn = sqrt(g.gyro.x * g.gyro.x + g.gyro.y * g.gyro.y + g.gyro.z * g.gyro.z);
  motionNow = fabs(accel - 9.81) + turn;
  motionMax = max(motionMax, motionNow);
  if (motionNow > REST_MOTION) lastMoving = now;
  bool still = now - lastMoving > REST_MS;
  if (still) strumReady = true;
  bool strummed = STRUM_PLAYS && strumReady && motionNow > HIT_MOTION;
  if (strummed) strumReady = false;  // one note per strum, and a press that shakes the board isn't a second note

  // End the note: finger up and the board still
  if (playingLane >= 0 && !touching && still) {
    sendRelease(playingLane);
    playingLane = -1;
  }

  // Play a note: a press, a slide to another lane, or a strum
  if ((pressed || slid || strummed) && now - lastHit >= MIN_HIT_GAP_MS) {
    if (pressed || slid) touchLane = lane;
    slideCount = 0;
    playNote(touchLane, strummed ? constrain(motionNow / FULL_MOTION, 0.4f, 1.0f) : PRESS_VELOCITY);
  }
  if (now - lastPrint >= 200) {
    lastPrint = now;
    Serial.print("pot ");
    Serial.print(potNow);
    Serial.print("  motion ");
    Serial.println(motionNow);
  }

  delay(5);
}
