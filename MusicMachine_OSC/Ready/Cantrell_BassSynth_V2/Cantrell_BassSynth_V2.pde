// ESP32 Bass — sound side (Processing 4 + the Sound library)
//
// Plays like Guitar Hero: hold fret buttons to pick a note, strum to play it.
// Listens to the BassController sketch over USB serial. The tone is a picked electric bass
// through a slightly driven amp (think the Strokes, "Is This It"): the harmonics of a string
// picked near the bridge (strong mids, highs that die first), a pick click, a mid "growl"
// boost, a warm top roll-off, and soft saturation that also compresses. Single notes, like a
// bass line. Every note is pre-rendered at startup, so playing is instant.
//
// No board plugged in? Hold 1, 2, 3 (the frets) and press the DOWN or UP arrow (or space) to
// strum, to try the notes and check your speakers.
// Close the Arduino IDE's Serial Monitor first: only one program can use the port.

import processing.serial.*;
import processing.sound.*;

// ---- The 8 notes ------------------------------------------------------------------------------
// Indexed by which buttons are held: fret 1 = 1, fret 2 = 2, fret 3 = 4 (so 3 = frets 1+2).
// In E: open E, then G, A, B on single frets, C, D, F# on two, high E on all three.
final String[] CHORD_NAMES = {"E", "G", "A", "C", "B", "F#", "D", "E (high)"};
// Bass register: open = E1 (MIDI 28), the low E string of a bass guitar.
final int[]    CHORD_ROOT  = {28,  31,  33,  36,  35,  30,   38,  40};

final int   RATE = 44100;
final float NOTE_SECONDS = 1.6;   // a picked bass note; a new strum cuts it anyway
final float STRUM_GAP = 0;        // (display only: one string per strum now)
final color[] FRET_COLORS = {color(60, 200, 90), color(230, 70, 70), color(250, 210, 60)};  // green, red, yellow

AudioSample[][] chords = new AudioSample[8][2];  // [chord][0 = down, 1 = up]
AudioSample ringing;
int ringChord = 0, ringStartMs = -10000;
float ringAmp = 0;
boolean ringDown = true;

Serial port;
String portName = "";
int heldChord = 0;            // from the board (F lines) or the keyboard
boolean[] keyFret = new boolean[3];
String lastEvent = "";

void setup() {
  size(900, 440);
  textFont(createFont("SansSerif", 16));
  for (int c = 0; c < 8; c++) {
    // Downstrokes and upstrokes play the same sound.
    chords[c][0] = new AudioSample(this, strum(c, true), RATE);
    chords[c][1] = chords[c][0];
  }
  connect();
  mmSetup();   // MM: Music Machine
}

// ---- Serial ---------------------------------------------------------------------------------

void connect() {
  String[] ports = Serial.list();
  println("Serial ports:");
  printArray(ports);
  // The HUZZAH32 shows up through its CP2104 USB chip as usbserial or SLAB_USBtoUART.
  for (String p : ports) {
    if (p.startsWith("/dev/cu.") && (p.contains("usbserial") || p.contains("SLAB") || p.contains("usbmodem"))) {
      portName = p;
      break;
    }
  }
  if (portName.isEmpty()) for (String p : ports) if (p.startsWith("COM")) portName = p;   // MM: Windows, newest COM port
  if (portName.isEmpty()) {
    println("No ESP32 found. Plug it in and restart, or set portName by hand.");
    return;
  }
  try {
    port = new Serial(this, portName, 115200);
    port.bufferUntil('\n');
  } catch (RuntimeException e) {
    println("Couldn't open " + portName + " (is the Serial Monitor open?): " + e.getMessage());
    port = null;
  }
}

void serialEvent(Serial p) {
  String line = p.readStringUntil('\n');
  if (line == null) return;
  line = trim(line);
  if (line.isEmpty() || line.startsWith("#")) {
    if (!line.isEmpty()) println(line);
    return;
  }
  String[] parts = splitTokens(line);
  try {
    if (parts[0].equals("P") && parts.length >= 4) {
      play(int(parts[1]), int(parts[2]), parts[3].equals("D"));
    } else if (parts[0].equals("F") && parts.length >= 2) {
      heldChord = constrain(int(parts[1]), 0, 7);
    }
  } catch (Exception e) {
    println("Bad line: " + line);
  }
}

// ---- Playing --------------------------------------------------------------------------------

void play(int chord, int velocity, boolean down) {
  if (chord < 0 || chord > 7) return;
  if (ringing != null) ringing.stop();  // a new strum cuts the last one, like muting with the pick
  float amp = map(constrain(velocity, 1, 127), 1, 127, 0.15, 1.0);
  AudioSample s = chords[chord][down ? 0 : 1];
  s.amp(amp);
  s.play();
  mmHit(chord, CHORD_ROOT[chord], velocity / 127.0);   // MM: lane = button combo (0-7)
  ringing = s;
  ringChord = chord;
  ringAmp = amp;
  ringDown = down;
  ringStartMs = millis();
  lastEvent = (down ? "Down" : "Up") + "stroke " + CHORD_NAMES[chord] + "  (velocity " + velocity + ")";
}

// Keyboard stand-in for the board: hold 1–3 as frets, strum with the arrows or space.
void keyPressed() {
  if (key >= '1' && key <= '3') {
    keyFret[key - '1'] = true;
    heldChord = keyChord();
  } else if (key == ' ' || (key == CODED && keyCode == DOWN)) {
    play(keyChord(), 100, true);
  } else if (key == CODED && keyCode == UP) {
    play(keyChord(), 85, false);
  }
}

void keyReleased() {
  if (key >= '1' && key <= '3') {
    keyFret[key - '1'] = false;
    heldChord = keyChord();
  }
}

int keyChord() {
  int bits = 0;
  for (int i = 0; i < 3; i++) if (keyFret[i]) bits |= 1 << i;
  return bits;
}

// ---- Synthesis ------------------------------------------------------------------------------
// Picked electric bass, built from scratch (no plucked-string loop):
//   1. Harmonics of a string picked near the bridge: partial k has strength |sin(k·π·PICK_POS)|/k^0.55
//      (strong mids), runs a touch sharp (string stiffness), and dies faster the higher it is.
//   2. A ~6 ms pick click.
//   3. The "amp": cut rumble, +7 dB growl at 900 Hz, a little weight at 60 Hz, pick presence at
//      2.2 kHz, roll-off above 5 kHz, then tanh drive (saturation that also evens out the level).

final float PICK_POS   = 0.11;   // fraction of the string from the bridge; lower = twangier
final float STIFFNESS  = 0.00012;
final float FUND_DECAY = 1.1;    // seconds for the fundamental to fall to 1/e
final float DRIVE      = 2.4;    // amp drive: higher = grittier and more compressed

float midiToFreq(int midi) {
  return 440 * pow(2, (midi - 69) / 12.0);
}

float[] strum(int chord, boolean down) {
  float[] x = bassNote(midiToFreq(CHORD_ROOT[chord]), down ? PICK_POS : PICK_POS * 0.85, down ? 2.2 : 1.6, chord * 7 + (down ? 1 : 2));
  x = highpass(x, 35);
  x = peak(x, 900, 7.0, 0.8);
  x = peak(x, 60, 3.0, 0.8);
  x = peak(x, 2200, 4.0, 1.2);
  x = lowpass(x, 5000);
  float p = 1e-6;
  for (float v : x) p = max(p, abs(v));
  for (int i = 0; i < x.length; i++) x[i] = (float) Math.tanh(DRIVE * x[i] / p);
  p = 1e-6;
  for (float v : x) p = max(p, abs(v));
  int fade = int(RATE * 0.15);
  for (int i = 0; i < x.length; i++) {
    x[i] *= 0.89 / p;
    if (i > x.length - fade) x[i] *= (x.length - i) / (float) fade;  // never end on a click
  }
  return x;
}

float[] bassNote(float f0, float pickPos, float clickLevel, int seed) {
  randomSeed(seed);
  int n = int(RATE * NOTE_SECONDS);
  float[] out = new float[n];
  for (int k = 1; ; k++) {
    float fk = k * f0 * sqrt(1 + STIFFNESS * k * k);
    if (fk > 7000) break;
    double a = abs(sin(k * PI * pickPos)) / pow(k, 0.55);
    double decay = Math.exp(-1.0 / (FUND_DECAY / (1 + 0.22 * (k - 1)) * RATE));
    double w = TWO_PI * fk / RATE, ph = random(TWO_PI);
    // Rotate a phasor instead of calling sin() every sample: same result, much faster.
    double c = Math.cos(w), s = Math.sin(w), re = Math.cos(ph), im = Math.sin(ph);
    for (int i = 0; i < n && a > 1e-5; i++) {
      out[i] += (float) (a * im);
      double r2 = re * c - im * s;
      im = re * s + im * c;
      re = r2;
      a *= decay;
    }
  }
  // Pick click: band-limited noise burst.
  int clickLen = int(RATE * 0.006);
  float hpIn = 0, hpOut = 0, lp = 0;
  for (int i = 0; i < clickLen; i++) {
    float v = random(-1, 1) * sq(1 - i / (float) clickLen);
    float hp = 0.85 * (hpOut + v - hpIn);
    hpIn = v; hpOut = hp;
    lp += 0.35 * (hp - lp);
    out[i] += clickLevel * lp;
  }
  int att = int(RATE * 0.002);
  for (int i = 0; i < att; i++) out[i] *= i / (float) att;
  return out;
}

// RBJ-cookbook biquads.
float[] peak(float[] x, float f, float gainDb, float q) {
  float A = pow(10, gainDb / 40), w = TWO_PI * f / RATE, al = sin(w) / (2 * q), c = cos(w);
  float a0 = 1 + al / A;
  return biquad(x, (1 + al * A) / a0, -2 * c / a0, (1 - al * A) / a0, -2 * c / a0, (1 - al / A) / a0);
}

float[] lowpass(float[] x, float f) {
  float w = TWO_PI * f / RATE, al = sin(w) / (2 * 0.707), c = cos(w), a0 = 1 + al;
  return biquad(x, (1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - al) / a0);
}

float[] highpass(float[] x, float f) {
  float w = TWO_PI * f / RATE, al = sin(w) / (2 * 0.707), c = cos(w), a0 = 1 + al;
  return biquad(x, (1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - al) / a0);
}

float[] biquad(float[] x, float b0, float b1, float b2, float a1, float a2) {
  float[] y = new float[x.length];
  float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  for (int i = 0; i < x.length; i++) {
    float o = b0 * x[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1; x1 = x[i]; y2 = y1; y1 = o;
    y[i] = o;
  }
  return y;
}

// ---- Display --------------------------------------------------------------------------------

void draw() {
  background(24, 26, 30);
  float age = (millis() - ringStartMs) / 1000.0;
  boolean live = ringing != null && ringing.isPlaying();

  // The three fret buttons, lit while held.
  for (int i = 0; i < 3; i++) {
    float x = 180 + i * 140, y = 120;
    boolean held = (heldChord & (1 << i)) != 0;
    stroke(FRET_COLORS[i]);
    strokeWeight(4);
    fill(held ? FRET_COLORS[i] : color(36, 38, 44));
    circle(x, y, 90);
    fill(held ? color(20) : color(150));
    noStroke();
    textAlign(CENTER, CENTER);
    textSize(22);
    text(i + 1, x, y);
  }

  // The chord the held buttons make, and what a strum would play.
  fill(235);
  textAlign(LEFT, CENTER);
  textSize(46);
  text(CHORD_NAMES[heldChord], 620, 120);
  fill(140);
  textSize(15);
  text("held", 622, 160);

  // Three strings, vibrating while the last strum rings.
  for (int s = 0; s < 3; s++) {
    float y = 250 + s * 45;
    // Strings are hit in strum order, so each starts moving a moment after the last.
    float start = (ringDown ? s : 2 - s) * STRUM_GAP;
    float t = max(0, age - start);
    float wobble = live && age >= start ? ringAmp * 12 * exp(-t * 1.6) : 0;
    noFill();
    stroke(live && ringChord == heldChord ? color(255, 210, 90) : color(190, 180, 160));
    strokeWeight(5 - s * 1.2);
    beginShape();
    for (float x = 60; x <= width - 60; x += 6) {
      float p = (x - 60) / (width - 120);
      vertex(x, y + wobble * sin(PI * p) * sin(millis() * 0.09 + s * 1.7));
    }
    endShape();
  }

  // Chord chart: which buttons make which chord.
  textSize(14);
  textAlign(LEFT, CENTER);
  for (int c = 0; c < 8; c++) {
    float x = 60 + (c % 4) * 200, y = 395 + (c / 4) * 24;
    String keys = c == 0 ? "none" : ((c & 1) != 0 ? "1" : "") + ((c & 2) != 0 ? "2" : "") + ((c & 4) != 0 ? "3" : "");
    fill(c == heldChord ? color(255, 210, 90) : color(140));
    text(keys + "  →  " + CHORD_NAMES[c], x, y);
  }

  fill(200);
  textSize(16);
  textAlign(LEFT, CENTER);
  text(port != null ? "Connected: " + portName : "No ESP32: hold 1–3, strum with ↓ / ↑ / space", 20, 30);
  textAlign(RIGHT, CENTER);
  text(lastEvent, width - 20, 30);
}
