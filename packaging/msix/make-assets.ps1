# Regenerates the Store logos in assets/ from resources/NativeNotes.ico.
# Only needed when the app icon changes; the PNG files are kept in source.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path (Split-Path $PSScriptRoot)
$out = Join-Path $PSScriptRoot 'assets'

# The last (largest) icon frame is a 256 x 256 PNG with transparency.
$ico = [IO.File]::ReadAllBytes((Join-Path $root 'resources\NativeNotes.ico'))
$source = $null
for ($i = 0; $i -lt [BitConverter]::ToUInt16($ico, 4); $i++) {
    $entry = 6 + 16 * $i
    if ($ico[$entry] -ne 0) { continue } # zero means 256 pixels
    $length = [BitConverter]::ToInt32($ico, $entry + 8)
    $offset = [BitConverter]::ToInt32($ico, $entry + 12)
    $source = [Drawing.Image]::FromStream([IO.MemoryStream]::new($ico, $offset, $length))
}
if (-not $source) { throw '256-pixel icon frame not found.' }

$logos = @(
    @{ Name = 'Square44x44Logo';   Width = 44;  Height = 44;  Icon = 44 },
    @{ Name = 'StoreLogo';         Width = 50;  Height = 50;  Icon = 50 },
    @{ Name = 'Square150x150Logo'; Width = 150; Height = 150; Icon = 96 },
    @{ Name = 'Wide310x150Logo';   Width = 310; Height = 150; Icon = 96 })
foreach ($logo in $logos) {
    foreach ($scale in 1, 2) {
        $w = $logo.Width * $scale; $h = $logo.Height * $scale; $size = $logo.Icon * $scale
        $bitmap = [Drawing.Bitmap]::new($w, $h, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [Drawing.Graphics]::FromImage($bitmap)
        $g.Clear([Drawing.Color]::Transparent)
        $g.InterpolationMode = 'HighQualityBicubic'
        $g.PixelOffsetMode = 'HighQuality'
        $g.DrawImage($source, [Drawing.Rectangle]::new(($w - $size) / 2, ($h - $size) / 2, $size, $size))
        $g.Dispose()
        $bitmap.Save((Join-Path $out "$($logo.Name).scale-$($scale * 100).png"), [Drawing.Imaging.ImageFormat]::Png)
        $bitmap.Dispose()
    }
}
