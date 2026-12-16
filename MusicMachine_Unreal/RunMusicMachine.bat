@echo off
rem Starts the Music Machine in its own window (no editor). Close the window to quit.
start "" "F:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0MusicMachine.uproject" -game -windowed -ResX=1600 -ResY=900
