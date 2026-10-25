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
    [int]$CellPx = 40,
    # 書き込み(区間の枠・想定ルート・番号付きの説明)。省略時は <レイアウト名>.notes.txt があれば読む。
    #   SECTION <名前> x0 z0 x1 z1 r g b   … 区間の枠(ワールド座標)
    #   ROUTE x,z x,z ...                   … 想定の道順(矢印。下に「高さの流れ」も描く)
    #   NOTE <番号> x z <説明>              … 地図に番号、図の下に説明
    [string]$Notes = ""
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
        Editable = ($t -contains "EDITABLE"); Zone = ($t -contains "RESPAWNZONE"); Glass = ($t -contains "GLASS")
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


# ---- 書き込み(区間・ルート・説明) ----
if (-not $Notes) { $Notes = $Layout -replace '\.txt$', '.notes.txt' }
elseif (-not [IO.Path]::IsPathRooted($Notes)) { $Notes = Join-Path $root $Notes }
$sections = @(); $route = @(); $noteItems = @(); $ghosts = @()
if (Test-Path $Notes) {
    foreach ($line in [IO.File]::ReadAllLines($Notes, [Text.Encoding]::UTF8)) {
        $s = $line.Trim().TrimStart([char]0xFEFF)
        if ($s -eq "" -or $s.StartsWith("#")) { continue }
        $tok = $s -split '\s+'
        switch ($tok[0]) {
            "SECTION" { $sections += [pscustomobject]@{ Name = $tok[1]; X0 = (Num $tok[2]); Z0 = (Num $tok[3]); X1 = (Num $tok[4]); Z1 = (Num $tok[5]); R = [int]$tok[6]; G = [int]$tok[7]; B = [int]$tok[8] } }
            "ROUTE" { foreach ($pt in $tok[1..($tok.Count - 1)]) { $xz = $pt -split ','; $route += , @((Num $xz[0]), (Num $xz[1])) } }
            "BUILD" {
                # BUILD Floor|Stairs|Wall x y z yaw … プレイヤーが建てる想定のピース(点線で描き、高さの流れにも入れる)
                $ty = @{ Wall = 0; Floor = 1; Stairs = 2 }[$tok[1]]
                $ghosts += [pscustomobject]@{ Type = $ty; X = (Num $tok[2]); Y = (Num $tok[3]); Z = (Num $tok[4]); SX = $Grid; SY = $(if ($ty -eq 0) { $Grid } else { 2 }); SZ = $(if ($ty -eq 0) { 1 } else { $Grid }); Yaw = ([int]$tok[5] % 4); Editable = $false; Zone = $false }
            }
            "NOTE" { $noteItems += [pscustomobject]@{ No = $tok[1]; X = (Num $tok[2]); Z = (Num $tok[3]); Text = (($tok[4..($tok.Count - 1)]) -join ' ') } }
        }
    }
}

$left = 46; $top = 86; $right = 46; $legendH = 150
$w = $left + $cols * $CellPx + $right
$w = [Math]::Max($w, $(if ($noteItems.Count -gt 0) { 760 } else { 560 }))
$profileH = if ($route.Count -ge 2) { 230 } else { 0 }
# 説明の行の高さを先に測る(折り返しを含める)。
$measureBmp = New-Object System.Drawing.Bitmap 1, 1
$mg = [System.Drawing.Graphics]::FromImage($measureBmp)
$noteFont = New-Object System.Drawing.Font "Meiryo", 10
$notesH = 0
foreach ($n in $noteItems) { $n | Add-Member -NotePropertyName H -NotePropertyValue ([Math]::Ceiling($mg.MeasureString($n.Text, $noteFont, ($w - 70)).Height) + 6); $notesH += $n.H }
if ($noteItems.Count -gt 0) { $notesH += 30 }
$mg.Dispose(); $measureBmp.Dispose()
$h = $top + $rows * $CellPx + 40 + $legendH + $profileH + $notesH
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
function ColName([int]$c) { if ($c -lt 0) { return "-" + (ColName (-$c - 1)) }; $n = $c; $s = ""; do { $s = [string][char][int](65 + ($n % 26)) + $s; $n = [int][Math]::Floor($n / 26) - 1 } while ($n -ge 0); return $s }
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

# ---- プレイヤーが建てる想定のピース(水色の点線) ----
foreach ($p in $ghosts) {
    $gp = PenOf 120 230 255 3; $gp.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dot
    if ($p.Type -eq 0) {
        if ($p.Yaw % 2 -eq 0) { $g.DrawLine($gp, (PX ($p.X - 45)), (PY $p.Z), (PX ($p.X + 45)), (PY $p.Z)) }
        else { $g.DrawLine($gp, (PX $p.X), (PY ($p.Z - 45)), (PX $p.X), (PY ($p.Z + 45))) }
        continue
    }
    $r = RectOf ($p.X - 45) ($p.Z - 45) ($p.X + 45) ($p.Z + 45)
    $g.FillRectangle((Brush 120 230 255 60), $r)
    $g.DrawRectangle($gp, ($r.X + 2), ($r.Y + 2), ($r.Width - 4), ($r.Height - 4))
    if ($p.Type -eq 2) {
        $cx = $r.X + $r.Width / 2; $cy = $r.Y + $r.Height / 2; $a = $r.Width * 0.3
        $dir = @(@(0, -1), @(1, 0), @(0, 1), @(-1, 0))[$p.Yaw]
        $pts = [System.Drawing.PointF[]]@((New-Object System.Drawing.PointF ($cx + $dir[0] * $a), ($cy + $dir[1] * $a)), (New-Object System.Drawing.PointF ($cx - $dir[0] * $a - $dir[1] * $a), ($cy - $dir[1] * $a + $dir[0] * $a)), (New-Object System.Drawing.PointF ($cx - $dir[0] * $a + $dir[1] * $a), ($cy - $dir[1] * $a - $dir[0] * $a)))
        $g.DrawPolygon((PenOf 120 230 255 2), $pts)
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
foreach ($p in ($pieces | Where-Object { $_.Type -eq 0 -and -not $_.Zone } | Sort-Object Editable)) {
    $pen = if ($p.Editable) { PenOf 214 140 60 5 } elseif ($p.Glass) { PenOf 120 210 255 5 } else { PenOf 225 228 235 5 }
    $half = $p.SX / 2
    if ($p.Yaw % 2 -eq 0) { $g.DrawLine($pen, (PX ($p.X - $half)), (PY $p.Z), (PX ($p.X + $half)), (PY $p.Z)) }
    else { $g.DrawLine($pen, (PX $p.X), (PY ($p.Z - $half)), (PX $p.X), (PY ($p.Z + $half))) }
}

# ---- 書き込み: 区間の枠・想定ルート・番号 ----
foreach ($s in $sections) {
    $r = RectOf $s.X0 $s.Z0 $s.X1 $s.Z1
    $pen = PenOf $s.R $s.G $s.B 3; $pen.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dash
    $g.DrawRectangle($pen, $r.X, $r.Y, $r.Width, $r.Height)
    $tag = $g.MeasureString($s.Name, $fontS)
    $g.FillRectangle((Brush $s.R $s.G $s.B 230), $r.X, ($r.Y - $tag.Height - 2), ($tag.Width + 6), ($tag.Height + 2))
    $g.DrawString($s.Name, $fontS, (Brush 20 20 24), ($r.X + 3), ($r.Y - $tag.Height - 1))
}
if ($route.Count -ge 2) {
    $routePen = PenOf 255 255 255 3 210
    $routePen.CustomEndCap = New-Object System.Drawing.Drawing2D.AdjustableArrowCap 4, 4
    for ($i = 1; $i -lt $route.Count; $i++) {
        $g.DrawLine($routePen, (PX $route[$i - 1][0]), (PY $route[$i - 1][1]), (PX $route[$i][0]), (PY $route[$i][1]))
    }
}
function NoteBadge([float]$x, [float]$y, [string]$no) {
    $g.FillEllipse((Brush 255 255 255), ($x - 10), ($y - 10), 20, 20)
    $g.DrawEllipse((PenOf 20 20 24 2), ($x - 10), ($y - 10), 20, 20)
    $g.DrawString($no, $fontS, (Brush 20 20 24), (New-Object System.Drawing.RectangleF ($x - 11), ($y - 10), 22, 20), $center)
}
foreach ($n in $noteItems) { NoteBadge (PX $n.X) (PY $n.Z) $n.No }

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
    @{ T = "ガラスの壁"; D = { param($x, $y) $g.DrawLine((PenOf 120 210 255 5), $x, $y + 7, $x + 18, $y + 7) } },
    @{ T = "編集できる壁/床"; D = { param($x, $y) $g.DrawLine((PenOf 214 140 60 5), $x, $y + 7, $x + 18, $y + 7) } },
    @{ T = "階段(三角 = 登る向き)"; D = { param($x, $y) $g.FillPolygon((Brush 245 210 90), [System.Drawing.PointF[]]@((New-Object System.Drawing.PointF ($x + 9), $y), (New-Object System.Drawing.PointF $x, ($y + 14)), (New-Object System.Drawing.PointF ($x + 18), ($y + 14)))) } }
)
$items2 = @(
    @{ T = "とげ床"; D = { param($x, $y) $g.FillRectangle((New-Object System.Drawing.Drawing2D.HatchBrush ([System.Drawing.Drawing2D.HatchStyle]::ZigZag), ([System.Drawing.Color]::FromArgb(230, 90, 80)), ([System.Drawing.Color]::FromArgb(60, 28, 30))), $x, $y, 18, 14) } },
    @{ T = "迫る壁(太線 = 板)"; D = { param($x, $y) $g.DrawRectangle((PenOf 250 150 50 2), $x, $y, 18, 14) } },
    @{ T = "建築禁止エリア"; D = { param($x, $y) $g.FillRectangle((Brush 170 110 230 90), $x, $y, 18, 14) } },
    @{ T = "矢印の中継地点"; D = { param($x, $y) $g.DrawEllipse((PenOf 120 220 255 2), $x + 2, $y, 14, 14) } },
    @{ T = "プレイヤーが建てる所"; D = { param($x, $y) $pp = PenOf 120 230 255 2; $pp.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dot; $g.DrawRectangle($pp, $x, $y, 18, 14) } }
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
$ly += 30

# ---- 高さの流れ(想定ルートに沿った断面) ----
if ($route.Count -ge 2) {
    $floorLv = @{}; $stairAt = @{}
    foreach ($p in @($pieces) + @($ghosts)) {
        if ($p.Zone) { continue }
        $key = "{0},{1}" -f [int][Math]::Floor($p.X / $Grid), [int][Math]::Floor($p.Z / $Grid)
        if ($p.Type -eq 1) { if (-not $floorLv.ContainsKey($key)) { $floorLv[$key] = @() }; $floorLv[$key] += [Math]::Round(($p.Y + $p.SY / 2) / $Grid) }
        elseif ($p.Type -eq 2) { $stairAt[$key] = $p }
    }
    $samples = @(); $dist = 0.0; $prev = $null
    for ($i = 1; $i -lt $route.Count; $i++) {
        $ax = $route[$i - 1][0]; $az = $route[$i - 1][1]; $bx = $route[$i][0]; $bz = $route[$i][1]
        $len = [Math]::Sqrt(($bx - $ax) * ($bx - $ax) + ($bz - $az) * ($bz - $az)); $steps = [Math]::Max(1, [int]($len / 15))
        for ($k = 0; $k -lt $steps; $k++) {
            $t = $k / $steps; $x = $ax + ($bx - $ax) * $t; $z = $az + ($bz - $az) * $t
            $c = [int][Math]::Floor($x / $Grid); $rr = [int][Math]::Floor($z / $Grid); $key = "$c,$rr"
            $cands = @()
            if ($floorLv.ContainsKey($key)) { $cands += $floorLv[$key] }
            if ($stairAt.ContainsKey($key)) {
                $st = $stairAt[$key]; $fx = ($x - $c * $Grid) / $Grid; $fz = ($z - $rr * $Grid) / $Grid
                $f = @($fz, $fx, (1 - $fz), (1 - $fx))[$st.Yaw]
                $cands += ([Math]::Round(($st.Y - $Grid / 2) / $Grid) + $f)
            }
            $kind = "floor"; $lvv = $null
            if ($cands.Count -gt 0) {
                $ref = if ($null -ne $prev) { $prev } else { $cands[0] }
                $lvv = ($cands | Sort-Object { [Math]::Abs($_ - $ref) } | Select-Object -First 1); $prev = $lvv
            }
            else {
                $kind = "gap"
                foreach ($s in $spikes) { if ($x -ge $s.X0 -and $x -le $s.X1 -and $z -ge $s.Z0 -and $z -le $s.Z1) { $kind = "spike" } }
            }
            $sec = $null
            foreach ($s in $sections) { if ($x -ge $s.X0 -and $x -le $s.X1 -and $z -ge $s.Z0 -and $z -le $s.Z1) { $sec = $s } }
            $samples += [pscustomobject]@{ D = $dist + $len * $t; X = $x; Z = $z; Lv = $lvv; Kind = $kind; Sec = $sec }
        }
        $dist += $len
    }
    $g.DrawString("高さの流れ（想定ルートに沿った断面。横 = 進んだ距離 / 縦 = 段。赤 = とげ＝自分で床を架ける所）", $fontS, $white, 12, $ly)
    $px0 = 50; $px1 = $w - 20; $base = $ly + 200; $unit = 30
    $maxLv = 5
    for ($lv = 0; $lv -le $maxLv; $lv++) {
        $yy = $base - $lv * $unit
        $g.DrawLine((PenOf 255 255 255 1 30), $px0, $yy, $px1, $yy)
        $g.DrawString([string]$lv, $fontS, (Brush 170 176 190), 30, ($yy - 8))
    }
    $sx = ($px1 - $px0) / [Math]::Max(1.0, $dist)
    $prevSec = $null
    foreach ($sm in $samples) {
        $x0 = $px0 + $sm.D * $sx; $bw = [Math]::Max(1.5, 15 * $sx + 0.6)
        if ($sm.Kind -eq "floor") {
            $col = if ($sm.Sec) { Brush $sm.Sec.R $sm.Sec.G $sm.Sec.B 200 } else { Brush 150 156 170 200 }
            $hh = [Math]::Max(2, $sm.Lv * $unit)
            $g.FillRectangle($col, $x0, ($base - $hh), $bw, $hh)
        }
        elseif ($sm.Kind -eq "spike") {
            $g.FillRectangle((Brush 230 80 70 230), $x0, ($base - 10), $bw, 10)
        }
        if ($sm.Sec -and $sm.Sec -ne $prevSec) {
            $g.DrawLine((PenOf $sm.Sec.R $sm.Sec.G $sm.Sec.B 1 200), $x0, ($base - $maxLv * $unit), $x0, $base)
            $g.DrawString($sm.Sec.Name, $fontS, (Brush $sm.Sec.R $sm.Sec.G $sm.Sec.B), ($x0 + 2), ($base - $maxLv * $unit - 16))
        }
        $prevSec = $sm.Sec
    }
    foreach ($n in $noteItems) {
        $best = $samples | Sort-Object { ($_.X - $n.X) * ($_.X - $n.X) + ($_.Z - $n.Z) * ($_.Z - $n.Z) } | Select-Object -First 1
        if ((($best.X - $n.X) * ($best.X - $n.X) + ($best.Z - $n.Z) * ($best.Z - $n.Z)) -gt $Grid * $Grid) { continue }   # ルートから離れた説明は断面に出さない
        $hh = if ($best.Kind -eq "floor") { $best.Lv * $unit } else { 10 }
        NoteBadge ($px0 + $best.D * $sx) ($base - $hh - 14) $n.No
    }
    $ly = $base + 26
}

# ---- 番号の説明 ----
if ($noteItems.Count -gt 0) {
    foreach ($n in $noteItems) {
        NoteBadge 22 ($ly + 10) $n.No
        $g.DrawString($n.Text, $noteFont, $white, (New-Object System.Drawing.RectangleF 40, $ly, ($w - 60), $n.H))
        $ly += $n.H
    }
}

$dir = Split-Path -Parent $Out
if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $bmp.Dispose()
"OK $Out  cols=$cols rows=$rows  A1 = grid($col0,$row0)"
