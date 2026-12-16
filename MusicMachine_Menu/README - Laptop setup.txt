MUSIC MACHINE - running it on a laptop  (v3.2)
===================================================
Made by IXD Cohort 10

Teammates: download the zip from the Releases page of the class GitHub instead. It has everything in it:
https://github.com/Hotshot11590/Music-Machine-2026/releases

Needs: a 64-bit Windows 10/11 laptop. Unreal does NOT need to be installed.

1. Keep every file of this folder together. Double-click "Start Music Machine.exe".
   If Windows says "Windows protected your PC": click More info > Run anyway.

2. The menu:
   PLAY       with the boards. It lets them through Windows Firewall (the first time, click YES when
              Windows asks), turns on the MusicMachine Wi-Fi (password rainbowroad) from this laptop's
              hotspot, or uses a router called MusicMachine if the laptop is already on one, and opens the
              game in the same window. Only ONE laptop in the room should press PLAY.
   PRACTICE   no boards or Wi-Fi: pick an instrument and play it on the keyboard. The keys are shown
              under the road. Tab changes instrument.
   SETTINGS   window, frame rate, glow, smooth mode, opening logo, song, difficulty, note speed, count-in,
              sound, timing, and the Wi-Fi name, password and port. They are saved in Setup\Settings.ini
              (delete it to go back to the defaults).

3. With the boards: turn them on. Each one joins the Wi-Fi and finds the Music Machine by itself:
   "DRUMS CONNECTED!" pops up and its name goes green.

4. Press SPACE to start.

Keys: SPACE start/stop, R restart, M music on/off, 1-9 test an instrument (plays its sound),
- slower notes, = faster notes, F11 (or Alt+Enter) full screen, Esc game menu, I setup info and all keys.

If the hotspot won't turn on, the menu says why. Usually the laptop needs some connection to share first
(school Wi-Fi or Ethernet). Or turn it on by hand: Settings > Network & internet > Mobile hotspot > Edit:
name MusicMachine, password rainbowroad, band 2.4 GHz. The hotspot takes 8 boards.

Sound: the song plays through Windows' built-in MIDI synth; the boards' sounds come from the Music Machine
itself. Plug the laptop into the room speakers. By default the song plays every instrument's part, so it
always sounds right, and the boards make no sound of their own. To do it like Guitar Hero instead (a
connected player's part is left out and their hits make the sound): SETTINGS > SOUND & SYNC > "Song plays
every part" OFF and "Hit sounds" ON. Then connect the boards before pressing SPACE: the song takes about
7 seconds to get ready after the line-up changes ("MUSIC LOADING..." on screen).

Running smoothly: next to the game is a small helper, MusicMachine\Binaries\Win64\d3d11.dll. It makes the
game much faster on some laptops, draws the glow and the fades, and lets the song play from deep folders.
If an antivirus complains or the picture looks wrong, delete that one file: the game still works without it.

Something wrong? The log is in  MusicMachine\Saved\Logs\MusicMachine.log  inside this folder.
Full checklist: TEST_DAY.md in the class GitHub repo.

Changing it (needs Visual Studio 2022):
   the menu                  Setup\Menu\*.cs        then run Setup\Menu\build.ps1
   the helper                Setup\Smooth\*         then run Setup\Smooth\build.ps1
   the zip for the release   Setup\Release\*        then run Setup\Release\make_release.ps1
