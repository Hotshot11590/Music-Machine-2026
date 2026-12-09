#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

/*
  Music Machine v3: six foil pads and a beat light
  v3: a drum note turns off in the Music Machine when you take your hand off the pad (v2 left them on)
  v2: the Wi-Fi version in the class GitHub
  Each pad sends its own word to Processing.
  Processing sends back the letter b on every beat while a groove runs,
  and the light on pin 13 blinks with it.

  Pad wiring (these are ESP32 touch pins; check them against your board's pinout):
    groove A  -> 27   starts and stops groove A
    crash     -> 33
    open hat  -> 32
    high tom  -> 15
    low tom   -> 14
    groove B  -> 4    starts and stops groove B (the busier one)
  Light: 13 (the board's red light, or an LED you mount in the shell)
*/

// ---------- SETTINGS ----------
const int   PAD_COUNT = 6;
const int   PAD_PIN[PAD_COUNT]     = { 27,       33,      32,        15,      14,      4         };
const char* PAD_WORD[PAD_COUNT]    = { "groove", "crash", "openhat", "tomhi", "tomlo", "grooveb" };  // must match WORDS in Processing
int         TOUCH_LIMIT[PAD_COUNT] = { 500,      500,     500,       500,     500,     500       };  // below this = hit. Tune each pad.
const int   LIGHT_PIN = 13;
const int   FLASH_MS  = 60;     // how long the light stays on for a beat or a hit

// Tuning mode: set to true to see all six pads as lines in Tools > Serial Plotter.
// No pad words are sent in tuning mode. Set back to false when done.
const bool  TUNING = false;
// ------------------------------

bool wasTouched[PAD_COUNT] = { false, false, false, false, false, false };
unsigned long lastChange[PAD_COUNT] = { 0, 0, 0, 0, 0, 0 };
unsigned long lightOffAt = 0;

void flashLight() {
  digitalWrite(LIGHT_PIN, HIGH);
  lightOffAt = millis() + FLASH_MS;
}

void setup() {
  Serial.begin(115200);
  pinMode(LIGHT_PIN, OUTPUT);
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

void loop() {
  // NEW: beat light. Processing sends 'b' on every beat of a running groove.
  while (Serial.available() > 0) {
    if (Serial.read() == 'b') flashLight();
  }
  if (lightOffAt != 0 && millis() >= lightOffAt) {
    digitalWrite(LIGHT_PIN, LOW);
    lightOffAt = 0;
  }

  if (TUNING) {
    // Prints like: groove:950 crash:940 openhat:960 ...
    for (int i = 0; i < PAD_COUNT; i++) {
      Serial.print(PAD_WORD[i]); Serial.print(":"); Serial.print(touchRead(PAD_PIN[i]));
      Serial.print(i < PAD_COUNT - 1 ? " " : "\n");
    }
    delay(100);
    return;
  }

  for (int i = 0; i < PAD_COUNT; i++) {
    bool isTouched = (touchRead(PAD_PIN[i]) < TOUCH_LIMIT[i]);  // READ this pad

    if (isTouched != wasTouched[i] && millis() - lastChange[i] > 30) {
      lastChange[i] = millis();
      wasTouched[i] = isTouched;
      if (isTouched) {
        Serial.println(PAD_WORD[i]);                            // SEND this pad's word
        mmPad(i, true);                                         // MM
        flashLight();                                           // a hit also flashes the light
      } else {
        mmPad(i, false);                                        // MM: hand off the pad = note off
      }
    }
  }
  mmRepeatOffs();   // MM
}

// MM: pads 1-4 (crash, open hat, high tom, low tom) are lanes 0-3 in the Music Machine.
// Touch = note on, hand off = note off. The groove pads (0 and 5) only talk to Processing.
const int MM_NOTE[4] = { 49, 46, 50, 45 };     // General MIDI drum notes
const unsigned long REPEAT_OFF_MS = 40;        // send each note-off twice, in case Wi-Fi loses one
unsigned long mmReleasedAt[4];
bool mmRepeatOff[4];

void mmPad(int pad, bool down) {
  if (pad < 1 || pad > 4) return;
  int lane = pad - 1;
  if (down) {
    mmRepeatOff[lane] = false;   // don't let a late repeat end the new note
    mmHit(lane, MM_NOTE[lane], 1.0);
  } else {
    mmRelease(lane);
    mmReleasedAt[lane] = millis();
    mmRepeatOff[lane] = true;
  }
}

void mmRepeatOffs() {
  for (int lane = 0; lane < 4; lane++) {
    if (mmRepeatOff[lane] && millis() - mmReleasedAt[lane] > REPEAT_OFF_MS) {
      mmRepeatOff[lane] = false;
      mmRelease(lane);
    }
  }
}
