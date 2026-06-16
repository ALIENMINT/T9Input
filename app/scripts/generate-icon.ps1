$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$resources = Join-Path $root "app\resources"
$pngPath = Join-Path $resources "T9Input-icon.png"
$icoPath = Join-Path $resources "T9Input.ico"

$bitmap = [System.Drawing.Bitmap]::new(256, 256)
$graphics = [System.Drawing.Graphics]::FromImage($bitmap)
$graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$graphics.Clear([System.Drawing.Color]::Transparent)

$background = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(255, 35, 105, 210))
$graphics.FillRectangle($background, 20, 20, 216, 216)

$cell = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(245, 255, 255, 255))
foreach ($row in 0..2) {
    foreach ($column in 0..2) {
        $graphics.FillRectangle($cell, 50 + $column * 58, 48 + $row * 58, 40, 40)
    }
}
$accent = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(255, 255, 190, 45))
$graphics.FillRectangle($accent, 108, 164, 40, 40)
$graphics.Dispose()
$background.Dispose()
$cell.Dispose()
$accent.Dispose()
$bitmap.Save($pngPath, [System.Drawing.Imaging.ImageFormat]::Png)
$bitmap.Dispose()

$png = [System.IO.File]::ReadAllBytes($pngPath)
$stream = [System.IO.File]::Create($icoPath)
$writer = [System.IO.BinaryWriter]::new($stream)
$writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]1)
$writer.Write([byte]0); $writer.Write([byte]0); $writer.Write([byte]0); $writer.Write([byte]0)
$writer.Write([uint16]1); $writer.Write([uint16]32); $writer.Write([uint32]$png.Length); $writer.Write([uint32]22)
$writer.Write($png)
$writer.Dispose()
