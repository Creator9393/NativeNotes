param([ValidateSet('dark','light')][string]$theme = 'dark')
Add-Type -AssemblyName System.Drawing
$out = Join-Path $PSScriptRoot $(if ($theme -eq 'dark') { 'NativeNotes.ico' } else { 'NativeNotes-light.ico' })
$sizes = @(16, 24, 32, 48, 64, 128, 256)
$entries = [System.Collections.Generic.List[byte[]]]::new()
foreach ($size in $sizes) {
    $bmp = [System.Drawing.Bitmap]::new($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.ScaleTransform($size / 256.0, $size / 256.0)
    $back = [System.Drawing.ColorTranslator]::FromHtml($(if ($theme -eq 'dark') { '#202831' } else { '#F3F3F3' }))
    $blue = [System.Drawing.ColorTranslator]::FromHtml($(if ($theme -eq 'dark') { '#4CA2E6' } else { '#0F6CBD' }))
    $white = [System.Drawing.ColorTranslator]::FromHtml($(if ($theme -eq 'dark') { '#E3E3E3' } else { '#404040' }))
    $bgPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $bgPath.AddArc(8, 8, 56, 56, 180, 90)
    $bgPath.AddArc(192, 8, 56, 56, 270, 90)
    $bgPath.AddArc(192, 192, 56, 56, 0, 90)
    $bgPath.AddArc(8, 192, 56, 56, 90, 90)
    $bgPath.CloseFigure()
    $brush = [System.Drawing.SolidBrush]::new($back)
    $g.FillPath($brush, $bgPath)
    if ($theme -eq 'light') {
        $border = [System.Drawing.Pen]::new([System.Drawing.ColorTranslator]::FromHtml('#C8D2DB'), 4)
        $g.DrawPath($border, $bgPath)
        $border.Dispose()
    }
    $pagePen = [System.Drawing.Pen]::new($blue, 13)
    $pagePen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $points = [System.Drawing.Point[]]@(
        [System.Drawing.Point]::new(74, 48), [System.Drawing.Point]::new(153, 48),
        [System.Drawing.Point]::new(187, 82), [System.Drawing.Point]::new(187, 208),
        [System.Drawing.Point]::new(74, 208), [System.Drawing.Point]::new(74, 48)
    )
    $g.DrawLines($pagePen, $points)
    $g.DrawLine($pagePen, 153, 48, 153, 82)
    $g.DrawLine($pagePen, 153, 82, 187, 82)
    $textPen = [System.Drawing.Pen]::new($white, 10)
    $textPen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $textPen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $g.DrawLine($textPen, 102, 115, 157, 115)
    $g.DrawLine($textPen, 102, 144, 157, 144)
    $g.DrawLine($textPen, 102, 173, 140, 173)
    $textPen.Dispose(); $pagePen.Dispose(); $brush.Dispose(); $bgPath.Dispose(); $g.Dispose()
    $stream = [System.IO.MemoryStream]::new()
    $bmp.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
    $entries.Add($stream.ToArray())
    $stream.Dispose(); $bmp.Dispose()
}
$file = [System.IO.File]::Create($out)
$writer = [System.IO.BinaryWriter]::new($file)
$writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $dimension = if ($sizes[$i] -eq 256) { 0 } else { $sizes[$i] }
    $writer.Write([byte]$dimension); $writer.Write([byte]$dimension)
    $writer.Write([byte]0); $writer.Write([byte]0)
    $writer.Write([uint16]1); $writer.Write([uint16]32)
    $writer.Write([uint32]$entries[$i].Length); $writer.Write([uint32]$offset)
    $offset += $entries[$i].Length
}
foreach ($entry in $entries) { $writer.Write($entry) }
$writer.Dispose()
Write-Output $out
