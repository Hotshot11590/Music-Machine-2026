#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

/*
  HONKY TONK PIANO: 7 chord buttons          VERSION 3
  v3: notes turn off when you let go, spare pins for E (A0) and C# (A5)
  v2: the version in the class GitHub
  Board code for the Adafruit HUZZAH32 (ESP32 Feather)

  What it does:
  Button pressed  -> note on in the Music Machine, and a line to USB like:   P,3
  Button let go   -> note off in the Music Machine
  (the number is the button, 0 to 6)

  Wiring (everything on the breadboard):
  Each button: one leg -> the pin below, the other leg -> GND rail (-).
  No resistors needed. Connect one board GND pin to the GND rail.

  Button 0 (D)  -> pin 14     Button 4 (A)  -> pin 27
  Button 1 (E)  -> pin 32     Button 5 (B)  -> pin 21
  Button 2 (F#) -> pin 15     Button 6 (C#) -> pin 13
  Button 3 (G)  -> pin 33

  Spare pins: if E or C# doesn't work, move its wire. No new upload needed.
  Button 1 (E)  -> pin A0 (GPIO 26)
  Button 6 (C#) -> pin A5 (GPIO 4)     (pin 13 is shared with the red LED, so it can misread)
*/

// ---------- SETTINGS ----------
const int NUM_BUTTONS = 7;
const int BUTTON_PINS[NUM_BUTTONS] = {14, 32, 15, 33, 27, 21, 13};
const int SPARE_PINS[NUM_BUTTONS]  = {-1, 26, -1, -1, -1, -1, 4};   // -1 = no spare
const int NOTES[NUM_BUTTONS]       = {62, 64, 66, 67, 57, 59, 61};  // MM: lowest note of each chord
const unsigned long DEBOUNCE_MS = 20;   // ignore flicker shorter than this
const unsigned long REPEAT_OFF_MS = 40; // send each note-off twice, in case Wi-Fi loses one
const int STATUS_PORT = 8002;           // a laptop can send "?" here to see every button
// ------------------------------

bool isDown[NUM_BUTTONS];
unsigned long lastChange[NUM_BUTTONS];
bool repeatOff[NUM_BUTTONS];
int presses[NUM_BUTTONS];
int highCount[NUM_BUTTONS][2];   // a pin only counts once it has been seen "not pressed" for a moment,
                                 // so a pin that is stuck low can't hold a note on
WiFiUDP statusUdp;
bool statusReady = false;

bool pinPressed(int button, int which) {
  int pin = which == 0 ? BUTTON_PINS[button] : SPARE_PINS[button];
  if (pin < 0) return false;
  bool low = digitalRead(pin) == LOW;
  if (highCount[button][which] < 50) {
    highCount[button][which] = low ? 0 : highCount[button][which] + 1;
    return false;
  }
  return low;
}

// Answers "?" with one entry per button: main pin / spare pin (1 = at rest, 0 = pressed or stuck) and presses so far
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
  char text[256];
  int n = snprintf(text, sizeof(text), "piano v3\n");
  for (int i = 0; i < NUM_BUTTONS; i++) {
    n += snprintf(text + n, sizeof(text) - n, "button %d: pin%d=%d", i, BUTTON_PINS[i], (int)digitalRead(BUTTON_PINS[i]));
    if (SPARE_PINS[i] >= 0) n += snprintf(text + n, sizeof(text) - n, " pin%d=%d", SPARE_PINS[i], (int)digitalRead(SPARE_PINS[i]));
    n += snprintf(text + n, sizeof(text) - n, " presses=%d\n", presses[i]);
  }
  statusUdp.beginPacket(statusUdp.remoteIP(), statusUdp.remotePort());
  statusUdp.write((const uint8_t*)text, n);
  statusUdp.endPacket();
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < NUM_BUTTONS; i++) {
    pinMode(BUTTON_PINS[i], INPUT_PULLUP);   // reads HIGH at rest, LOW when pressed
    if (SPARE_PINS[i] >= 0) pinMode(SPARE_PINS[i], INPUT_PULLUP);
  }
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

void loop() {
  for (int i = 0; i < NUM_BUTTONS; i++) {
    bool mainDown = pinPressed(i, 0);
    bool spareDown = pinPressed(i, 1);
    bool down = mainDown || spareDown;
    unsigned long now = millis();

    if (down != isDown[i] && now - lastChange[i] > DEBOUNCE_MS) {
      lastChange[i] = now;
      isDown[i] = down;
      if (down) {                    // just pressed
        Serial.print("P,");          // SEND: a line like P,3
        Serial.println(i);
        presses[i]++;
        repeatOff[i] = false;
        mmHit(i, NOTES[i], 1.0);     // MM: lane = chord button
      } else {                       // just let go
        mmRelease(i);                // MM: note off
        repeatOff[i] = true;
      }
    }

    if (repeatOff[i] && now - lastChange[i] > REPEAT_OFF_MS) {
      repeatOff[i] = false;
      mmRelease(i);
    }
  }
  answerStatus();
  delay(1);
}