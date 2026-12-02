# Music Machine board programs (Wi-Fi)

Each folder is a student's latest board code plus `MusicMachineWiFi.h`, so the ESP32 sends its notes
straight to the Music Machine over Wi-Fi. The board still prints to USB exactly as before. Every added
line is marked `// MM`.

- **Upload one:** double-click `flash_board.bat` with the board plugged in, or open the folder's `.ino`
  in the Arduino IDE (board: Adafruit ESP32 Feather) and press Upload.
- **Wi-Fi name and password:** `MusicMachine` / `rainbowroad`, set in `MusicMachineWiFi.h` (`MM_WIFI`).
- **After students change their board code:** run `bash MusicMachine_Boards/make_boards.sh` in Git Bash
  to remake these folders, then upload again.
- **Your own board code:** copy `MusicMachineWiFi.h` next to your `.ino` and follow the steps at its top.

| Board | Lanes it sends |
|---|---|
| Drums (Briggans) | 0 crash, 1 open hat, 2 high tom, 3 low tom |
| Bass (Cantrell) | 0 to 7 = held chord buttons, on each strum |
| Lights (Fune) | 0, 1 = sensor 1, 2: on when a light shines on it, off when it goes away |
| Theremin (Gates) | 0: button down = note on (pitch from the hand distance), up = off |
| Piano (Groves) | 0 to 6 = chord buttons |
| Viola (Lin) | 0: each button press = next note, all buttons up = off |
| Violin (Salazar) | 0 to 3 = G, D, A, E string buttons, held |
| Shaker (McKenzie) | 0 = shake, 1 = shake while holding the button |

Full test-day steps: `TEST_DAY.md` at the top of the repo.
