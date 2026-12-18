# Draws res\app.ico: a dark rounded square with a white cloud over an amber seismograph line, as PNG images from 16 to 256 px. Rerun after changing the design, then rebuild.
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
# ASCII-only on purpose: PowerShell 5.1 reads a BOM-less .ps1 as the ANSI codepage.
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$pngs = New-Object 'System.Collections.Generic.List[byte[]]'

foreach ($s in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap $s, $s, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

    # Rounded square filling the image, corner radius ~23%.
    $w = [single]$s
    $r = $w * 0.23
    $d = 2 * $r
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddArc(0, 0, $d, $d, 180, 90)
    $path.AddArc($w - $d, 0, $d, $d, 270, 90)
    $path.AddArc($w - $d, $w - $d, $d, $d, 0, 90)
    $path.AddArc(0, $w - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    $rect = New-Object System.Drawing.RectangleF 0, 0, $w, $w
    $top = [System.Drawing.ColorTranslator]::FromHtml('#3b82c4')
    $bottom = [System.Drawing.ColorTranslator]::FromHtml('#173a63')
    $fill = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, $top, $bottom, ([single]90)
    $g.FillPath($fill, $path)

    # The cloud: three circles on a rounded base (fractions of the size: center x, center y, radius).
    $white = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml('#f4f8fc'))
    foreach ($c in @(@(0.36, 0.44, 0.15), @(0.56, 0.35, 0.19), @(0.72, 0.46, 0.13))) {
        $g.FillEllipse($white, [single](($c[0] - $c[2]) * $w), [single](($c[1] - $c[2]) * $w), [single](2 * $c[2] * $w), [single](2 * $c[2] * $w))
    }
    $base = New-Object System.Drawing.Drawing2D.GraphicsPath
    $bh = 0.17 * $w
    $base.AddArc([single](0.20 * $w), [single](0.42 * $w), [single]$bh, [single]$bh, 90, 180)
    $base.AddArc([single](0.85 * $w - $bh), [single](0.42 * $w), [single]$bh, [single]$bh, 270, 180)
    $base.CloseFigure()
    $g.FillPath($white, $base)

    # The seismograph line under it.
    $pw = [math]::Max(1.2, $w * 0.075)
    $pen = New-Object System.Drawing.Pen ([System.Drawing.ColorTranslator]::FromHtml('#ffb547')), ([single]$pw)
    $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $pen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $pen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $pts = @(@(0.14, 0.78), @(0.34, 0.78), @(0.42, 0.66), @(0.52, 0.90), @(0.60, 0.72), @(0.67, 0.78), @(0.86, 0.78))
    $points = New-Object 'System.Drawing.PointF[]' $pts.Count
    for ($i = 0; $i -lt $pts.Count; $i++) { $points[$i] = New-Object System.Drawing.PointF ([single]($pts[$i][0] * $w)), ([single]($pts[$i][1] * $w)) }
    $g.DrawLines($pen, $points)
    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    $pngs.Add($ms.ToArray())
}

# ICO: header, one 16-byte entry per image, then the PNG data.
$out = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter $out
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $px = [byte]($sizes[$i] % 256)   # 256 is written as 0
    $bw.Write($px); $bw.Write($px); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]$pngs[$i].Length); $bw.Write([uint32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $bw.Write($p) }
$bw.Flush()
New-Item -ItemType Directory -Force -Path (Join-Path $root "res") | Out-Null
$ico = Join-Path $root "res\app.ico"
[System.IO.File]::WriteAllBytes($ico, $out.ToArray())
Write-Host "Wrote $ico ($([math]::Round($out.Length / 1KB)) KB)"
