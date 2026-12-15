# Makes the download for the GitHub release: MusicMachine_v<version>_Windows.zip, next to the MusicMachine folder.
# Inside is one folder with "Music Machine.exe", README.txt and Game\. Left out: crash files, logs and settings of this
# laptop, debugging files and installers. Run Setup\Menu\build.ps1 and Setup\Smooth\build.ps1 first if their code changed.
param([string]$Stage = (Join-Path $env:TEMP 'MusicMachineRelease'))
$ErrorActionPreference = 'Stop'
$root  = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$menu  = Join-Path $root 'Start Music Machine.exe'
$version = ((Select-String -Path (Join-Path $root 'Setup\Menu\MusicMachineMenu.cs') -Pattern 'Version = "([\d.]+)"').Matches[0].Groups[1].Value)
$zip   = Join-Path (Split-Path $root -Parent) "MusicMachine_v${version}_Windows.zip"
$top   = Join-Path $Stage 'Music Machine'
$game  = Join-Path $top 'Game'

if (Test-Path $Stage) { Remove-Item $Stage -Recurse -Force }
New-Item -ItemType Directory -Force $game | Out-Null

# ---- the game, without what players don't need
$skip = '\.pdb$', '^Engine\\Extras\\', '^Engine\\Saved\\', '^Engine\\Binaries\\ThirdParty\\Vulkan\\', '^Engine\\Content\\SlateDebug\\',
        '^MusicMachine\\Saved\\', '\\d3d12SDKLayers\.dll$'
foreach ($part in 'Engine', 'MusicMachine') {
  Get-ChildItem (Join-Path $root $part) -Recurse -File | ForEach-Object {
    $rel = $_.FullName.Substring($root.Length + 1)
    if ($skip | Where-Object { $rel -match $_ }) { return }
    $to = Join-Path $game $rel
    New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
    Copy-Item $_.FullName $to
  }
}
New-Item -ItemType Directory -Force (Join-Path $game 'Setup') | Out-Null
Copy-Item (Join-Path $root 'Setup\Connect.ps1'), (Join-Path $root 'Setup\InstrumentLanes.ini') (Join-Path $game 'Setup')

# ---- Microsoft's C++ files next to the game, so nobody has to run an installer
$crt = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\2022\*\VC\Redist\MSVC\14.4*\x64\Microsoft.VC143.CRT' -Directory | Sort-Object FullName | Select-Object -Last 1
Copy-Item (Join-Path $crt.FullName '*.dll') (Join-Path $game 'MusicMachine\Binaries\Win64')

# ---- the menu and the papers
Copy-Item $menu (Join-Path $top 'Music Machine.exe')
Copy-Item (Join-Path $PSScriptRoot 'README.txt') $top
$notices = (Get-Content (Join-Path $root 'NOTICES.txt') -Raw -Encoding UTF8).Trim() + "`r`n`r`nThe Roboto font is used under the Apache License, Version 2.0:`r`n`r`n" +
           (Get-Content (Join-Path $PSScriptRoot 'apache.txt') -Raw)
[IO.File]::WriteAllText((Join-Path $game 'NOTICES.txt'), $notices)
Get-ChildItem $top -Recurse -File | ForEach-Object { $_.IsReadOnly = $false }

# ---- the zip
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
if (Test-Path $zip) { Remove-Item $zip -Force }
$z = [IO.Compression.ZipFile]::Open($zip, 'Create')
try {
  foreach ($f in Get-ChildItem $top -Recurse -File) {
    $name = $f.FullName.Substring($Stage.TrimEnd('\').Length + 1).Replace('\', '/')
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $f.FullName, $name, 'Optimal')
  }
} finally { $z.Dispose() }
$files = @(Get-ChildItem $top -Recurse -File)
"{0}  {1:0} MB, {2} files, {3:0} MB when extracted" -f $zip, ((Get-Item $zip).Length / 1MB), $files.Count, (($files | Measure-Object Length -Sum).Sum / 1MB)
"SHA-256 " + (Get-FileHash $zip -Algorithm SHA256).Hash
Remove-Item $Stage -Recurse -Force
