# Connecting your instrument to the Music Machine

The Music Machine is an Unreal program on one computer. It plays Rainbow Road, shows the notes coming
for every instrument (like Guitar Hero), and scores your hits. Your board and your Processing sketch
stay exactly as they are: your sketch still plays your sound. One extra tab also tells the Music
Machine every time you play a note, over the classroom Wi-Fi.

No library to install, and no IP address to type: the tab broadcasts to the whole Wi-Fi network,
and the Music Machine picks it up. A badge in the bottom-right corner of your sketch window turns
**green** when the Music Machine answers (orange blinking = still looking, red = wrong instrument id).

> **The main way is now the boards themselves on Wi-Fi, no laptop needed.** See `TEST_DAY.md` and
> `MusicMachine_Boards/`. This laptop route is the backup, and it works at the same time: if both are
> running for an instrument, the board's notes count and the laptop makes the sound.

## The quick way: run your ready copy

`Ready/` has a copy of each sketch with the tab already added and set up. Open yours in Processing,
plug in your board and press Run. Your name shows up on the Music Machine screen with a green dot.

| Student | Ready sketch | `MM_INSTRUMENT` | Lanes |
|---|---|---|---|
| Marcus Briggans | `Ready/Briggans_Marcus_touch_kit_v3` | `drums` | 0 crash, 1 open hat, 2 high tom, 3 low tom |
| Cory Cantrell | `Ready/Cantrell_BassSynth_V2` | `bass` | 0 to 7 = button combo (chord) |
| Audreen Fune | `Ready/fune_audreen_lightsound_v2` | `lights` | 0, 1, 2 = sensor 1, 2, 3 |
| Marcus Gates | `Ready/Gates_Marcus_Processing` | `theremin` | 0 (one lane, pitch comes from distance) |
| Maple Groves | `Ready/groves_maple_piano_sheet_v2` | `piano` | 0 to 6 = chord buttons |
| Tyler Lin | `Ready/Lin_Tyler_ViolaSheet_v1` | `viola` | 0 (one lane, pitch comes from the part) |
| Valery Salazar | `Ready/Salazar_Valery_ViolinSheet` | `violin` | 0 to 3 = G, D, A, E string |
| Romell McKenzie | `Ready/Mckenzie_Romell_Shaker` | `shaker` | 0 = ONE (shake), 1 = TWO (shake + button) |
| (open seat) | `OSC_Test_Sender` | `player9` | the Guitar lane, for anyone |

Every line the ready copies add is marked `// MM`, so you can see exactly what changed. If you
change your own sketch later, copy those lines over again (or ask the integrator to rebuild the
ready copies: `bash MusicMachine_OSC/Ready/make_ready.sh` remakes them all from the latest sketches).

Things the ready copies also fix:

- **Windows**: sketches that only looked for Mac ports (`/dev/cu...`) now also find COM ports.
- **Marcus Gates**: `portIndex = 3` only fit one Mac and stopped the sketch when no board was there.
  It now uses the last port if there are fewer than 4, and keeps running without a board.
- **Valery Salazar**: the v4 board sends `D,b0,b1,b2,b3,slider,distCm`, but the sketch read the
  first two numbers as `distCm,buttons`, so the strings and the hand distance were wrong. The ready
  copy reads the board's format (999 = no hand).
- **Maple Groves**: `piano_D4.aiff` isn't in the repo. If it's missing from `data/`, the ready copy
  makes a simple stand-in piano note so the sketch still runs. Put your recording in `data/` to use it.
- **Marcus Briggans**: the drum samples are in `data/` so Processing finds them.
- **Romell McKenzie**: the shaker used a p5.js page, and a browser can't send to the Music Machine.
  `Mckenzie_Romell_Shaker` is a Processing version: it reads ONE/TWO from the same board and plays
  `Shaker_One_Note.wav` / `Shaker_Two_Note.wav` from `data/` (or a made-up shaker sound without them).
  Keys 1 and 2 test it without the board.

## The long way: add the tab to your own sketch

1. Copy `MusicMachineOSC.pde` from this folder into **your sketch folder**. Reopen the sketch and you'll see a new tab.
2. In that tab, set `MM_INSTRUMENT` (your id from the table above) and `MM_PLAYER` (your name).
3. Add `mmSetup();` as the **last line of your `setup()`**.
4. Add the `mmHit(...)` line (and `mmRelease(...)` if you hold notes) where your section below says.
5. Run your sketch and play. The console prints `mm hit lane ...` for every note.

### What the numbers mean

`mmHit(lane, midiNote, velocity)`

- **lane**: which button, pad or string (0, 1, 2 ...).
- **midiNote**: the pitch as a MIDI number (60 = middle C). Use `-1` if your instrument has no pitch.
- **velocity**: how hard you played, from 0.0 to 1.0. Use `1.0` if you don't measure it.

`mmRelease(lane)`: the note on that lane stopped. Only for instruments that hold notes.

### Marcus Briggans (drums): `Briggans_Marcus_touch_kit_v3.pde`

In `draw()`, find the line that plays the four live pads and add the hit right after it:

```java
    else drums[i + 2].play();          // pads 1-4 -> crash, open hat, high tom, low tom
```
becomes
```java
    else {
      drums[i + 2].play();             // pads 1-4 -> crash, open hat, high tom, low tom
      int[] GM = { 49, 46, 50, 45 };   // crash, open hat, high tom, low tom (General MIDI drum numbers)
      mmHit(i - 1, GM[i - 1], 1.0);
    }
```
When playing with the Music Machine, **don't start your own groove**: the Music Machine plays the backing track.
Kick, snare and closed hi-hat aren't pads yet, so they aren't scored.

### Cory Cantrell (bass): `Cantrell_BassSynth_V2.pde`

In `play()`, after `s.play();` add:
```java
  mmHit(chord, CHORD_ROOT[chord], velocity / 127.0);
```
On Windows, `connect()` only looks for `/dev/cu.` ports. Before `if (portName.isEmpty()) {` add:
```java
  if (portName.isEmpty()) for (String p : ports) if (p.startsWith("COM")) portName = p;
```

### Audreen Fune (lights): `fune_audreen_lightsound_v2.pde`

In `runDetector()`, add one line in each branch of the on/off check:
```java
    if (!isBright[i] && change > onDist) {
      isBright[i] = true;
      brightStart[i] = millis();
      mmHit(i, -1, 1.0);               // NEW
    } else if (isBright[i] && change < offDist) {
      isBright[i] = false;
      mmRelease(i);                    // NEW
    }
```

### Marcus Gates (theremin): `Gates_Marcus_Processing.pde`

In `serialEvent()`, replace `buttonState = int(data[1]);` with:
```java
        int newButton = int(data[1]);
        if (newButton == 1 && buttonState == 0) {
          int midi = round(69 + 12 * log(targetFreq / 440.0) / log(2));   // the pitch you're playing
          mmHit(0, midi, 1.0);
        }
        if (newButton == 0 && buttonState == 1) mmRelease(0);
        buttonState = newButton;
```
Also: `int portIndex = 3;` only works on your Mac. On another computer, check the list printed in the console.

### Maple Groves (piano): `groves_maple_piano_sheet_v2.pde`

In `playChord()`, after the `if (i < 0 ...) return;` line add:
```java
  mmHit(i, 62 + CHORDS[i][0], 1.0);   // 62 = D4, so this sends the chord's lowest note
```
The keyboard keys 1 to 7 call `playChord()` too, so you can test without the board.

### Tyler Lin (viola): `Player.pde` tab of `Lin_Tyler_ViolaSheet_v1`

In `press()`, after `idx++;` add:
```java
    mmHit(0, lastEvent.midis[0], 1.0);
```
In `setButtonsHeld()`, inside the `if (buttonsHeld && !held)` line, send the release:
```java
    if (buttonsHeld && !held) { allUpTime = now; mmRelease(0); }
```

### Valery Salazar (violin): `Salazar_Valery_ViolinSheet`

Give the file a `.pde` ending (`Salazar_Valery_ViolinSheet.pde`, in a folder with the same name) so
Processing can open it. Next to `boolean snap = true;` add:
```java
boolean[] mmWasBowed = new boolean[4];
```
In `draw()`, right after `boolean on = bowed(s) && !calibrating;` add:
```java
    if (on && !mmWasBowed[s]) mmHit(s, round(stringMidi(s)), 1.0);
    if (!on && mmWasBowed[s]) mmRelease(s);
    mmWasBowed[s] = on;
```
Also fix `serialEvent()` to read the v4 board's `D,b0,b1,b2,b3,slider,distCm` line (see the ready copy).

### Romell McKenzie (shaker)

Use `Ready/Mckenzie_Romell_Shaker`. It calls `mmHit(0, -1, 1.0)` for ONE and `mmHit(1, -1, 1.0)` for TWO.

## Testing without a board

- `OSC_Test_Sender`: a pretend instrument. Keys 1 to 9 send hits on lanes 0 to 8. Change `MM_INSTRUMENT` in its tab to pretend to be anyone.
- `OSC_Monitor`: run it on the Music Machine computer (with Unreal closed). It shows each instrument, whether it's connected (green dot), and every hit.
- On the Music Machine itself, the band list on the right shows a green dot for each instrument it hears.

If your instrument doesn't show up:
- Both computers must be on the **same Wi-Fi**. Some school networks block computers from talking to each other ("client isolation"). If so, use a phone hotspot or a separate router.
- Some networks also block broadcast. Then set `MM_HOST` in the tab to the IP shown at the top right of the Music Machine screen (`SEND TO ...`).
- On Windows, allow Processing (Java) through the firewall the first time it asks, on both computers.
- Check that `mmSetup();` is in `setup()`. When the sketch starts, the console prints `Music Machine: sending ...`.

## The messages (for the Unreal side)

Port 8000, UDP, OSC 1.0:

| Address | Arguments |
|---|---|
| `/mm/<instrument>/hit` | int lane, int midiNote, float velocity (0 to 1) |
| `/mm/<instrument>/release` | int lane |
| `/mm/<instrument>/hello` | string playerName, sent once a second |
