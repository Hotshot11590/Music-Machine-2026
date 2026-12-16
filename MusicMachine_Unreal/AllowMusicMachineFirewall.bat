@echo off
rem Lets the boards and laptops reach the Music Machine: allows incoming UDP port 8000 on every
rem network type (public, private, domain). Right-click > Run as administrator. Safe to run twice.
net session >nul 2>&1
if errorlevel 1 (
  echo Right-click this file and choose "Run as administrator".
  pause
  exit /b 1
)
netsh advfirewall firewall delete rule name="Music Machine (UDP 8000)" >nul 2>&1
netsh advfirewall firewall add rule name="Music Machine (UDP 8000)" dir=in action=allow protocol=UDP localport=8000 profile=any
echo.
echo Done: the Music Machine can now hear boards and laptops on any network.
pause
