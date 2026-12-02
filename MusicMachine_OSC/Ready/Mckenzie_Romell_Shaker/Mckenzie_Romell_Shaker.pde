// Shaker player for the Music Machine (Romell McKenzie's shaker board: Mckenzie_mario_shaker.ino).
//
// The board sends "ONE" for a shake and "TWO" for a shake while holding the button.
// This sketch plays a shaker sound for each and tells the Music Machine (lane 0 = ONE, lane 1 = TWO).
// It stands in for the p5.js version: a browser sketch can't send to the Music Machine.
//
// Sounds: put Shaker_One_Note.wav and Shaker_Two_Note.wav in this sketch's data folder to use
// your own. Without them, a shaker sound is made by the computer.
// No board? Press 1 (ONE) or 2 (TWO).

import processing.serial.*;
import processing.sound.*;

final int RATE = 44100;

Serial port;
String portName = "";
String status = "";
SoundFile oneFile, twoFile;
AudioSample oneSynth, twoSynth;
float flash = 0;
String lastWord = "";
int shakes = 0;

void setup() {
  size(600, 360);
  textAlign(CENTER, CENTER);
  if (new File(dataPath("Shaker_One_Note.wav")).exists()) oneFile = new SoundFile(this, "Shaker_One_Note.wav");
  if (new File(dataPath("Shaker_Two_Note.wav")).exists()) twoFile = new SoundFile(this, "Shaker_Two_Note.wav");
  oneSynth = new AudioSample(this, shakerSound(1), RATE);
  twoSynth = new AudioSample(this, shakerSound(2), RATE);
  connect();
  mmSetup();
}

// Shaker = short bursts of bright, fast-decaying noise.
float[] shakerSound(int bursts) {
  int len = int(RATE * (bursts == 1 ? 0.18 : 0.36));
  float[] x = new float[len];
  randomSeed(bursts);
  float hpIn = 0, hpOut = 0;
  for (int b = 0; b < bursts; b++) {
    int start = int(RATE * 0.14 * b);
    for (int i = start; i < len; i++) {
      float t = (i - start) / (float) RATE;
      float env = exp(-t * 38) * min(1, t * 2000);
      float n = random(-1, 1) * env;
      float hp = 0.96 * (hpOut + n - hpIn);   // keep only the bright rattle
      hpIn = n; hpOut = hp;
      x[i] += hp * 0.8;
    }
  }
  return x;
}

void connect() {
  String[] ports = Serial.list();
  for (String p : ports) {
    if (p.startsWith("/dev/cu.") && (p.contains("usbserial") || p.contains("SLAB") || p.contains("usbmodem"))) portName = p;
  }
  if (portName.isEmpty()) {
    for (String p : ports) if (p.startsWith("COM")) portName = p;   // Windows: the newest COM port
  }
  if (portName.isEmpty()) {
    status = "No board found: press 1 or 2 to test";
    return;
  }
  try {
    port = new Serial(this, portName, 115200);
    port.bufferUntil('\n');
    status = "Board on " + portName;
  } catch (Exception e) {
    status = "Couldn't open " + portName + " (close the Arduino Serial Monitor)";
  }
}

void serialEvent(Serial p) {
  String line = p.readStringUntil('\n');
  if (line == null) return;
  line = trim(line);
  if (line.equals("ONE")) shake(1);
  else if (line.equals("TWO")) shake(2);
  else if (line.length() > 0) status = line;   // READY / ERROR messages from the board
}

void shake(int kind) {
  if (kind == 1) { if (oneFile != null) oneFile.play(); else oneSynth.play(); }
  else           { if (twoFile != null) twoFile.play(); else twoSynth.play(); }
  mmHit(kind - 1, -1, 1.0);
  flash = 1;
  lastWord = kind == 1 ? "ONE" : "TWO";
  shakes++;
}

void keyPressed() {
  if (key == '1') shake(1);
  if (key == '2') shake(2);
}

void draw() {
  background(20, 16, 30);
  flash *= 0.88;
  float wobble = sin(millis() * 0.08) * 18 * flash;
  pushMatrix();
  translate(width / 2 + wobble, height / 2 - 10);
  rotate(wobble * 0.02);
  noStroke();
  fill(lerpColor(color(90, 60, 140), color(255, 200, 80), flash));
  ellipse(0, -30, 120, 150);
  rect(-14, 40, 28, 70, 8);
  popMatrix();
  fill(255);
  textSize(34);
  text(lastWord, width / 2, 50);
  textSize(14);
  fill(190);
  text(status + "     shakes: " + shakes, width / 2, height - 46);
  text(mmStatus, width / 2, height - 22);
}
