/*
  Music Machine v3: PLAYS THE RAINBOW ROAD DRUM SCORE
  Processing sketch

  What it does:
  The groove A pad starts the drum part of Rainbow Road (Mario Kart World) and
  the sketch plays it bar by bar at 158 BPM, straight from the score
  (the Briggans_Marcus_drum_score_v3 tab). Press the pad again to stop.
  The four hit pads (crash, open hi-hat, high tom, low tom) always play live.
  The groove B pad switches "you play the hits" on and off:
    off (default): the sketch plays every drum in the score.
    on:            the sketch plays only kick, snare and closed hi-hat, and
                   leaves the crash, open hi-hat and toms for you to hit live.
  On every beat the sketch sends the letter b to the board, and the board blinks.

  Song order (the score's two repeats are played out):
    bars 1-52, then 29-36 again, then 53-310, then 257-306 again, then 311-337.
  Bars 186-250 are a 65-bar rest in the score, so the drums stay quiet there
  for about a minute and a half. The screen counts the rest down.

  Pads (must match PAD_WORD in the board code; the v2 board code works as is):
    "groove"  -> start or stop the song
    "crash"   -> crash.wav
    "openhat" -> openhat.wav
    "tomhi"   -> tomhi.wav
    "tomlo"   -> tomlo.wav
    "grooveb" -> "you play the hits" on or off

  Before you run it:
  1. Copy the data folder from your v1 sketch (kick.wav, snare.wav, hihat.wav)
     into this sketch's folder.
  2. Add crash.wav, openhat.wav, tomhi.wav and tomlo.wav to the data folder.
     Until you do, each missing one plays a stand-in sound, and the screen
     lists what is missing.
  3. Keep the Briggans_Marcus_drum_score_v3 tab in this sketch folder. It holds the score.
  4. Upload the board code in the touch_kit_board_v2 folder (unchanged).
  5. Close the Arduino Serial Monitor and Serial Plotter.

  Test without the board: keys 1 to 6 press pads 1 to 6. Space starts or stops the song.
*/

import processing.serial.*;
import processing.sound.*;

// ---------- SETTINGS ----------
String   PORT_MATCH = "";        // leave "" to search automatically
int      BAUD       = 115200;    // must match Serial.begin() in the board code
float    BPM        = 158;       // the score's tempo
float    END_BPM    = 130;       // the score slows to 130 for the last two bars
int      END_BAR    = 336;       // bar where END_BPM starts
int      START_BAR  = 1;         // where the song starts: 1 = the beginning, 57 = Rainbow Road "Section 1"
int      PLAY_BARS  = 62;        // how many bars to play, then stop. 62 bars = about 1:34. Set to 0 for the whole song
boolean  liveHits   = false;     // true = you play crash, open hi-hat and toms on the pads

String[] WORDS  = { "groove", "crash", "openhat",     "tomhi",    "tomlo",   "grooveb"  };
String[] LABELS = { "song",   "crash", "open hi-hat", "high tom", "low tom", "you play hits" };

// One sound per drum letter in the score: K S H C O T L
String   LETTERS  = "KSHCOTL";
String[] FILES    = { "kick.wav", "snare.wav", "hihat.wav", "crash.wav", "openhat.wav", "tomhi.wav", "tomlo.wav" };
String[] STANDINS = { "kick.wav", "snare.wav", "hihat.wav", "hihat.wav", "hihat.wav",   "snare.wav", "kick.wav"  };
int[]    PAD_OF   = { -1, -1, -1, 1, 2, 3, 4 };   // which pad lights up for each drum (-1 = none)

// The score's repeats, played out in order: { first bar, last bar }
int[][] SONG_ORDER = { {1, 52}, {29, 36}, {53, 310}, {257, 306}, {311, 337} };
int TICKS_PER_BEAT = 12;
int TICKS_PER_BAR  = 48;
// ------------------------------

Serial board;
SoundFile[] drums = new SoundFile[7];
boolean[] pressNow = new boolean[6];   // set when a word arrives, used in draw()
float[] flash = new float[6];          // brightness of each pad's flash
float[] drumFlash = new float[7];      // brightness of each drum's light on screen
float beatFlash = 0;
String status = "";
String missing = "";

// The whole song as a list of timed events, built once in setup()
double[] evMs;        // when each event happens, in ms from the start of the song
int[]    evDrum;      // 0-6 = a drum letter, 7 = a beat (blink the light)
int[]    evBar;       // which score bar the event is in
int      evCount = 0;
int[]    playBars;    // score bar numbers in the order they are played
double[] playBarMs;   // when each of those bars starts

boolean playing = false;
int     nextEv = 0;
double  songStart = 0;
double  stopMs = 0;       // when this run stops, in ms from the start of the song
int     barNow = 0;

void setup() {
  size(900, 600);
  frameRate(240);                      // check the clock often, for steady timing
  for (int i = 0; i < 7; i++) drums[i] = loadOr(FILES[i], STANDINS[i]);
  buildSong();
  connect();
  mmSetup();   // MM: Music Machine
}

// Loads a sound, or its stand-in if the file is not in the data folder yet.
SoundFile loadOr(String file, String standin) {
  if (new File(dataPath(file)).exists()) return new SoundFile(this, file);
  missing += file + "  ";
  return new SoundFile(this, standin);
}

// ---------- READ THE SCORE INTO A TIMED LIST ----------

void buildSong() {
  // count bars in play order
  int total = 0;
  for (int[] r : SONG_ORDER) total += r[1] - r[0] + 1;
  playBars = new int[total];
  playBarMs = new double[total];

  // first pass: count events so the arrays are the right size
  int count = 0;
  for (int[] r : SONG_ORDER) {
    for (int bar = r[0]; bar <= r[1]; bar++) count += countHits(SCORE[bar - 1]) + 4;
  }
  evMs = new double[count];
  evDrum = new int[count];
  evBar = new int[count];

  // second pass: fill them in
  double barStart = 0;
  int k = 0;
  for (int[] r : SONG_ORDER) {
    for (int bar = r[0]; bar <= r[1]; bar++) {
      double tickMs = 60000.0 / tempoAt(bar) / TICKS_PER_BEAT;
      playBars[k] = bar;
      playBarMs[k] = barStart;
      k++;
      for (int beat = 0; beat < 4; beat++) addEvent(barStart + beat * TICKS_PER_BEAT * tickMs, 7, bar);
      String[] parts = splitTokens(SCORE[bar - 1], " ");
      for (String part : parts) {
        int drum = LETTERS.indexOf(part.charAt(0));
        if (drum < 0 || part.length() < 3) continue;
        for (String t : split(part.substring(2), ',')) {
          addEvent(barStart + float(t) * tickMs, drum, bar);
        }
      }
      barStart += TICKS_PER_BAR * tickMs;
    }
  }
  sortEvents();
  println("Song built: " + total + " bars, " + evCount + " events, "
          + nf((float)(barStart / 60000.0), 0, 1) + " minutes");
}

float tempoAt(int bar) {
  return (bar >= END_BAR) ? END_BPM : BPM;
}

int countHits(String line) {
  int n = 0;
  for (String part : splitTokens(line, " ")) n += split(part, ',').length;
  return n;
}

void addEvent(double ms, int drum, int bar) {
  evMs[evCount] = ms;
  evDrum[evCount] = drum;
  evBar[evCount] = bar;
  evCount++;
}

// Puts the events in time order (insertion sort; the list is almost sorted already).
void sortEvents() {
  for (int i = 1; i < evCount; i++) {
    double m = evMs[i]; int d = evDrum[i]; int b = evBar[i];
    int j = i - 1;
    while (j >= 0 && evMs[j] > m) {
      evMs[j + 1] = evMs[j]; evDrum[j + 1] = evDrum[j]; evBar[j + 1] = evBar[j];
      j--;
    }
    evMs[j + 1] = m; evDrum[j + 1] = d; evBar[j + 1] = b;
  }
}

// ---------- PLAYING ----------

// Runs each time a full line arrives from the board.
void serialEvent(Serial p) {
  String line = p.readStringUntil('\n');
  if (line == null) return;
  line = trim(line);
  for (int i = 0; i < 6; i++) {
    if (line.equals(WORDS[i])) pressNow[i] = true;   // RECEIVE: which pad was hit
  }
}

void draw() {
  runSong();

  // USE: act on each pad that was hit
  for (int i = 0; i < 6; i++) {
    if (!pressNow[i]) continue;
    pressNow[i] = false;
    flash[i] = 255;
    if (i == 0) toggleSong();
    else if (i == 5) liveHits = !liveHits;
    else {
      drums[i + 2].play();          // pads 1-4 -> crash, open hat, high tom, low tom
      int[] MM_GM = { 49, 46, 50, 45 };   // MM: crash, open hat, high tom, low tom (General MIDI)
      mmHit(i - 1, MM_GM[i - 1], 1.0);   // MM
    }
  }

  drawScreen();
}

void toggleSong() {
  if (playing) {
    playing = false;
    return;
  }
  // start at START_BAR (its first time through the song order)
  int k = 0;
  while (k < playBars.length - 1 && playBars[k] != START_BAR) k++;
  if (playBars[k] != START_BAR) k = 0;
  songStart = millis() - playBarMs[k];
  int stopK = k + PLAY_BARS;
  stopMs = (PLAY_BARS > 0 && stopK < playBarMs.length) ? playBarMs[stopK] : Double.MAX_VALUE;
  nextEv = 0;
  while (nextEv < evCount && evMs[nextEv] < playBarMs[k]) nextEv++;
  playing = true;
}

void runSong() {
  if (!playing) return;
  double now = millis() - songStart;
  if (nextEv < evCount && now - evMs[nextEv] > 250) {
    // fell far behind (window dragged): skip ahead instead of playing a pile of notes at once
    songStart += now - evMs[nextEv];
    now = millis() - songStart;
  }
  while (nextEv < evCount && now >= evMs[nextEv]) {
    int d = evDrum[nextEv];
    barNow = evBar[nextEv];
    if (d == 7) {
      beatFlash = 255;
      if (board != null) board.write('b');           // SEND: blink the board's light
    } else if (!(liveHits && PAD_OF[d] >= 0)) {
      drums[d].play();
      drumFlash[d] = 255;
      if (PAD_OF[d] >= 0) flash[PAD_OF[d]] = max(flash[PAD_OF[d]], 150);
    }
    nextEv++;
  }
  if (nextEv >= evCount) playing = false;           // end of the song
  if (now >= stopMs) playing = false;               // end of the PLAY_BARS section
}

// ---------- THE SCREEN ----------

void drawScreen() {
  background(240, 236, 228);

  // Song progress bar
  double now = playing ? millis() - songStart : 0;
  double songMs = playBarMs[playBarMs.length - 1] + 4 * 60000.0 / END_BPM;
  noStroke();
  fill(222, 216, 206);
  rect(40, 70, width - 80, 14, 4);
  fill(118, 93, 113);
  rect(40, 70, (float)((width - 80) * constrain((float)(now / songMs), 0, 1)), 14, 4);

  // Drum lights: what the score is playing right now
  for (int d = 0; d < 7; d++) {
    float x = 40 + d * 60;
    noStroke();
    fill(118, 93, 113, drumFlash[d]);
    rect(x, 96, 50, 22, 4);
    noFill();
    stroke(22, 40, 59);
    strokeWeight(1);
    rect(x, 96, 50, 22, 4);
    fill(22, 40, 59);
    textAlign(CENTER);
    textSize(12);
    text(FILES[d].replace(".wav", ""), x + 25, 112);
    drumFlash[d] = max(0, drumFlash[d] - 30);
  }

  // Beat light on screen (matches the board's light)
  noStroke();
  fill(220, 60, 60, beatFlash);
  circle(width - 40, 30, 26);
  noFill();
  stroke(22, 40, 59);
  strokeWeight(2);
  circle(width - 40, 30, 26);
  beatFlash = max(0, beatFlash - 25);

  // Six pads in two rows
  for (int i = 0; i < 6; i++) {
    float cx = width * ((i % 3) + 1) / 4.0;
    float cy = (i < 3) ? 250 : 450;
    boolean on = (i == 0 && playing) || (i == 5 && liveHits);

    noStroke();
    fill(118, 93, 113, max(flash[i], on ? 140 : 0));
    circle(cx, cy, 140);
    flash[i] = max(0, flash[i] - 20);
    noFill();
    stroke(22, 40, 59);
    strokeWeight(3);
    circle(cx, cy, 140);

    noStroke();
    fill(22, 40, 59);
    textSize(17);
    textAlign(CENTER);
    text(LABELS[i] + "  (" + (i + 1) + ")", cx, cy + 95);
  }

  // Status lines
  fill(22, 40, 59);
  textAlign(LEFT);
  textSize(15);
  text(status, 20, 14, width - 90, 40);
  String where = playing ? ("Bar " + barNow + " of 337") : ("Stopped. Press pad 1 to start at bar " + START_BAR + ".");
  if (playing && barNow >= 186 && barNow <= 250) where += "   (65-bar rest: " + (251 - barNow) + " bars to go)";
  text(where + "    " + round(tempoAt(max(barNow, 1))) + " BPM    You play hits: " + (liveHits ? "on" : "off"), 40, 62);
  if (missing.length() > 0) {
    fill(170, 50, 50);
    text("Playing stand-ins for: " + missing, 20, height - 14);
  }
}

void keyPressed() {
  if (key >= '1' && key <= '6') pressNow[key - '1'] = true;
  if (key == ' ') pressNow[0] = true;
}

// ---------- CONNECT TO THE BOARD ----------
// Same as v1 and v2. Finds the board's port by its name and opens it.

void connect() {
  String[] ports = Serial.list();
  println("Ports on this computer:");
  printArray(ports);

  String name = findPort(ports);
  if (name == null) {
    status = "No board found. Keys 1 to 6 still play. Check the data cable; ports are listed in the console.";
    return;
  }

  try {
    board = new Serial(this, name, BAUD);
    board.bufferUntil('\n');
    status = "Connected to " + name;
  } catch (Exception e) {
    status = "Found " + name + " but could not open it. Close the Arduino Serial Monitor, then run this sketch again.";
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
