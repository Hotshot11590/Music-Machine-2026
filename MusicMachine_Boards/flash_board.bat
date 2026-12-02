@echo off
rem Uploads a Music Machine Wi-Fi board program to the ESP32 plugged into this PC.
rem Double-click it, pick the board, wait about a minute. Needs the Arduino IDE with the esp32 boards installed.
setlocal enabledelayedexpansion
cd /d "%~dp0"
set CLI=C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe
if not exist "%CLI%" (
  echo The Arduino IDE isn't installed in the usual place. Open the board's .ino in the Arduino IDE and press Upload instead.
  pause
  exit /b 1
)

echo.
echo Which board is plugged in?
set n=0
for /d %%d in (*) do (
  set /a n+=1
  set "b!n!=%%d"
  echo   !n!. %%d
)
echo.
set /p pick=Type its number and press Enter:
set "board=!b%pick%!"
if "%board%"=="" (
  echo That isn't one of the numbers.
  pause
  exit /b 1
)

rem The board is the newest COM port Arduino can see.
set port=
for /f "tokens=1" %%p in ('call "%CLI%" board list ^| findstr /b /r "COM[0-9]"') do set port=%%p
if "%port%"=="" (
  echo No board found on USB. Plug it in with a data cable and close the Arduino Serial Monitor, then try again.
  pause
  exit /b 1
)

echo.
echo Uploading %board% to %port% (about a minute) ...
"%CLI%" compile --upload -p %port% --fqbn esp32:esp32:featheresp32 "%board%"
if errorlevel 1 (
  echo.
  echo Upload FAILED. Hold the board's BOOT button while it says "Connecting...", or try another USB cable.
  pause
  exit /b 1
)
echo.
echo Done. Unplug it and power it from any USB charger or battery: it joins the MusicMachine Wi-Fi by itself.
pause
