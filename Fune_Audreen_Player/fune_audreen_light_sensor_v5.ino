// Feather ESP32 on THREE HALF BREADBOARDS, powered by a battery.  (same code as fune_audreen_breadboard_battery)
// One light sensor and ONE red LED per breadboard (one per mole).
// The red LED sits at the end of two female-to-male wires (see the diagrams).
//
// Works on its own, no computer needed: shine a light on a mole -> its red LED turns on.
// Optional WiFi: the Processing sketch (fune_audreen_lightsound_v5) can connect to  moles.local
// port 5204 to play the sounds. Put your WiFi name and password in the secrets.h tab,
// or set USE_WIFI = false. The USB cable still works too (for uploading and the Serial Monitor).
//
// Each line it sends looks like:  812,640,3055   (sensor 1, sensor 2, sensor 3)
// 0 = dark, 4095 = very bright.
//
// Messages it understands (from Processing, over WiFi or USB):
//   'A' / 'a' = board 1's red LED on / off
//   'B' / 'b' = board 2's red LED on / off
//   'C' / 'c' = board 3's red LED on / off
//   ('1' / '0' are also accepted, so the Processing sketch works unchanged; they do nothing here.)
//
// WITHOUT THE COMPUTER: if Processing isn't connected (no message for 1.5 seconds), the board
// decides by itself: a board's LED lights when its sensor is clearly brighter than the room.
// It learns the room light during the first 2 seconds after power-up or reset,
// so keep the flashlight OFF for those 2 seconds.

#include <WiFi.h>
#include <ESPmDNS.h>
#include "secrets.h"

// light sensors
const int SENSOR1_PIN = A2;   // Board 1: orange jumper from b9
const int SENSOR2_PIN = A3;   // Board 2: orange wire into b10 on Board 1
const int SENSOR3_PIN = A4;   // Board 3: orange wire into b11 on Board 1

// red LEDs (each one goes through its own 220 ohm resistor)
const int BOARD1_LED_PIN = A0;   // Board 1: blue jumper from b7
const int BOARD2_LED_PIN = A1;   // Board 2: blue wire from b8 on Board 1
const int BOARD3_LED_PIN = A5;   // Board 3: blue wire from b12 on Board 1
// (A2, A3, A4 keep working as sensors while WiFi is on; A0, A1, A5 are fine as LED pins.)

// ===== WiFi =====
// true  = join WiFi so Processing can play the sounds.
// false = no WiFi at all: the LEDs still work, and the battery lasts about twice as long.
const bool USE_WIFI = true;
const char* HOSTNAME = "moles";        // Processing finds the board as moles.local
const int   PORT     = 5204;
WiFiServer server(PORT);
WiFiClient computer;                   // the Processing sketch, once it connects
bool mdnsStarted = false;

// ===== settings for "without the computer" mode =====
// Wiring is 3V -> light sensor -> sensor wire -> 10k resistor -> GND,
// so MORE light gives a BIGGER number. If you ever wire one the other way round, set this to false.
const bool LIGHT_RAISES_NUMBER = true;
const int  ON_CHANGE  = 400;   // how much brighter than the room counts as "light on" (smaller = more sensitive)
const int  OFF_CHANGE = 250;   // must drop back below this to turn off (stops flickering)
const unsigned long COMPUTER_TIMEOUT_MS = 1500;
// =====================================================

const int sensorPins[3] = {SENSOR1_PIN, SENSOR2_PIN, SENSOR3_PIN};
const int ledPins[3]    = {BOARD1_LED_PIN, BOARD2_LED_PIN, BOARD3_LED_PIN};

float baseline[3];                  // the normal room light for each sensor
bool  bright[3] = {false, false, false};
unsigned long lastCommandMs = 0;    // when the computer last sent something
bool  heardComputer = false;
unsigned long lastSendMs = 0;

// Turns one board's red LED on or off. board = 0, 1 or 2.
void setBoardLed(int board, bool on) {
  digitalWrite(ledPins[board], on ? HIGH : LOW);
}

void setAllLeds(bool on) {
  for (int b = 0; b < 3; b++) setBoardLed(b, on);
}

// Reads a pin 4 times and averages the results, which smooths out jitter.
// The first read is thrown away so the previous pin can't leak into this one.
int readSmooth(int pin) {
  analogRead(pin);
  long total = 0;
  for (int i = 0; i < 4; i++) {
    total += analogRead(pin);
  }
  return total / 4;
}

// One command letter from Processing (from WiFi or USB).
void handleCommand(char c) {
  bool known = true;
  if      (c == 'A') setBoardLed(0, true);
  else if (c == 'a') setBoardLed(0, false);
  else if (c == 'B') setBoardLed(1, true);
  else if (c == 'b') setBoardLed(1, false);
  else if (c == 'C') setBoardLed(2, true);
  else if (c == 'c') setBoardLed(2, false);
  else if (c == '1' || c == '0') { /* old nose-LED command: nothing to do */ }
  else known = false;
  if (known) {
    lastCommandMs = millis();
    heardComputer = true;
  }
}

void startWifi() {
  if (!USE_WIFI) {
    WiFi.mode(WIFI_OFF);
    Serial.println("WiFi is off (USE_WIFI = false). The LEDs work on their own.");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_NAME, WIFI_PASSWORD);
  Serial.print("Joining WiFi \"");
  Serial.print(WIFI_NAME);
  Serial.println("\" ...");
  // wait up to 10 seconds, blinking Board 1's LED; carry on without WiFi if it doesn't connect
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
    setBoardLed(0, (millis() / 250) % 2);
    delay(50);
  }
  setBoardLed(0, false);
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Could NOT join WiFi. Check the name and password in secrets.h.");
    Serial.println("  - WIFI_NAME is the network's name (what your phone shows), not an email or username.");
    Serial.println("  - School networks where you log in with a username/email do NOT work. Use a phone hotspot");
    Serial.println("    (on iPhone turn on 'Maximize Compatibility'), and connect your computer to it too.");
    Serial.println("  The LEDs still work without WiFi. It keeps trying in the background.");
  }
  server.begin();
}

// Once WiFi is up: announce "moles.local" and print the address (also if WiFi comes up later).
void checkWifi() {
  if (!USE_WIFI) return;
  if (WiFi.status() == WL_CONNECTED && !mdnsStarted) {
    if (MDNS.begin(HOSTNAME)) MDNS.addService("moles", "tcp", PORT);
    mdnsStarted = true;
    Serial.print("WiFi OK. In Processing use  moles.local  or  ");
    Serial.println(WiFi.localIP());
  }
}

void setup() {
  Serial.begin(115200);       // USB still works for uploading and the Serial Monitor
  for (int b = 0; b < 3; b++) {
    pinMode(ledPins[b], OUTPUT);
    setBoardLed(b, false);
  }

  startWifi();

  // flash all 3 red LEDs once so you know they're wired right,
  // then learn the room light (flashlight OFF) for 2 seconds
  setAllLeds(true);
  delay(500);
  setAllLeds(false);
  float sum[3] = {0, 0, 0};
  int count = 0;
  unsigned long start = millis();
  while (millis() - start < 2000) {
    for (int b = 0; b < 3; b++) sum[b] += readSmooth(sensorPins[b]);
    count++;
    delay(5);
  }
  for (int b = 0; b < 3; b++) baseline[b] = sum[b] / count;
}

void loop() {
  checkWifi();

  // 0) a new Processing connection replaces the old one
  if (USE_WIFI) {
    WiFiClient incoming = server.accept();
    if (incoming) {
      computer.stop();
      computer = incoming;
      computer.setNoDelay(true);
    }
  }

  // 1) listen for LED commands (WiFi and USB)
  while (computer && computer.connected() && computer.available() > 0) handleCommand(computer.read());
  while (Serial.available() > 0) handleCommand(Serial.read());

  // 2) read the three sensors
  int reading[3];
  for (int b = 0; b < 3; b++) reading[b] = readSmooth(sensorPins[b]);

  // 3) no computer? then decide here: a board's LED is on while its sensor is clearly brighter than the room
  bool computerActive = heardComputer && (millis() - lastCommandMs < COMPUTER_TIMEOUT_MS);
  if (!computerActive) {
    for (int b = 0; b < 3; b++) {
      float change = reading[b] - baseline[b];
      if (!LIGHT_RAISES_NUMBER) change = -change;          // positive always means "more light"
      if (!bright[b] && change > ON_CHANGE) bright[b] = true;
      else if (bright[b] && change < OFF_CHANGE) bright[b] = false;
      if (!bright[b]) baseline[b] += (reading[b] - baseline[b]) * 0.002;   // slowly follow the room
      setBoardLed(b, bright[b]);
    }
  }

  // 4) send the three light readings, 50 times a second
  if (millis() - lastSendMs >= 20) {
    lastSendMs = millis();
    String line = String(reading[0]) + "," + String(reading[1]) + "," + String(reading[2]) + "\n";
    Serial.print(line);
    if (computer && computer.connected()) computer.print(line);
  }

  delay(5);
}
