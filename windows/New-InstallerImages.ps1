# Windows Installer scales bitmap controls to dialog units and ignores PNG alpha.
# Compose the same artwork used by the app on opaque WiX backgrounds.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Directory)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$dir=(New-Item -ItemType Directory -Force -Path $Directory).FullName
$icon=[Drawing.Bitmap]::new((Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../portable/assets/desktop.png')).Path)
try {
    foreach($kind in 'Banner','Dialog'){
        $height=if($kind -eq 'Banner'){58}else{312}
        $canvas=[Drawing.Bitmap]::new(493,$height,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g=[Drawing.Graphics]::FromImage($canvas)
        try {
            $g.Clear([Drawing.Color]::White)
            $g.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $g.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            if($kind -eq 'Banner'){
                # Titles are separate, localizable MSI controls on the left.
                $g.DrawImage($icon,[Drawing.Rectangle]::new(436,6,46,46))
            } else {
                # Text in the exit, cancellation and error dialogs starts at 135 DLU.
                $strip=[Drawing.Rectangle]::new(0,0,158,312)
                $blue=[Drawing.Drawing2D.LinearGradientBrush]::new($strip,
                    [Drawing.Color]::FromArgb(225,243,255),[Drawing.Color]::FromArgb(240,244,255),90.0)
                try { $g.FillRectangle($blue,$strip) } finally { $blue.Dispose() }
                $g.DrawImage($icon,[Drawing.Rectangle]::new(34,48,90,90))
            }
            $g.Flush()
            $canvas.Save((Join-Path $dir "$kind.bmp"),[Drawing.Imaging.ImageFormat]::Bmp)
        } finally {
            $g.Dispose()
            $canvas.Dispose()
        }
    }
} finally { $icon.Dispose() }
