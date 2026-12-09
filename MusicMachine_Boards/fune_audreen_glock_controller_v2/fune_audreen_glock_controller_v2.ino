// GLOCK controller, VERSION 2 (player: Audreen)
//   v2: the instrument is now called "glock" (it was "lights") and the player name is Audreen.
//       The red LED blinks while it looks for the Music Machine and stays on once connected.
//   v1: first Wi-Fi version.
#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

// Feather ESP32: reads two photoresistors and sends the numbers to your computer.
// Each line it sends looks like:  812,3055   (sensor 1, sensor 2)
// 0 = dark, 4095 = very bright.
// It sends about 200 readings per second so the sound reacts almost instantly.

const int SENSOR1_PIN = A2;   // photoresistor 1 middle point goes here
const int SENSOR2_PIN = A3;   // photoresistor 2 middle point goes here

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
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

void loop() {
  int s1 = readSmooth(SENSOR1_PIN);   // MM: read once, so the Music Machine and the laptop see the same numbers
  int s2 = readSmooth(SENSOR2_PIN);
  Serial.print(s1);
  Serial.print(",");
  Serial.println(s2);
  mmLight(0, s1);   // MM
  mmLight(1, s2);   // MM
  delay(5);               // wait 5 ms, so about 200 readings per second
}

// MM: a flashlight on a sensor = a note on that lane. The board learns the room's light and
// counts a jump of MM_LIGHT_ON above it as "on", like the Processing sketch does.
const float MM_LIGHT_ON = 500;   // how much brighter than the room counts as on (out of 4095)
float mmRoom[2] = { -1, -1 };
bool  mmLit[2]  = { false, false };

void mmLight(int s, int value) {
  if (mmRoom[s] < 0) mmRoom[s] = value;
  float change = value - mmRoom[s];
  if (!mmLit[s] && change > MM_LIGHT_ON) {
    mmLit[s] = true;
    mmHit(s, -1, 1.0);
  } else if (mmLit[s] && change < MM_LIGHT_ON * 0.6) {
    mmLit[s] = false;
    mmRelease(s);
  }
  if (!mmLit[s]) mmRoom[s] += (value - mmRoom[s]) * 0.002;   // follow slow changes in the room light
}
