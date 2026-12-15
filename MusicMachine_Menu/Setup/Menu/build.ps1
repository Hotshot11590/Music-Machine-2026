# Builds the start menu: Setup\Menu\*.cs -> "Start Music Machine.exe" in the Music Machine folder.
# Needs Visual Studio 2022's C# compiler (Roslyn) and the .NET Framework 4.8 reference assemblies; the finished exe
# only needs .NET Framework 4.8, which every Windows 10/11 laptop has.
$ErrorActionPreference = 'Stop'
$menu = $PSScriptRoot
$root = Split-Path -Parent (Split-Path -Parent $menu)
$out = Join-Path $root 'Start Music Machine.exe'
$icon = Join-Path $menu 'MusicMachine.ico'

# ---- the icon: a rainbow road on a night sky, drawn here so there's no image file to keep
if (-not (Test-Path $icon)) {
  Add-Type -AssemblyName System.Drawing
  $sizes = 256, 64, 48, 32, 16
  $pngs = foreach ($n in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap $n, $n
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $r = [int]($n * 0.2)
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddArc(0, 0, $r, $r, 180, 90); $path.AddArc($n - $r - 1, 0, $r, $r, 270, 90)
    $path.AddArc($n - $r - 1, $n - $r - 1, $r, $r, 0, 90); $path.AddArc(0, $n - $r - 1, $r, $r, 90, 90); $path.CloseFigure()
    $sky = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.Point 0, 0), (New-Object System.Drawing.Point 0, $n), ([System.Drawing.Color]::FromArgb(255, 12, 14, 40)), ([System.Drawing.Color]::FromArgb(255, 48, 14, 80))
    $g.FillPath($sky, $path)
    $g.SetClip($path)
    $colors = @(@(255,92,122), @(255,158,64), @(255,227,92), @(92,224,138), @(92,199,255), @(140,115,255), @(217,115,255))
    $hx = $n / 2; $hy = $n * 0.30; $bw = $n * 1.5
    for ($i = 0; $i -lt 7; $i++) {
      $c = $colors[$i]
      $x0 = $hx - $bw / 2 + $bw * $i / 7; $x1 = $hx - $bw / 2 + $bw * ($i + 1) / 7
      $pts = [System.Drawing.PointF[]]@((New-Object System.Drawing.PointF $hx, $hy), (New-Object System.Drawing.PointF $x1, $n), (New-Object System.Drawing.PointF $x0, $n))
      $g.FillPolygon((New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, $c[0], $c[1], $c[2]))), $pts)
    }
    $glow = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(235, 255, 255, 255))
    $d = [Math]::Max(2, $n * 0.16)
    $g.FillEllipse($glow, $hx - $d / 2, $hy - $d / 2, $d, $d)
    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    , $ms.ToArray()
  }
  $fs = [System.IO.File]::Create($icon); $w = New-Object System.IO.BinaryWriter $fs
  $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
  $offset = 6 + 16 * $sizes.Count
  for ($i = 0; $i -lt $sizes.Count; $i++) {
    $n = $sizes[$i]; $b = if ($n -ge 256) { 0 } else { $n }
    $w.Write([byte]$b); $w.Write([byte]$b); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$pngs[$i].Length); $w.Write([uint32]$offset)
    $offset += $pngs[$i].Length
  }
  foreach ($p in $pngs) { $w.Write($p) }
  $w.Close()
}

# ---- the fonts, packed inside the exe (WPF finds them at pack://application:,,,/fonts/)
Add-Type -AssemblyName System.Drawing
$packed = Join-Path $env:TEMP "mm_menu.g.resources"
$rw = New-Object System.Resources.ResourceWriter $packed
Get-ChildItem (Join-Path $menu "Fonts") -Filter *.ttf | ForEach-Object {
  $rw.AddResource("fonts/" + $_.Name.ToLowerInvariant(), (New-Object System.IO.MemoryStream (,[System.IO.File]::ReadAllBytes($_.FullName))))
}
$rw.Close()

# ---- compile
$csc = 'C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\Roslyn\csc.exe'
$ref = 'C:\Program Files (x86)\Reference Assemblies\Microsoft\Framework\.NETFramework\v4.8'
$refs = 'mscorlib', 'System', 'System.Core', 'System.Xaml', 'WindowsBase', 'PresentationCore', 'PresentationFramework', 'System.Drawing', 'System.Windows.Forms' |
  ForEach-Object { "-reference:`"$ref\$_.dll`"" }
& $csc -nologo -noconfig -nostdlib -target:winexe -platform:anycpu -optimize+ -langversion:7.3 "-out:$out" "-win32icon:$icon" "-win32manifest:$(Join-Path $menu 'app.manifest')" @refs "-resource:$packed,Start Music Machine.g.resources" (Get-ChildItem $menu -Filter *.cs | ForEach-Object { $_.FullName })
if ($LASTEXITCODE -ne 0) { throw "build failed" }
"built $out"
