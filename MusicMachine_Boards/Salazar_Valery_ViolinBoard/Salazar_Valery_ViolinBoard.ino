#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

// Violin controller - board code v4 (ESP32 Feather)
// Parts: 4 buttons, 1 slider, 1 ultrasonic sensor.
// Sends one line ~50x/sec:  D,b0,b1,b2,b3,slider,distCm
//   buttons: 1 = pressed | slider: 0-4095 | distCm: hand distance (999 = nothing in range)
// !! Pins match the wiring map. Change them here if your wires differ. !!

const int BTN_PINS[4] = {27, 26, 25, 4};  // each button: one leg to the pin, other leg to GND
const int SLIDER   = 33;                  // slider middle leg; outer legs to 3V and GND
const int TRIG_PIN = 14;                  // HC-SR04 Trig
const int ECHO_PIN = 15;                  // HC-SR04 Echo (through the voltage divider!)

unsigned long lastSend = 0;
unsigned long lastPing = 0;
int distanceCm = 999;

int readDistanceCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  unsigned long t = pulseIn(ECHO_PIN, HIGH, 5000);  // gives up after ~85 cm
  if (t == 0) return 999;
  return t / 58;                                    // microseconds -> cm
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 4; i++) pinMode(BTN_PINS[i], INPUT_PULLUP);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  analogReadResolution(12);
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

void loop() {
  // The sensor needs about 60 ms between pings
  if (millis() - lastPing >= 60) {
    lastPing = millis();
    distanceCm = readDistanceCm();
  }

  if (millis() - lastSend >= 20) {
    lastSend = millis();
    Serial.print("D");
    for (int i = 0; i < 4; i++) {
      Serial.print(",");
      Serial.print(digitalRead(BTN_PINS[i]) == LOW ? 1 : 0);
    }
    Serial.print(","); Serial.print(analogRead(SLIDER));
    Serial.print(","); Serial.println(distanceCm);
  }

  mmStrings();   // MM
}

// MM: buttons 0-3 = the G, D, A, E strings: press = note on that lane, let go = note off.
const int MM_OPEN_MIDI[4] = { 55, 62, 69, 76 };

void mmStrings() {
  for (int s = 0; s < 4; s++) {
    int edge = mmEdge(s, digitalRead(BTN_PINS[s]) == LOW);
    if (edge == 1) mmHit(s, MM_OPEN_MIDI[s], 1.0);
    if (edge == -1) mmRelease(s);
  }
}
