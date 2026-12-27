# Render the original two-screen mark for each native shell.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
Push-Location (Join-Path $PSScriptRoot '..')
try {
function New-BrandImage([int]$Size,[bool]$Opaque) {
    $scale=if($Size -lt 256){4}else{1}
    $canvas=[Drawing.Bitmap]::new($Size*$scale,$Size*$scale)
    $g=[Drawing.Graphics]::FromImage($canvas)
    $g.SmoothingMode='AntiAlias'
    $g.ScaleTransform($Size*$scale/256.0,$Size*$scale/256.0)
    $blue=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Point]::new(0,0),[Drawing.Point]::new(236,256),[Drawing.Color]::FromArgb(4,169,252),[Drawing.Color]::FromArgb(25,65,215))
    $white=[Drawing.Brushes]::White
    $mint=[Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(105,249,230))
    function Add-RoundedPanel($x,$y,$w,$h,$r,$brush) {
        $p=[Drawing.Drawing2D.GraphicsPath]::new()
        $p.AddArc($x,$y,2*$r,2*$r,180,90)
        $p.AddArc($x+$w-2*$r,$y,2*$r,2*$r,270,90)
        $p.AddArc($x+$w-2*$r,$y+$h-2*$r,2*$r,2*$r,0,90)
        $p.AddArc($x,$y+$h-2*$r,2*$r,2*$r,90,90)
        $p.CloseFigure()
        $g.FillPath($brush,$p)
        $p.Dispose()
    }
    if($Opaque){$g.FillRectangle($blue,0,0,256,256)}else{Add-RoundedPanel 4 4 248 248 55 $blue}
    Add-RoundedPanel 84 46 134 107 18 $mint
    Add-RoundedPanel 99 61 104 77 5 $blue
    Add-RoundedPanel 27 88 155 127 26 $blue
    Add-RoundedPanel 37 98 135 107 17 $white
    Add-RoundedPanel 53 114 103 75 4 $blue
    $g.FillPolygon($white,[Drawing.Point[]]@('82,130','133,149','112,155','104,177'))
    $g.Dispose();$mint.Dispose();$blue.Dispose()
    $small=[Drawing.Bitmap]::new($canvas,$Size,$Size)
    $mem=[IO.MemoryStream]::new()
    $small.Save($mem,[Drawing.Imaging.ImageFormat]::Png)
    $small.Dispose();$canvas.Dispose()
    $arr=$mem.ToArray();$mem.Dispose()
    return ,$arr
}
function Write-BrandFile($name,[byte[]]$data) {
    $f=Join-Path $pwd $name
    $null=New-Item -ItemType Directory -Force -Path (Split-Path $f)
    [IO.File]::WriteAllBytes($f,$data)
}
$icons=@{}
foreach($n in 16,20,24,32,40,48,64,96,128,256,512,1024){$icons[$n]=New-BrandImage $n $false}
Write-BrandFile 'portable/assets/desktop.png' $icons[256]
Write-BrandFile 'portable/android/src/main/res/drawable-nodpi/desktop.png' $icons[256]
foreach($n in 40,58,60,76,80,87,120,152,167,180,1024){Write-BrandFile "portable/assets/apple/AppIcon$n.png" (New-BrandImage $n $true)}
$m=[IO.MemoryStream]::new()
$b=[IO.BinaryWriter]::new($m)
$sizes=16,20,24,32,40,48,64,96,128,256
$b.Write([uint16]0);$b.Write([uint16]1);$b.Write([uint16]$sizes.Count)
$pos=6+16*$sizes.Count
foreach($n in $sizes){
    $b.Write([byte]($n%256));$b.Write([byte]($n%256));$b.Write([uint16]0);$b.Write([uint16]1);$b.Write([uint16]32)
    $b.Write([int]$icons[$n].Length);$b.Write([int]$pos);$pos+=$icons[$n].Length
}
foreach($n in $sizes){$b.Write([byte[]]$icons[$n])}
Write-BrandFile 'res/desktop.ico' $m.ToArray()
$m.SetLength(0)
$b.Write([Text.Encoding]::ASCII.GetBytes('icns'));$b.Write([int]0)
$types=@{16='icp4';32='icp5';64='icp6';128='ic07';256='ic08';512='ic09';1024='ic10'}
foreach($n in $types.Keys|Sort-Object){
    $b.Write([Text.Encoding]::ASCII.GetBytes($types[$n]))
    $b.Write([Net.IPAddress]::HostToNetworkOrder([int](8+$icons[$n].Length)))
    $b.Write([byte[]]$icons[$n])
}
$m.Position=4;$b.Write([Net.IPAddress]::HostToNetworkOrder([int]$m.Length))
Write-BrandFile 'portable/assets/desktop.icns' $m.ToArray()
$b.Dispose()
} finally {Pop-Location}
