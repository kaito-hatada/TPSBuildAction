Add-Type -AssemblyName System.Drawing

$size = 512
$out = $args[0]

$bmp = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$rect = New-Object System.Drawing.Rectangle(0, 0, $size, $size)
$data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::WriteOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$stride = $data.Stride
$buf = New-Object byte[] ($stride * $size)

function Hash01([int]$a, [int]$b) {
    $n = ($a * 374761393 + $b * 668265263) -band 0x7fffffff
    $n = ($n -bxor ($n -shr 13)) * 1274126177
    $n = $n -band 0x7fffffff
    return ($n % 100000) / 100000.0
}

function Noise([double]$x, [double]$y) {
    $xi = [Math]::Floor($x); $yi = [Math]::Floor($y)
    $xf = $x - $xi; $yf = $y - $yi
    $sx = $xf * $xf * (3 - 2 * $xf)
    $sy = $yf * $yf * (3 - 2 * $yf)
    $n00 = Hash01 ([int]$xi) ([int]$yi)
    $n10 = Hash01 ([int]$xi + 1) ([int]$yi)
    $n01 = Hash01 ([int]$xi) ([int]$yi + 1)
    $n11 = Hash01 ([int]$xi + 1) ([int]$yi + 1)
    $a = $n00 + ($n10 - $n00) * $sx
    $b = $n01 + ($n11 - $n01) * $sx
    return $a + ($b - $a) * $sy
}

function SegDist([double]$px, [double]$py, [double]$ax, [double]$ay, [double]$bx, [double]$by) {
    $vx = $bx - $ax; $vy = $by - $ay
    $wx = $px - $ax; $wy = $py - $ay
    $len2 = $vx * $vx + $vy * $vy
    $t = 0.0
    if ($len2 -gt 0) { $t = ($wx * $vx + $wy * $vy) / $len2 }
    if ($t -lt 0) { $t = 0.0 }
    if ($t -gt 1) { $t = 1.0 }
    $cx = $ax + $vx * $t; $cy = $ay + $vy * $t
    $dx = $px - $cx; $dy = $py - $cy
    return [Math]::Sqrt($dx * $dx + $dy * $dy)
}

# --- plank boundaries (uneven widths, like hand-cut logs) ---
$plankCount = 12
$edges = New-Object double[] ($plankCount + 1)
$edges[0] = 0.0
$acc = 0.0
$w = New-Object double[] $plankCount
for ($i = 0; $i -lt $plankCount; $i++) {
    $w[$i] = 0.7 + (Hash01 $i 31) * 0.7
    $acc += $w[$i]
}
$run = 0.0
for ($i = 0; $i -lt $plankCount; $i++) {
    $run += $w[$i] / $acc
    $edges[$i + 1] = $run
}
# lookup table: pixel column -> plank index
$plankOf = New-Object int[] $size
for ($x = 0; $x -lt $size; $x++) {
    $u = ($x + 0.5) / $size
    $idx = 0
    for ($i = 0; $i -lt $plankCount; $i++) {
        if ($u -ge $edges[$i] -and $u -lt $edges[$i + 1]) { $idx = $i; break }
        if ($i -eq $plankCount - 1) { $idx = $i }
    }
    $plankOf[$x] = $idx
}

$frameTop = 0.085
$frameBottom = 0.915
$framePostL = 0.055
$framePostR = 0.945

# braces: long diagonal + short lower one (Fortnite wood wall look)
$braces = @(
    @(0.09, 0.74, 0.90, 0.31, 0.043),
    @(0.10, 0.50, 0.46, 0.41, 0.034)
)

for ($y = 0; $y -lt $size; $y++) {
    $v = ($y + 0.5) / $size
    $rowBase = $y * $stride
    for ($x = 0; $x -lt $size; $x++) {
        $u = ($x + 0.5) / $size

        # ---- vertical planks (base layer) ----
        $pi = $plankOf[$x]
        $pw = $edges[$pi + 1] - $edges[$pi]
        $f = ($u - $edges[$pi]) / $pw
        # per-plank tone: mostly mid tan, some clearly darker / lighter boards
        $h = Hash01 $pi 7
        $tone = 0.70 + $h * 0.62
        if ((Hash01 $pi 91) -lt 0.22) { $tone *= 0.74 }
        $r = 182.0 * $tone
        $g = 144.0 * $tone
        $b = 97.0 * $tone
        # vertical grain streaks
        $grain = (Noise ($u * 80.0 + $pi * 23.0) ($v * 5.0)) - 0.5
        $r += $grain * 40; $g += $grain * 32; $b += $grain * 20
        # soft rounding across the board + dark seam at both sides
        $round = 0.84 + 0.16 * [Math]::Sin([Math]::PI * $f)
        $r *= $round; $g *= $round; $b *= $round
        $seam = 0.0
        if ($f -lt 0.05) { $seam = 1.0 - $f / 0.05 }
        elseif ($f -gt 0.95) { $seam = ($f - 0.95) / 0.05 }
        if ($seam -gt 0) {
            $k = $seam * 0.85
            $r = $r * (1 - $k) + 62 * $k
            $g = $g * (1 - $k) + 44 * $k
            $b = $b * (1 - $k) + 29 * $k
        }

        # ---- braces (flat boards with a dark outline) ----
        foreach ($br in $braces) {
            $d = SegDist $u $v $br[0] $br[1] $br[2] $br[3]
            $bw = $br[4]
            $ds = SegDist ($u - 0.013) ($v - 0.017) $br[0] $br[1] $br[2] $br[3]
            if ($ds -lt $bw -and $d -ge $bw) {
                $r *= 0.55; $g *= 0.55; $b *= 0.55
            }
            if ($d -lt $bw) {
                $bt = 0.96 + (Noise ($u * 60.0) ($v * 60.0)) * 0.14
                $bg = (Noise (($u * 0.6 + $v * 0.8) * 120.0) (($v * 0.6 - $u * 0.8) * 6.0)) - 0.5
                $r = 158.0 * $bt + $bg * 26
                $g = 120.0 * $bt + $bg * 20
                $b = 76.0 * $bt + $bg * 13
                $rel = $d / $bw
                if ($rel -gt 0.86) {
                    $k = ($rel - 0.86) / 0.14 * 0.7
                    $r = $r * (1 - $k) + 68 * $k
                    $g = $g * (1 - $k) + 48 * $k
                    $b = $b * (1 - $k) + 30 * $k
                }
            }
        }

        # ---- outer frame (top/bottom beams + side posts) ----
        $inFrame = ($v -lt $frameTop) -or ($v -gt $frameBottom) -or ($u -lt $framePostL) -or ($u -gt $framePostR)
        if ($inFrame) {
            $ft = 0.92 + (Noise ($u * 40.0) ($v * 40.0)) * 0.16
            $r = 208.0 * $ft; $g = 178.0 * $ft; $b = 128.0 * $ft
            if (($v -lt $frameTop) -or ($v -gt $frameBottom)) {
                $fg = (Noise ($u * 70.0) ($v * 8.0)) - 0.5
            }
            else {
                $fg = (Noise ($u * 8.0) ($v * 70.0)) - 0.5
            }
            $r += $fg * 32; $g += $fg * 26; $b += $fg * 17
            $dEdge = [Math]::Min([Math]::Min($v, 1.0 - $v), [Math]::Min($u, 1.0 - $u))
            if ($dEdge -gt 0.045) { $r *= 0.88; $g *= 0.88; $b *= 0.88 }
        }

        # ---- outer border line ----
        if ($x -lt 3 -or $y -lt 3 -or $x -ge $size - 3 -or $y -ge $size - 3) {
            $r *= 0.55; $g *= 0.55; $b *= 0.55
        }

        # ---- overall dirt noise ----
        $n = (Noise ($u * 160.0) ($v * 160.0)) - 0.5
        $r += $n * 12; $g += $n * 12; $b += $n * 10

        if ($r -lt 0) { $r = 0 }; if ($r -gt 255) { $r = 255 }
        if ($g -lt 0) { $g = 0 }; if ($g -gt 255) { $g = 255 }
        if ($b -lt 0) { $b = 0 }; if ($b -gt 255) { $b = 255 }

        $i = $rowBase + $x * 4
        $buf[$i] = [byte]$b
        $buf[$i + 1] = [byte]$g
        $buf[$i + 2] = [byte]$r
        $buf[$i + 3] = 255
    }
}

[System.Runtime.InteropServices.Marshal]::Copy($buf, 0, $data.Scan0, $buf.Length)
$bmp.UnlockBits($data)
$bmp.Save($out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
Write-Output "saved $out"
