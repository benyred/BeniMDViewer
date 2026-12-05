# アプリアイコン res\mdview.ico を作る（元は SVG\icon.svg。viewBox 0 0 110 110 の座標をここに写してある）
# 使い方: pwsh -File tools\make-icon.ps1   （PowerShell 7。Windows PowerShell 5 では System.Drawing の型が見つからず失敗する）
# 中央の V 字はアンチエイリアスで描き、左右の長方形は小さいサイズでぼやけないようにピクセル境界にそろえる。
Add-Type -AssemblyName System.Drawing

$root  = Split-Path -Parent $PSScriptRoot
$out   = Join-Path $root 'res\mdview.ico'
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$color = [System.Drawing.Color]::FromArgb(255, 0x77, 0x77, 0x77)

# icon.svg の図形
$rects = @(
    @(3.4375,   23.13195, 19.12083, 63.73609),
    @(87.44167, 23.13195, 19.12083, 63.73609)
)
$poly = @(55.00002,51.79203, 34.37499,31.167, 34.37499,58.20797, 55.00002,78.833,
          75.62501,58.20801, 75.62501,31.16704, 55.00002,51.79203)

function Render([int]$n) {
    $bmp = New-Object System.Drawing.Bitmap $n, $n, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::Transparent)
    $k = $n / 110.0
    $brush = New-Object System.Drawing.SolidBrush $color

    # 長方形：端をピクセルにそろえる（幅は最低 1px）
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::None
    foreach ($r in $rects) {
        $l = [math]::Round($r[0] * $k); $t = [math]::Round($r[1] * $k)
        $w = [math]::Max(1, [math]::Round(($r[0] + $r[2]) * $k) - $l)
        $h = [math]::Max(1, [math]::Round(($r[1] + $r[3]) * $k) - $t)
        $g.FillRectangle($brush, [int]$l, [int]$t, [int]$w, [int]$h)
    }

    # V 字：アンチエイリアス
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $pts = New-Object 'System.Drawing.PointF[]' ($poly.Count / 2)
    for ($i = 0; $i -lt $pts.Length; $i++) {
        $pts[$i] = New-Object System.Drawing.PointF ([float]($poly[2*$i] * $k)), ([float]($poly[2*$i+1] * $k))
    }
    $g.FillPolygon($brush, $pts)

    $g.Dispose(); $brush.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    return ,$ms.ToArray()
}

# ICO（各サイズを PNG のまま格納。Windows Vista 以降で読める）
$images = foreach ($n in $sizes) { ,(Render $n) }
$fs = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter $fs
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $n = $sizes[$i]; $d = $images[$i]
    $bw.Write([byte]($(if ($n -ge 256) { 0 } else { $n })))
    $bw.Write([byte]($(if ($n -ge 256) { 0 } else { $n })))
    $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]$d.Length); $bw.Write([uint32]$offset)
    $offset += $d.Length
}
foreach ($d in $images) { $bw.Write([byte[]]$d) }
$bw.Flush()
New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null
[System.IO.File]::WriteAllBytes($out, $fs.ToArray())
"saved $out ($($fs.Length) bytes, sizes: $($sizes -join ', '))"
