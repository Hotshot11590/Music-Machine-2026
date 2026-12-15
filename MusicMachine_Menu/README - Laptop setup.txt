MUSIC MACHINE - running it on a laptop
======================================

Needs: a Windows 10/11 laptop with Wi-Fi. Unreal does NOT need to be installed.

1. Copy this whole folder to the laptop (for example to the Desktop) and unzip it if it's a zip.
   Keep every file together.

2. Double-click "Start Music Machine.exe" (or "Start Music Machine.bat"). The start menu opens:
   PLAY, SETTINGS, HOW TO PLAY, QUIT. PLAY does everything:
   - lets the boards through Windows Firewall (the first time, click YES when Windows asks)
   - turns on the MusicMachine Wi-Fi (password rainbowroad) from this laptop's hotspot,
     or uses a router called MusicMachine if the laptop is already on one
   - opens the game inside the same window. Press Esc twice to come back to the menu.
   SETTINGS: window/full screen, frame rate, glow, smooth mode, Direct3D 11 or 12, song, difficulty, note speed, count-in, sound, timing fixes for slow speakers, and the Wi-Fi name,
   password and port. They are saved in Setup\Settings.ini (delete it to go back to the defaults).
   If Windows says "Windows protected your PC": click More info > Run anyway.
   The menu needs .NET Framework 4.8, which Windows 10 and 11 already have.
   To change the menu, edit Setup\Menu\MusicMachineMenu.cs and run Setup\Menu\build.ps1
   (needs Visual Studio 2022).

3. Turn the boards on. Each one joins the Wi-Fi and finds the Music Machine by itself:
   "DRUMS CONNECTED!" pops up and its name goes green. That's it.

4. Press SPACE to start.

If the hotspot won't turn on, the window says why. Usually the laptop needs some connection to share
first (school Wi-Fi or Ethernet). Or turn it on by hand: Settings > Network & internet > Mobile
hotspot > Edit: name MusicMachine, password rainbowroad, band 2.4 GHz. The hotspot takes 8 boards.

Keys: SPACE start/stop, R restart, M music on/off, T track list, 1-9 test an instrument (plays its sound),
- slower notes, = faster notes, F11 (or Alt+Enter) full screen, Esc back to the menu.

Running smoothly: next to the game is a small helper, MusicMachine\Binaries\Win64\d3d11.dll (made from
Setup\Smooth, build with Setup\Smooth\build.ps1). It reuses graphics memory, which makes the game much
faster on some laptops, and it draws the glow. Turn either off in SETTINGS > DISPLAY. If an antivirus
complains or the picture looks wrong, delete that one file: the game still works without it.

Each instrument's column is split into its real inputs: drums 4 pads, bass 3 buttons (a bar across
all three = strum with no buttons), lights 2 sensors, piano 7 chord buttons, violin 4 strings,
shaker shake / hold. Hitting the right instrument at the right time on the wrong lane still counts.

Sound: the song plays through Windows' built-in MIDI synth; the boards' sounds come from the
Music Machine itself. Plug the laptop into the room speakers.
By default the song plays every instrument's part, so it always sounds right, and the boards make no
sound of their own. To do it like Guitar Hero instead (a connected player's part is left out and their
hits make the sound): SETTINGS > SOUND & SYNC > "Song plays every part" OFF and "Hit sounds" ON.
Then connect the boards before pressing SPACE: the song takes about 7 seconds to get ready after the
line-up changes ("MUSIC LOADING..." on screen).

Something wrong? The log is in  MusicMachine\Saved\Logs\MusicMachine.log  inside this folder.
Full checklist: TEST_DAY.md in the class GitHub repo.
