# Test day: connecting every board to the Music Machine

The boards talk to the Music Machine **over Wi-Fi by themselves**. No laptop and no USB cable during
play: each board joins one Wi-Fi network, finds the Music Machine computer, and sends its notes. The
Music Machine scores them **and plays their sound**.

```
 ESP32 board ──Wi-Fi──▶  Wi-Fi network "MusicMachine"  ──▶  Music Machine PC (Unreal)
 (on a USB charger)       (2.4 GHz, password rainbowroad)     scores + plays every instrument
```

Laptops are the backup: if a board won't join the Wi-Fi, plug it into its laptop and run the
student's ready sketch from `MusicMachine_OSC/Ready/` (see `MusicMachine_OSC/OSC_GUIDE.md`). It still
works, because the board keeps printing to USB exactly as before.

## 1. The Wi-Fi network (do this first)

Every board has this network built in: **name `MusicMachine`, password `rainbowroad`**. The ESP32
only joins **2.4 GHz** networks with a normal password. School Wi-Fi with a login page won't work, and
school networks often block devices from talking to each other.

Pick one:

| Option | How | Notes |
|---|---|---|
| **A. Spare Wi-Fi router** (best) | Any old home router or travel router. Set its Wi-Fi name to `MusicMachine`, password `rainbowroad`, 2.4 GHz on. Plug the Music Machine PC into it with a cable or join it over Wi-Fi. | No internet needed. No device limit. |
| **B. The Music Machine PC's hotspot** (free) | Windows Settings → Network & internet → Mobile hotspot → Edit: name `MusicMachine`, password `rainbowroad`, band **2.4 GHz** → turn it on. | Max **8 devices**, exactly the 8 boards. Needs the PC to have a connection to share (Ethernet or Wi-Fi). |
| C. A phone hotspot | Name `MusicMachine`, password `rainbowroad`. iPhone: turn on **Maximize Compatibility** (2.4 GHz). Connect the Music Machine PC to it too. | Phones often limit to 5 to 10 devices. |

A different network name? Change `MM_WIFI` in `MusicMachine_Boards/MusicMachineWiFi.h`, run
`bash MusicMachine_Boards/make_boards.sh`, and re-upload the boards.

## 2. Put the Wi-Fi program on each board (once)

Each board needs its new program uploaded once. It's the student's own code with a few lines added
(marked `// MM`). Two ways:

- **On the Music Machine PC:** plug the board in with USB, double-click `MusicMachine_Boards/flash_board.bat`,
  type the board's number. About a minute each.
- **On the student's laptop:** open their folder in `MusicMachine_Boards/` in the Arduino IDE, pick
  board **Adafruit ESP32 Feather** and the port, press Upload.

| Student | Board program |
|---|---|
| Marcus Briggans (drums) | `Briggans_Marcus_touch_kit_board_v2` |
| Cory Cantrell (bass) | `Cantrell_BassController_V2` |
| Audreen Fune (lights) | `fune_audreen_glock_controller_v1` |
| Marcus Gates (theremin) | `Gates_Marcus_Prox_instrument` |
| Maple Groves (piano) | `groves_maple_piano_board_v2` |
| Tyler Lin (viola) | `Lin_Tyler_ViolaBoard_v1` |
| Valery Salazar (violin) | `Salazar_Valery_ViolinBoard` |
| Romell McKenzie (shaker) | `Mckenzie_mario_shaker` |

## 3. On the day

1. Turn on the `MusicMachine` Wi-Fi (step 1) and connect the Music Machine PC to it.
2. Start the Music Machine: double-click `RunMusicMachine.bat` in the Unreal project. Wait for the title screen.
3. Power each board from a USB charger or battery pack (or its laptop's USB port, nothing to run).
4. Within about 5 seconds its row in **THE BAND** list on the right turns green and says **Wi-Fi**.
5. Press a button on each board. Its lane flashes on screen and you hear its sound from the PC.
6. Press **SPACE** to start the song.

Keys on the Music Machine: SPACE start/stop, R restart, M music on/off, T track list, 1 to 9 test a lane (plays its sound).

## If a board doesn't show up

- **Is the board on the Wi-Fi?** The router's or hotspot's device list shows it (named `esp32-...`).
  If it isn't, check the network name and password, and that 2.4 GHz is on.
- **On the Wi-Fi but not on screen?** The Music Machine PC must be on the same network. Windows may
  ask to allow Unreal through the firewall: allow it on both private and public networks.
- **Still nothing?** Plug the board into a laptop and run that student's `MusicMachine_OSC/Ready/` sketch.
  The corner badge turns green when the Music Machine hears it.
- A wrong instrument id shows as a warning at the top of the Music Machine screen.
- To see what a board is doing, set `MM_DEBUG` to `true` in its `MusicMachineWiFi.h`, upload, and open the
  Serial Monitor at 115200: it prints Wi-Fi and connection lines starting with `# `.
  (Turn it back off afterwards: the Processing sketches don't expect those lines.)

## Sound

- A board on Wi-Fi with no sketch running: **the Music Machine plays the sound** (drum samples, plucked
  bass, bells, piano, strings, theremin, shaker). Pressing on time plays the song's own note.
- A board plugged into a laptop running its sketch: the **laptop** plays the sound. The Music Machine
  stays quiet for that instrument, so nothing plays twice.
