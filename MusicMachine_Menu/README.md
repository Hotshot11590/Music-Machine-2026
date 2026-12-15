# Music Machine start menu (v2.0)

The start menu for the Music Machine game. The game itself is not in this folder.

To use it, copy everything here into the game folder (the one with `MusicMachine.exe` in it), keeping the
folders as they are, then open `Start Music Machine.exe`. See `README - Laptop setup.txt` for the rest.

- `Start Music Machine.exe`: the menu. The game plays inside its window.
- `MusicMachine/Binaries/Win64/d3d11.dll`: a helper that makes the game run faster and adds the glow. It is not
  signed, so antivirus may ask about it. The game also works without it.
- `Setup/Menu` and `Setup/Smooth`: the source code of both. Each has a `build.ps1` (needs Visual Studio 2022).
