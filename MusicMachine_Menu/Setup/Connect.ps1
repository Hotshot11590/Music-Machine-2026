# Gets this laptop ready for the boards, then opens the Music Machine:
#   1. lets the boards through Windows Firewall (asks for admin once, the first time only)
#   2. puts the laptop on the MusicMachine Wi-Fi: uses it if the laptop is already on it (a router),
#      otherwise turns on this laptop's Mobile hotspot with that name and password
#   3. starts the game
# The start menu (Start Music Machine.exe) runs this with -SetupOnly and its own settings, then opens the game itself:
#   -SetupOnly    do steps 1-2 and put the game settings in place, but don't open the game
#   -GameIni      the game settings file to use (default: Setup\InstrumentLanes.ini)
#   -NoHotspot    don't turn on the hotspot (the laptop is on a router, or the person turns it on by hand)
#   -WifiName -WifiPassword -Port   the Wi-Fi and port the boards use
param([switch]$CheckOnly, [switch]$SetupOnly, [switch]$NoHotspot, [string]$GameIni = '',
      [string]$WifiName = 'MusicMachine', [string]$WifiPassword = 'rainbowroad', [int]$Port = 8000)

$RuleName = "Music Machine (UDP $Port)"
$Root = Split-Path -Parent $PSScriptRoot

try { $Host.UI.RawUI.WindowTitle = 'Music Machine' } catch { }
function Say([string]$Text, [string]$Color = 'Gray') { Write-Host $Text -ForegroundColor $Color }
function Good([string]$Text) { Say "  [OK] $Text" 'Green' }
function Bad([string]$Text) { Say "  [!!] $Text" 'Yellow' }

Say ''
Say '  MUSIC MACHINE - getting ready' 'Cyan'
Say ''

# ---------------------------------------------------------------- 1. firewall
# Two things are needed: the port open, and the game itself not blocked. Windows adds its own "block" rules for a game
# when someone closes its firewall question without answering, and those win over any "allow" rule.
$GameExe = Join-Path $Root 'MusicMachine\Binaries\Win64\MusicMachine.exe'
function Test-Firewall {
  $port = $false; $allowed = $false; $blocked = $false
  foreach ($r in (New-Object -ComObject HNetCfg.FwPolicy2).Rules) {
    if ($r.Name -eq $RuleName -and $r.Enabled -and $r.Action -eq 1) { $port = $true }
    elseif ($r.ApplicationName -eq $GameExe -and $r.Enabled -and $r.Direction -eq 1) { if ($r.Action -eq 1) { $allowed = $true } else { $blocked = $true } }
  }
  $port -and $allowed -and -not $blocked
}
$open = $false
try { $open = Test-Firewall } catch { }
if ($open) {
  Good 'Firewall lets the boards in'
} elseif ($CheckOnly) {
  Bad 'Firewall rules missing (would ask for admin to add them)'
} else {
  Say '  Letting the boards through Windows Firewall - click YES on the next box...'
  $fw = 'netsh advfirewall firewall'
  $do = "$fw delete rule name=all dir=in program=`"$GameExe`" & $fw delete rule name=`"$RuleName`" & " +
        "$fw add rule name=`"$RuleName`" dir=in action=allow protocol=UDP localport=$Port profile=any & " +
        "$fw add rule name=`"Music Machine (game)`" dir=in action=allow program=`"$GameExe`" profile=any"
  try { Start-Process cmd.exe -Verb RunAs -Wait -WindowStyle Hidden -ArgumentList "/s /c `"$do`"" } catch { }
  try { $open = Test-Firewall } catch { }
  if ($open) { Good 'Firewall lets the boards in' }
  else { Bad 'Firewall not changed. If Windows asks later, tick Private AND Public and click Allow.' }
}

# ---------------------------------------------------------------- 2. Wi-Fi
function Get-CurrentSsid {
  $line = netsh wlan show interfaces | Select-String '^\s+SSID\s+:\s+(.+)$' | Select-Object -First 1
  if ($line) { return $line.Matches[0].Groups[1].Value.Trim() }
  # newer Windows hides the name from programs without location permission: the connection has the same name (maybe with a number)
  $name = Get-NetConnectionProfile -ErrorAction SilentlyContinue | Where-Object { $_.Name -match "^$([regex]::Escape($WifiName))( \d+)?$" } | Select-Object -First 1
  if ($name) { $WifiName } else { '' }
}

function Start-MusicHotspot {
  Add-Type -AssemblyName System.Runtime.WindowsRuntime
  $asTaskOp = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } | Select-Object -First 1
  $asTaskAction = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncAction' } | Select-Object -First 1
  function Await($op, [Type]$type) { $t = $asTaskOp.MakeGenericMethod($type).Invoke($null, @($op)); [void]$t.Wait(-1); $t.Result }
  function AwaitAction($op) { $t = $asTaskAction.Invoke($null, @($op)); [void]$t.Wait(-1) }

  [void][Windows.Networking.Connectivity.NetworkInformation, Windows.Networking.Connectivity, ContentType = WindowsRuntime]
  [void][Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager, Windows.Networking.NetworkOperators, ContentType = WindowsRuntime]
  $resultType = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringOperationResult]

  # The hotspot shares a connection: the internet one if there is one, otherwise any that works.
  $profiles = @([Windows.Networking.Connectivity.NetworkInformation]::GetInternetConnectionProfile()) +
              @([Windows.Networking.Connectivity.NetworkInformation]::GetConnectionProfiles()) | Where-Object { $_ }
  $mgr = $null
  foreach ($p in $profiles) {
    try { $mgr = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager]::CreateFromConnectionProfile($p); break } catch { }
  }
  if (-not $mgr) { return 'This laptop has no connection to share. Plug in Ethernet or join any Wi-Fi first, or use a router named ' + $WifiName + '.' }

  $cfg = $mgr.GetCurrentAccessPointConfiguration()
  $on = $mgr.TetheringOperationalState -eq [Windows.Networking.NetworkOperators.TetheringOperationalState]::On
  if ($on -and $cfg.Ssid -eq $WifiName -and $cfg.Passphrase -eq $WifiPassword) { return $null }
  if ($CheckOnly) { return "Hotspot would be set to $WifiName (now: '$($cfg.Ssid)', on: $on)" }

  if ($on) { [void](Await ($mgr.StopTetheringAsync()) $resultType) }
  $cfg.Ssid = $WifiName
  $cfg.Passphrase = $WifiPassword
  try { if ($cfg.IsBandSupported([Windows.Networking.NetworkOperators.TetheringWiFiBand]::TwoPointFourGigahertz)) { $cfg.Band = [Windows.Networking.NetworkOperators.TetheringWiFiBand]::TwoPointFourGigahertz } } catch { }
  AwaitAction ($mgr.ConfigureAccessPointAsync($cfg))
  $r = Await ($mgr.StartTetheringAsync()) $resultType
  if ($r.Status -ne [Windows.Networking.NetworkOperators.TetheringOperationStatus]::Success) {
    return "Windows said: $($r.Status) $($r.AdditionalErrorMessage)"
  }
  return $null
}

$ssid = Get-CurrentSsid
if ($ssid -eq $WifiName) {
  Good "On the $WifiName Wi-Fi"
} elseif ($NoHotspot) {
  Bad "Hotspot is switched off in Settings. Put this laptop on the $WifiName Wi-Fi, or turn on its hotspot by hand."
} else {
  Say "  Turning on this laptop's hotspot:  $WifiName  /  $WifiPassword ..."
  $err = $null
  try { $err = Start-MusicHotspot } catch { $err = $_.Exception.Message }
  if (-not $err) {
    Good "Hotspot on:  $WifiName  (password $WifiPassword, 2.4 GHz). The boards join it by themselves."
  } else {
    Bad "Couldn't turn on the hotspot. $err"
    Say  "       Do it by hand: Settings > Network & internet > Mobile hotspot > Edit:" 'Yellow'
    Say  "       name $WifiName, password $WifiPassword, band 2.4 GHz > turn it on." 'Yellow'
    Say  "       Or connect this laptop to a router called $WifiName." 'Yellow'
  }
}

# ---------------------------------------------------------------- 3. the game
Say ''
if ($CheckOnly) { exit 0 }
$exe = Join-Path $Root 'MusicMachine.exe'
if (-not (Test-Path $exe)) { $exe = $GameExe }

# Instrument lanes and names (3 viola lanes: Low, Mid, High; the lights instrument is called GLOCK). The game
# tries to delete its copy when it closes, so it is put back every time and marked read-only: that way it is
# still there if someone opens MusicMachine.exe directly. To go back to the original lanes, delete
# Setup\InstrumentLanes.ini and MusicMachine\Saved\Config\Windows\Game.ini.
$lanes = if ($GameIni) { $GameIni } else { Join-Path $PSScriptRoot 'InstrumentLanes.ini' }
if ((Test-Path $lanes) -and -not ($SetupOnly -and -not $GameIni)) {   # the start menu puts its own settings in place
  try {
    $configDir = Join-Path $Root 'MusicMachine\Saved\Config\Windows'
    New-Item -ItemType Directory -Force $configDir -ErrorAction Stop | Out-Null
    $gameIni = Join-Path $configDir 'Game.ini'
    if (Test-Path $gameIni) { Set-ItemProperty $gameIni IsReadOnly $false -ErrorAction Stop }
    Copy-Item $lanes $gameIni -Force -ErrorAction Stop
    Set-ItemProperty $gameIni IsReadOnly $true -ErrorAction Stop
    Good 'Game settings in place (lanes, GLOCK moles, sound, timing)'
  } catch { Bad "Couldn't put the game settings in place: $($_.Exception.Message)" }
}
if ($SetupOnly) { exit 0 }
Say '  Opening the Music Machine. Turn the boards on: each name goes green when it connects.' 'Cyan'
# Direct3D 12 hangs the GPU driver on some laptops (DXGI_ERROR_DEVICE_HUNG on Qualcomm Adreno), which closes
# the game mid-song. Run on Direct3D 11 with the heavy lighting off. The 60 fps cap goes in ExecCmds because
# the game's saved settings (GameUserSettings.ini) reset it if it's set any earlier.
$SafeGraphics = @(
  'r.DynamicGlobalIlluminationMethod=0', 'r.ReflectionMethod=0',
  'r.Lumen.DiffuseIndirect.Allow=0', 'r.Lumen.Reflections.Allow=0',
  'r.RayTracing.Enable=0', 'r.AntiAliasingMethod=1', 'r.MotionBlurQuality=0'
) -join ','
Start-Process $exe -ArgumentList "-d3d11 -windowed -ResX=1600 -ResY=900 -dpcvars=$SafeGraphics -ExecCmds=`"t.MaxFPS 60`""
Start-Sleep -Seconds 6
