# Connecting your instrument to the Music Machine

The Music Machine is an Unreal program on one computer. It plays Rainbow Road, shows the notes coming
for every instrument (like Guitar Hero), and scores your hits. Your board and your Processing sketch
stay exactly as they are: your sketch still plays your sound. You add **one tab** that also tells
the Music Machine every time you play a note, over the classroom Wi-Fi.

No library to install.

## Steps (about 10 minutes)

1. Copy `MusicMachineOSC.pde` from this folder into **your sketch folder**. Reopen the sketch and you'll see a new tab.
2. In that tab, change the settings:
   - `MM_INSTRUMENT`: your id from the table below
   - `MM_PLAYER`: your name
   - `MM_HOST`: the IP address of the Music Machine computer (it's shown on the big screen; for now ask the integrator)
3. Add `mmSetup();` as the **last line of your `setup()`**.
4. Add the `mmHit(...)` line (and `mmRelease(...)` if you hold notes) where your section below says.
5. Run your sketch and play. The console prints `mm hit lane ...` for every note.
6. To check that it arrives, run `OSC_Monitor` on the Music Machine computer. Your instrument shows up as a row and flashes on every hit.

### What the numbers mean

`mmHit(lane, midiNote, velocity)`

- **lane**: which button, pad or string (0, 1, 2 ...). This is the lane your notes fall down on screen.
- **midiNote**: the pitch as a MIDI number (60 = middle C). Use `-1` if your instrument has no pitch.
- **velocity**: how hard you played, from 0.0 to 1.0. Use `1.0` if you don't measure it.

`mmRelease(lane)`: the note on that lane stopped. Only for instruments that hold notes.

## Instrument ids and where to add the line

| Student | `MM_INSTRUMENT` | Lanes |
|---|---|---|
| Marcus Briggans | `drums` | 0 crash, 1 open hat, 2 high tom, 3 low tom |
| Cory Cantrell | `bass` | 0 E string, 1 A string, 2 D string |
| Audreen Fune | `lights` | 0, 1, 2 = sensor 1, 2, 3 |
| Marcus Gates | `theremin` | 0 (one lane, pitch comes from distance) |
| Maple Groves | `piano` | 0 to 6 = chord buttons |
| Tyler Lin | `viola` | 0 (one lane, pitch comes from the part) |
| (not in the repo yet) | ask the integrator | |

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

### Cory Cantrell (bass): `Cantrell_Cory_BassSynth.pde`

In `pluckString()`, after `note.play();` add:
```java
  mmHit(s, OPEN_MIDI[s] + f, velocity / 127.0);
```
Optional, so hammer-ons count as notes too: in `hammer()`, after `note.play();` add:
```java
  mmHit(s, OPEN_MIDI[s] + f, 0.6);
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

## Testing without a board

- `OSC_Test_Sender`: a pretend instrument. Keys 1 to 9 send hits on lanes 0 to 8. Change `MM_INSTRUMENT` in its tab to pretend to be anyone.
- `OSC_Monitor`: run it on the Music Machine computer (with Unreal closed). It shows each instrument, whether it's connected (green dot), and every hit. The top line shows the computer's IP address. That's what goes in everyone's `MM_HOST`.

If nothing shows up on the monitor:
- Both computers must be on the **same Wi-Fi**. Some school networks block computers from talking to each other ("client isolation"). If so, use a phone hotspot or a separate router.
- On Windows, allow Processing (Java) through the firewall the first time it asks, on both computers.
- Double-check `MM_HOST` and that `mmSetup();` is in `setup()`.

## The messages (for the Unreal side)

Port 8000, UDP, OSC 1.0:

| Address | Arguments |
|---|---|
| `/mm/<instrument>/hit` | int lane, int midiNote, float velocity (0 to 1) |
| `/mm/<instrument>/release` | int lane |
| `/mm/<instrument>/hello` | string playerName, sent once a second |
