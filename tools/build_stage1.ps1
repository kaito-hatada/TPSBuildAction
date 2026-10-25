# ステージ1(応用ステージ)を作り直す(docs/応用ステージ_仕様書.md)。レイアウトと objects を新しく書く。
# 例: powershell -File tools/build_stage1.ps1 -Layout Stage1Layout.txt
#   今のファイルは上書きする(依頼者の調整中の版は、取り込む前に Stage1Layout_old*.txt として残す)。
# 1マス = 90。段1 = y 90。通路は3マス幅。北へ進み(x 0〜270)、角(z 720〜990)で東へ曲がってゴールへ。
#   区間1 2枚の迫る壁      : z 450〜720
#   区間2 止めてから渡る    : とげの穴 x 540〜990(5マス。最初の列は壁だけ建築禁止)
#   区間3 壊さず開けて降りる: 階段を置く所 x 1170〜1260、上の段 U x 1260〜1440(段2)、穴の下の小部屋 L x 1440〜1530
#   仕上げ 止めるか越えるか : 手前 x 1530〜1710(階段を置く所 x 1620〜1710)、低い迫る壁 x 1710〜2340(7マス・北から1枚)、ゴール x 2430〜2520
# 壁は「床のマス」と「段」から自動で作る(外側の辺・段差の面)。迫る壁の板が引っ込む所だけ、板の高さの壁を抜く。
param(
    [Parameter(Mandatory = $true)][string]$Layout
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($Layout)) { $Layout = Join-Path $root $Layout }
$objectsPath = $Layout -replace '\.txt$', '.objects.txt'
$utf8 = New-Object Text.UTF8Encoding $false
$G = 90

# ---------------- マス(キー "cx,cz" → 床の段。0 = とげの穴) ----------------
$cells = @{}
for ($cz = 0; $cz -le 10; $cz++) { for ($cx = 0; $cx -le 2; $cx++) { $cells["$cx,$cz"] = 1 } }
for ($cx = 3; $cx -le 27; $cx++) {
    for ($cz = 8; $cz -le 10; $cz++) {
        $layer = 1
        if ($cx -ge 6 -and $cx -le 10) { $layer = 0 }      # 区間2 とげの穴
        elseif ($cx -eq 14 -or $cx -eq 15) { $layer = 2 }  # 区間3 上の段 U
        $cells["$cx,$cz"] = $layer
    }
}

# 迫る壁の板が引っ込む所(その辺の、その高さの壁を置かない)。キー "cx,cz,向き"(W/E/N/S)。
$openings = @{}
function Open([int]$cx, [int]$cz, [string]$side, [int[]]$tiers) { $openings["$cx,$cz,$side"] = $tiers }
# 区間1(西と東から)
for ($cz = 5; $cz -le 7; $cz++) { Open 0 $cz 'W' @(135, 225); Open 2 $cz 'E' @(135, 225) }
# 区間2(北から)。板は穴の底から段2 の高さまで(穴の上に架けた床も壊す)ので、穴の北の辺は下の段の壁も抜く
for ($cx = 6; $cx -le 10; $cx++) { Open $cx 10 'N' @(45, 135, 225) }
# 区間3(北から)
Open 16 10 'N' @(135, 225)
# 仕上げ(北から1枚。低い板)
for ($cx = 19; $cx -le 25; $cx++) { Open $cx 10 'N' @(135) }

$walls = New-Object System.Collections.Generic.List[string]
$seen = @{}
function AddWall([int]$x, [int]$y, [int]$z, [int]$yaw, [string]$flag = "") {
    $key = "$x,$y,$z,$yaw"
    if ($seen.ContainsKey($key)) { return }
    $seen[$key] = $true
    $s = "0 $x $y $z 90 90 1 $yaw"
    if ($flag) { $s += " $flag" }
    $walls.Add($s)
}
function EdgeWall([int]$cx, [int]$cz, [string]$side, [int]$y, [string]$flag = "") {
    switch ($side) {
        'W' { AddWall ($cx * $G) $y ($cz * $G + 45) 1 $flag }
        'E' { AddWall (($cx + 1) * $G) $y ($cz * $G + 45) 1 $flag }
        'S' { AddWall ($cx * $G + 45) $y ($cz * $G) 0 $flag }
        'N' { AddWall ($cx * $G + 45) $y (($cz + 1) * $G) 0 $flag }
    }
}

# 区間3 の小部屋 L の出口(x 1530 の線)。真ん中の列だけ木目、上の段は灰色(段2 から仕上げの通路へ渡れないように)。
$special = @{ "16,8,E" = $true; "16,9,E" = $true; "16,10,E" = $true }
foreach ($cz in 8, 9, 10) {
    if ($cz -eq 9) { EdgeWall 16 $cz 'E' 135 "EDITABLE" } else { EdgeWall 16 $cz 'E' 135 }
    EdgeWall 16 $cz 'E' 225
    EdgeWall 16 $cz 'E' 315
}

$dirs = @(@('W', -1, 0), @('E', 1, 0), @('S', 0, -1), @('N', 0, 1))
foreach ($key in $cells.Keys) {
    $p = $key.Split(','); $cx = [int]$p[0]; $cz = [int]$p[1]; $layer = $cells[$key]
    foreach ($d in $dirs) {
        $side = $d[0]; $nk = "$($cx + $d[1]),$($cz + $d[2])"
        if ($special.ContainsKey("$cx,$cz,$side")) { continue }
        $skip = @()
        if ($openings.ContainsKey("$cx,$cz,$side")) { $skip = $openings["$cx,$cz,$side"] }
        if (-not $cells.ContainsKey($nk)) {
            # 外側の辺: 地面の下(段0)から段4 の高さまで
            foreach ($y in 45, 135, 225, 315) { if ($skip -notcontains $y) { EdgeWall $cx $cz $side $y } }
        }
        else {
            # 段差の面(高い方から作る)
            $nl = $cells[$nk]
            for ($k = $nl; $k -lt $layer; $k++) { $y = $k * $G + 45; if ($skip -notcontains $y) { EdgeWall $cx $cz $side $y } }
        }
    }
}

# 迫る壁の板の箱(引っ込んだ板の後ろと両端。板の厚み 90 = 1マス)
function BoxBackZ([int]$cx0, [int]$cx1, [int]$z, [int[]]$tiers) { for ($cx = $cx0; $cx -le $cx1; $cx++) { foreach ($y in $tiers) { AddWall ($cx * $G + 45) $y $z 0 } } }
function BoxCapX([int]$x, [int]$zc, [int[]]$tiers) { foreach ($y in $tiers) { AddWall $x $y $zc 1 } }
function BoxBackX([int]$x, [int]$cz0, [int]$cz1, [int[]]$tiers) { for ($cz = $cz0; $cz -le $cz1; $cz++) { foreach ($y in $tiers) { AddWall $x $y ($cz * $G + 45) 1 } } }
function BoxCapZ([int]$xc, [int]$z, [int[]]$tiers) { foreach ($y in $tiers) { AddWall $xc $y $z 0 } }
# 区間1(西 x -90〜0・東 x 270〜360)
BoxBackX (-90) 5 7 @(135, 225); BoxCapZ (-45) 450 @(135, 225); BoxCapZ (-45) 720 @(135, 225)
BoxBackX 360 5 7 @(135, 225); BoxCapZ 315 450 @(135, 225); BoxCapZ 315 720 @(135, 225)
# 区間2(北 z 990〜1080、x 540〜990)
BoxBackZ 6 10 1080 @(45, 135, 225); BoxCapX 540 1035 @(45, 135, 225); BoxCapX 990 1035 @(45, 135, 225)
# 区間3(北 z 990〜1080、x 1440〜1530)
BoxBackZ 16 16 1080 @(135, 225); BoxCapX 1440 1035 @(135, 225); BoxCapX 1530 1035 @(135, 225)
# 仕上げ(北 z 990〜1080、x 1710〜2340)
BoxBackZ 19 25 1080 @(135); BoxCapX 1710 1035 @(135); BoxCapX 2340 1035 @(135)

# 床
$floors = New-Object System.Collections.Generic.List[string]
foreach ($key in ($cells.Keys | Sort-Object { [int]($_.Split(',')[1]) }, { [int]($_.Split(',')[0]) })) {
    $p = $key.Split(','); $cx = [int]$p[0]; $cz = [int]$p[1]; $layer = $cells[$key]
    if ($layer -le 0) { continue }
    $floors.Add("1 $($cx * $G + 45) $($layer * $G - 1) $($cz * $G + 45) 90 2 90 0")
}

# 復活の範囲(各区間の手前)。「1 中心 180 中心 大きさ 180 大きさ 0 RESPAWNZONE 復活地点」
$zones = @(
    '1 135 180 360 270 180 180 0 RESPAWNZONE 135 90 360',      # 区間1 の手前
    '1 135 180 855 270 180 270 0 RESPAWNZONE 135 90 855',      # 角(区間2 の手前)
    '1 1080 180 855 180 180 270 0 RESPAWNZONE 1080 90 855',    # 穴の先(区間3 の手前)
    '1 1350 270 855 180 180 270 0 RESPAWNZONE 1350 180 855',   # 上の段 U
    '1 1620 180 855 180 180 270 0 RESPAWNZONE 1575 90 855'     # 仕上げの手前
)

$all = New-Object System.Collections.Generic.List[string]
$all.AddRange($floors)
$all.AddRange($walls)
$all.AddRange([string[]]$zones)
[IO.File]::WriteAllLines($Layout, $all, $utf8)
Write-Output "layout: floors $($floors.Count) / walls $($walls.Count) / zones $($zones.Count) -> $Layout"

# ---------------- objects ----------------
$goal = '2475,90,855'
$obj = @(
    '# TPSBuildAction stage objects v1',
    'SPAWN pos=135,90,135 yaw=0',
    "GOAL pos=$goal radius=42 pole=240 clothYaw=0",
    # 区間1 2枚の迫る壁(西と東から)。上は建築禁止(階段で越えられない)
    'CRUSHER name=CR_S1 mode=Cycle axis=X center=135,90,585 lane=270 length=270 height=180 thickness=90 closeSpeed=60 openSpeed=90 closedHold=1.5 openHold=2.5 startDelay=0 kill=1 respawn=135,90,360 plates=2',
    'NOBUILD name=NB_S1 box=0,185,450..270,600,720',
    # 区間2 止めてから渡る(北から1枚。穴の底から段2 の高さまでの板で、穴の上に架けた床も壊す)。
    # 穴の最初の列は壁だけ建築禁止(床は置ける)= 止める壁は2枚目の床の上。穴の上の高い所も建築禁止(上を越えられない)。
    'CRUSHER name=CR_S2 mode=Cycle axis=Z center=765,0,855 lane=270 length=450 height=270 thickness=90 closeSpeed=70 openSpeed=90 closedHold=1.5 openHold=2.5 startDelay=0 kill=1 respawn=135,90,855 plates=1 side=B',
    'SPIKES name=SP_S2 min=540,720 max=990,990 baseY=0 killY=45 radius=18 height=70 spacing=50',
    'NOBUILD name=NB_S2 box=540,95,720..630,600,990',
    'NOBUILD name=NB_S2_HIGH box=630,185,720..990,600,990',
    # 区間3 壊さず開けて降りる(北から1枚。段1〜2 の高さ。小部屋 L は建築禁止)
    'CRUSHER name=CR_S3 mode=Cycle axis=Z center=1485,90,855 lane=270 length=90 height=180 thickness=90 closeSpeed=80 openSpeed=90 closedHold=2 openHold=1 startDelay=0 kill=1 respawn=1350,180,855 plates=1 side=B',
    'NOBUILD name=NB_S3 box=1440,60,720..1530,175,990',
    # 仕上げ 止めるか越えるか(北から1枚。低い板 = 上の床と人には当たらない)。7マスと速さで、ダッシュでは下を抜けられない。
    # 仕様書の「板2枚」は、開いている間に壁を2枚置く時間が1秒ほどしか無いので1枚にした(docs/応用ステージ_仕様書.md 実装メモ)。
    'CRUSHER name=CR_FIN mode=Cycle axis=Z center=2025,90,855 lane=270 length=630 height=80 thickness=90 closeSpeed=250 openSpeed=400 closedHold=1.5 openHold=0.3 startDelay=0 kill=1 respawn=1575,90,855 plates=1 side=B',
    'GUIDE order=1 pos=135,90,855 radius=135',
    'GUIDE order=2 pos=1080,90,855 radius=135',
    'GUIDE order=3 pos=1575,90,855 radius=135',
    "CAMCUE name=CAM_INTRO start=spawn look=$goal turn=0.6 hold=2 return=0.8 zoomFov=45 zoomIn=0.6 lock=1 once=1 style=flyover height=600 dist=600 rise=0.8 travel=1.6 marker=MK_GOAL",
    'MARKER name=MK_GOAL target=goal kind=arrow color=1,0.86,0.2,1 size=1 height=320 bob=1 spin=1 beam=1 show=cue,always,near',
    'TEXTUI name=TX_GOAL text="ゴールを目指せ！！" pos=0.5,0.62 size=64 scale=1 rot=0 color=1,0.86,0.2,1 shadow=1 area=0,0,0..0,0,0 seconds=0 fadeIn=0.25 fadeOut=0.4 once=1 cue=CAM_INTRO',
    'TEXTUI name=TX_TITLE text="ステージ1　応用" pos=0.5,0.3 size=64 scale=1 rot=0 color=1,0.86,0.2,1 shadow=1 area=0,60,0..270,360,270 seconds=2.2 fadeIn=0.25 fadeOut=0.4 once=1',
    'TEXTUI name=TX_DESC text="覚えた建築と編集を組み合わせて進め！！" pos=0.5,0.4 size=36 scale=1 rot=0 color=1,1,1,1 shadow=1 area=0,60,0..270,360,270 seconds=2.2 fadeIn=0.25 fadeOut=0.4 once=1',
    'TEXTUI name=TX_S1 text="板が2枚なら、壁も2枚" pos=0.5,0.3 size=44 scale=1 rot=0 color=1,1,1,1 shadow=1 area=0,60,270..270,360,450 seconds=3 fadeIn=0.25 fadeOut=0.4 once=1',
    'TEXTUI name=TX_S2 text="とげの上の迫る壁を止めて、渡ろう" pos=0.5,0.3 size=44 scale=1 rot=0 color=1,1,1,1 shadow=1 area=270,60,720..540,360,990 seconds=3 fadeIn=0.25 fadeOut=0.4 once=1',
    'TEXTUI name=TX_S3 text="壁で止めたまま、下へ降りよう" pos=0.5,0.3 size=44 scale=1 rot=0 color=1,1,1,1 shadow=1 area=1260,150,720..1440,450,990 seconds=3 fadeIn=0.25 fadeOut=0.4 once=1',
    'TEXTUI name=TX_FIN text="止めるか、越えるか" pos=0.5,0.3 size=44 scale=1 rot=0 color=1,1,1,1 shadow=1 area=1530,60,720..1710,360,990 seconds=3 fadeIn=0.25 fadeOut=0.4 once=1'
)
[IO.File]::WriteAllLines($objectsPath, [string[]]$obj, $utf8)
Write-Output "objects: $($obj.Count) lines -> $objectsPath"
