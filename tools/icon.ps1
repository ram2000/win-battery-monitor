# Original vector mark, rasterized into multi-resolution windows icons during the build.
Add-Type -AssemblyName System.Drawing
function New-MarkBrush([string]$color) {
    [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml($color))
}
function Get-MarkBytes([int]$size) {
    $img = [Drawing.Bitmap]::new($size,$size)
    $g = [Drawing.Graphics]::FromImage($img)
    $g.SmoothingMode=[Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.ScaleTransform(($size/64),($size/64))
    $sky = New-MarkBrush '#323456'
    $sun = New-MarkBrush '#ffb17e'
    $peak = New-MarkBrush '#fff3d4'
    $shade = New-MarkBrush '#7abcc9'
    $g.FillEllipse($sky,0,0,64,64)
    $g.FillEllipse($sun,32,8,21,21)
    $g.FillPolygon($peak,[Drawing.Point[]]@([Drawing.Point]::new(5,45),[Drawing.Point]::new(25,15),[Drawing.Point]::new(46,45)))
    $g.FillPolygon($shade,[Drawing.Point[]]@([Drawing.Point]::new(20,45),[Drawing.Point]::new(43,26),[Drawing.Point]::new(59,45)))
    $g.FillRectangle($sun,18,49,28,5)
    $ms=[IO.MemoryStream]::new()
    $img.Save($ms,[Drawing.Imaging.ImageFormat]::Png)
    $out=$ms.ToArray()
    foreach ($item in @($g,$img,$sun,$sky,$peak,$shade,$ms)) { $item.Dispose() }
    return ,$out
}
$sizes=@(16,20,24,32,40,48,64,128,256)
$data=@{}
$bin=[IO.BinaryWriter]::new([IO.File]::Open((Join-Path $PWD 'build\mountain.ico'),[IO.FileMode]::Create))
try {
    $bin.Write([uint16]0)
    $bin.Write([uint16]1)
    $bin.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    foreach ($size in $sizes) {
        $raw=Get-MarkBytes $size
        $data[$size]=$raw
        $bin.Write([byte]($size%256))
        $bin.Write([byte]($size%256))
        $bin.Write([uint16]0)
        $bin.Write([uint16]1)
        $bin.Write([uint16]32)
        $bin.Write([uint32]$raw.Length)
        $bin.Write([uint32]$offset)
        $offset+=$raw.Length
    }
    foreach ($size in $sizes) { $bin.Write([byte[]]$data[$size]) }
} finally { $bin.Dispose() }
