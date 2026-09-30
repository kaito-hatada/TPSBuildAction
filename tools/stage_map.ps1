# ステージを真上から見た配置図(PNG)を、レイアウトのファイルから描く(ゲームは起動しない)。
# 依頼者がスマホで見て「区間2の B4 を1マス奥へ」と指示できるよう、マスに 列=英字 / 行=数字 を振る。
# 例: powershell -File tools/stage_map.ps1 -Layout Stage1Layout.txt -Out debug_output/stage1_map.png -Title "ステージ1"
# 向き: 右 = +X、上 = +Z(スタート時にキャラが向く方向が上)。マス = グリッド1つ(既定 90)。
# 列の英字 = floor(x / 90) を A から、行の数字 = floor(z / 90) + 1。
param(
    [Parameter(Mandatory = $true)][string]$Layout,
    [string]$Out = "",
    [string]$Title = "",
    [float]$Grid = 90,
    [int]$CellPx = 40
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($Layout)) { $Layout = Join-Path $root $Layout }
$objectsPath = $Layout -replace '\.txt$', '.objects.txt'
if (-not $Out) { $Out = Join-Path $root ("debug_output\" + [IO.Path]::GetFileNameWithoutExtension($Layout) + "_map.png") }
elseif (-not [IO.Path]::IsPathRooted($Out)) { $Out = Join-Path $root $Out }
if (-not $Title) { $Title = [IO.Path]::GetFileNameWithoutExtension($Layout) }
$inv = [Globalization.CultureInfo]::InvariantCulture
function Num([string]$s) { return [float]::Parse($s, $inv) }

# ---- レイアウト(ピース)を読む ----
$pieces = @()
foreach ($line in [IO.File]::ReadAllLines($Layout)) {
    $t = $line.Trim() -split '\s+'
    if ($t.Count -lt 8) { continue }
    $pieces += [pscustomobject]@{
        Type = [int]$t[0]; X = (Num $t[1]); Y = (Num $t[2]); Z = (Num $t[3])
        SX = (Num $t[4]); SY = (Num $t[5]); SZ = (Num $t[6]); Yaw = (([int]$t[7] % 4) + 4) % 4
        Editable = ($t -contains "EDITABLE"); Zone = ($t -contains "RESPAWNZONE")
    }
}

# ---- objects(スタート・ゴール・ギミック)を読む ----
$spawn = $null; $goal = $null
$crushers = @(); $spikes = @(); $noBuilds = @(); $guides = @()
function KeyValues([string]$line) {
    $kv = @{}
    foreach ($m in [regex]::Matches($line, '(\w+)=("[^"]*"|\S+)')) { $kv[$m.Groups[1].Value] = $m.Groups[2].Value.Trim('"') }
    return $kv
}
function V3([string]$s) { $p = $s -split ','; return @((Num $p[0]), (Num $p[1]), (Num $p[2])) }
if (Test-Path $objectsPath) {
    foreach ($line in [IO.File]::ReadAllLines($objectsPath)) {
        $s = $line.Trim().TrimStart([char]0xFEFF)
        if ($s -eq "" -or $s.StartsWith("#")) { continue }
        $type = ($s -split '\s+')[0]
        $kv = KeyValues $s
        switch ($type) {
            "SPAWN" { $spawn = V3 $kv["pos"] }
            "GOAL" { $goal = V3 $kv["pos"] }
            "CRUSHER" {
                $c = V3 $kv["center"]; $lane = Num $kv["lane"]; $len = Num $kv["length"]
                $axisX = ($kv["axis"] -ne "Z")
                $hx = if ($axisX) { $lane / 2 } else { $len / 2 }
                $hz = if ($axisX) { $len / 2 } else { $lane / 2 }
                $crushers += [pscustomobject]@{ Name = $kv["name"]; X0 = $c[0] - $hx; X1 = $c[0] + $hx; Z0 = $c[2] - $hz; Z1 = $c[2] + $hz; AxisX = $axisX; Trap = ($kv["mode"] -eq "Trap") }
            }
            "SPIKES" {
                $a = $kv["min"] -split ','; $b = $kv["max"] -split ','
                $spikes += [pscustomobject]@{ Name = $kv["name"]; X0 = (Num $a[0]); Z0 = (Num $a[1]); X1 = (Num $b[0]); Z1 = (Num $b[1]) }
            }
            "NOBUILD" {
                $parts = $kv["box"] -split '\.\.'; $a = V3 $parts[0]; $b = V3 $parts[1]
                $noBuilds += [pscustomobject]@{ Name = $kv["name"]; X0 = $a[0]; Z0 = $a[2]; X1 = $b[0]; Z1 = $b[2] }
            }
            "GUIDE" { $p = V3 $kv["pos"]; $guides += [pscustomobject]@{ Order = [int]$kv["order"]; X = $p[0]; Z = $p[2] } }
        }
    }
}

# ---- 描く範囲(マス単位) ----
$xs = @(); $zs = @()
foreach ($p in $pieces) {
    $hx = $p.SX / 2; $hz = $p.SZ / 2
    if ($p.Type -eq 0) { if ($p.Yaw % 2 -eq 0) { $hz = 0 } else { $hx = 0; $hz = $p.SX / 2 } }
    $xs += ($p.X - $hx), ($p.X + $hx); $zs += ($p.Z - $hz), ($p.Z + $hz)
}
foreach ($o in @($spikes) + @($noBuilds) + @($crushers)) { $xs += $o.X0, $o.X1; $zs += $o.Z0, $o.Z1 }
if ($xs.Count -eq 0) { throw "no pieces in $Layout" }
$col0 = [int][Math]::Floor((($xs | Measure-Object -Minimum).Minimum + 0.5) / $Grid)
$col1 = [int][Math]::Ceiling((($xs | Measure-Object -Maximum).Maximum - 0.5) / $Grid) - 1
$row0 = [int][Math]::Floor((($zs | Measure-Object -Minimum).Minimum + 0.5) / $Grid)
$row1 = [int][Math]::Ceiling((($zs | Measure-Object -Maximum).Maximum - 0.5) / $Grid) - 1
$cols = $col1 - $col0 + 1; $rows = $row1 - $row0 + 1

$left = 46; $top = 86; $right = 46; $legendH = 150
$w = $left + $cols * $CellPx + $right
$w = [Math]::Max($w, 560)
$h = $top + $rows * $CellPx + 40 + $legendH
$bmp = New-Object System.Drawing.Bitmap $w, $h
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAlias
$g.Clear([System.Drawing.Color]::FromArgb(24, 28, 38))

$scale = $CellPx / $Grid
function PX([float]$x) { return $left + ($x - $col0 * $Grid) * $scale }
function PY([float]$z) { return $top + (($row1 + 1) * $Grid - $z) * $scale }
function Brush($r, $gg, $b, $a = 255) { return New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb($a, $r, $gg, $b)) }
function PenOf($r, $gg, $b, $width = 1, $a = 255) { return New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb($a, $r, $gg, $b)), $width }
function ColName([int]$c) { if ($c -lt 0) { return "-" + (ColName (-$c - 1)) }; $n = $c; $s = ""; do { $s = [string][char](65 + ($n % 26)) + $s; $n = [Math]::Floor($n / 26) - 1 } while ($n -ge 0); return $s }
function RectOf([float]$x0, [float]$z0, [float]$x1, [float]$z1) {
    return New-Object System.Drawing.RectangleF (PX $x0), (PY $z1), (($x1 - $x0) * $scale), (($z1 - $z0) * $scale)
}
$fontS = New-Object System.Drawing.Font "Meiryo", 9
$fontM = New-Object System.Drawing.Font "Meiryo", 11, ([System.Drawing.FontStyle]::Bold)
$fontL = New-Object System.Drawing.Font "Meiryo", 15, ([System.Drawing.FontStyle]::Bold)
$white = Brush 235 238 245
$center = New-Object System.Drawing.StringFormat
$center.Alignment = [System.Drawing.StringAlignment]::Center; $center.LineAlignment = [System.Drawing.StringAlignment]::Center

# 高さ(段 = 上面 / 90)ごとの床の色。0 段(地面)から順に明るく・暖色へ。
$levelColors = @(@(70, 78, 92), @(112, 124, 142), @(86, 148, 170), @(96, 170, 120), @(196, 170, 84), @(206, 128, 84), @(190, 96, 140))
function LevelBrush([int]$lv) { $c = $levelColors[[Math]::Max(0, [Math]::Min($levelColors.Count - 1, $lv))]; return Brush $c[0] $c[1] $c[2] }

# ---- とげ床(下に敷く) ----
foreach ($s in $spikes) {
    $r = RectOf $s.X0 $s.Z0 $s.X1 $s.Z1
    $hb = New-Object System.Drawing.Drawing2D.HatchBrush ([System.Drawing.Drawing2D.HatchStyle]::ZigZag), ([System.Drawing.Color]::FromArgb(230, 90, 80)), ([System.Drawing.Color]::FromArgb(60, 28, 30))
    $g.FillRectangle($hb, $r)
}

# ---- 床・階段(低い段から) ----
$usedLevels = New-Object System.Collections.Generic.SortedSet[int]
$cellEdge = PenOf 20 24 32 1 150
$flat = $pieces | Where-Object { $_.Type -ne 0 -and -not $_.Zone } | Sort-Object Y
foreach ($p in $flat) {
    $r = RectOf ($p.X - $p.SX / 2) ($p.Z - $p.SZ / 2) ($p.X + $p.SX / 2) ($p.Z + $p.SZ / 2)
    if ($p.Type -eq 1) {
        $lv = [int][Math]::Round(($p.Y + $p.SY / 2) / $Grid)
        [void]$usedLevels.Add($lv)
        $g.FillRectangle((LevelBrush $lv), $r)
        $g.DrawRectangle($cellEdge, $r.X, $r.Y, $r.Width, $r.Height)   # マスの境目(床の上でも見えるよう暗い線)
        if ($p.Editable) {
            # 編集できる床(木目)は斜線を重ねる
            $hb = New-Object System.Drawing.Drawing2D.HatchBrush ([System.Drawing.Drawing2D.HatchStyle]::WideUpwardDiagonal), ([System.Drawing.Color]::FromArgb(200, 150, 90, 40)), ([System.Drawing.Color]::FromArgb(0, 0, 0, 0))
            $g.FillRectangle($hb, $r)
        }
    }
    else {
        # 階段: 下の段の色で塗り、登る向きへ三角(yaw 0=+Z 1=+X 2=-Z 3=-X)
        $lv = [int][Math]::Round(($p.Y - $Grid / 2) / $Grid)
        [void]$usedLevels.Add($lv); [void]$usedLevels.Add($lv + 1)
        $g.FillRectangle((LevelBrush $lv), $r)
        $cx = $r.X + $r.Width / 2; $cy = $r.Y + $r.Height / 2; $a = $r.Width * 0.34
        $dir = @(@(0, -1), @(1, 0), @(0, 1), @(-1, 0))[$p.Yaw]   # 画面上の向き(上 = +Z)
        $tip = New-Object System.Drawing.PointF ($cx + $dir[0] * $a), ($cy + $dir[1] * $a)
        $b1 = New-Object System.Drawing.PointF ($cx - $dir[0] * $a - $dir[1] * $a), ($cy - $dir[1] * $a + $dir[0] * $a)
        $b2 = New-Object System.Drawing.PointF ($cx - $dir[0] * $a + $dir[1] * $a), ($cy - $dir[1] * $a - $dir[0] * $a)
        $g.FillPolygon((Brush 245 210 90), [System.Drawing.PointF[]]@($tip, $b1, $b2))
    }
}

# ---- マスの線と番号 ----
$gridPen = PenOf 255 255 255 1 34
for ($c = 0; $c -le $cols; $c++) { $x = $left + $c * $CellPx; $g.DrawLine($gridPen, $x, $top, $x, $top + $rows * $CellPx) }
for ($r = 0; $r -le $rows; $r++) { $y = $top + $r * $CellPx; $g.DrawLine($gridPen, $left, $y, $left + $cols * $CellPx, $y) }
for ($c = 0; $c -lt $cols; $c++) {
    $name = ColName ($col0 + $c)
    $x = $left + $c * $CellPx
    $g.DrawString($name, $fontS, $white, (New-Object System.Drawing.RectangleF $x, ($top - 20), $CellPx, 18), $center)
    $g.DrawString($name, $fontS, $white, (New-Object System.Drawing.RectangleF $x, ($top + $rows * $CellPx + 2), $CellPx, 18), $center)
}
for ($r = 0; $r -lt $rows; $r++) {
    $name = [string]($row1 - $r + 1)
    $y = $top + $r * $CellPx
    $g.DrawString($name, $fontS, $white, (New-Object System.Drawing.RectangleF 0, $y, ($left - 4), $CellPx), $center)
    $g.DrawString($name, $fontS, $white, (New-Object System.Drawing.RectangleF ($left + $cols * $CellPx + 4), $y, ($right - 4), $CellPx), $center)
}

# ---- 建築禁止エリア・迫る壁 ----
foreach ($n in $noBuilds) {
    $r = RectOf $n.X0 $n.Z0 $n.X1 $n.Z1
    $g.FillRectangle((Brush 170 110 230 40), $r)
    $pen = PenOf 205 160 255 3; $pen.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
    $g.DrawRectangle($pen, $r.X, $r.Y, $r.Width, $r.Height)
}
foreach ($c in $crushers) {
    $r = RectOf $c.X0 $c.Z0 $c.X1 $c.Z1
    $g.FillRectangle((Brush 245 140 40 60), $r)
    $g.DrawRectangle((PenOf 250 150 50 2), $r.X, $r.Y, $r.Width, $r.Height)
    # 板は動く向きの両端にある(太線)。
    $plate = PenOf 250 150 50 5
    if ($c.AxisX) { $g.DrawLine($plate, $r.X, $r.Y, $r.X, $r.Bottom); $g.DrawLine($plate, $r.Right, $r.Y, $r.Right, $r.Bottom) }
    else { $g.DrawLine($plate, $r.X, $r.Y, $r.Right, $r.Y); $g.DrawLine($plate, $r.X, $r.Bottom, $r.Right, $r.Bottom) }
    $label = if ($c.Trap) { $c.Name + "(わな)" } else { $c.Name }
    $g.DrawString($label, $fontS, (Brush 255 200 120), $r, $center)
}

# ---- 壁(グリッド線の上。編集できる壁は茶色) ----
foreach ($p in ($pieces | Where-Object { $_.Type -eq 0 -and -not $_.Zone })) {
    $pen = if ($p.Editable) { PenOf 214 140 60 5 } else { PenOf 225 228 235 5 }
    $half = $p.SX / 2
    if ($p.Yaw % 2 -eq 0) { $g.DrawLine($pen, (PX ($p.X - $half)), (PY $p.Z), (PX ($p.X + $half)), (PY $p.Z)) }
    else { $g.DrawLine($pen, (PX $p.X), (PY ($p.Z - $half)), (PX $p.X), (PY ($p.Z + $half))) }
}

# ---- 矢印の中継地点・スタート・ゴール ----
foreach ($gd in $guides) {
    $x = PX $gd.X; $y = PY $gd.Z
    $g.DrawEllipse((PenOf 120 220 255 2), ($x - 11), ($y - 11), 22, 22)
    $g.DrawString([string]$gd.Order, $fontS, (Brush 120 220 255), (New-Object System.Drawing.RectangleF ($x - 11), ($y - 11), 22, 22), $center)
}
function Marker($pos, [string]$text, $brush) {
    if ($null -eq $pos) { return }
    $x = PX $pos[0]; $y = PY $pos[2]; $d = [Math]::Max(22, $CellPx * 0.7)
    $g.FillEllipse($brush, ($x - $d / 2), ($y - $d / 2), $d, $d)
    $g.DrawEllipse((PenOf 20 20 24 2), ($x - $d / 2), ($y - $d / 2), $d, $d)
    $g.DrawString($text, $fontM, (Brush 20 20 24), (New-Object System.Drawing.RectangleF ($x - $d / 2), ($y - $d / 2), $d, $d), $center)
}
Marker $spawn "S" (Brush 90 170 255)
Marker $goal "G" (Brush 250 210 60)

# ---- 見出しと凡例 ----
$g.DrawString($Title, $fontL, $white, 10, 8)
$g.DrawString(("{0} 列 x {1} 行 / 1マス = {2}  (上 = +Z / 右 = +X)" -f $cols, $rows, $Grid), $fontS, (Brush 170 176 190), 12, 38)
$ly = $top + $rows * $CellPx + 34
$lx = 12
$g.DrawString("床の高さ(段):", $fontS, $white, $lx, $ly); $lx += 96
foreach ($lv in $usedLevels) {
    $g.FillRectangle((LevelBrush $lv), $lx, $ly + 1, 18, 14)
    $g.DrawString([string]$lv, $fontS, $white, ($lx + 20), $ly); $lx += 46
}
$ly += 24; $lx = 12
$items = @(
    @{ T = "スタート"; D = { param($x, $y) $g.FillEllipse((Brush 90 170 255), $x, $y, 14, 14) } },
    @{ T = "ゴール"; D = { param($x, $y) $g.FillEllipse((Brush 250 210 60), $x, $y, 14, 14) } },
    @{ T = "壁"; D = { param($x, $y) $g.DrawLine((PenOf 225 228 235 5), $x, $y + 7, $x + 18, $y + 7) } },
    @{ T = "編集できる壁/床"; D = { param($x, $y) $g.DrawLine((PenOf 214 140 60 5), $x, $y + 7, $x + 18, $y + 7) } },
    @{ T = "階段(三角 = 登る向き)"; D = { param($x, $y) $g.FillPolygon((Brush 245 210 90), [System.Drawing.PointF[]]@((New-Object System.Drawing.PointF ($x + 9), $y), (New-Object System.Drawing.PointF $x, ($y + 14)), (New-Object System.Drawing.PointF ($x + 18), ($y + 14)))) } }
)
$items2 = @(
    @{ T = "とげ床"; D = { param($x, $y) $g.FillRectangle((New-Object System.Drawing.Drawing2D.HatchBrush ([System.Drawing.Drawing2D.HatchStyle]::ZigZag), ([System.Drawing.Color]::FromArgb(230, 90, 80)), ([System.Drawing.Color]::FromArgb(60, 28, 30))), $x, $y, 18, 14) } },
    @{ T = "迫る壁(太線 = 板)"; D = { param($x, $y) $g.DrawRectangle((PenOf 250 150 50 2), $x, $y, 18, 14) } },
    @{ T = "建築禁止エリア"; D = { param($x, $y) $g.FillRectangle((Brush 170 110 230 90), $x, $y, 18, 14) } },
    @{ T = "矢印の中継地点"; D = { param($x, $y) $g.DrawEllipse((PenOf 120 220 255 2), $x + 2, $y, 14, 14) } }
)
foreach ($row in @($items, $items2)) {
    $lx = 12
    foreach ($it in $row) {
        & $it.D $lx $ly
        $g.DrawString($it.T, $fontS, $white, ($lx + 22), ($ly - 1))
        $lx += 30 + [int]$g.MeasureString($it.T, $fontS).Width
    }
    $ly += 24
}
$g.DrawString("マスの呼び方: 列(英字) + 行(数字)。例 B4 = 左から2列目・下から4行目", $fontS, (Brush 170 176 190), 12, $ly)

$dir = Split-Path -Parent $Out
if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $bmp.Dispose()
"OK $Out  cols=$cols rows=$rows  A1 = grid($col0,$row0)"
