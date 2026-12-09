#include "MusicMachineWiFi.h"   // MM: sends the notes to the Music Machine over Wi-Fi

// ESP32 Bass - controller side (Adafruit HUZZAH32 ESP32 Feather)
// VERSION 3
// v3: each note turns off in the game (when you let go of the frets, strum again, or after 1.6 s),
//     player name "Cory", the red LED shows the Wi-Fi connection, and the laptop can ask the board how it is doing
// v2: the Wi-Fi version in the class GitHub (notes stayed on in the game)
//
// Plays like Guitar Hero:
//   Buttons (frets)  = hold one, or a combination, to pick the chord. Nothing plays until you strum.
//   Joystick up/down = strum: each flick up or down plays the held chord once.
//                      A faster flick plays louder. Down and up strums sound slightly different,
//                      like a real strum (low-to-high vs high-to-low).
// Joystick side to side isn't used.
//
// Sends one text line per event over USB serial (115200) to the Processing sketch BassSynth:
//   P <chord> <velocity> <D|U>   strum: chord 0-7 (which buttons are held, see below), D = down, U = up
//   F <chord>                    the held buttons changed (for the on-screen display)
//
// <chord> is the held buttons as bits: fret 1 = 1, fret 2 = 2, fret 3 = 4. So 0 = no buttons,
// 3 = frets 1+2, 7 = all three: 8 different chords. In the Music Machine each chord is a lane:
//   none = E, 1 = G, 2 = A, 1+2 = C, 3 = B, 1+3 = F#, 2+3 = D, 1+2+3 = high E
//
// Red LED (pin 13, on the board): blinking = looking for the Music Machine, on = connected.

// ---- Pins ---------------------------------------------------------------------------------
// The strum reads whichever joystick output moves when you flick up and down. On this build
// that's the wire on A3 (the stick sits turned 90 degrees), so A2's axis (side to side) is ignored.
// Swap A3 for A2 here if your stick is mounted the other way. Both are ADC1 inputs: steady,
// and they keep working with Wi-Fi on (the ADC2 pins don't).
const int PIN_STRUM = A3;
const int FRET_PINS[3] = {14, 32, 33};   // fret 1, 2, 3 (labeled 14/A6, 32/A7, 33/A9)
// Avoid 12 (must be low at boot) and 34/36/39 (input-only, no pull-up) for buttons.

// ---- Feel -----------------------------------------------------------------------------------
const int  STRUM_ENTER  = 1100;  // how far from center (of +/-2048) counts as a strum
const int  STRUM_EXIT   = 500;   // must come back this close to center before the next strum
const bool INVERT_STRUM = false; // set true if up and down strums come out swapped
// Chord buttons pressed this long after the stick starts moving still count for that strum, so
// pressing the frets and flicking "at the same time" plays the chord you meant.
const unsigned long CHORD_GRACE_MS = 40;
const unsigned long DEBOUNCE_MS = 15;

// ---- State ----------------------------------------------------------------------------------
int centerY = 2048;
enum Zone { CENTER, UP, DOWN };
Zone zone = CENTER;
unsigned long leftCenterAt = 0;   // when the stick left center on this stroke (for velocity)
bool movingOut = false;
int stickNow = 0;                 // how far the stick is from center right now

int chordRaw = 0, chordStable = 0, chordShown = -1;
unsigned long chordChangedAt = 0;

int readAverage(int pin, int samples) {
  long total = 0;
  for (int i = 0; i < samples; i++) total += analogRead(pin);
  return total / samples;
}

// Which buttons are held, as bits (pressed connects the pin to GND).
int readChord() {
  int bits = 0;
  for (int i = 0; i < 3; i++) {
    if (digitalRead(FRET_PINS[i]) == LOW) bits |= 1 << i;
  }
  return bits;
}

// Faster flick -> louder: ~5 ms is a hard strum, ~120 ms a gentle one.
int velocityFor(unsigned long ms) {
  ms = constrain(ms, 5, 120);
  return map(ms, 5, 120, 127, 35);
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);  // 0-4095
  for (int pin : FRET_PINS) pinMode(pin, INPUT_PULLUP);

  // Don't touch the stick for the first half second: this learns where "center" is.
  delay(500);
  centerY = readAverage(PIN_STRUM, 64);
  Serial.printf("# ready, center Y=%d\n", centerY);
  mmBegin();   // MM: joins the Wi-Fi and finds the Music Machine
}

void loop() {
  unsigned long now = millis();

  // Chord buttons, debounced.
  int raw = readChord();
  if (raw != chordRaw) {
    chordRaw = raw;
    chordChangedAt = now;
  }
  if (raw != chordStable && now - chordChangedAt >= DEBOUNCE_MS) chordStable = raw;

  // Strum.
  int dy = readAverage(PIN_STRUM, 4) - centerY;
  if (INVERT_STRUM) dy = -dy;
  int distance = abs(dy);
  stickNow = dy;

  if (zone == CENTER) {
    if (distance > STRUM_EXIT && !movingOut) {
      movingOut = true;
      leftCenterAt = now;
    } else if (distance <= STRUM_EXIT) {
      movingOut = false;
    }
    if (distance > STRUM_ENTER) {
      zone = dy > 0 ? UP : DOWN;
      // Buttons that landed in the last moment count too (pressed with the flick).
      int chord = (now - chordChangedAt < CHORD_GRACE_MS) ? chordRaw | chordStable : chordStable;
      int velocity = velocityFor(now - leftCenterAt);
      Serial.printf("P %d %d %c\n", chord, velocity, zone == DOWN ? 'D' : 'U');
      mmStrum(chord, velocity);   // MM: lane = chord (0-7)
    }
  } else if (distance < STRUM_EXIT) {
    zone = CENTER;  // back at rest: ready for the next stroke
    movingOut = false;
  }

  // Tell the display which chord is held (only when it changes).
  if (chordStable != chordShown) {
    chordShown = chordStable;
    Serial.printf("F %d\n", chordStable);
  }

  mmUpdate();   // MM: ends notes, answers the laptop
  delay(1);  // ~1 kHz loop: quick enough to time a flick
}

// ---- MM: Music Machine notes ---------------------------------------------------------------
// A strum starts a note on its chord's lane. The note ends, like a real bass note, when you
// let go of (or change) the frets, when you strum again, or after NOTE_MS when it has died away.
static const int MM_ROOT[8] = { 28, 31, 33, 36, 35, 30, 38, 40 };   // root note of each chord
const unsigned long NOTE_MS = 1600;          // a picked bass note rings this long (same as BassSynth)
const unsigned long REPEAT_OFF_MS = 40;      // send each note-off twice, in case Wi-Fi loses one
const int STATUS_PORT = 8002;                // a laptop can send "?" here to see how the board is doing

int playingLane = -1;
unsigned long noteOnAt = 0;
int repeatLane = -1;
unsigned long releasedAt = 0;
int strums[8];
WiFiUDP statusUdp;
bool statusReady = false;

void mmStrum(int chord, int velocity) {
  if (playingLane >= 0) endNote();
  if (repeatLane == chord) repeatLane = -1;   // don't let a late repeat end the new note
  mmHit(chord, MM_ROOT[chord], velocity / 127.0);
  playingLane = chord;
  noteOnAt = millis();
  strums[chord]++;
}

void endNote() {
  mmRelease(playingLane);
  repeatLane = playingLane;
  releasedAt = millis();
  playingLane = -1;
}

void mmUpdate() {
  unsigned long now = millis();
  if (playingLane >= 0) {
    // Frets let go or changed (after the moment where pressing with the flick still counts)
    bool fretsChanged = chordStable != playingLane && now - noteOnAt > CHORD_GRACE_MS + DEBOUNCE_MS;
    if (fretsChanged || now - noteOnAt >= NOTE_MS) endNote();
  }
  if (repeatLane >= 0 && now - releasedAt >= REPEAT_OFF_MS) {
    mmRelease(repeatLane);
    repeatLane = -1;
  }
  answerStatus();
}

// Answers "?" with the stick, each fret and the strums so far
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
  char text[240];
  int n = snprintf(text, sizeof(text), "bass v3 | stick %d from center %d (strum needs %d) | frets:", stickNow, centerY, STRUM_ENTER);
  for (int i = 0; i < 3; i++) {
    n += snprintf(text + n, sizeof(text) - n, " pin%d=%d", FRET_PINS[i], (int)digitalRead(FRET_PINS[i]));
  }
  n += snprintf(text + n, sizeof(text) - n, " | strums per lane:");
  for (int i = 0; i < 8; i++) n += snprintf(text + n, sizeof(text) - n, " %d", strums[i]);
  n += snprintf(text + n, sizeof(text) - n, "\n");
  statusUdp.beginPacket(statusUdp.remoteIP(), statusUdp.remotePort());
  statusUdp.write((const uint8_t*)text, n);
  statusUdp.endPacket();
}
