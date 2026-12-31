param(
    [double]$Aspect = 1.0,
    [string]$OutIco = (Join-Path $PSScriptRoot '..\hzip.ico'),
    [string]$OutPreview = (Join-Path $PSScriptRoot 'icon_preview_256.png')
)

Add-Type -AssemblyName System.Drawing

# 形状宽高比（任意正数）：1=正方形，1.618…=横向黄金长方形，0.618…=竖向黄金长方形
$aspect = if ($Aspect -le 0) { 1.0 } else { $Aspect }

function New-RoundedRectPath([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $r * 2
    $path.AddArc($x, $y, $d, $d, 180, 90)
    $path.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $path.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $path.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    return $path
}

function New-IconBitmap([int]$size, [double]$aspectRatio) {
    $bmp = New-Object System.Drawing.Bitmap -ArgumentList $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAlias
    $g.Clear([System.Drawing.Color]::Transparent)

    $margin = [float]($size * 0.03)
    $inner = [float]($size - 2 * $margin)
    if ($aspectRatio -ge 1.0) {
        $shapeW = $inner
        $shapeH = [float]($inner / $aspectRatio)
    } else {
        $shapeH = $inner
        $shapeW = [float]($inner * $aspectRatio)
    }
    $shapeX = [float](($size - $shapeW) / 2.0)
    $shapeY = [float](($size - $shapeH) / 2.0)
    $radius = [float]([Math]::Min($shapeW, $shapeH) * 0.24)
    $path = New-RoundedRectPath $shapeX $shapeY $shapeW $shapeH $radius

    # Google 蓝渐变圆角底
    $rect = New-Object System.Drawing.RectangleF -ArgumentList $shapeX, $shapeY, $shapeW, $shapeH
    $blueTop = [System.Drawing.Color]::FromArgb(255, 66, 133, 244)
    $blueBottom = [System.Drawing.Color]::FromArgb(255, 26, 115, 232)
    $bgBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush -ArgumentList $rect, $blueTop, $blueBottom, ([float]45)
    $g.FillPath($bgBrush, $path)

    # 白色小写 h（按字形轮廓居中，略偏上给彩点留位置）
    $fontPx = [float]($shapeH * 0.80)
    $family = New-Object System.Drawing.FontFamily -ArgumentList 'Segoe UI'
    $white = New-Object System.Drawing.SolidBrush -ArgumentList ([System.Drawing.Color]::White)
    $textPath = New-Object System.Drawing.Drawing2D.GraphicsPath
    $sf = New-Object System.Drawing.StringFormat
    $textPath.AddString('h', $family, [int][System.Drawing.FontStyle]::Bold, $fontPx, (New-Object System.Drawing.PointF(0, 0)), $sf)
    $bounds = $textPath.GetBounds()
    $dx = $shapeX + ($shapeW - $bounds.Width) / 2.0 - $bounds.X
    $centerY = $shapeY + $shapeH * 0.43
    $dy = $centerY - $bounds.Height / 2.0 - $bounds.Y
    $m = New-Object System.Drawing.Drawing2D.Matrix
    $m.Translate([float]$dx, [float]$dy)
    $textPath.Transform($m)
    $g.FillPath($white, $textPath)

    # 三个 Google 彩点：红 / 黄 / 绿
    $dotD = [float][Math]::Max(1.0, $shapeH * 0.065)
    $dotGap = [float]($dotD * 0.55)
    $rowW = [float]($dotD * 3 + $dotGap * 2)
    $dotX = $shapeX + ($shapeW - $rowW) / 2.0
    $dotY = $shapeY + $shapeH * 0.80
    $dots = @(
        [System.Drawing.Color]::FromArgb(255, 234, 67, 53),
        [System.Drawing.Color]::FromArgb(255, 251, 188, 5),
        [System.Drawing.Color]::FromArgb(255, 52, 168, 83)
    )
    for ($i = 0; $i -lt 3; $i++) {
        $db = New-Object System.Drawing.SolidBrush -ArgumentList $dots[$i]
        $g.FillEllipse($db, [float]($dotX + $i * ($dotD + $dotGap)), [float]$dotY, $dotD, $dotD)
        $db.Dispose()
    }

    $g.Dispose()
    $path.Dispose()
    $bgBrush.Dispose()
    $white.Dispose()
    $family.Dispose()
    $textPath.Dispose()
    $sf.Dispose()
    $m.Dispose()
    return $bmp
}

# ICO 容器为方形画布；长方形居中绘制在画布内（圆角外透明）
$sizes = @(16, 24, 32, 48, 64, 128, 256)
$images = @()

foreach ($s in $sizes) {
    $bmp = New-IconBitmap $s $aspect
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $images += [pscustomobject]@{ Size = $s; Bytes = $ms.ToArray() }
    if ($s -eq 256) {
        $bmp.Save($OutPreview, [System.Drawing.Imaging.ImageFormat]::Png)
    }
    $ms.Dispose()
    $bmp.Dispose()
}

# 写 ICO 文件（PNG 压缩格式，Vista+ 支持）
$icoDir = Split-Path -Parent $OutIco
if ($icoDir -and -not (Test-Path $icoDir)) { New-Item -ItemType Directory -Path $icoDir -Force | Out-Null }

$fs = [System.IO.File]::Create($OutIco)
$bw = New-Object System.IO.BinaryWriter -ArgumentList $fs

$bw.Write([uint16]0)
$bw.Write([uint16]1)
$bw.Write([uint16]$images.Count)

$offset = 6 + 16 * $images.Count
foreach ($img in $images) {
    $dim = if ($img.Size -ge 256) { 0 } else { $img.Size }
    $bw.Write([byte]$dim)
    $bw.Write([byte]$dim)
    $bw.Write([byte]0)
    $bw.Write([byte]0)
    $bw.Write([uint16]1)
    $bw.Write([uint16]32)
    $bw.Write([uint32]$img.Bytes.Length)
    $bw.Write([uint32]$offset)
    $offset += $img.Bytes.Length
}
foreach ($img in $images) {
    $bw.Write($img.Bytes)
}

$bw.Flush()
$bw.Dispose()
$fs.Dispose()

Write-Output ("ICO written: {0} ({1} bytes, aspect {2})" -f $OutIco, (Get-Item $OutIco).Length, $aspect)
Write-Output ("Preview: {0}" -f $OutPreview)
