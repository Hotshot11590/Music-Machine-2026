# Music Machine start menu (v3.8)

**Just want to play or practice?** Download the zip from [Releases](https://github.com/Hotshot11590/Music-Machine-2026/releases),
extract it, and open `Music Machine`. It has the whole game in it.

This folder is the menu's code and parts. The game itself is not here. To add them to a game folder you already have (the
one with `MusicMachine.exe` in it), copy everything here into it, keeping the folders as they are, then open
`Start Music Machine.exe`. See `README - Laptop setup.txt` for the rest.

- `Start Music Machine.exe`: the menu. The game plays inside its window.
- `MusicMachine/Binaries/Win64/d3d11.dll`: a helper that makes the game run faster and draws the glow and fades. It is
  not signed, so antivirus may ask about it. The game also works without it.
- `Setup/Menu`, `Setup/Smooth`: the source code of both. `Setup/Release` makes the zip. Each has a script to build it
  (needs Visual Studio 2022).

New in v3.8

- A board can use the instrument's name on the screen as its ID: `GUITAR` works as well as `player9`.

New in v3.7

- The theremin shows its player's name (`Player` in `Setup/InstrumentLanes.ini`), and the band list shows just the names.
- The guitar board shows its player's name with `MusicMachineBoard_guitar_v4` (not tried on the real board yet).

New in v3.6

- The music: `Setup/Song/clean_song.py` gives every part its own channel, sound and volume, and the game plays the song with
  its own MIDI player, because Windows' player left notes out.
- The guitar has 3 lanes (Low, Mid, High). The board needs `MusicMachineBoard_guitar_v3`, not tried on the real board yet.
- More forgiving timing, clearer misses, and the bass needs the right frets.

New in v3.2

- PRACTICE keeps its connection when a song starts, and tells the game when a note is let go.
- HOW TO PLAY lists the **I** key: setup info and all the keys.
- Goes with the newest game code in `MusicMachine_Unreal`: held notes count (also through joined notes), letting go early
  costs part of the credit, and the game screens are new.

New in v3.0

- An opening: made by IXD Cohort 10.
- PRACTICE: play any of the nine instruments on the keyboard, with no board or Wi-Fi.
- The menu looks like the game: its font, colours, panels and road. The game fades in and out of the menu.
- Esc opens a game menu: keep playing, restart, full screen, back to the menu.
- Fixes: music plays from folders with long names, the laptop stays awake during a song, firewall blocks are cleared, and
  Wi-Fi problems are explained with a way to try again.
