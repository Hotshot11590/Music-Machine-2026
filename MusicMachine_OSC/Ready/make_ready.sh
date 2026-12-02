#!/bin/bash
# Builds MusicMachine_OSC/Ready/<sketch>/ copies of each student's latest sketch with the OSC tab added.
# Run from Git Bash after students push changes: bash MusicMachine_OSC/Ready/make_ready.sh
# Each patch is checked: if a student changed the lines a patch looks for, it says which one failed.
set -e
R=$(cd "$(dirname "$0")/../.." && pwd)   # repo root
OUT=$R/MusicMachine_OSC/Ready
TAB=$R/MusicMachine_OSC/MusicMachineOSC.pde
FAIL=0

# patch FILE PERL_EXPR  -- applies a multi-line perl substitution and fails if nothing changed
patch_it() {
  local f="$1" expr="$2" before after
  sed -i 's/\r$//' "$f"   # student files may have Windows line endings
  before=$(md5sum "$f")
  perl -0pi -e "$expr" "$f"
  after=$(md5sum "$f")
  if [ "$before" == "$after" ]; then echo "  !! patch did not apply in $(basename "$f"): $expr" | head -c 300; echo; FAIL=1; fi
}

# tab DIR ID NAME
tab() {
  sed -e "s/^String  MM_INSTRUMENT = \"test\";/String  MM_INSTRUMENT = \"$2\";/" \
      -e "s/^String  MM_PLAYER     = \"Your Name\";/String  MM_PLAYER     = \"$3\";/" "$TAB" > "$1/MusicMachineOSC.pde"
  grep -q "MM_INSTRUMENT = \"$2\"" "$1/MusicMachineOSC.pde" || { echo "  !! tab id not set in $1"; FAIL=1; }
}

new_dir() { rm -rf "$OUT/$1"; mkdir -p "$OUT/$1"; echo "== $1"; }

# ---------------------------------------------------------------- drums (Marcus Briggans)
D=Briggans_Marcus_touch_kit_v3; new_dir $D
cp $R/Briggans_Marcus_Player/Briggans_Marcus_touch_kit_v3.pde $R/Briggans_Marcus_Player/Briggans_Marcus_drum_score_v3.pde $OUT/$D/
mkdir -p $OUT/$D/data && cp $R/Briggans_Marcus_Player/*.wav $OUT/$D/data/
tab $OUT/$D drums "Marcus Briggans"
F=$OUT/$D/$D.pde
patch_it $F 's/(  buildSong\(\);\n  connect\(\);\n)\}/$1  mmSetup();   \/\/ MM: Music Machine\n}/'
patch_it $F 's/    else drums\[i \+ 2\]\.play\(\);(.*)\n/    else {\n      drums[i + 2].play();$1\n      int[] MM_GM = { 49, 46, 50, 45 };   \/\/ MM: crash, open hat, high tom, low tom (General MIDI)\n      mmHit(i - 1, MM_GM[i - 1], 1.0);   \/\/ MM\n    }\n/'

# ---------------------------------------------------------------- bass V2 (Cory Cantrell)
D=Cantrell_BassSynth_V2; new_dir $D
cp $R/Cantrell_Cory_Player/Cantrell_BassSynth_V2.pde $OUT/$D/
tab $OUT/$D bass "Cory Cantrell"
F=$OUT/$D/$D.pde
patch_it $F 's/(    chords\[c\]\[1\] = chords\[c\]\[0\];\n  \}\n  connect\(\);\n)\}/$1  mmSetup();   \/\/ MM: Music Machine\n}/'
patch_it $F 's/(  s\.amp\(amp\);\n  s\.play\(\);\n)/$1  mmHit(chord, CHORD_ROOT[chord], velocity \/ 127.0);   \/\/ MM: lane = button combo (0-7)\n/'
patch_it $F 's/(  if \(portName\.isEmpty\(\)\) \{\n    println\("No ESP32 found)/  if (portName.isEmpty()) for (String p : ports) if (p.startsWith("COM")) portName = p;   \/\/ MM: Windows, newest COM port\n$1/'

# ---------------------------------------------------------------- lights (Audreen Fune)
D=fune_audreen_lightsound_v2; new_dir $D
cp $R/Fune_Audreen_Player/fune_audreen_lightsound_v2.pde $OUT/$D/
tab $OUT/$D lights "Audreen Fune"
F=$OUT/$D/$D.pde
patch_it $F 's/(  connectToBoard\(\);\n  startCalibration\(\);\n)\}/$1  mmSetup();   \/\/ MM: Music Machine\n}/'
patch_it $F 's/(      isBright\[i\] = true;\n      brightStart\[i\] = millis\(\);\n)/$1      mmHit(i, -1, 1.0);   \/\/ MM\n/'
patch_it $F 's/(    \} else if \(isBright\[i\] && change < offDist\) \{\n      isBright\[i\] = false;\n)/$1      mmRelease(i);   \/\/ MM\n/'

# ---------------------------------------------------------------- theremin (Marcus Gates)
D=Gates_Marcus_Processing; new_dir $D
cp $R/Gates_Marcus_Player/Gates_Marcus_Processing.pde $OUT/$D/
tab $OUT/$D theremin "Marcus Gates"
F=$OUT/$D/$D.pde
patch_it $F 's{  int portIndex = 3; ?\n  String portName = Serial\.list\(\)\[portIndex\];\n  myPort = new Serial\(this, portName, 115200\);\n  myPort\.bufferUntil\((.{4})\); (//[^\n]*)\n}{  // MM: 3 only fits one Mac, and a missing board stopped the whole sketch. Use your port number from the list.\n  String[] ports = Serial.list();\n  int portIndex = min(3, ports.length - 1);\n  if (portIndex < 0) println("No serial ports found: plug in the board");\n  else try {\n    myPort = new Serial(this, ports[portIndex], 115200);\n    myPort.bufferUntil($1); $2\n  } catch (Exception e) {\n    println("Couldn\x27t open " + ports[portIndex] + ": " + e.getMessage());\n  }\n}'
patch_it $F 's/(  osc\.amp\(0\); \/\/ Start silent\n)\}/$1  mmSetup();   \/\/ MM: Music Machine\n}/'
patch_it $F 's/        buttonState = int\(data\[1\]\);\n/        int newButton = int(data[1]);   \/\/ MM: tell the Music Machine when the button goes down \/ up\n        if (newButton == 1 && buttonState == 0) mmHit(0, round(69 + 12 * log(targetFreq \/ 440.0) \/ log(2)), 1.0);\n        if (newButton == 0 && buttonState == 1) mmRelease(0);\n        buttonState = newButton;\n/'

# ---------------------------------------------------------------- piano (Maple Groves)
D=groves_maple_piano_sheet_v2; new_dir $D
cp $R/Groves_Maple_Player/groves_maple_piano_sheet_v2.pde $OUT/$D/
mkdir -p $OUT/$D/data
tab $OUT/$D piano "Maple Groves"
F=$OUT/$D/$D.pde
patch_it $F 's/(  size\(640, 300\);\n)/$1  mmMakeStandInNote();   \/\/ MM: makes a piano note if piano_D4.aiff is missing from data\/\n/'
patch_it $F 's/(  for \(int i = 0; i < POOL; i\+\+\) pool\[i\] = new SoundFile\(this, NOTE_FILE\);\n  connect\(\);\n)\}/$1  mmSetup();   \/\/ MM: Music Machine\n}/'
patch_it $F 's/(  if \(i < 0 \|\| i >= CHORDS\.length\) return;\n)/$1  mmHit(i, 62 + CHORDS[i][0], 1.0);   \/\/ MM: lane = chord button, note = lowest note (62 = D4)\n/'
patch_it $F 's{(^String  NOTE_FILE  = "piano_D4.aiff";.*)$}{$1   // MM: a stand-in note is made if this file is missing}m'
cat >> $F <<'EOF'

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
EOF

# ---------------------------------------------------------------- viola (Tyler Lin)
D=Lin_Tyler_ViolaSheet_v1; new_dir $D
cp -r $R/Lin_Tyler_Player/Lin_Tyler_ViolaSheet_v1/. $OUT/$D/
tab $OUT/$D viola "Tyler Lin"
patch_it $OUT/$D/$D.pde 's/(    portStatus = PORT_NAME \+ " not found: check the USB cable, or change PORT_NAME";\n  \}\n)\}/$1  mmSetup();   \/\/ MM: Music Machine\n}/'
patch_it $OUT/$D/Player.pde 's/(    lastEvent = events\.get\(idx\);\n    idx\+\+;\n)/$1    mmHit(0, lastEvent.midis[0], 1.0);   \/\/ MM\n/'
patch_it $OUT/$D/Player.pde 's/    if \(buttonsHeld && !held\) allUpTime = now;\n/    if (buttonsHeld && !held) { allUpTime = now; mmRelease(0); }   \/\/ MM\n/'

# ---------------------------------------------------------------- violin (Valery Salazar)
D=Salazar_Valery_ViolinSheet; new_dir $D
cp $R/Salazar_Valery_Player/Salazar_Valery_ViolinSheet $OUT/$D/$D.pde
tab $OUT/$D violin "Valery Salazar"
F=$OUT/$D/$D.pde
patch_it $F 's/(  thread\("audioLoop"\);\n  openPort\(\);\n)\}/$1  mmSetup();   \/\/ MM: Music Machine\n}/'
patch_it $F 's/(boolean snap = true;\n)/$1boolean[] mmWasBowed = new boolean[4];   \/\/ MM: which strings were sounding last frame\n/'
patch_it $F 's/(    boolean on = bowed\(s\) && !calibrating;\n)/$1    if (on && !mmWasBowed[s]) mmHit(s, round(stringMidi(s)), 1.0);   \/\/ MM: lane = string (G D A E)\n    if (!on && mmWasBowed[s]) mmRelease(s);   \/\/ MM\n    mmWasBowed[s] = on;\n/'
patch_it $F 's/    if \(name\.startsWith\("\/dev\/cu\.usbserial"\)/    if (name.startsWith("COM") || name.startsWith("\/dev\/cu.usbserial")/'
patch_it $F 's/  for \(String name : Serial\.list\(\)\) \{/  for (String name : reverse(Serial.list())) {   \/\/ MM: newest port first (Windows COM ports too)/'
# The v4 board sends "D,b0,b1,b2,b3,slider,distCm"; the sketch expected "distCm,buttons". Read the board's format.
patch_it $F 's/void serialEvent\(Serial p\) \{.*?\n\}\n/void serialEvent(Serial p) {\n  \/\/ MM: the v4 board sends "D,b0,b1,b2,b3,slider,distCm" (distCm 999 = no hand), so read that format.\n  String line = p.readStringUntil(\x27\\n\x27);\n  if (line == null) return;\n  String[] parts = split(trim(line), \x27,\x27);\n  if (parts.length < 7 || !parts[0].equals("D")) return;\n  try {\n    int mask = 0;\n    for (int i = 0; i < 4; i++) if (parts[1 + i].equals("1")) mask |= 1 << i;\n    boardMask = mask;\n    float cm = Float.parseFloat(parts[6]);\n    if (cm > 0 && cm < 999) {\n      handCm = cm;\n      lastReading = millis();\n      if (calibrating) {\n        calMin = min(calMin, cm);\n        calMax = max(calMax, cm);\n      }\n    }\n  } catch (NumberFormatException e) { }\n}\n/s'

# ---------------------------------------------------------------- shaker (Romell McKenzie): hand-written sketch, just needs the tab
D=Mckenzie_Romell_Shaker
echo "== $D"
tab $OUT/$D shaker "Romell McKenzie"

[ $FAIL == 0 ] && echo "ALL PATCHES APPLIED" || { echo "SOME PATCHES FAILED"; exit 1; }
