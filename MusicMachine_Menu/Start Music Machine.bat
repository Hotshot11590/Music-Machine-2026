@echo off
rem Opens the Music Machine start menu (PLAY / PRACTICE / SETTINGS / HOW TO PLAY / QUIT).
rem PLAY lets the boards through the firewall, turns on the Wi-Fi hotspot and opens the game.
rem If the menu is missing, this does the old thing: set everything up and open the game straight away.
if exist "%~dp0Start Music Machine.exe" (
  start "" "%~dp0Start Music Machine.exe"
) else (
  powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Setup\Connect.ps1"
)
