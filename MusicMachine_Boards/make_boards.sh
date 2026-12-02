#!/bin/bash
# Builds MusicMachine_Boards/<board>/ : each student's latest board code plus MusicMachineWiFi.h,
# so the board sends its notes straight to the Music Machine over Wi-Fi.
# The board still prints to USB serial exactly as before. Every added line is marked // MM.
# Run from Git Bash after students push changes:  bash MusicMachine_Boards/make_boards.sh
# Each patch is checked: if a student changed the lines a patch looks for, it says which one failed.
set -e
R=$(cd "$(dirname "$0")/.." && pwd)   # repo root
OUT=$R/MusicMachine_Boards
TAB=$OUT/MusicMachineWiFi.h
FAIL=0

patch_it() {
  local f="$1" expr="$2" before after
  before=$(md5sum "$f")
  perl -0pi -e "$expr" "$f"
  after=$(md5sum "$f")
  if [ "$before" == "$after" ]; then echo "  !! patch did not apply in $(basename "$f"): $expr" | head -c 300; echo; FAIL=1; fi
}

# board SOURCE_FILE FOLDER_NAME ID PLAYER : copies the code, adds the tab, the include and mmBegin()
board() {
  D=$OUT/$2
  F=$D/$2.ino
  rm -rf "$D"; mkdir -p "$D"
  tr -d '\r' < "$R/$1" > "$F"
  sed -e "s/^#define MM_INSTRUMENT \"test\"/#define MM_INSTRUMENT \"$3\"/" \
      -e "s/^#define MM_PLAYER     \"Your Name\"/#define MM_PLAYER     \"$4\"/" "$TAB" > "$D/MusicMachineWiFi.h"
  grep -q "MM_INSTRUMENT \"$3\"" "$D/MusicMachineWiFi.h" || { echo "  !! tab id not set in $2"; FAIL=1; }
  echo "== $2"
  patch_it "$F" 's/\A/#include "MusicMachineWiFi.h"   \/\/ MM: sends the notes to the Music Machine over Wi-Fi\n\n/'
  patch_it "$F" 's/(void setup\(\) \{.*?)\n\}\n/$1\n  mmBegin();   \/\/ MM: joins the Wi-Fi and finds the Music Machine\n}\n/s'
}

# ---------------------------------------------------------------- drums (Marcus Briggans)
board Briggans_Marcus_Player/Briggans_Marcus_touch_kit_board_v2.ino Briggans_Marcus_touch_kit_board_v2 drums "Marcus Briggans"
patch_it "$F" 's/(\n(\s*)Serial\.println\(PAD_WORD\[i\]\);[^\n]*\n)/$1$2if (i >= 1 && i <= 4) {   \/\/ MM: crash, open hat, high tom, low tom (General MIDI notes)\n$2  const int MM_NOTE[4] = { 49, 46, 50, 45 };\n$2  mmHit(i - 1, MM_NOTE[i - 1], 1.0);\n$2}\n/'

# ---------------------------------------------------------------- bass (Cory Cantrell)
board Cantrell_Cory_Player/Cantrell_BassController_V2.ino Cantrell_BassController_V2 bass "Cory Cantrell"
patch_it "$F" 's/(\n(\s*)Serial\.printf\("P %d %d %c.n", chord, velocity, zone == DOWN \? .D. : .U.\);\n)/$1$2static const int MM_ROOT[8] = { 28, 31, 33, 36, 35, 30, 38, 40 };   \/\/ MM: root note of each chord\n$2mmHit(chord, MM_ROOT[chord], velocity \/ 127.0);   \/\/ MM: lane = chord (0-7)\n/'

# ---------------------------------------------------------------- lights (Audreen Fune)
board Fune_Audreen_Player/fune_audreen_glock_controller_v1.ino fune_audreen_glock_controller_v1 lights "Audreen Fune"
patch_it "$F" 's/void loop\(\) \{\n  Serial\.print\(readSmooth\(SENSOR1_PIN\)\);\n  Serial\.print\(","\);\n  Serial\.println\(readSmooth\(SENSOR2_PIN\)\);\n/void loop() {\n  int s1 = readSmooth(SENSOR1_PIN);   \/\/ MM: read once, so the Music Machine and the laptop see the same numbers\n  int s2 = readSmooth(SENSOR2_PIN);\n  Serial.print(s1);\n  Serial.print(",");\n  Serial.println(s2);\n  mmLight(0, s1);   \/\/ MM\n  mmLight(1, s2);   \/\/ MM\n/'
cat >> "$F" <<'EOF'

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
EOF

# ---------------------------------------------------------------- theremin (Marcus Gates)
board Gates_Marcus_Player/Gates_Marcus_Prox_instrument Gates_Marcus_Prox_instrument theremin "Marcus Gates"
patch_it "$F" 's/(\n  Serial\.println\(buttonState\);\n)/$1\n  \/\/ MM: button down = note on, pitched by the hand distance like the sketch (5 cm = 800 Hz, 35 cm = 200 Hz)\n  int mmButton = mmEdge(0, buttonState == 1);\n  if (mmButton == 1) mmHit(0, round(69 + 12 * log(constrain(800 - (distance - 5) * 20, 200, 800) \/ 440.0) \/ log(2)), 1.0);\n  if (mmButton == -1) mmRelease(0);\n/'

# ---------------------------------------------------------------- piano (Maple Groves)
board Groves_Maple_Player/groves_maple_piano_board_v2.ino groves_maple_piano_board_v2 piano "Maple Groves"
patch_it "$F" 's/(\n(\s*)Serial\.println\(i\);\n)/$1$2static const int MM_LOW[7] = { 0, 2, 4, 5, -5, -3, -1 };   \/\/ MM: lowest note of each chord, from D4\n$2mmHit(i, 62 + MM_LOW[i], 1.0);   \/\/ MM: lane = chord button\n/'

# ---------------------------------------------------------------- viola (Tyler Lin)
board Lin_Tyler_Player/Lin_Tyler_ViolaBoard_v1/Lin_Tyler_ViolaBoard_v1.ino Lin_Tyler_ViolaBoard_v1 viola "Tyler Lin"
patch_it "$F" 's/(void loop\(\) \{.*?)\n\}\n/$1\n\n  mmButtons();   \/\/ MM\n}\n/s'
cat >> "$F" <<'EOF'

// MM: each button press = the next note of the part (lane 0); all buttons up = note off.
void mmButtons() {
  static bool anyWasDown = false;
  bool anyDown = false;
  for (int i = 0; i < 3; i++) {
    bool down = digitalRead(BUTTON_PINS[i]) == LOW;
    if (mmEdge(i, down) == 1) mmHit(0, -1, 1.0);
    anyDown = anyDown || down;
  }
  if (anyWasDown && !anyDown) mmRelease(0);
  anyWasDown = anyDown;
}
EOF

# ---------------------------------------------------------------- violin (Valery Salazar)
board Salazar_Valery_Player/Salazar_Valery_ViolinBoard Salazar_Valery_ViolinBoard violin "Valery Salazar"
patch_it "$F" 's/(void loop\(\) \{.*?)\n\}\n/$1\n\n  mmStrings();   \/\/ MM\n}\n/s'
cat >> "$F" <<'EOF'

// MM: buttons 0-3 = the G, D, A, E strings: press = note on that lane, let go = note off.
const int MM_OPEN_MIDI[4] = { 55, 62, 69, 76 };

void mmStrings() {
  for (int s = 0; s < 4; s++) {
    int edge = mmEdge(s, digitalRead(BTN_PINS[s]) == LOW);
    if (edge == 1) mmHit(s, MM_OPEN_MIDI[s], 1.0);
    if (edge == -1) mmRelease(s);
  }
}
EOF

# ---------------------------------------------------------------- shaker (Romell McKenzie)
board Mckenzie_Romell_Player/Mckenzie_mario_shaker.ino Mckenzie_mario_shaker shaker "Romell McKenzie"
patch_it "$F" 's/(\n(\s*)Serial\.println\(held \? "TWO" : "ONE"\);\n)/$1$2mmHit(held ? 1 : 0, -1, 1.0);   \/\/ MM: lane 0 = ONE, lane 1 = TWO\n/'

[ $FAIL == 0 ] && echo "ALL PATCHES APPLIED" || { echo "SOME PATCHES FAILED"; exit 1; }
