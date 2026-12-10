// GLOCK controller, VERSION 3 (player: Audreen)
//   v3: three moles. Each mole's light sensor plays its own lane (Mole 1, Mole 2, Mole 3), and that mole's
//       red LED lights while its note is on. Same wiring as fune_audreen_light_sensor_v5.
//   v2: the instrument is now called "glock" (it was "lights") and the player name is Audreen.
//       The Feather's red LED (pin 13) blinks while it looks for the Music Machine and stays on once connected.
//   v1: first Wi-Fi version (two sensors).
#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

// Feather ESP32: reads three photoresistors (one per mole) and sends the numbers to your computer.
// Each line it sends looks like:  812,640,3055   (mole 1, mole 2, mole 3)
// 0 = dark, 4095 = very bright.

const int SENSOR1_PIN = A2;   // Mole 1: orange jumper from b9
const int SENSOR2_PIN = A3;   // Mole 2: orange wire into b10 on Board 1
const int SENSOR3_PIN = A4;   // Mole 3: orange wire into b11 on Board 1

const int MOLE1_LED_PIN = A0;   // Mole 1 red LED: blue jumper from b7
const int MOLE2_LED_PIN = A1;   // Mole 2 red LED: blue wire from b8 on Board 1
const int MOLE3_LED_PIN = A5;   // Mole 3 red LED: blue wire from b12 on Board 1

const int sensorPins[3] = { SENSOR1_PIN, SENSOR2_PIN, SENSOR3_PIN };
const int ledPins[3]    = { MOLE1_LED_PIN, MOLE2_LED_PIN, MOLE3_LED_PIN };

// Reads a pin 4 times and averages the results, which smooths out jitter.
int readSmooth(int pin) {
  long total = 0;
  for (int i = 0; i < 4; i++) {
    total += analogRead(pin);
  }
  return total / 4;
}

void setup() {
  Serial.begin(115200);   // open the USB connection to the computer
  for (int m = 0; m < 3; m++) {
    pinMode(ledPins[m], OUTPUT);
    digitalWrite(ledPins[m], LOW);
  }
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

void loop() {
  int value[3];
  for (int m = 0; m < 3; m++) value[m] = readSmooth(sensorPins[m]);   // MM: read once, so both see the same numbers
  Serial.print(value[0]);
  Serial.print(",");
  Serial.print(value[1]);
  Serial.print(",");
  Serial.println(value[2]);
  for (int m = 0; m < 3; m++) mmLight(m, value[m]);   // MM
  mmRepeatOffs();   // MM
  delay(5);               // wait 5 ms, so about 200 readings per second
}

// MM: a flashlight on a mole = a note on that mole's lane. The board learns the room's light and counts a jump of
// MM_LIGHT_ON above it as "on", and a drop back below MM_LIGHT_OFF as "off" (the same numbers as Audreen's v5).
const float MM_LIGHT_ON  = 400;   // how much brighter than the room counts as on (out of 4095; smaller = more sensitive)
const float MM_LIGHT_OFF = 250;   // must drop back below this to turn off (stops flickering)
const unsigned long REPEAT_OFF_MS = 40;   // the note-off is sent twice, in case Wi-Fi drops one
float mmRoom[3] = { -1, -1, -1 };
bool  mmLit[3]  = { false, false, false };
unsigned long mmReleasedAt[3];
bool  mmRepeatOff[3] = { false, false, false };

void mmLight(int m, int value) {
  if (mmRoom[m] < 0) mmRoom[m] = value;
  float change = value - mmRoom[m];
  if (!mmLit[m] && change > MM_LIGHT_ON) {
    mmLit[m] = true;
    mmRepeatOff[m] = false;
    digitalWrite(ledPins[m], HIGH);
    mmHit(m, -1, 1.0);
  } else if (mmLit[m] && change < MM_LIGHT_OFF) {
    mmLit[m] = false;
    digitalWrite(ledPins[m], LOW);
    mmRelease(m);
    mmReleasedAt[m] = millis();
    mmRepeatOff[m] = true;
  }
  if (!mmLit[m]) mmRoom[m] += (value - mmRoom[m]) * 0.002;   // follow slow changes in the room light
}

void mmRepeatOffs() {
  for (int m = 0; m < 3; m++) {
    if (mmRepeatOff[m] && millis() - mmReleasedAt[m] > REPEAT_OFF_MS) {
      mmRepeatOff[m] = false;
      mmRelease(m);
    }
  }
}
