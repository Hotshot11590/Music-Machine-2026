# Builds d3d11.dll (the smooth helper) and puts it next to MusicMachine.exe. Needs Visual Studio 2022 with C++.
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$out  = Join-Path $here '..\..\MusicMachine\Binaries\Win64\d3d11.dll'
$work = Join-Path $env:TEMP 'mm_smooth'; New-Item -ItemType Directory -Force $work | Out-Null
$vcvars = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat'

# the list of functions to pass through (same names as the d3d11.dll in Windows)
$dump = cmd /c "call `"$vcvars`" x64 >nul 2>nul & dumpbin /nologo /exports C:\Windows\System32\d3d11.dll"
$names = $dump | ForEach-Object { if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+([A-Za-z0-9_]+)') { $Matches[1] } } | Select-Object -Unique
if ($names -notcontains 'D3D11CreateDevice') { throw 'could not read the export list' }
$names = @($names)

$asm = @('EXTERN g_real:QWORD', '.code')
$def = @('LIBRARY d3d11', 'EXPORTS')
for ($i = 0; $i -lt $names.Count; $i++) {
  if ($names[$i] -eq 'D3D11CreateDevice') { $def += '  D3D11CreateDevice=MM_CreateDevice'; continue }
  $asm += "stub$i PROC", "  jmp QWORD PTR [g_real + $($i * 8)]", "stub$i ENDP"
  $def += "  $($names[$i])=stub$i"
}
$asm += 'END'
$asm | Set-Content "$work\exports.asm" -Encoding ascii
$def | Set-Content "$work\d3d11.def" -Encoding ascii
("extern `"C`" { void* g_real[$($names.Count)]; extern const int g_count = $($names.Count); extern const char* const g_names[$($names.Count)] = {" +
  (($names | ForEach-Object { "`"$_`"" }) -join ',') + '}; }') | Set-Content "$work\names.cpp" -Encoding ascii

Push-Location $work
try {
  Remove-Item d3d11.dll, *.inc, shaders.h -ErrorAction SilentlyContinue
  # the glow's shaders, compiled into shaders.h
  $fx = 'VS:vs_5_0', 'Bright:ps_5_0', 'BlurX:ps_5_0', 'BlurY:ps_5_0', 'Final:ps_5_0', 'Night:ps_5_0' | ForEach-Object { $n, $p = $_.Split(':')
    "fxc /nologo /O3 /T $p /E $n /Vn g_$n /Fh $n.inc `"$here\glow.hlsl`" >nul" }
  ("@call `"$vcvars`" x64 >nul 2>nul`r`n" + (($fx | ForEach-Object { "@$_" }) -join "`r`n")) | Set-Content fx.bat -Encoding ascii
  cmd /c '.\fx.bat' | Out-Host
  Get-Content VS.inc, Bright.inc, BlurX.inc, BlurY.inc, Final.inc, Night.inc | Set-Content shaders.h -Encoding ascii
  cmd /c "call `"$vcvars`" x64 >nul 2>nul & ml64 /nologo /c exports.asm && cl /nologo /LD /O2 /MT /EHsc /W3 /I. `"$here\smooth.cpp`" names.cpp exports.obj /Fe:d3d11.dll /link /DEF:d3d11.def user32.lib" | Out-Host
  if (-not (Test-Path d3d11.dll)) { throw 'build failed' }
} finally { Pop-Location }
Copy-Item "$work\d3d11.dll" $out -Force
"built $((Resolve-Path $out).Path) ($($names.Count) functions passed through)"
