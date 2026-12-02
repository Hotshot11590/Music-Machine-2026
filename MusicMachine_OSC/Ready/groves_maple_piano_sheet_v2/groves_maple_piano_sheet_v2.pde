/*
  HONKY TONK PIANO: Processing sketch

  What it does:
  Each button plays a chord on a honky-tonk piano.
  Every note is played twice, the second copy slightly out of tune,
  which is what makes a piano sound honky-tonk.

  What I did before I ran it (and it worked):
  1. Install the Sound library (same as the joystick starter).
  2. Put one clean piano note in this sketch's data folder, named piano_D4.wav.
     Every other note is made by changing its playback speed.
  3. Upload piano_board_v2.ino. Close the Arduino Serial Monitor.

      Keys (test without the board):
      1 to 7   play chords 0 to 6
*/

import processing.serial.*;
import processing.sound.*;

// ---------- SETTINGS ----------
String  PORT_MATCH = "";             // leave "" to search automatically
int     BAUD       = 115200;
String  NOTE_FILE  = "piano_D4.aiff"; // one piano note, recorded at D4   // MM: a stand-in note is made if this file is missing
float   DETUNE     = 1.007;          // the out-of-tune copy
float   MAIN_VOL   = 0.6;
float   DETUNE_VOL = 0.4;
// ------------------------------

// Each row is one button's chord, in semitones above D4 (negative = below).
// Currently the D major chords: D, Em, F#m, G, A, Bm, C#dim.
// To match Rainbow Road, change these numbers (D=0, E=2, F#=4, G=5, A=7, B=9, C#=11).
int[][] CHORDS = {
  {0, 4, 7},      // D
  {2, 5, 9},      // Em
  {4, 7, 11},     // F#m
  {5, 9, 12},     // G
  {-5, -1, 2},    // A
  {-3, 0, 4},     // Bm
  {-1, 2, 5}      // C#dim
};
String[] NAMES = {"D", "Em", "F#m", "G", "A", "Bm", "C#dim"};

final int POOL = 48;         // lets many notes ring at once
SoundFile[] pool = new SoundFile[POOL];
int poolIdx = 0;

Serial board;
String status = "";
String lastChord = "-";

void setup() {
  size(640, 300);
  mmMakeStandInNote();   // MM: makes a piano note if piano_D4.aiff is missing from data/
  for (int i = 0; i < POOL; i++) pool[i] = new SoundFile(this, NOTE_FILE);
  connect();
  mmSetup();   // MM: Music Machine
}

void playChord(int i) {
  if (i < 0 || i >= CHORDS.length) return;
  mmHit(i, 62 + CHORDS[i][0], 1.0);   // MM: lane = chord button, note = lowest note (62 = D4)
  for (int semis : CHORDS[i]) {
    float rate = pow(2, semis / 12.0);
    voice(rate, MAIN_VOL);
    voice(rate * DETUNE, DETUNE_VOL);   // the honky-tonk layer
  }
  lastChord = NAMES[i];
}

void voice(float rate, float amp) {
  SoundFile f = pool[poolIdx];
  poolIdx = (poolIdx + 1) % POOL;
  f.stop();
  f.rate(rate);
  f.amp(amp);
  f.play();
}

// RECEIVE: lines like P,3 arrive here. Read every line that is waiting.
void serialEvent(Serial p) {
  String line;
  while ((line = p.readStringUntil('\n')) != null) {
    line = trim(line);
    String[] parts = split(line, ',');
    if (parts.length == 2 && parts[0].equals("P")) {
      playChord(int(parts[1]));
    }
  }
}

void keyPressed() {
  if (key >= '1' && key <= '7') playChord(key - '1');
}

void draw() {
  background(240, 236, 228);
  fill(22, 40, 59);
  textSize(16);
  text(status, 20, 20, width - 40, 60);
  textSize(48);
  text(lastChord, 20, 160);
}

// ---------- CONNECT TO THE BOARD ----------
void connect() {
  String[] ports = Serial.list();
  println("Ports on this computer:");
  printArray(ports);

  String name = findPort(ports);
  if (name == null) {
    status = "No board found. Check that the board is plugged in with a data cable. Use keys 1 to 7 to test the sound.";
    return;
  }
  try {
    board = new Serial(this, name, BAUD);
    board.bufferUntil('\n');
    status = "Connected to " + name;
  } catch (Exception e) {
    status = "Found " + name + " but could not open it. Close the Arduino Serial Monitor, then run again.";
  }
}

String findPort(String[] ports) {
  if (PORT_MATCH.length() > 0) {
    for (String p : ports) {
      if (p.contains(PORT_MATCH)) return p;
    }
    return null;
  }
  String[] guesses = { "cu.usbserial", "cu.SLAB_USBtoUART", "cu.wchusbserial", "cu.usbmodem", "ttyUSB", "ttyACM" };
  for (String g : guesses) {
    for (String p : ports) {
      if (p.contains(g)) return p;
    }
  }
  for (int i = ports.length - 1; i >= 0; i--) {
    if (ports[i].startsWith("COM")) return ports[i];
  }
  return null;
}

// MM: if the recorded piano note isn't in the data folder, make a simple one (D4, 293.66 Hz)
// so the sketch still runs. Your own piano_D4.aiff is used whenever it's there.
void mmMakeStandInNote() {
  if (new File(dataPath(NOTE_FILE)).exists()) return;
  NOTE_FILE = "piano_D4_standin.wav";
  File out = new File(dataPath(NOTE_FILE));
  if (out.exists()) return;
  int rate = 44100, n = rate * 3;
  byte[] pcm = new byte[n * 2];
  for (int i = 0; i < n; i++) {
    float t = i / (float) rate, v = 0;
    for (int k = 1; k <= 6; k++) v += sin(TWO_PI * 293.66 * k * t) * exp(-t * (1.2 + k * 0.9)) / k;
    v *= 0.45 * min(1, t * 400);
    int s = (int) (constrain(v, -1, 1) * 32767);
    pcm[i * 2] = (byte) s;
    pcm[i * 2 + 1] = (byte) (s >> 8);
  }
  try {
    out.getParentFile().mkdirs();
    javax.sound.sampled.AudioFormat fmt = new javax.sound.sampled.AudioFormat(rate, 16, 1, true, false);
    javax.sound.sampled.AudioInputStream in = new javax.sound.sampled.AudioInputStream(new java.io.ByteArrayInputStream(pcm), fmt, n);
    javax.sound.sampled.AudioSystem.write(in, javax.sound.sampled.AudioFileFormat.Type.WAVE, out);
  } catch (Exception e) {
    println("Couldn't make the stand-in note: " + e);
  }
}
